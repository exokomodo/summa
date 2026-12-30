#include <komodo/km_ui.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static float km_ui_snap_px(const KmUiContext* ui, float v) {
    float dpr = (ui && ui->pixel_scale >= 0.5f && isfinite(ui->pixel_scale)) ? ui->pixel_scale : 1.0f;
    return floorf(v * dpr + 0.5f) / dpr;
}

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

static bool km_ascii_strieq(const char* a, const char* b) {
    if (!a || !b)
        return false;
    while (*a && *b) {
        unsigned char ca = (unsigned char)*a;
        unsigned char cb = (unsigned char)*b;
        if (ca >= 'A' && ca <= 'Z')
            ca = (unsigned char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z')
            cb = (unsigned char)(cb - 'A' + 'a');
        if (ca != cb)
            return false;
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

static float km_ui_clamp_min0(float v, float lo, float hi, float fallback) {
    if (!isfinite(v) || v < 0.0f)
        return fallback;
    if (v < lo)
        return lo;
    if (v > hi)
        return hi;
    return v;
}

static float km_ui_clamp_pos(float v, float lo, float hi, float fallback) {
    if (!isfinite(v) || v <= 0.0f)
        return fallback;
    if (v < lo)
        return lo;
    if (v > hi)
        return hi;
    return v;
}

static KmUiTheme km_ui_sanitize_theme(KmUiTheme t) {
    t.font_scale       = km_ui_clamp_pos(t.font_scale, 0.5f, 8.0f, 1.5f);
    t.padding          = km_ui_clamp_min0(t.padding, 0.0f, 64.0f, 0.0f);
    t.spacing          = km_ui_clamp_min0(t.spacing, 0.0f, 64.0f, 0.0f);
    t.header_height    = km_ui_clamp_pos(t.header_height, 12.0f, 96.0f, 26.0f);
    t.border_width     = km_ui_clamp_min0(t.border_width, 0.0f, 8.0f, 0.0f);
    t.widget_padding_x = km_ui_clamp_min0(t.widget_padding_x, 0.0f, 48.0f, 0.0f);
    return t;
}

static float km_ui_effective_font_scale(const KmUiContext* ui) {
    return ui ? km_ui_clamp_pos(ui->theme.font_scale, 0.5f, 8.0f, 1.5f) : 1.5f;
}

static float km_ui_effective_padding(const KmUiContext* ui) {
    return ui ? km_ui_clamp_min0(ui->theme.padding, 0.0f, 64.0f, 0.0f) : 10.0f;
}

static float km_ui_effective_spacing(const KmUiContext* ui) {
    return ui ? km_ui_clamp_min0(ui->theme.spacing, 0.0f, 64.0f, 0.0f) : 6.0f;
}

static float km_ui_effective_header_height(const KmUiContext* ui) {
    return ui ? km_ui_clamp_pos(ui->theme.header_height, 12.0f, 96.0f, 26.0f) : 26.0f;
}

static float km_ui_effective_border_width(const KmUiContext* ui) {
    return ui ? km_ui_clamp_min0(ui->theme.border_width, 0.0f, 8.0f, 0.0f) : 1.0f;
}

static float km_ui_effective_widget_padding_x(const KmUiContext* ui) {
    return ui ? km_ui_clamp_min0(ui->theme.widget_padding_x, 0.0f, 48.0f, 0.0f) : 6.0f;
}

typedef struct {
    const char* name;
    KmUiTheme   theme;
} KmUiPresetEntry;

static const KmUiPresetEntry KM_UI_PRESETS[] = {
    {
        "midnight",
        {
            .panel_bg               = {24, 27, 34, 240},
            .panel_border           = {66, 75, 92, 255},
            .header_bg              = {36, 42, 54, 255},
            .widget_bg              = {44, 50, 64, 255},
            .widget_hover           = {58, 67, 86, 255},
            .widget_active          = {76, 92, 120, 255},
            .accent                 = {92, 184, 255, 255},
            .text                   = {235, 240, 246, 255},
            .muted_text             = {156, 166, 184, 255},
            .font_scale             = 1.5f,
            .padding                = 10.0f,
            .spacing                = 6.0f,
            .header_text            = {235, 240, 246, 255},
            .widget_border          = {66, 75, 92, 255},
            .widget_hover_border    = {92, 184, 255, 255},
            .slider_fill            = {92, 184, 255, 115},
            .input_bg               = {18, 20, 26, 255},
            .swatch_selected_border = {255, 255, 255, 255},
            .font_id                = 0u,
            .header_height          = 26.0f,
            .border_width           = 1.0f,
            .widget_padding_x       = 6.0f,
            .enable_ellipsis        = true,
        },
    },
    {
        "paper",
        {
            .panel_bg               = {244, 240, 232, 248},
            .panel_border           = {184, 174, 158, 255},
            .header_bg              = {228, 221, 208, 255},
            .widget_bg              = {236, 231, 220, 255},
            .widget_hover           = {224, 217, 204, 255},
            .widget_active          = {208, 199, 184, 255},
            .accent                 = {204, 92, 54, 255},
            .text                   = {38, 35, 30, 255},
            .muted_text             = {112, 104, 92, 255},
            .font_scale             = 1.5f,
            .padding                = 10.0f,
            .spacing                = 6.0f,
            .header_text            = {38, 35, 30, 255},
            .widget_border          = {172, 162, 146, 255},
            .widget_hover_border    = {204, 92, 54, 255},
            .slider_fill            = {204, 92, 54, 105},
            .input_bg               = {252, 250, 245, 255},
            .swatch_selected_border = {32, 30, 26, 255},
            .font_id                = 0u,
            .header_height          = 26.0f,
            .border_width           = 1.0f,
            .widget_padding_x       = 6.0f,
            .enable_ellipsis        = true,
        },
    },
    {
        "blueprint",
        {
            .panel_bg               = {14, 34, 64, 242},
            .panel_border           = {72, 140, 214, 255},
            .header_bg              = {20, 48, 88, 255},
            .widget_bg              = {22, 52, 94, 255},
            .widget_hover           = {30, 68, 120, 255},
            .widget_active          = {42, 88, 150, 255},
            .accent                 = {102, 217, 255, 255},
            .text                   = {224, 242, 255, 255},
            .muted_text             = {142, 184, 224, 255},
            .font_scale             = 1.5f,
            .padding                = 10.0f,
            .spacing                = 6.0f,
            .header_text            = {224, 242, 255, 255},
            .widget_border          = {64, 128, 198, 255},
            .widget_hover_border    = {102, 217, 255, 255},
            .slider_fill            = {102, 217, 255, 115},
            .input_bg               = {10, 24, 48, 255},
            .swatch_selected_border = {235, 248, 255, 255},
            .font_id                = 0u,
            .header_height          = 26.0f,
            .border_width           = 1.0f,
            .widget_padding_x       = 6.0f,
            .enable_ellipsis        = true,
        },
    },
    {
        "amber",
        {
            .panel_bg               = {26, 20, 14, 244},
            .panel_border           = {122, 86, 36, 255},
            .header_bg              = {44, 32, 18, 255},
            .widget_bg              = {48, 36, 22, 255},
            .widget_hover           = {68, 50, 28, 255},
            .widget_active          = {92, 66, 34, 255},
            .accent                 = {255, 179, 56, 255},
            .text                   = {252, 220, 156, 255},
            .muted_text             = {184, 144, 88, 255},
            .font_scale             = 1.5f,
            .padding                = 10.0f,
            .spacing                = 6.0f,
            .header_text            = {255, 212, 128, 255},
            .widget_border          = {112, 78, 34, 255},
            .widget_hover_border    = {255, 179, 56, 255},
            .slider_fill            = {255, 179, 56, 115},
            .input_bg               = {18, 14, 10, 255},
            .swatch_selected_border = {255, 232, 176, 255},
            .font_id                = 0u,
            .header_height          = 26.0f,
            .border_width           = 1.0f,
            .widget_padding_x       = 6.0f,
            .enable_ellipsis        = true,
        },
    },
    {
        "forest",
        {
            .panel_bg               = {20, 30, 24, 242},
            .panel_border           = {62, 92, 72, 255},
            .header_bg              = {28, 44, 34, 255},
            .widget_bg              = {34, 52, 40, 255},
            .widget_hover           = {46, 70, 54, 255},
            .widget_active          = {58, 90, 68, 255},
            .accent                 = {110, 214, 148, 255},
            .text                   = {226, 242, 230, 255},
            .muted_text             = {146, 178, 156, 255},
            .font_scale             = 1.5f,
            .padding                = 10.0f,
            .spacing                = 6.0f,
            .header_text            = {226, 242, 230, 255},
            .widget_border          = {62, 92, 72, 255},
            .widget_hover_border    = {110, 214, 148, 255},
            .slider_fill            = {110, 214, 148, 115},
            .input_bg               = {14, 22, 17, 255},
            .swatch_selected_border = {240, 252, 244, 255},
            .font_id                = 0u,
            .header_height          = 26.0f,
            .border_width           = 1.0f,
            .widget_padding_x       = 6.0f,
            .enable_ellipsis        = true,
        },
    },
    {
        "high-contrast",
        {
            .panel_bg               = {0, 0, 0, 255},
            .panel_border           = {255, 255, 255, 255},
            .header_bg              = {18, 18, 18, 255},
            .widget_bg              = {12, 12, 12, 255},
            .widget_hover           = {36, 36, 36, 255},
            .widget_active          = {64, 64, 64, 255},
            .accent                 = {255, 230, 0, 255},
            .text                   = {255, 255, 255, 255},
            .muted_text             = {212, 212, 212, 255},
            .font_scale             = 1.5f,
            .padding                = 10.0f,
            .spacing                = 6.0f,
            .header_text            = {255, 255, 255, 255},
            .widget_border          = {255, 255, 255, 255},
            .widget_hover_border    = {255, 230, 0, 255},
            .slider_fill            = {20, 110, 185, 230},
            .input_bg               = {0, 0, 0, 255},
            .swatch_selected_border = {255, 230, 0, 255},
            .font_id                = 0u,
            .header_height          = 26.0f,
            .border_width           = 2.0f,
            .widget_padding_x       = 6.0f,
            .enable_ellipsis        = true,
        },
    },
};

static KmFontId km_ui_active_font(const KmUiContext* ui, const KmFont** out_font) {
    if (out_font)
        *out_font = nullptr;
    if (!ui || ui->theme.font_id == 0u || !ui->fonts)
        return 0u;
    const KmFont* f = km_font_get(ui->fonts, ui->theme.font_id);
    if (!f)
        return 0u;
    if (out_font)
        *out_font = f;
    return ui->theme.font_id;
}

static float km_ui_line_height(const KmUiContext* ui) {
    const KmFont* f = nullptr;
    if (km_ui_active_font(ui, &f) != 0u && f)
        return f->line_height;
    return 7.0f * km_ui_effective_font_scale(ui);
}

static void km_ui_draw_text_str(KmUiContext* ui, const char* text, float x, float y, KmColor color) {
    if (!ui || !ui->dl || !text || !*text)
        return;
    KmFontId fid = km_ui_active_font(ui, nullptr);
    if (fid != 0u) {
        km_draw_text_font(ui->dl, fid, text, x, y, color);
    } else {
        km_draw_text(ui->dl, text, x, y, km_ui_effective_font_scale(ui), color);
    }
}

/* Measure up to 3 concatenated slices in one pass so bitmap -1*scale spacing matches verbatim rendering. */
static KmVec2 km_ui_measure_slices(
    const KmUiContext* ui, const char* s1, size_t n1, const char* s2, size_t n2, const char* s3, size_t n3) {
    const char* slices[3] = {s1, s2, s3};
    size_t      lens[3]   = {s1 ? n1 : 0u, s2 ? n2 : 0u, s3 ? n3 : 0u};
    size_t      total_len = lens[0] + lens[1] + lens[2];
    if (total_len == 0u)
        return (KmVec2){0.0f, 0.0f};

    const KmFont* f   = nullptr;
    KmFontId      fid = km_ui_active_font(ui, &f);
    if (fid != 0u && f) {
        float max_w = 0.0f;
        float cur_w = 0.0f;
        int   lines = 1;
        for (size_t si = 0u; si < 3u; ++si) {
            const char* p = slices[si];
            size_t      i = 0u;
            while (i < lens[si]) {
                int gi = km_utf8_next_glyph_index(p, lens[si], &i);
                if (gi == -2) {
                    if (cur_w > max_w)
                        max_w = cur_w;
                    cur_w = 0.0f;
                    lines++;
                    continue;
                }
                if (gi < 0)
                    continue;
                cur_w += f->glyphs[gi].xadvance;
            }
        }
        if (cur_w > max_w)
            max_w = cur_w;
        return (KmVec2){max_w, (float)lines * f->line_height};
    }

    float scale    = km_ui_effective_font_scale(ui);
    float max_cols = 0.0f;
    float cur_cols = 0.0f;
    int   lines    = 1;
    for (size_t si = 0u; si < 3u; ++si) {
        const char* p = slices[si];
        size_t      i = 0u;
        while (i < lens[si]) {
            char c = km_utf8_next_ascii(p, lens[si], &i);
            if (c == '\n') {
                if (cur_cols > max_cols)
                    max_cols = cur_cols;
                cur_cols = 0.0f;
                lines++;
            } else {
                cur_cols += 6.0f;
            }
        }
    }
    if (cur_cols > max_cols)
        max_cols = cur_cols;
    float w = max_cols > 0.0f ? (max_cols - 1.0f) * scale : 0.0f;
    float h = (lines == 1) ? 7.0f * scale : ((float)(lines - 1) * 9.0f + 7.0f) * scale;
    return (KmVec2){w, h};
}

static size_t km_ui_fit_prefix_len(const KmUiContext* ui,
                                   const char*        text,
                                   size_t             limit,
                                   const char*        s2,
                                   size_t             n2,
                                   const char*        s3,
                                   size_t             n3,
                                   float              max_width) {
    size_t lo = 0u;
    size_t hi = limit;
    while (lo < hi) {
        size_t mid = lo + (hi - lo + 1u) / 2u;
        if (km_ui_measure_slices(ui, text, mid, s2, n2, s3, n3).x <= max_width) {
            lo = mid;
        } else {
            hi = mid - 1u;
        }
    }
    return lo;
}

static uint32_t km_color_luma(KmColor c) {
    return (uint32_t)c.r * 299u + (uint32_t)c.g * 587u + (uint32_t)c.b * 114u;
}

static KmColor km_ui_contrast_text(const KmUiTheme* theme, KmColor bg) {
    KmColor candidates[3] = {
        theme->text,
        theme->input_bg,
        theme->swatch_selected_border,
    };
    uint32_t bg_luma   = km_color_luma(bg);
    KmColor  best      = theme->text;
    uint32_t best_diff = 0u;
    for (size_t i = 0u; i < 3u; ++i) {
        uint32_t cl   = km_color_luma(candidates[i]);
        uint32_t diff = bg_luma > cl ? (bg_luma - cl) : (cl - bg_luma);
        if (diff > best_diff) {
            best_diff = diff;
            best      = candidates[i];
        }
    }
    best.a = 255u;
    return best;
}

static KmRect km_ui_next_rect(KmUiContext* ui) {
    float pad     = km_ui_effective_padding(ui);
    float sp      = km_ui_effective_spacing(ui);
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
    bool in_clip = true;
    if (ui->scroll_stack_depth > 0u) {
        KmRect vp = ui->scroll_stack[ui->scroll_stack_depth - 1u].viewport;
        KmRect pr = ui->scroll_stack[0].saved_panel_rect;
        if (pr.w > 0.0f && pr.h > 0.0f) {
            float  hdr_h = km_ui_effective_header_height(ui);
            KmRect body  = {pr.x, pr.y + hdr_h, pr.w, pr.h - hdr_h};
            vp           = km_rect_intersect(vp, body);
        }
        in_clip = (vp.w > 0.0f && vp.h > 0.0f) && km_rect_contains(vp, ui->input->mouse_x, ui->input->mouse_y);
    } else if (ui->in_panel) {
        float  hdr_h = km_ui_effective_header_height(ui);
        KmRect body  = {ui->panel_rect.x, ui->panel_rect.y + hdr_h, ui->panel_rect.w, ui->panel_rect.h - hdr_h};
        in_clip = (body.w > 0.0f && body.h > 0.0f) && km_rect_contains(body, ui->input->mouse_x, ui->input->mouse_y);
    }
    bool lock_other = (ui->active_id != 0u && ui->active_id != id);
    bool hovered    = !lock_other && in_clip && km_rect_contains(r, ui->input->mouse_x, ui->input->mouse_y);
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
    return KM_UI_PRESETS[0].theme;
}

bool km_ui_theme_preset(const char* name, KmUiTheme* out) {
    if (!name || !out)
        return false;
    size_t n = km_ui_theme_preset_count();
    for (size_t i = 0u; i < n; ++i) {
        if (km_ascii_strieq(name, KM_UI_PRESETS[i].name)) {
            *out = KM_UI_PRESETS[i].theme;
            return true;
        }
    }
    return false;
}

size_t km_ui_theme_preset_count(void) {
    return sizeof(KM_UI_PRESETS) / sizeof(KM_UI_PRESETS[0]);
}

const char* km_ui_theme_preset_name(size_t index) {
    if (index >= km_ui_theme_preset_count())
        return nullptr;
    return KM_UI_PRESETS[index].name;
}

void km_ui_init(KmUiContext* ui) {
    if (!ui)
        return;
    memset(ui, 0, sizeof(*ui));
    ui->theme       = km_ui_default_theme();
    ui->pixel_scale = 1.0f;
}

void km_ui_bind_fonts(KmUiContext* ui, const KmFontStore* fonts) {
    if (!ui)
        return;
    ui->fonts = fonts;
}

void km_ui_set_pixel_scale(KmUiContext* ui, float pixel_scale) {
    if (!ui)
        return;
    ui->pixel_scale = (pixel_scale >= 0.5f && isfinite(pixel_scale)) ? pixel_scale : 1.0f;
}

void km_ui_bind_clipboard(KmUiContext* ui, KmUiClipboardGetFn get_fn, KmUiClipboardSetFn set_fn, void* userdata) {
    if (!ui)
        return;
    ui->clipboard_get      = get_fn;
    ui->clipboard_set      = set_fn;
    ui->clipboard_userdata = userdata;
}

void km_ui_set_theme(KmUiContext* ui, KmUiTheme theme) {
    if (!ui)
        return;
    ui->theme = km_ui_sanitize_theme(theme);
}

KmUiTheme km_ui_get_theme(const KmUiContext* ui) {
    if (!ui)
        return km_ui_default_theme();
    return ui->theme;
}

bool km_ui_set_theme_preset(KmUiContext* ui, const char* preset_name) {
    if (!ui || !preset_name)
        return false;
    KmUiTheme next = {0};
    if (!km_ui_theme_preset(preset_name, &next))
        return false;
    ui->theme = km_ui_sanitize_theme(next);
    return true;
}

bool km_ui_push_theme(KmUiContext* ui, KmUiTheme theme) {
    if (!ui || ui->theme_stack_depth >= KM_UI_THEME_STACK_CAP)
        return false;
    ui->theme_stack[ui->theme_stack_depth++] = ui->theme;
    ui->theme                                = km_ui_sanitize_theme(theme);
    return true;
}

bool km_ui_pop_theme(KmUiContext* ui) {
    if (!ui || ui->theme_stack_depth == 0u)
        return false;
    ui->theme = ui->theme_stack[--ui->theme_stack_depth];
    return true;
}

KmVec2 km_ui_measure_text(const KmUiContext* ui, const char* text) {
    if (!text || !*text)
        return (KmVec2){0.0f, 0.0f};
    return km_ui_measure_slices(ui, text, strlen(text), nullptr, 0u, nullptr, 0u);
}

size_t km_ui_fit_text(const KmUiContext* ui, const char* text, float max_width, char* out, size_t out_cap) {
    if (!out || out_cap == 0u)
        return 0u;
    out[0] = '\0';
    if (!text || !*text || !isfinite(max_width) || max_width <= 0.0f)
        return 0u;

    size_t len       = strlen(text);
    size_t max_chars = out_cap - 1u;
    if (len <= max_chars && km_ui_measure_slices(ui, text, len, nullptr, 0u, nullptr, 0u).x <= max_width) {
        memcpy(out, text, len);
        out[len] = '\0';
        return len;
    }

    bool enable_ellipsis = ui ? ui->theme.enable_ellipsis : true;
    if (!enable_ellipsis) {
        size_t limit = len < max_chars ? len : max_chars;
        size_t k     = km_ui_fit_prefix_len(ui, text, limit, nullptr, 0u, nullptr, 0u, max_width);
        if (k > 0u)
            memcpy(out, text, k);
        out[k] = '\0';
        return k;
    }

    if (max_chars >= 3u && km_ui_measure_slices(ui, "...", 3u, nullptr, 0u, nullptr, 0u).x <= max_width) {
        size_t avail = max_chars - 3u;
        size_t limit = len < avail ? len : avail;
        size_t k     = km_ui_fit_prefix_len(ui, text, limit, "...", 3u, nullptr, 0u, max_width);
        while (k > 0u && (((unsigned char)text[k]) & 0xC0u) == 0x80u) {
            k--;
        }
        while (k > 1u && (text[k - 1u] == ' ' || text[k - 1u] == '\t')) {
            k--;
        }
        if (k > 0u)
            memcpy(out, text, k);
        memcpy(out + k, "...", 3u);
        out[k + 3u] = '\0';
        return k + 3u;
    }

    if (max_chars >= 2u && km_ui_measure_slices(ui, "..", 2u, nullptr, 0u, nullptr, 0u).x <= max_width) {
        memcpy(out, "..", 2u);
        out[2] = '\0';
        return 2u;
    }

    if (max_chars >= 1u && km_ui_measure_slices(ui, ".", 1u, nullptr, 0u, nullptr, 0u).x <= max_width) {
        out[0] = '.';
        out[1] = '\0';
        return 1u;
    }

    out[0] = '\0';
    return 0u;
}

void km_ui_begin(KmUiContext* ui, KmDrawList* dl, const KmInputState* input) {
    if (!ui)
        return;
    ui->dl                 = dl;
    ui->input              = input;
    ui->hot_id             = 0;
    ui->pointer_consumed   = false;
    ui->in_panel           = false;
    ui->scroll_stack_depth = 0u;
}

void km_ui_end(KmUiContext* ui) {
    if (!ui)
        return;
    while (ui->scroll_stack_depth > 0u)
        km_ui_end_scroll(ui);
    if (ui->in_panel)
        km_ui_end_panel(ui);
    if (ui->input && ui->input->mouse_pressed[KM_MOUSE_LEFT] && ui->hot_id == 0u) {
        ui->focus_id     = 0u;
        ui->text_edit_id = 0u;
        ui->text_has_sel = false;
    }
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
    float header_h = km_ui_effective_header_height(ui);
    float border_w = km_ui_effective_border_width(ui);
    float pad      = km_ui_effective_padding(ui);
    km_draw_rect(ui->dl, rect, ui->theme.panel_bg);
    km_draw_rect(ui->dl, (KmRect){rect.x, rect.y, rect.w, header_h}, ui->theme.header_bg);
    km_draw_rect_lines(ui->dl, rect, border_w, ui->theme.panel_border);
    if (title && *title) {
        float avail_w = rect.w - 2.0f * pad;
        if (avail_w > 0.0f) {
            char fitted[512];
            if (km_ui_fit_text(ui, title, avail_w, fitted, sizeof(fitted)) > 0u) {
                KmVec2 m  = km_ui_measure_text(ui, fitted);
                float  ty = rect.y + (header_h - m.y) * 0.5f;
                km_ui_draw_text_str(ui, fitted, rect.x + pad, ty, ui->theme.header_text);
            }
        }
    }
    float clip_inset = border_w > 0.0f ? border_w : 0.0f;
    float clip_w     = rect.w - 2.0f * clip_inset;
    float clip_h     = rect.h - header_h - clip_inset;
    if (clip_w < 0.0f)
        clip_w = 0.0f;
    if (clip_h < 0.0f)
        clip_h = 0.0f;
    km_draw_push_clip(ui->dl, (KmRect){rect.x + clip_inset, rect.y + header_h, clip_w, clip_h});

    ui->in_panel    = true;
    ui->panel_rect  = rect;
    ui->cursor_x    = rect.x + pad;
    ui->cursor_y    = rect.y + header_h + pad;
    ui->row_height  = 24.0f;
    ui->row_cols    = 1;
    ui->row_col_idx = 0;
    return true;
}

void km_ui_end_panel(KmUiContext* ui) {
    if (!ui || !ui->in_panel)
        return;
    while (ui->scroll_stack_depth > 0u)
        km_ui_end_scroll(ui);
    km_draw_pop_clip(ui->dl);
    ui->in_panel = false;
}

bool km_ui_begin_scroll(KmUiContext* ui, const char* id, float height, float* scroll_y) {
    if (!ui || !ui->dl || !ui->input || ui->scroll_stack_depth >= KM_UI_SCROLL_STACK_CAP)
        return false;
    float pad = km_ui_effective_padding(ui);
    float sp  = km_ui_effective_spacing(ui);
    if (ui->row_col_idx > 0) {
        ui->cursor_y += ui->row_height + sp;
    }
    if (height < 20.0f)
        height = 20.0f;

    KmRect vp = {
        km_ui_snap_px(ui, ui->in_panel ? (ui->panel_rect.x + pad) : ui->cursor_x),
        km_ui_snap_px(ui, ui->cursor_y),
        km_ui_snap_px(ui, ui->in_panel ? (ui->panel_rect.w - 2.0f * pad) : 200.0f),
        km_ui_snap_px(ui, height),
    };
    if (vp.w < 24.0f)
        vp.w = 24.0f;

    uint64_t wid        = km_ui_hash(id);
    float    cur_scroll = scroll_y ? *scroll_y : 0.0f;
    if (!isfinite(cur_scroll) || cur_scroll < 0.0f)
        cur_scroll = 0.0f;

    if (km_rect_contains(vp, ui->input->mouse_x, ui->input->mouse_y)) {
        ui->pointer_consumed = true;
        if (ui->input->scroll_y != 0.0f) {
            cur_scroll -= ui->input->scroll_y * 24.0f;
            if (cur_scroll < 0.0f)
                cur_scroll = 0.0f;
            for (size_t ci = 0u; ci < KM_UI_SCROLL_STACK_CAP; ++ci) {
                if (ui->scroll_cache[ci].id == wid && cur_scroll > ui->scroll_cache[ci].max_scroll) {
                    cur_scroll = ui->scroll_cache[ci].max_scroll;
                    break;
                }
            }
        }
    }
    if (scroll_y)
        *scroll_y = cur_scroll;

    float border_w = km_ui_effective_border_width(ui);
    km_draw_rect(ui->dl, vp, ui->theme.input_bg);
    km_draw_rect_lines(ui->dl, vp, border_w, ui->theme.widget_border);

    float sb_w      = 8.0f;
    float inner_pad = 4.0f;
    float clip_w    = vp.w - sb_w - 2.0f * border_w;
    float clip_h    = vp.h - 2.0f * border_w;
    if (clip_w < 0.0f)
        clip_w = 0.0f;
    if (clip_h < 0.0f)
        clip_h = 0.0f;
    km_draw_push_clip(ui->dl, (KmRect){vp.x + border_w, vp.y + border_w, clip_w, clip_h});

    KmUiScrollState* st   = &ui->scroll_stack[ui->scroll_stack_depth++];
    st->id                = wid;
    st->viewport          = vp;
    st->saved_panel_rect  = ui->panel_rect;
    st->saved_cursor_x    = ui->cursor_x;
    st->saved_cursor_y    = ui->cursor_y;
    st->saved_row_height  = ui->row_height;
    st->saved_row_cols    = ui->row_cols;
    st->saved_row_col_idx = ui->row_col_idx;
    st->content_start_y   = vp.y + inner_pad;
    st->scroll_val        = cur_scroll;
    st->scroll_y_ptr      = scroll_y;

    float inner_avail_w = vp.w - sb_w - 2.0f * inner_pad;
    if (inner_avail_w < 8.0f)
        inner_avail_w = 8.0f;
    ui->panel_rect = (KmRect){
        (vp.x + inner_pad) - pad,
        vp.y,
        inner_avail_w + 2.0f * pad,
        vp.h,
    };
    ui->cursor_x    = vp.x + inner_pad;
    ui->cursor_y    = st->content_start_y - cur_scroll;
    ui->row_height  = 24.0f;
    ui->row_cols    = 1;
    ui->row_col_idx = 0;
    return true;
}

void km_ui_end_scroll(KmUiContext* ui) {
    if (!ui || ui->scroll_stack_depth == 0u)
        return;
    KmUiScrollState st = ui->scroll_stack[--ui->scroll_stack_depth];
    float           sp = km_ui_effective_spacing(ui);
    float end_y = (ui->row_col_idx > 0)
                      ? (ui->cursor_y + ui->row_height)
                      : (ui->cursor_y > (st.content_start_y - st.scroll_val) ? ui->cursor_y - sp : ui->cursor_y);

    float inner_pad = 4.0f;
    float content_h = end_y - (st.content_start_y - st.scroll_val);
    if (content_h < 0.0f)
        content_h = 0.0f;
    float inner_h    = st.viewport.h - 2.0f * inner_pad;
    float max_scroll = content_h > inner_h ? (content_h - inner_h) : 0.0f;

    float cur_scroll = st.scroll_y_ptr ? *st.scroll_y_ptr : st.scroll_val;
    if (!isfinite(cur_scroll) || cur_scroll < 0.0f)
        cur_scroll = 0.0f;
    if (cur_scroll > max_scroll)
        cur_scroll = max_scroll;

    bool cache_hit = false;
    for (size_t ci = 0u; ci < KM_UI_SCROLL_STACK_CAP; ++ci) {
        if (ui->scroll_cache[ci].id == st.id) {
            ui->scroll_cache[ci].max_scroll = max_scroll;
            cache_hit                       = true;
            break;
        }
    }
    if (!cache_hit) {
        ui->scroll_cache[ui->scroll_cache_cursor % KM_UI_SCROLL_STACK_CAP].id         = st.id;
        ui->scroll_cache[ui->scroll_cache_cursor % KM_UI_SCROLL_STACK_CAP].max_scroll = max_scroll;
        ui->scroll_cache_cursor++;
    }

    float  sb_w     = 8.0f;
    KmRect sb_track = {
        km_ui_snap_px(ui, st.viewport.x + st.viewport.w - sb_w - 1.0f),
        km_ui_snap_px(ui, st.viewport.y + 2.0f),
        km_ui_snap_px(ui, sb_w),
        km_ui_snap_px(ui, st.viewport.h - 4.0f),
    };
    uint64_t sb_id   = st.id ^ 0x5343524cULL;
    float    thumb_h = 0.0f;
    float    thumb_y = sb_track.y;
    bool     sb_hov  = false;
    if (max_scroll > 0.5f && sb_track.h > 4.0f) {
        float thumb_ratio = content_h > 0.0f ? (inner_h / content_h) : 1.0f;
        if (thumb_ratio > 1.0f)
            thumb_ratio = 1.0f;
        thumb_h = sb_track.h * thumb_ratio;
        if (thumb_h < 12.0f)
            thumb_h = 12.0f;
        if (thumb_h > sb_track.h)
            thumb_h = sb_track.h;
        float frac = cur_scroll / max_scroll;
        thumb_y    = sb_track.y + frac * (sb_track.h - thumb_h);

        bool lock_other = (ui->active_id != 0u && ui->active_id != sb_id);
        sb_hov          = !lock_other && km_rect_contains(sb_track, ui->input->mouse_x, ui->input->mouse_y);
        if (sb_hov) {
            ui->hot_id           = sb_id;
            ui->pointer_consumed = true;
        }
        if (sb_hov && ui->input->mouse_pressed[KM_MOUSE_LEFT]) {
            ui->active_id = sb_id;
            if (ui->input->mouse_y >= thumb_y && ui->input->mouse_y <= thumb_y + thumb_h)
                ui->scroll_grab_offset = ui->input->mouse_y - thumb_y;
            else
                ui->scroll_grab_offset = thumb_h * 0.5f;
        }
    }
    if (ui->active_id == sb_id && ui->input->mouse_released[KM_MOUSE_LEFT]) {
        ui->active_id = 0;
    }
    if (ui->active_id == sb_id && ui->input->mouse_down[KM_MOUSE_LEFT] && max_scroll > 0.5f &&
        sb_track.h > thumb_h + 1.0f) {
        float span = sb_track.h - thumb_h;
        float t    = ((ui->input->mouse_y - ui->scroll_grab_offset) - sb_track.y) / span;
        if (t < 0.0f)
            t = 0.0f;
        if (t > 1.0f)
            t = 1.0f;
        cur_scroll = t * max_scroll;
        thumb_y    = sb_track.y + t * span;
    }
    if (st.scroll_y_ptr)
        *st.scroll_y_ptr = cur_scroll;

    km_draw_pop_clip(ui->dl);

    if (max_scroll > 0.5f && sb_track.h > 4.0f) {
        km_draw_rect(ui->dl, sb_track, ui->theme.panel_bg);
        KmColor tcol = (ui->active_id == sb_id || sb_hov) ? ui->theme.accent : ui->theme.widget_hover;
        km_draw_rect(
            ui->dl, (KmRect){sb_track.x + 1.0f, km_ui_snap_px(ui, thumb_y), sb_track.w - 2.0f, thumb_h}, tcol);
    }

    float pad       = km_ui_effective_padding(ui);
    ui->panel_rect  = st.saved_panel_rect;
    ui->cursor_x    = ui->panel_rect.x + pad;
    ui->cursor_y    = st.viewport.y + st.viewport.h + sp;
    ui->row_height  = st.saved_row_height;
    ui->row_cols    = st.saved_row_cols;
    ui->row_col_idx = 0;
}

void km_ui_row(KmUiContext* ui, float height, int cols) {
    if (!ui)
        return;
    if (ui->row_col_idx > 0) {
        ui->cursor_y += ui->row_height + km_ui_effective_spacing(ui);
    }
    ui->row_height  = height > 8.0f ? height : 8.0f;
    ui->row_cols    = cols > 0 ? cols : 1;
    ui->row_col_idx = 0;
    ui->cursor_x    = ui->panel_rect.x + km_ui_effective_padding(ui);
}

void km_ui_label(KmUiContext* ui, const char* text) {
    if (!ui || !ui->dl || !text)
        return;
    KmRect r = km_ui_next_rect(ui);
    if (!*text || r.w <= 0.0f)
        return;
    char fitted[512];
    if (km_ui_fit_text(ui, text, r.w, fitted, sizeof(fitted)) == 0u)
        return;
    KmVec2 m  = km_ui_measure_text(ui, fitted);
    float  ty = r.y + (r.h - m.y) * 0.5f;
    km_ui_draw_text_str(ui, fitted, r.x, ty, ui->theme.text);
}

bool km_ui_button_disabled(KmUiContext* ui, const char* id, const char* label, bool disabled) {
    if (!ui || !ui->dl || !ui->input)
        return false;
    KmRect   r       = km_ui_next_rect(ui);
    uint64_t wid     = km_ui_hash(id ? id : label);
    bool     hovered = false;
    bool     held    = false;
    bool     clicked = disabled ? false : km_ui_widget_interact(ui, wid, r, &hovered, &held);

    float   border_w = km_ui_effective_border_width(ui);
    float   pad_x    = km_ui_effective_widget_padding_x(ui);
    KmColor fill = disabled
                       ? ui->theme.panel_bg
                       : (held ? ui->theme.widget_active : (hovered ? ui->theme.widget_hover : ui->theme.widget_bg));
    KmColor border =
        disabled ? ui->theme.panel_border : (hovered ? ui->theme.widget_hover_border : ui->theme.widget_border);
    KmColor fg = disabled ? ui->theme.muted_text : ui->theme.text;
    km_draw_rect(ui->dl, r, fill);
    km_draw_rect_lines(ui->dl, r, border_w, border);
    if (label && *label) {
        float avail_w = r.w - 2.0f * pad_x;
        if (avail_w > 0.0f) {
            char fitted[512];
            if (km_ui_fit_text(ui, label, avail_w, fitted, sizeof(fitted)) > 0u) {
                KmVec2 m  = km_ui_measure_text(ui, fitted);
                float  tx = r.x + (r.w - m.x) * 0.5f;
                if (tx < r.x + pad_x)
                    tx = r.x + pad_x;
                if (tx + m.x > r.x + r.w - pad_x)
                    tx = r.x + r.w - pad_x - m.x;
                if (tx < r.x + pad_x)
                    tx = r.x + pad_x;
                float ty = r.y + (r.h - m.y) * 0.5f;
                km_ui_draw_text_str(ui, fitted, tx, ty, fg);
            }
        }
    }
    return clicked;
}

bool km_ui_button(KmUiContext* ui, const char* id, const char* label) {
    return km_ui_button_disabled(ui, id, label, false);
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
    float   border_w = km_ui_effective_border_width(ui);
    KmRect  box      = {r.x, r.y + (r.h - box_s) * 0.5f, box_s, box_s};
    KmColor border   = hovered ? ui->theme.widget_hover_border : ui->theme.widget_border;
    km_draw_rect(ui->dl, box, hovered ? ui->theme.widget_hover : ui->theme.widget_bg);
    km_draw_rect_lines(ui->dl, box, border_w, border);
    if (*value) {
        KmRect inner = {box.x + 3.0f, box.y + 3.0f, box.w - 6.0f, box.h - 6.0f};
        km_draw_rect(ui->dl, inner, ui->theme.accent);
    }
    if (label && *label) {
        float tx      = box.x + box.w + 8.0f;
        float avail_w = (r.x + r.w) - tx;
        if (avail_w > 0.0f) {
            char fitted[512];
            if (km_ui_fit_text(ui, label, avail_w, fitted, sizeof(fitted)) > 0u) {
                KmVec2 m  = km_ui_measure_text(ui, fitted);
                float  ty = r.y + (r.h - m.y) * 0.5f;
                km_ui_draw_text_str(ui, fitted, tx, ty, ui->theme.text);
            }
        }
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

    float   border_w = km_ui_effective_border_width(ui);
    float   pad_x    = km_ui_effective_widget_padding_x(ui);
    KmColor border   = held ? ui->theme.accent : (hovered ? ui->theme.widget_hover_border : ui->theme.widget_border);
    km_draw_rect(ui->dl, r, hovered ? ui->theme.widget_hover : ui->theme.widget_bg);
    km_draw_rect(ui->dl, (KmRect){r.x, r.y, r.w * norm, r.h}, ui->theme.slider_fill);
    km_draw_rect_lines(ui->dl, r, border_w, border);

    float avail_w = r.w - 2.0f * pad_x;
    if (avail_w > 0.0f) {
        char   val_suffix[384];
        double v_d    = (double)*value;
        double span_d = (double)(max_v - min_v);
        int    sn_len = 0;
        if (v_d >= -1e7 && v_d <= 1e7) {
            if (span_d > 1e-6 && span_d <= 0.5001) {
                double             scaled = v_d * 1000.0;
                long long          mills  = (long long)(scaled >= 0.0 ? scaled + 0.5 : scaled - 0.5);
                bool               neg    = (mills < 0);
                unsigned long long mag = neg ? (unsigned long long)(-(mills + 1)) + 1ULL : (unsigned long long)mills;
                sn_len                 = snprintf(
                    val_suffix, sizeof(val_suffix), ": %s%llu.%03llu", neg ? "-" : "", mag / 1000ULL, mag % 1000ULL);
            } else {
                double             scaled = v_d * 10.0;
                long long          tenths = (long long)(scaled >= 0.0 ? scaled + 0.5 : scaled - 0.5);
                bool               neg    = (tenths < 0);
                unsigned long long mag = neg ? (unsigned long long)(-(tenths + 1)) + 1ULL : (unsigned long long)tenths;
                sn_len                 = snprintf(
                    val_suffix, sizeof(val_suffix), ": %s%llu.%llu", neg ? "-" : "", mag / 10ULL, mag % 10ULL);
            }
        } else {
            sn_len = snprintf(val_suffix, sizeof(val_suffix), ": %.1f", v_d);
        }
        if (sn_len < 0)
            val_suffix[0] = '\0';
        size_t      val_len = strlen(val_suffix);
        const char* lbl     = label ? label : "";
        size_t      lbl_len = strlen(lbl);
        char        draw_buf[512];
        draw_buf[0] = '\0';

        if (km_ui_measure_slices(ui, lbl, lbl_len, val_suffix, val_len, nullptr, 0u).x <= avail_w &&
            lbl_len + val_len < sizeof(draw_buf)) {
            if (lbl_len > 0u)
                memcpy(draw_buf, lbl, lbl_len);
            memcpy(draw_buf + lbl_len, val_suffix, val_len + 1u);
        } else if (km_ui_measure_slices(ui, val_suffix, val_len, nullptr, 0u, nullptr, 0u).x <= avail_w &&
                   val_len < sizeof(draw_buf)) {
            size_t max_chars = sizeof(draw_buf) - 1u;
            bool   use_ell   = ui->theme.enable_ellipsis;
            if (use_ell && val_len + 3u <= max_chars &&
                km_ui_measure_slices(ui, "...", 3u, val_suffix, val_len, nullptr, 0u).x <= avail_w) {
                size_t avail_lbl = max_chars - val_len - 3u;
                size_t limit     = lbl_len < avail_lbl ? lbl_len : avail_lbl;
                size_t k         = km_ui_fit_prefix_len(ui, lbl, limit, "...", 3u, val_suffix, val_len, avail_w);
                while (k > 1u && (lbl[k - 1u] == ' ' || lbl[k - 1u] == '\t')) {
                    k--;
                }
                if (k > 0u)
                    memcpy(draw_buf, lbl, k);
                memcpy(draw_buf + k, "...", 3u);
                memcpy(draw_buf + k + 3u, val_suffix, val_len + 1u);
            } else if (use_ell && val_len + 2u <= max_chars &&
                       km_ui_measure_slices(ui, "..", 2u, val_suffix, val_len, nullptr, 0u).x <= avail_w) {
                memcpy(draw_buf, "..", 2u);
                memcpy(draw_buf + 2u, val_suffix, val_len + 1u);
            } else if (use_ell && val_len + 1u <= max_chars &&
                       km_ui_measure_slices(ui, ".", 1u, val_suffix, val_len, nullptr, 0u).x <= avail_w) {
                draw_buf[0] = '.';
                memcpy(draw_buf + 1u, val_suffix, val_len + 1u);
            } else if (!use_ell) {
                size_t avail_lbl = max_chars - val_len;
                size_t limit     = lbl_len < avail_lbl ? lbl_len : avail_lbl;
                size_t k         = km_ui_fit_prefix_len(ui, lbl, limit, val_suffix, val_len, nullptr, 0u, avail_w);
                if (k > 0u)
                    memcpy(draw_buf, lbl, k);
                memcpy(draw_buf + k, val_suffix, val_len + 1u);
            } else {
                memcpy(draw_buf, val_suffix, val_len + 1u);
            }
        } else {
            char   full[512];
            size_t cap      = sizeof(full) - 1u;
            size_t copy_lbl = lbl_len < cap ? lbl_len : cap;
            if (copy_lbl > 0u)
                memcpy(full, lbl, copy_lbl);
            size_t rem      = cap - copy_lbl;
            size_t copy_val = val_len < rem ? val_len : rem;
            if (copy_val > 0u)
                memcpy(full + copy_lbl, val_suffix, copy_val);
            full[copy_lbl + copy_val] = '\0';
            km_ui_fit_text(ui, full, avail_w, draw_buf, sizeof(draw_buf));
        }

        if (draw_buf[0] != '\0') {
            KmVec2 m  = km_ui_measure_text(ui, draw_buf);
            float  ty = r.y + (r.h - m.y) * 0.5f;
            km_ui_draw_text_str(ui, draw_buf, r.x + pad_x, ty, ui->theme.text);
        }
    }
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

    float   border_w = km_ui_effective_border_width(ui);
    float   stroke   = selected ? (border_w + 1.5f) : border_w;
    KmColor border   = selected ? ui->theme.swatch_selected_border
                                : (hovered ? ui->theme.widget_hover_border : ui->theme.widget_border);
    km_draw_rect(ui->dl, r, color);
    km_draw_rect_lines(ui->dl, r, stroke, border);
    if (label && *label) {
        float inset   = border_w + 2.0f;
        float avail_w = r.w - 2.0f * inset;
        if (avail_w > 0.0f) {
            char fitted[512];
            if (km_ui_fit_text(ui, label, avail_w, fitted, sizeof(fitted)) > 0u) {
                KmColor fg = km_ui_contrast_text(&ui->theme, color);
                KmVec2  m  = km_ui_measure_text(ui, fitted);
                float   tx = r.x + (r.w - m.x) * 0.5f;
                if (tx < r.x + inset)
                    tx = r.x + inset;
                if (tx + m.x > r.x + r.w - inset)
                    tx = r.x + r.w - inset - m.x;
                if (tx < r.x + inset)
                    tx = r.x + inset;
                float ty = r.y + (r.h - m.y) * 0.5f;
                km_ui_draw_text_str(ui, fitted, tx, ty, fg);
            }
        }
    }
    return clicked;
}

static void km_ui_draw_text_slice(KmUiContext* ui, const char* text, size_t len, float x, float y, KmColor color) {
    if (!ui || !ui->dl || !text || len == 0u)
        return;
    KmFontId fid = km_ui_active_font(ui, nullptr);
    if (fid != 0u) {
        km_draw_text_font_n(ui->dl, fid, text, len, x, y, color);
    } else {
        km_draw_text_n(ui->dl, text, len, x, y, km_ui_effective_font_scale(ui), color);
    }
}

static size_t
km_ui_text_hit_caret(const KmUiContext* ui, const char* buf, size_t vis_start, size_t vis_end, float rel_x) {
    if (rel_x <= 0.0f || vis_end <= vis_start)
        return vis_start;
    float prev_w = 0.0f;
    for (size_t i = vis_start + 1u; i <= vis_end; ++i) {
        float w = km_ui_measure_slices(ui, buf + vis_start, i - vis_start, nullptr, 0u, nullptr, 0u).x;
        if (rel_x < (prev_w + w) * 0.5f)
            return i - 1u;
        prev_w = w;
    }
    return vis_end;
}

static void km_ui_text_delete_range(char* buf, size_t* io_len, size_t s0, size_t s1) {
    if (s1 <= s0 || s1 > *io_len)
        return;
    memmove(buf + s0, buf + s1, (*io_len - s1) + 1u);
    *io_len -= (s1 - s0);
}

static void km_ui_text_visible_window(const KmUiContext* ui,
                                      const char*        buf,
                                      size_t             len,
                                      size_t             caret,
                                      float              avail_w,
                                      size_t*            io_scroll,
                                      size_t*            out_end) {
    if (avail_w <= 0.0f || len == 0u) {
        *io_scroll = len;
        *out_end   = len;
        return;
    }
    if (caret > len)
        caret = len;
    size_t vs = *io_scroll;
    if (vs > caret)
        vs = caret;
    while (vs < caret && km_ui_measure_slices(ui, buf + vs, caret - vs, nullptr, 0u, nullptr, 0u).x > avail_w) {
        vs++;
    }
    if (caret == len) {
        size_t lo = 0u;
        size_t hi = len;
        while (lo < hi) {
            size_t mid = lo + (hi - lo) / 2u;
            if (km_ui_measure_slices(ui, buf + mid, len - mid, nullptr, 0u, nullptr, 0u).x <= avail_w) {
                hi = mid;
            } else {
                lo = mid + 1u;
            }
        }
        vs = lo;
    }
    size_t k  = km_ui_fit_prefix_len(ui, buf + vs, len - vs, nullptr, 0u, nullptr, 0u, avail_w);
    size_t ve = vs + k;
    if (ve < caret)
        ve = caret;
    *io_scroll = vs;
    *out_end   = ve;
}

static bool km_ui_is_word_char(char ch) {
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '_' || ch == '-';
}

static size_t km_ui_text_word_left(const char* buf, size_t pos) {
    while (pos > 0u && !km_ui_is_word_char(buf[pos - 1u]))
        pos--;
    while (pos > 0u && km_ui_is_word_char(buf[pos - 1u]))
        pos--;
    return pos;
}

static size_t km_ui_text_word_right(const char* buf, size_t len, size_t pos) {
    while (pos < len && km_ui_is_word_char(buf[pos]))
        pos++;
    while (pos < len && !km_ui_is_word_char(buf[pos]))
        pos++;
    return pos;
}

bool km_ui_text_input(KmUiContext* ui, const char* id, char* buf, size_t cap) {
    if (!ui || !ui->dl || !ui->input || !buf || cap == 0)
        return false;
    KmRect   r           = km_ui_next_rect(ui);
    uint64_t wid         = km_ui_hash(id);
    bool     was_focused = (ui->focus_id == wid && ui->text_edit_id == wid);
    bool     hovered     = false;
    bool     held        = false;
    km_ui_widget_interact(ui, wid, r, &hovered, &held);

    float border_w = km_ui_effective_border_width(ui);
    float pad_x    = km_ui_effective_widget_padding_x(ui);
    float avail_w  = r.w - 2.0f * pad_x - 4.0f;
    if (avail_w < 0.0f)
        avail_w = 0.0f;
    size_t len     = strlen(buf);
    bool   focused = (ui->focus_id == wid);

    if (focused && ui->input->keys_pressed[KM_KEY_ESCAPE]) {
        ui->focus_id     = 0u;
        ui->text_edit_id = 0u;
        ui->text_has_sel = false;
        focused          = false;
    }

    if (focused) {
        if (!was_focused) {
            ui->text_edit_id    = wid;
            ui->text_caret      = len;
            ui->text_sel_anchor = len;
            ui->text_has_sel    = false;
            ui->text_scroll_x   = 0.0f;
        }
        if (ui->text_caret > len)
            ui->text_caret = len;
        if (ui->text_sel_anchor > len)
            ui->text_sel_anchor = len;

        size_t vs_cur = (size_t)ui->text_scroll_x;
        size_t ve_cur = len;
        km_ui_text_visible_window(ui, buf, len, ui->text_caret, avail_w, &vs_cur, &ve_cur);

        if (was_focused && hovered && ui->input->mouse_pressed[KM_MOUSE_LEFT]) {
            if (ui->input->mouse_clicks[KM_MOUSE_LEFT] >= 2u) {
                ui->text_sel_anchor = 0u;
                ui->text_caret      = len;
                ui->text_has_sel    = (len > 0u);
            } else {
                float  rel_x        = ui->input->mouse_x - (r.x + pad_x);
                size_t hit          = km_ui_text_hit_caret(ui, buf, vs_cur, ve_cur, rel_x);
                ui->text_caret      = hit;
                ui->text_sel_anchor = hit;
                ui->text_has_sel    = false;
            }
        } else if (was_focused && held && ui->input->mouse_clicks[KM_MOUSE_LEFT] < 2u) {
            float  rel_x     = ui->input->mouse_x - (r.x + pad_x);
            size_t hit       = km_ui_text_hit_caret(ui, buf, vs_cur, ve_cur, rel_x);
            ui->text_caret   = hit;
            ui->text_has_sel = (ui->text_caret != ui->text_sel_anchor);
        }
    }

    bool modified = false;
    if (focused) {
        bool gui_mod  = (ui->input->mods & KM_MOD_GUI) != 0u;
        bool word_mod = (ui->input->mods & (KM_MOD_ALT | KM_MOD_CTRL)) != 0u;
        bool ctrl_cmd = (ui->input->mods & (KM_MOD_CTRL | KM_MOD_GUI)) != 0u;
        bool shift    = (ui->input->mods & KM_MOD_SHIFT) != 0u;

        size_t sel0 = ui->text_sel_anchor < ui->text_caret ? ui->text_sel_anchor : ui->text_caret;
        size_t sel1 = ui->text_sel_anchor < ui->text_caret ? ui->text_caret : ui->text_sel_anchor;

        if (ctrl_cmd && ui->input->keys_pressed['a']) {
            ui->text_sel_anchor = 0u;
            ui->text_caret      = len;
            ui->text_has_sel    = (len > 0u);
        }
        if (ctrl_cmd && (ui->input->keys_pressed['c'] || ui->input->keys_pressed['x']) && ui->text_has_sel &&
            sel1 > sel0 && ui->clipboard_set) {
            size_t sn  = sel1 - sel0;
            char*  tmp = malloc(sn + 1u);
            if (tmp) {
                memcpy(tmp, buf + sel0, sn);
                tmp[sn] = '\0';
                ui->clipboard_set(tmp, ui->clipboard_userdata);
                free(tmp);
            }
            if (ui->input->keys_pressed['x']) {
                km_ui_text_delete_range(buf, &len, sel0, sel1);
                ui->text_caret      = sel0;
                ui->text_sel_anchor = sel0;
                ui->text_has_sel    = false;
                modified            = true;
            }
        }
        if (ctrl_cmd && ui->input->keys_pressed['v'] && ui->clipboard_get) {
            char* clip = ui->clipboard_get(ui->clipboard_userdata);
            if (clip) {
                if (ui->text_has_sel) {
                    size_t d0 = ui->text_sel_anchor < ui->text_caret ? ui->text_sel_anchor : ui->text_caret;
                    size_t d1 = ui->text_sel_anchor < ui->text_caret ? ui->text_caret : ui->text_sel_anchor;
                    km_ui_text_delete_range(buf, &len, d0, d1);
                    ui->text_caret      = d0;
                    ui->text_sel_anchor = d0;
                    ui->text_has_sel    = false;
                }
                for (size_t i = 0u; clip[i] != '\0'; ++i) {
                    unsigned char ch = (unsigned char)clip[i];
                    if (ch >= 32u && ch < 127u && len + 1u < cap) {
                        memmove(buf + ui->text_caret + 1u, buf + ui->text_caret, (len - ui->text_caret) + 1u);
                        buf[ui->text_caret++] = (char)ch;
                        len++;
                        modified = true;
                    }
                }
                ui->text_sel_anchor = ui->text_caret;
                free(clip);
            }
        }

        if (ui->input->keys_pressed[KM_KEY_LEFT]) {
            if (ui->text_has_sel && !shift && !gui_mod && !word_mod) {
                ui->text_caret   = sel0;
                ui->text_has_sel = false;
            } else {
                size_t prev_c = ui->text_caret;
                if (gui_mod)
                    ui->text_caret = 0u;
                else if (word_mod)
                    ui->text_caret = km_ui_text_word_left(buf, ui->text_caret);
                else if (ui->text_caret > 0u)
                    ui->text_caret--;
                if (shift) {
                    if (!ui->text_has_sel)
                        ui->text_sel_anchor = prev_c;
                    ui->text_has_sel = (ui->text_caret != ui->text_sel_anchor);
                } else {
                    ui->text_sel_anchor = ui->text_caret;
                    ui->text_has_sel    = false;
                }
            }
        }
        if (ui->input->keys_pressed[KM_KEY_RIGHT]) {
            if (ui->text_has_sel && !shift && !gui_mod && !word_mod) {
                ui->text_caret   = sel1;
                ui->text_has_sel = false;
            } else {
                size_t prev_c = ui->text_caret;
                if (gui_mod)
                    ui->text_caret = len;
                else if (word_mod)
                    ui->text_caret = km_ui_text_word_right(buf, len, ui->text_caret);
                else if (ui->text_caret < len)
                    ui->text_caret++;
                if (shift) {
                    if (!ui->text_has_sel)
                        ui->text_sel_anchor = prev_c;
                    ui->text_has_sel = (ui->text_caret != ui->text_sel_anchor);
                } else {
                    ui->text_sel_anchor = ui->text_caret;
                    ui->text_has_sel    = false;
                }
            }
        }
        if (ui->input->keys_pressed[KM_KEY_HOME]) {
            size_t prev_c  = ui->text_caret;
            ui->text_caret = 0u;
            if (shift) {
                if (!ui->text_has_sel)
                    ui->text_sel_anchor = prev_c;
                ui->text_has_sel = (ui->text_caret != ui->text_sel_anchor);
            } else {
                ui->text_sel_anchor = 0u;
                ui->text_has_sel    = false;
            }
        }
        if (ui->input->keys_pressed[KM_KEY_END]) {
            size_t prev_c  = ui->text_caret;
            ui->text_caret = len;
            if (shift) {
                if (!ui->text_has_sel)
                    ui->text_sel_anchor = prev_c;
                ui->text_has_sel = (ui->text_caret != ui->text_sel_anchor);
            } else {
                ui->text_sel_anchor = len;
                ui->text_has_sel    = false;
            }
        }

        if (ui->input->keys_pressed[KM_KEY_BACKSPACE]) {
            if (ui->text_has_sel) {
                size_t d0 = ui->text_sel_anchor < ui->text_caret ? ui->text_sel_anchor : ui->text_caret;
                size_t d1 = ui->text_sel_anchor < ui->text_caret ? ui->text_caret : ui->text_sel_anchor;
                km_ui_text_delete_range(buf, &len, d0, d1);
                ui->text_caret      = d0;
                ui->text_sel_anchor = d0;
                ui->text_has_sel    = false;
                modified            = true;
            } else if (ui->text_caret > 0u) {
                km_ui_text_delete_range(buf, &len, ui->text_caret - 1u, ui->text_caret);
                ui->text_caret--;
                ui->text_sel_anchor = ui->text_caret;
                modified            = true;
            }
        }
        if (ui->input->keys_pressed[KM_KEY_DELETE]) {
            if (ui->text_has_sel) {
                size_t d0 = ui->text_sel_anchor < ui->text_caret ? ui->text_sel_anchor : ui->text_caret;
                size_t d1 = ui->text_sel_anchor < ui->text_caret ? ui->text_caret : ui->text_sel_anchor;
                km_ui_text_delete_range(buf, &len, d0, d1);
                ui->text_caret      = d0;
                ui->text_sel_anchor = d0;
                ui->text_has_sel    = false;
                modified            = true;
            } else if (ui->text_caret < len) {
                km_ui_text_delete_range(buf, &len, ui->text_caret, ui->text_caret + 1u);
                ui->text_sel_anchor = ui->text_caret;
                modified            = true;
            }
        }
        if (!ctrl_cmd) {
            for (size_t i = 0u; i < ui->input->text_len; ++i) {
                unsigned char ch = (unsigned char)ui->input->text_input[i];
                if (ch >= 32u && ch < 127u) {
                    if (ui->text_has_sel) {
                        size_t d0 = ui->text_sel_anchor < ui->text_caret ? ui->text_sel_anchor : ui->text_caret;
                        size_t d1 = ui->text_sel_anchor < ui->text_caret ? ui->text_caret : ui->text_sel_anchor;
                        km_ui_text_delete_range(buf, &len, d0, d1);
                        ui->text_caret      = d0;
                        ui->text_sel_anchor = d0;
                        ui->text_has_sel    = false;
                    }
                    if (len + 1u < cap) {
                        memmove(buf + ui->text_caret + 1u, buf + ui->text_caret, (len - ui->text_caret) + 1u);
                        buf[ui->text_caret++] = (char)ch;
                        len++;
                        ui->text_sel_anchor = ui->text_caret;
                        modified            = true;
                    }
                }
            }
        }
    }

    KmColor border = focused ? ui->theme.accent : (hovered ? ui->theme.widget_hover_border : ui->theme.widget_border);
    km_draw_rect(ui->dl, r, ui->theme.input_bg);
    km_draw_rect_lines(ui->dl, r, focused ? (border_w + 0.5f) : border_w, border);

    if (focused) {
        size_t vis_start = (size_t)ui->text_scroll_x;
        size_t vis_end   = len;
        km_ui_text_visible_window(ui, buf, len, ui->text_caret, avail_w, &vis_start, &vis_end);
        ui->text_scroll_x = (float)vis_start;

        size_t vis_len = vis_end > vis_start ? (vis_end - vis_start) : 0u;
        KmVec2 vis_m   = vis_len > 0u ? km_ui_measure_slices(ui, buf + vis_start, vis_len, nullptr, 0u, nullptr, 0u)
                                      : (KmVec2){0.0f, 0.0f};
        float  line_h  = vis_m.y > 0.0f ? vis_m.y : km_ui_line_height(ui);
        float  ty      = r.y + (r.h - line_h) * 0.5f;

        if (ui->text_has_sel) {
            size_t s0 = ui->text_sel_anchor < ui->text_caret ? ui->text_sel_anchor : ui->text_caret;
            size_t s1 = ui->text_sel_anchor < ui->text_caret ? ui->text_caret : ui->text_sel_anchor;
            if (s0 < vis_start)
                s0 = vis_start;
            if (s1 > vis_end)
                s1 = vis_end;
            if (s1 > s0) {
                float sx0 = km_ui_measure_slices(ui, buf + vis_start, s0 - vis_start, nullptr, 0u, nullptr, 0u).x;
                float sx1 = km_ui_measure_slices(ui, buf + vis_start, s1 - vis_start, nullptr, 0u, nullptr, 0u).x;
                km_draw_rect(
                    ui->dl, (KmRect){r.x + pad_x + sx0, r.y + 3.0f, sx1 - sx0, r.h - 6.0f}, ui->theme.slider_fill);
            }
        }

        if (vis_len > 0u) {
            km_ui_draw_text_slice(ui, buf + vis_start, vis_len, r.x + pad_x, ty, ui->theme.text);
        }

        size_t caret_rel   = ui->text_caret > vis_start ? (ui->text_caret - vis_start) : 0u;
        float  caret_px    = km_ui_measure_slices(ui, buf + vis_start, caret_rel, nullptr, 0u, nullptr, 0u).x;
        float  caret_x     = km_ui_snap_px(ui, r.x + pad_x + caret_px + 1.0f);
        float  max_caret_x = r.x + r.w - pad_x - 2.0f;
        if (caret_x > max_caret_x)
            caret_x = max_caret_x;
        if (caret_x < r.x + pad_x)
            caret_x = r.x + pad_x;
        float caret_h = r.h - 8.0f;
        if (caret_h > 0.0f) {
            km_draw_rect(ui->dl, (KmRect){caret_x, km_ui_snap_px(ui, r.y + 4.0f), 2.0f, caret_h}, ui->theme.accent);
        }
    } else if (len > 0u && avail_w > 0.0f) {
        char fitted[512];
        if (km_ui_fit_text(ui, buf, avail_w, fitted, sizeof(fitted)) > 0u) {
            KmVec2 m  = km_ui_measure_text(ui, fitted);
            float  ty = r.y + (r.h - m.y) * 0.5f;
            km_ui_draw_text_str(ui, fitted, r.x + pad_x, ty, ui->theme.text);
        }
    }
    return modified;
}

bool km_ui_tabs(KmUiContext* ui, const char* id, const char* const* labels, size_t count, int* active_index) {
    if (!ui || !ui->dl || !ui->input || !labels || count == 0u || !active_index)
        return false;
    KmRect   r        = km_ui_next_rect(ui);
    uint64_t base_id  = km_ui_hash(id ? id : "tabs");
    float    border_w = km_ui_effective_border_width(ui);
    float    pad_x    = km_ui_effective_widget_padding_x(ui);
    float    gap      = 2.0f;
    float    tab_w    = (r.w - gap * (float)(count - 1u)) / (float)count;
    if (tab_w < 8.0f)
        tab_w = 8.0f;

    bool changed = false;
    for (size_t i = 0u; i < count; ++i) {
        KmRect tr = {
            km_ui_snap_px(ui, r.x + (float)i * (tab_w + gap)),
            km_ui_snap_px(ui, r.y),
            km_ui_snap_px(ui, tab_w),
            km_ui_snap_px(ui, r.h),
        };
        uint64_t tid     = base_id ^ ((uint64_t)(i + 1u) * 0x9e3779b97f4a7c15ULL);
        bool     hovered = false;
        bool     held    = false;
        bool     clicked = km_ui_widget_interact(ui, tid, tr, &hovered, &held);
        bool     active  = ((int)i == *active_index);
        if (clicked && !active) {
            *active_index = (int)i;
            active        = true;
            changed       = true;
        }
        KmColor fill = active ? ui->theme.widget_active : (hovered ? ui->theme.widget_hover : ui->theme.widget_bg);
        KmColor border =
            active ? ui->theme.accent : (hovered ? ui->theme.widget_hover_border : ui->theme.widget_border);
        km_draw_rect(ui->dl, tr, fill);
        km_draw_rect_lines(ui->dl, tr, border_w, border);
        if (active) {
            km_draw_rect(ui->dl, (KmRect){tr.x, tr.y + tr.h - 2.0f, tr.w, 2.0f}, ui->theme.accent);
        }
        const char* lbl = labels[i];
        if (lbl && *lbl) {
            float avail_w = tr.w - 2.0f * pad_x;
            if (avail_w > 0.0f) {
                char fitted[256];
                if (km_ui_fit_text(ui, lbl, avail_w, fitted, sizeof(fitted)) > 0u) {
                    KmVec2 m  = km_ui_measure_text(ui, fitted);
                    float  tx = tr.x + (tr.w - m.x) * 0.5f;
                    if (tx < tr.x + pad_x)
                        tx = tr.x + pad_x;
                    float ty = tr.y + (tr.h - m.y) * 0.5f;
                    km_ui_draw_text_str(ui, fitted, tx, ty, active ? ui->theme.text : ui->theme.muted_text);
                }
            }
        }
    }
    return changed;
}

void km_ui_focus(KmUiContext* ui, const char* id) {
    if (ui)
        ui->focus_id = km_ui_hash(id);
}

bool km_ui_is_pointer_over_ui(const KmUiContext* ui) {
    return ui ? ui->pointer_consumed : false;
}
