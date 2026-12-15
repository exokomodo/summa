#include <komodo/km_ui.h>
#include <math.h>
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
            .slider_fill            = {255, 230, 0, 140},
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
            for (size_t i = 0u; i < lens[si]; ++i) {
                unsigned char uc = (unsigned char)p[i];
                if (uc == '\n') {
                    if (cur_w > max_w)
                        max_w = cur_w;
                    cur_w = 0.0f;
                    lines++;
                    continue;
                }
                int gi = (uc >= 32u && uc <= 126u) ? (int)(uc - 32u) : 95;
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
        for (size_t i = 0u; i < lens[si]; ++i) {
            if (p[i] == '\n') {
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
    ui->theme = km_ui_default_theme();
}

void km_ui_bind_fonts(KmUiContext* ui, const KmFontStore* fonts) {
    if (!ui)
        return;
    ui->fonts = fonts;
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
    km_draw_pop_clip(ui->dl);
    ui->in_panel = false;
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

bool km_ui_button(KmUiContext* ui, const char* id, const char* label) {
    if (!ui || !ui->dl || !ui->input)
        return false;
    KmRect   r       = km_ui_next_rect(ui);
    uint64_t wid     = km_ui_hash(id ? id : label);
    bool     hovered = false;
    bool     held    = false;
    bool     clicked = km_ui_widget_interact(ui, wid, r, &hovered, &held);

    float   border_w = km_ui_effective_border_width(ui);
    float   pad_x    = km_ui_effective_widget_padding_x(ui);
    KmColor fill     = held ? ui->theme.widget_active : (hovered ? ui->theme.widget_hover : ui->theme.widget_bg);
    KmColor border   = hovered ? ui->theme.widget_hover_border : ui->theme.widget_border;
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
                km_ui_draw_text_str(ui, fitted, tx, ty, ui->theme.text);
            }
        }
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
        char val_suffix[384];
        int  sn_len = snprintf(val_suffix, sizeof(val_suffix), ": %.1f", (double)*value);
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

    float   border_w = km_ui_effective_border_width(ui);
    float   pad_x    = km_ui_effective_widget_padding_x(ui);
    KmColor border = focused ? ui->theme.accent : (hovered ? ui->theme.widget_hover_border : ui->theme.widget_border);
    km_draw_rect(ui->dl, r, ui->theme.input_bg);
    km_draw_rect_lines(ui->dl, r, focused ? (border_w + 0.5f) : border_w, border);

    float       avail_w = r.w - 2.0f * pad_x - 4.0f;
    size_t      len     = strlen(buf);
    const char* visible = buf + len;
    if (avail_w > 0.0f && len > 0u) {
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
        visible = buf + lo;
    }

    KmVec2 vis_m  = (*visible != '\0') ? km_ui_measure_text(ui, visible) : (KmVec2){0.0f, 0.0f};
    float  line_h = vis_m.y > 0.0f ? vis_m.y : km_ui_line_height(ui);
    float  ty     = r.y + (r.h - line_h) * 0.5f;
    if (*visible != '\0') {
        km_ui_draw_text_str(ui, visible, r.x + pad_x, ty, ui->theme.text);
    }
    if (focused) {
        float caret_x     = r.x + pad_x + vis_m.x + 1.0f;
        float max_caret_x = r.x + r.w - pad_x - 2.0f;
        if (caret_x > max_caret_x)
            caret_x = max_caret_x;
        if (caret_x < r.x + pad_x)
            caret_x = r.x + pad_x;
        float caret_h = r.h - 8.0f;
        if (caret_h > 0.0f) {
            km_draw_rect(ui->dl, (KmRect){caret_x, r.y + 4.0f, 2.0f, caret_h}, ui->theme.accent);
        }
    }
    return modified;
}

bool km_ui_is_pointer_over_ui(const KmUiContext* ui) {
    return ui ? ui->pointer_consumed : false;
}
