#define SUMMA_TEST_IMPLEMENTATION
#include <komodo/km_engine.h>
#include <komodo/km_ui.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <summa/test/test.h>

static void test_ui_button_and_pointer_consume(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 320, 240, 1));

    bool clicked = false;
    km_engine_begin_step(&eng, 0.016f);
    SUMMA_TEST_ASSERT(km_ui_begin_panel(&eng.ui, "Panel", (KmRect){10.0f, 10.0f, 140.0f, 120.0f}));
    km_ui_row(&eng.ui, 26.0f, 1);
    clicked = km_ui_button(&eng.ui, "btn", "Go");
    km_ui_end_panel(&eng.ui);
    km_engine_end_step(&eng, false);
    SUMMA_TEST_ASSERT(!clicked);

    /* Press inside button rect (panel header y=10..36, pad=10 -> widget y=46..72, x=20..140) */
    km_engine_inject_mouse(&eng, 60.0f, 56.0f, KM_MOUSE_LEFT, true);
    km_engine_begin_step(&eng, 0.016f);
    km_ui_begin_panel(&eng.ui, "Panel", (KmRect){10.0f, 10.0f, 140.0f, 120.0f});
    km_ui_row(&eng.ui, 26.0f, 1);
    clicked = km_ui_button(&eng.ui, "btn", "Go");
    SUMMA_TEST_ASSERT(km_ui_is_pointer_over_ui(&eng.ui));
    km_ui_end_panel(&eng.ui);
    km_engine_end_step(&eng, false);
    SUMMA_TEST_ASSERT(!clicked);

    /* Release inside button rect triggers click once */
    km_engine_inject_mouse(&eng, 60.0f, 56.0f, KM_MOUSE_LEFT, false);
    km_engine_begin_step(&eng, 0.016f);
    km_ui_begin_panel(&eng.ui, "Panel", (KmRect){10.0f, 10.0f, 140.0f, 120.0f});
    km_ui_row(&eng.ui, 26.0f, 1);
    clicked = km_ui_button(&eng.ui, "btn", "Go");
    km_ui_end_panel(&eng.ui);
    km_engine_end_step(&eng, false);
    SUMMA_TEST_ASSERT(clicked);

    /* Outside panel -> not over UI */
    km_engine_inject_mouse(&eng, 250.0f, 200.0f, KM_MOUSE_LEFT, false);
    km_engine_begin_step(&eng, 0.016f);
    km_ui_begin_panel(&eng.ui, "Panel", (KmRect){10.0f, 10.0f, 140.0f, 120.0f});
    km_ui_end_panel(&eng.ui);
    SUMMA_TEST_ASSERT(!km_ui_is_pointer_over_ui(&eng.ui));
    km_engine_end_step(&eng, false);

    km_engine_free(&eng);
}

static void test_ui_checkbox_slider_and_text_input(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 320, 240, 1));

    bool  checked  = false;
    float slider_v = 5.0f;
    char  buf[32]  = {0};

    /* Click checkbox (y = 46..70, x = 20..140) */
    km_engine_inject_mouse(&eng, 30.0f, 56.0f, KM_MOUSE_LEFT, true);
    km_engine_begin_step(&eng, 0.016f);
    km_ui_begin_panel(&eng.ui, "Controls", (KmRect){10.0f, 10.0f, 140.0f, 180.0f});
    km_ui_row(&eng.ui, 24.0f, 1);
    km_ui_checkbox(&eng.ui, "chk", "Grid", &checked);
    km_ui_slider(&eng.ui, "sld", "Val", &slider_v, 0.0f, 100.0f);
    km_ui_text_input(&eng.ui, "txt", buf, sizeof(buf));
    km_ui_end_panel(&eng.ui);
    km_engine_end_step(&eng, false);

    km_engine_inject_mouse(&eng, 30.0f, 56.0f, KM_MOUSE_LEFT, false);
    km_engine_begin_step(&eng, 0.016f);
    km_ui_begin_panel(&eng.ui, "Controls", (KmRect){10.0f, 10.0f, 140.0f, 180.0f});
    km_ui_row(&eng.ui, 24.0f, 1);
    km_ui_checkbox(&eng.ui, "chk", "Grid", &checked);
    km_ui_slider(&eng.ui, "sld", "Val", &slider_v, 0.0f, 100.0f);
    km_ui_text_input(&eng.ui, "txt", buf, sizeof(buf));
    km_ui_end_panel(&eng.ui);
    km_engine_end_step(&eng, false);
    SUMMA_TEST_ASSERT(checked);

    /* Drag slider at x=80 (midpoint of 20..140 => 50%), y=80 (46+24+6 = 76..100) */
    km_engine_inject_mouse(&eng, 80.0f, 84.0f, KM_MOUSE_LEFT, true);
    km_engine_begin_step(&eng, 0.016f);
    km_ui_begin_panel(&eng.ui, "Controls", (KmRect){10.0f, 10.0f, 140.0f, 180.0f});
    km_ui_row(&eng.ui, 24.0f, 1);
    km_ui_checkbox(&eng.ui, "chk", "Grid", &checked);
    bool s_changed = km_ui_slider(&eng.ui, "sld", "Val", &slider_v, 0.0f, 100.0f);
    km_ui_text_input(&eng.ui, "txt", buf, sizeof(buf));
    km_ui_end_panel(&eng.ui);
    km_engine_end_step(&eng, false);
    SUMMA_TEST_ASSERT(s_changed);
    SUMMA_TEST_ASSERT(slider_v > 45.0f && slider_v < 55.0f);

    /* Release slider, click text input at y=112 (76+24+6 = 106..130), type + backspace */
    km_engine_inject_mouse(&eng, 80.0f, 114.0f, KM_MOUSE_LEFT, false);
    km_engine_begin_step(&eng, 0.016f);
    km_ui_begin_panel(&eng.ui, "Controls", (KmRect){10.0f, 10.0f, 140.0f, 180.0f});
    km_ui_row(&eng.ui, 24.0f, 1);
    km_ui_checkbox(&eng.ui, "chk", "Grid", &checked);
    km_ui_slider(&eng.ui, "sld", "Val", &slider_v, 0.0f, 100.0f);
    km_ui_text_input(&eng.ui, "txt", buf, sizeof(buf));
    km_ui_end_panel(&eng.ui);
    km_engine_end_step(&eng, false);

    km_engine_inject_mouse(&eng, 50.0f, 114.0f, KM_MOUSE_LEFT, true);
    km_engine_inject_text(&eng, "hi!");
    km_engine_begin_step(&eng, 0.016f);
    km_ui_begin_panel(&eng.ui, "Controls", (KmRect){10.0f, 10.0f, 140.0f, 180.0f});
    km_ui_row(&eng.ui, 24.0f, 1);
    km_ui_checkbox(&eng.ui, "chk", "Grid", &checked);
    km_ui_slider(&eng.ui, "sld", "Val", &slider_v, 0.0f, 100.0f);
    bool t_changed = km_ui_text_input(&eng.ui, "txt", buf, sizeof(buf));
    km_ui_end_panel(&eng.ui);
    km_engine_end_step(&eng, false);
    SUMMA_TEST_ASSERT(t_changed);
    SUMMA_TEST_ASSERT(strcmp(buf, "hi!") == 0);

    km_engine_inject_key(&eng, KM_KEY_BACKSPACE, true);
    km_engine_begin_step(&eng, 0.016f);
    km_ui_begin_panel(&eng.ui, "Controls", (KmRect){10.0f, 10.0f, 140.0f, 180.0f});
    km_ui_row(&eng.ui, 24.0f, 1);
    km_ui_checkbox(&eng.ui, "chk", "Grid", &checked);
    km_ui_slider(&eng.ui, "sld", "Val", &slider_v, 0.0f, 100.0f);
    km_ui_text_input(&eng.ui, "txt", buf, sizeof(buf));
    km_ui_end_panel(&eng.ui);
    km_engine_end_step(&eng, false);
    SUMMA_TEST_ASSERT(strcmp(buf, "hi") == 0);

    km_engine_free(&eng);
}

static size_t collect_draw_texts(const KmDrawList* dl, const KmDrawCmd* out_cmds[], size_t cap) {
    size_t n = 0u;
    for (size_t i = 0u; i < dl->count; ++i) {
        if (dl->cmds[i].kind == KM_CMD_TEXT && n < cap) {
            out_cmds[n++] = &dl->cmds[i];
        }
    }
    return n;
}

static size_t count_draw_clips(const KmDrawList* dl) {
    size_t n = 0u;
    for (size_t i = 0u; i < dl->count; ++i) {
        if (dl->cmds[i].kind == KM_CMD_CLIP)
            n++;
    }
    return n;
}

static bool ends_with(const char* s, const char* suffix) {
    if (!s || !suffix)
        return false;
    size_t sl = strlen(s);
    size_t pl = strlen(suffix);
    if (sl < pl)
        return false;
    return strcmp(s + sl - pl, suffix) == 0;
}

static bool color_eq(KmColor a, KmColor b) {
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

static void test_ui_ellipsis_all_widgets(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 320, 320, 1));

    bool   chk = true;
    float  sld = 42.5f;
    KmRect pr  = {10.0f, 10.0f, 130.0f, 260.0f};
    KmRect nr  = {160.0f, 10.0f, 66.0f, 120.0f};

    km_engine_begin_step(&eng, 0.016f);
    SUMMA_TEST_ASSERT(km_ui_begin_panel(&eng.ui, "VERY LONG PANEL HEADER TITLE", pr));
    km_ui_row(&eng.ui, 24.0f, 1);
    km_ui_label(&eng.ui, "EXTREMELY LONG LABEL THAT OVERFLOWS");
    km_ui_button(&eng.ui, "long_btn", "SUPER LONG BUTTON TEXT");
    km_ui_checkbox(&eng.ui, "long_chk", "LONG CHECKBOX LABEL", &chk);
    km_ui_slider(&eng.ui, "long_sld", "LONG_SLIDER_LABEL", &sld, 0.0f, 100.0f);
    km_ui_swatch(&eng.ui, "long_sw", "LONG_SWATCH_NAME", km_color_rgb(40, 80, 160), true);
    km_ui_end_panel(&eng.ui);

    /* Ultra-narrow panel where ": 42.5" itself exceeds widget width */
    SUMMA_TEST_ASSERT(km_ui_begin_panel(&eng.ui, "NARROW", nr));
    km_ui_row(&eng.ui, 24.0f, 1);
    km_ui_slider(&eng.ui, "narrow_sld", "SLD", &sld, 0.0f, 100.0f);
    km_ui_end_panel(&eng.ui);
    km_engine_end_step(&eng, false);

    /* Zero per-widget clips: exactly 2 clip commands (push + pop) per panel */
    SUMMA_TEST_ASSERT_EQ(4u, count_draw_clips(&eng.draw));

    const KmDrawCmd* cmds[16] = {nullptr};
    size_t           n        = collect_draw_texts(&eng.draw, cmds, 16u);
    SUMMA_TEST_ASSERT_EQ(8u, n);

    float  pad   = eng.ui.theme.padding;
    float  pad_x = eng.ui.theme.widget_padding_x;
    KmRect wid_r = {pr.x + pad, 0.0f, pr.w - 2.0f * pad, 24.0f};

    /* 0: Panel title */
    const char* title_txt = km_draw_cmd_text_ptr(&eng.draw, cmds[0]);
    SUMMA_TEST_ASSERT(ends_with(title_txt, "..."));
    SUMMA_TEST_ASSERT(km_ui_measure_text(&eng.ui, title_txt).x <= pr.w - 2.0f * pad + 1e-4f);

    /* 1: Label */
    const char* lbl_txt = km_draw_cmd_text_ptr(&eng.draw, cmds[1]);
    SUMMA_TEST_ASSERT(ends_with(lbl_txt, "..."));
    SUMMA_TEST_ASSERT(km_ui_measure_text(&eng.ui, lbl_txt).x <= wid_r.w + 1e-4f);

    /* 2: Button */
    const char* btn_txt = km_draw_cmd_text_ptr(&eng.draw, cmds[2]);
    KmVec2      btn_m   = km_ui_measure_text(&eng.ui, btn_txt);
    SUMMA_TEST_ASSERT(ends_with(btn_txt, "..."));
    SUMMA_TEST_ASSERT(cmds[2]->as.text.x >= wid_r.x + pad_x - 1e-4f);
    SUMMA_TEST_ASSERT(cmds[2]->as.text.x + btn_m.x <= wid_r.x + wid_r.w - pad_x + 1e-4f);

    /* 3: Checkbox */
    const char* chk_txt = km_draw_cmd_text_ptr(&eng.draw, cmds[3]);
    float       box_end = wid_r.x + 18.0f + 8.0f;
    SUMMA_TEST_ASSERT(ends_with(chk_txt, "..."));
    SUMMA_TEST_ASSERT(cmds[3]->as.text.x + km_ui_measure_text(&eng.ui, chk_txt).x <= wid_r.x + wid_r.w + 1e-4f);
    SUMMA_TEST_ASSERT(cmds[3]->as.text.x >= box_end - 1e-4f);

    /* 4: Slider preserves ": 42.5" while truncating label prefix */
    const char* sld_txt = km_draw_cmd_text_ptr(&eng.draw, cmds[4]);
    SUMMA_TEST_ASSERT(ends_with(sld_txt, ": 42.5"));
    SUMMA_TEST_ASSERT(strstr(sld_txt, "...") != nullptr);
    SUMMA_TEST_ASSERT(sld_txt[0] == 'L');
    SUMMA_TEST_ASSERT(km_ui_measure_text(&eng.ui, sld_txt).x <= wid_r.w - 2.0f * pad_x + 1e-4f);

    /* 5: Swatch */
    const char* sw_txt   = km_draw_cmd_text_ptr(&eng.draw, cmds[5]);
    float       sw_inset = eng.ui.theme.border_width + 2.0f;
    SUMMA_TEST_ASSERT(ends_with(sw_txt, "..."));
    SUMMA_TEST_ASSERT(cmds[5]->as.text.x >= wid_r.x + sw_inset - 1e-4f);
    SUMMA_TEST_ASSERT(cmds[5]->as.text.x + km_ui_measure_text(&eng.ui, sw_txt).x <=
                      wid_r.x + wid_r.w - sw_inset + 1e-4f);

    /* 7: Ultra-narrow slider falls back to fitting whole string */
    const char* nsld_txt   = km_draw_cmd_text_ptr(&eng.draw, cmds[7]);
    float       nsld_avail = (nr.w - 2.0f * pad) - 2.0f * pad_x;
    SUMMA_TEST_ASSERT(ends_with(nsld_txt, "..."));
    SUMMA_TEST_ASSERT(km_ui_measure_text(&eng.ui, nsld_txt).x <= nsld_avail + 1e-4f);

    km_engine_free(&eng);
}

static void test_ui_fit_text_edge_cases_and_disable_ellipsis(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 240, 200, 1));

    KmUiTheme t  = km_ui_default_theme();
    t.font_scale = 1.0f;
    t.padding    = 10.0f;
    km_ui_set_theme(&eng.ui, t);

    char out[64];
    /* Exact fit copied verbatim */
    size_t len = km_ui_fit_text(&eng.ui, "OK", 50.0f, out, sizeof(out));
    SUMMA_TEST_ASSERT_EQ(2u, len);
    SUMMA_TEST_ASSERT_EQ_STR("OK", out);

    /* Trailing spaces before ellipsis are trimmed when prefix_len > 1 */
    len = km_ui_fit_text(&eng.ui, "ABCD EFGH", 50.0f, out, sizeof(out));
    SUMMA_TEST_ASSERT_EQ_STR("ABCD...", out);
    SUMMA_TEST_ASSERT(len == strlen(out));
    SUMMA_TEST_ASSERT(km_ui_measure_text(&eng.ui, out).x <= 50.0f + 1e-4f);

    /* Clean fallback "..", ".", "" at tiny max widths */
    SUMMA_TEST_ASSERT_EQ(2u, km_ui_fit_text(&eng.ui, "ABCDEF", 12.0f, out, sizeof(out)));
    SUMMA_TEST_ASSERT_EQ_STR("..", out);
    SUMMA_TEST_ASSERT(km_ui_measure_text(&eng.ui, out).x <= 12.0f + 1e-4f);

    SUMMA_TEST_ASSERT_EQ(1u, km_ui_fit_text(&eng.ui, "ABCDEF", 6.0f, out, sizeof(out)));
    SUMMA_TEST_ASSERT_EQ_STR(".", out);
    SUMMA_TEST_ASSERT(km_ui_measure_text(&eng.ui, out).x <= 6.0f + 1e-4f);

    SUMMA_TEST_ASSERT_EQ(0u, km_ui_fit_text(&eng.ui, "ABCDEF", 2.0f, out, sizeof(out)));
    SUMMA_TEST_ASSERT_EQ_STR("", out);

    SUMMA_TEST_ASSERT_EQ(0u, km_ui_fit_text(&eng.ui, "ABCDEF", 0.0f, out, sizeof(out)));
    SUMMA_TEST_ASSERT_EQ_STR("", out);
    SUMMA_TEST_ASSERT_EQ(0u, km_ui_fit_text(&eng.ui, "ABCDEF", -10.0f, out, sizeof(out)));

    /* Disabled ellipsis: hard-truncate without "..." */
    t.enable_ellipsis = false;
    km_ui_set_theme(&eng.ui, t);

    len = km_ui_fit_text(&eng.ui, "ABCDEFGHIJK", 36.0f, out, sizeof(out));
    SUMMA_TEST_ASSERT(len > 0u);
    SUMMA_TEST_ASSERT(!ends_with(out, "..."));
    SUMMA_TEST_ASSERT_EQ_STR("ABCDEF", out);
    SUMMA_TEST_ASSERT(km_ui_measure_text(&eng.ui, out).x <= 36.0f + 1e-4f);

    /* Button and slider with enable_ellipsis = false */
    float sld = 42.5f;
    km_engine_begin_step(&eng, 0.016f);
    km_ui_begin_panel(&eng.ui, "NO_ELL", (KmRect){10.0f, 10.0f, 100.0f, 120.0f});
    km_ui_row(&eng.ui, 24.0f, 1);
    km_ui_button(&eng.ui, "b", "SUPER_LONG_BUTTON");
    km_ui_slider(&eng.ui, "s", "SUPER_LONG_SLIDER", &sld, 0.0f, 100.0f);
    km_ui_end_panel(&eng.ui);
    km_engine_end_step(&eng, false);

    const KmDrawCmd* cmds[8] = {nullptr};
    size_t           n       = collect_draw_texts(&eng.draw, cmds, 8u);
    SUMMA_TEST_ASSERT_EQ(3u, n);
    const char* btn_txt = km_draw_cmd_text_ptr(&eng.draw, cmds[1]);
    const char* sld_txt = km_draw_cmd_text_ptr(&eng.draw, cmds[2]);
    SUMMA_TEST_ASSERT(strstr(btn_txt, "...") == nullptr);
    SUMMA_TEST_ASSERT(strstr(sld_txt, "...") == nullptr);
    SUMMA_TEST_ASSERT(ends_with(sld_txt, ": 42.5"));

    km_engine_free(&eng);
}

static void test_ui_text_input_tail_scrolling_and_caret(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 240, 200, 1));

    char   buf[64] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    KmRect pr      = {10.0f, 10.0f, 120.0f, 100.0f};
    float  pad     = eng.ui.theme.padding;
    float  pad_x   = eng.ui.theme.widget_padding_x;
    KmRect inp_r   = {pr.x + pad, pr.y + eng.ui.theme.header_height + pad, pr.w - 2.0f * pad, 24.0f};

    /* Focus the text input */
    km_engine_inject_mouse(&eng, inp_r.x + 10.0f, inp_r.y + 10.0f, KM_MOUSE_LEFT, true);
    km_engine_begin_step(&eng, 0.016f);
    km_ui_begin_panel(&eng.ui, "INP", pr);
    km_ui_row(&eng.ui, 24.0f, 1);
    km_ui_text_input(&eng.ui, "inp", buf, sizeof(buf));
    km_ui_end_panel(&eng.ui);
    km_engine_end_step(&eng, false);

    const KmDrawCmd* cmds[4] = {nullptr};
    size_t           n       = collect_draw_texts(&eng.draw, cmds, 4u);
    SUMMA_TEST_ASSERT_EQ(2u, n);

    const char* vis = km_draw_cmd_text_ptr(&eng.draw, cmds[1]);
    SUMMA_TEST_ASSERT(strlen(vis) < strlen(buf));
    SUMMA_TEST_ASSERT(ends_with(vis, "UVWXYZ"));
    SUMMA_TEST_ASSERT(strstr(buf, vis) != nullptr);
    SUMMA_TEST_ASSERT(km_ui_measure_text(&eng.ui, vis).x <= inp_r.w - 2.0f * pad_x - 4.0f + 1e-4f);

    /* Find caret rect and verify it stays strictly inside inp_r */
    bool found_caret = false;
    for (size_t i = 0u; i < eng.draw.count; ++i) {
        const KmDrawCmd* c = &eng.draw.cmds[i];
        if (c->kind == KM_CMD_RECT && c->as.rect.filled && fabsf(c->as.rect.rect.w - 2.0f) < 0.01f &&
            color_eq(c->color, eng.ui.theme.accent)) {
            KmRect cr = c->as.rect.rect;
            SUMMA_TEST_ASSERT(cr.x >= inp_r.x + pad_x - 1e-4f);
            SUMMA_TEST_ASSERT(cr.x + cr.w <= inp_r.x + inp_r.w - pad_x + 1e-4f);
            found_caret = true;
        }
    }
    SUMMA_TEST_ASSERT(found_caret);

    km_engine_free(&eng);
}

static void test_ui_theme_presets_stack_and_colors(void) {
    SUMMA_TEST_ASSERT_EQ(6u, km_ui_theme_preset_count());
    static const char* EXPECTED[6] = {"midnight", "paper", "blueprint", "amber", "forest", "high-contrast"};
    KmUiTheme          presets[6];
    for (size_t i = 0u; i < 6u; ++i) {
        const char* name = km_ui_theme_preset_name(i);
        SUMMA_TEST_ASSERT(name != nullptr);
        SUMMA_TEST_ASSERT_EQ_STR(EXPECTED[i], name);
        SUMMA_TEST_ASSERT(km_ui_theme_preset(name, &presets[i]));
    }
    SUMMA_TEST_ASSERT(km_ui_theme_preset_name(6u) == nullptr);

    /* Case-insensitive lookup and unknown failure leaves *out untouched */
    KmUiTheme paper = {0};
    SUMMA_TEST_ASSERT(km_ui_theme_preset("PAPER", &paper));
    SUMMA_TEST_ASSERT(color_eq(paper.panel_bg, presets[1].panel_bg));
    KmUiTheme hc = {0};
    SUMMA_TEST_ASSERT(km_ui_theme_preset("High-Contrast", &hc));
    SUMMA_TEST_ASSERT(hc.border_width > 1.5f);

    KmUiTheme sentinel = presets[1];
    SUMMA_TEST_ASSERT(!km_ui_theme_preset("unknown-theme", &sentinel));
    SUMMA_TEST_ASSERT(color_eq(sentinel.panel_bg, presets[1].panel_bg));

    /* All presets have distinct panel_bg or accent */
    for (size_t i = 0u; i < 6u; ++i) {
        for (size_t j = i + 1u; j < 6u; ++j) {
            SUMMA_TEST_ASSERT(!color_eq(presets[i].panel_bg, presets[j].panel_bg) ||
                              !color_eq(presets[i].accent, presets[j].accent));
        }
    }

    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 320, 240, 1));
    KmUiTheme def = km_ui_get_theme(&eng.ui);
    SUMMA_TEST_ASSERT(color_eq(def.panel_bg, presets[0].panel_bg));
    SUMMA_TEST_ASSERT(fabsf(def.font_scale - 1.5f) < 1e-5f);
    SUMMA_TEST_ASSERT(fabsf(def.header_height - 26.0f) < 1e-5f);
    SUMMA_TEST_ASSERT(fabsf(def.padding - 10.0f) < 1e-5f);
    SUMMA_TEST_ASSERT(fabsf(def.spacing - 6.0f) < 1e-5f);
    SUMMA_TEST_ASSERT(def.enable_ellipsis);

    /* Empty pop fails */
    SUMMA_TEST_ASSERT(!km_ui_pop_theme(&eng.ui));

    /* Push/pop stack and 16-entry overflow guard */
    SUMMA_TEST_ASSERT(km_ui_set_theme_preset(&eng.ui, "midnight"));
    SUMMA_TEST_ASSERT(km_ui_push_theme(&eng.ui, presets[1]));
    SUMMA_TEST_ASSERT(color_eq(km_ui_get_theme(&eng.ui).accent, presets[1].accent));
    SUMMA_TEST_ASSERT(km_ui_push_theme(&eng.ui, presets[3]));
    SUMMA_TEST_ASSERT(color_eq(km_ui_get_theme(&eng.ui).accent, presets[3].accent));
    SUMMA_TEST_ASSERT(km_ui_pop_theme(&eng.ui));
    SUMMA_TEST_ASSERT(color_eq(km_ui_get_theme(&eng.ui).accent, presets[1].accent));
    SUMMA_TEST_ASSERT(km_ui_pop_theme(&eng.ui));
    SUMMA_TEST_ASSERT(color_eq(km_ui_get_theme(&eng.ui).accent, presets[0].accent));
    SUMMA_TEST_ASSERT(!km_ui_pop_theme(&eng.ui));

    for (size_t i = 0u; i < KM_UI_THEME_STACK_CAP; ++i) {
        SUMMA_TEST_ASSERT(km_ui_push_theme(&eng.ui, presets[i % 6u]));
    }
    SUMMA_TEST_ASSERT(!km_ui_push_theme(&eng.ui, presets[0]));
    for (size_t i = 0u; i < KM_UI_THEME_STACK_CAP; ++i) {
        SUMMA_TEST_ASSERT(km_ui_pop_theme(&eng.ui));
    }
    SUMMA_TEST_ASSERT(color_eq(km_ui_get_theme(&eng.ui).accent, presets[0].accent));

    /* Sanitization clamps bad theme metrics */
    KmUiTheme bad     = presets[0];
    bad.font_scale    = NAN;
    bad.padding       = -5.0f;
    bad.header_height = 0.0f;
    km_ui_set_theme(&eng.ui, bad);
    KmUiTheme san = km_ui_get_theme(&eng.ui);
    SUMMA_TEST_ASSERT(fabsf(san.font_scale - 1.5f) < 1e-5f);
    SUMMA_TEST_ASSERT(fabsf(san.padding - 0.0f) < 1e-5f);
    SUMMA_TEST_ASSERT(fabsf(san.header_height - 26.0f) < 1e-5f);

    /* Verify draw commands use theme colors instead of hardcoded values */
    SUMMA_TEST_ASSERT(km_ui_set_theme_preset(&eng.ui, "amber"));
    KmUiTheme amber    = km_ui_get_theme(&eng.ui);
    float     sv       = 50.0f;
    char      ibuf[16] = "abc";
    km_engine_inject_mouse(&eng, 50.0f, 52.0f, KM_MOUSE_LEFT, false); /* hover button */
    km_engine_begin_step(&eng, 0.016f);
    km_ui_begin_panel(&eng.ui, "AMBER", (KmRect){10.0f, 10.0f, 180.0f, 200.0f});
    km_ui_row(&eng.ui, 24.0f, 1);
    km_ui_button(&eng.ui, "b", "Btn");
    km_ui_slider(&eng.ui, "s", "Sld", &sv, 0.0f, 100.0f);
    km_ui_swatch(&eng.ui, "w", "W", km_color_rgb(20, 40, 60), true);
    km_ui_text_input(&eng.ui, "t", ibuf, sizeof(ibuf));
    km_ui_end_panel(&eng.ui);
    km_engine_end_step(&eng, false);

    bool saw_header_text   = false;
    bool saw_hover_border  = false;
    bool saw_slider_fill   = false;
    bool saw_swatch_border = false;
    bool saw_input_bg      = false;
    for (size_t i = 0u; i < eng.draw.count; ++i) {
        const KmDrawCmd* c = &eng.draw.cmds[i];
        if (c->kind == KM_CMD_TEXT && strcmp(km_draw_cmd_text_ptr(&eng.draw, c), "AMBER") == 0 &&
            color_eq(c->color, amber.header_text))
            saw_header_text = true;
        if (c->kind == KM_CMD_RECT && !c->as.rect.filled && color_eq(c->color, amber.widget_hover_border))
            saw_hover_border = true;
        if (c->kind == KM_CMD_RECT && c->as.rect.filled && color_eq(c->color, amber.slider_fill))
            saw_slider_fill = true;
        if (c->kind == KM_CMD_RECT && !c->as.rect.filled && color_eq(c->color, amber.swatch_selected_border))
            saw_swatch_border = true;
        if (c->kind == KM_CMD_RECT && c->as.rect.filled && color_eq(c->color, amber.input_bg))
            saw_input_bg = true;
    }
    SUMMA_TEST_ASSERT(saw_header_text);
    SUMMA_TEST_ASSERT(saw_hover_border);
    SUMMA_TEST_ASSERT(saw_slider_fill);
    SUMMA_TEST_ASSERT(saw_swatch_border);
    SUMMA_TEST_ASSERT(saw_input_bg);

    km_engine_free(&eng);
}

static void test_ui_font_store_binding_and_fallback(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 240, 160, 1));

    KmFontStore custom_fonts = {0};
    km_font_store_init(&custom_fonts);
    KmFont* slot      = &custom_fonts.slots[0];
    slot->in_use      = true;
    slot->line_height = 18.0f;
    for (int i = 0; i < 96; ++i) {
        slot->glyphs[i].xadvance = 8.0f;
    }
    slot->glyphs['W' - 32].xadvance = 16.0f;
    slot->glyphs['i' - 32].xadvance = 5.0f;
    slot->glyphs['.' - 32].xadvance = 4.0f;

    km_ui_bind_fonts(&eng.ui, &custom_fonts);
    KmUiTheme t = km_ui_get_theme(&eng.ui);
    t.font_id   = 1u;
    km_ui_set_theme(&eng.ui, t);

    KmVec2 m = km_ui_measure_text(&eng.ui, "Wi");
    SUMMA_TEST_ASSERT(fabsf(m.x - 21.0f) < 1e-4f);
    SUMMA_TEST_ASSERT(fabsf(m.y - 18.0f) < 1e-4f);

    /* Proportional widths: "WWW..." fits 3 'W's (48+12=60), while "iiiiiiiii..." fits 9 'i's (45+12=57) */
    char out_w[64], out_i[64];
    km_ui_fit_text(&eng.ui, "WWWWWWWW", 60.0f, out_w, sizeof(out_w));
    km_ui_fit_text(&eng.ui, "iiiiiiiiiiiiiii", 60.0f, out_i, sizeof(out_i));
    SUMMA_TEST_ASSERT_EQ_STR("WWW...", out_w);
    SUMMA_TEST_ASSERT_EQ_STR("iiiiiiiii...", out_i);

    /* Emitted KM_CMD_TEXT carries font == 1u */
    km_engine_begin_step(&eng, 0.016f);
    km_ui_begin_panel(&eng.ui, "TTF", (KmRect){10.0f, 10.0f, 120.0f, 100.0f});
    km_ui_row(&eng.ui, 24.0f, 1);
    km_ui_button(&eng.ui, "b", "WWWWWWWW");
    km_ui_end_panel(&eng.ui);
    km_engine_end_step(&eng, false);

    const KmDrawCmd* cmds[4] = {nullptr};
    SUMMA_TEST_ASSERT_EQ(2u, collect_draw_texts(&eng.draw, cmds, 4u));
    SUMMA_TEST_ASSERT_EQ(1u, cmds[1]->as.text.font);
    SUMMA_TEST_ASSERT(ends_with(km_draw_cmd_text_ptr(&eng.draw, cmds[1]), "..."));

    /* Invalid font_id falls back cleanly to bitmap font (font == 0u) */
    t.font_id = 99u;
    km_ui_set_theme(&eng.ui, t);
    km_engine_begin_step(&eng, 0.016f);
    km_ui_begin_panel(&eng.ui, "FB", (KmRect){10.0f, 10.0f, 120.0f, 100.0f});
    km_ui_row(&eng.ui, 24.0f, 1);
    km_ui_button(&eng.ui, "b", "Go");
    km_ui_end_panel(&eng.ui);
    km_engine_end_step(&eng, false);

    SUMMA_TEST_ASSERT_EQ(2u, collect_draw_texts(&eng.draw, cmds, 4u));
    SUMMA_TEST_ASSERT_EQ(0u, cmds[1]->as.text.font);

    km_font_store_free(&custom_fonts);
    km_engine_free(&eng);
}

typedef struct {
    char buf[256];
} MockUiClip;

static char* mock_ui_clip_get(void* ud) {
    MockUiClip* mc   = ud;
    size_t      len  = strlen(mc->buf);
    char*       copy = malloc(len + 1u);
    if (copy)
        memcpy(copy, mc->buf, len + 1u);
    return copy;
}

static bool mock_ui_clip_set(const char* text, void* ud) {
    MockUiClip* mc = ud;
    if (!text)
        return false;
    snprintf(mc->buf, sizeof(mc->buf), "%.255s", text);
    return true;
}

static void test_ui_scroll_tabs_and_rich_text_input(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 400, 320, 1));
    MockUiClip clip = {0};
    km_engine_set_clipboard_hooks(&eng, mock_ui_clip_get, mock_ui_clip_set, &clip);

    /* 1. Scroll container: wheel scroll, clamping, and clip-guarded hit testing */
    float scroll_y   = 0.0f;
    int   clicked_id = -1;
    for (int f = 0; f < 3; ++f) {
        if (f == 1) {
            /* Mouse inside scroll area + scroll down */
            km_engine_inject_mouse(&eng, 60.0f, 80.0f, -1, false);
            eng.input.scroll_y = -2.0f; /* scrolls content down (+48px) */
        }
        if (f == 2) {
            /* Click well below scroll viewport (y=185) where scrolled items sit -> must NOT trigger hidden button */
            km_engine_inject_mouse(&eng, 60.0f, 185.0f, KM_MOUSE_LEFT, true);
        }
        km_engine_begin_step(&eng, 0.016f);
        km_ui_begin_panel(&eng.ui, "ScrollPanel", (KmRect){10.0f, 10.0f, 220.0f, 160.0f});
        km_ui_begin_scroll(&eng.ui, "sc", 90.0f, &scroll_y);
        km_ui_row(&eng.ui, 24.0f, 1);
        for (int b = 0; b < 8; ++b) {
            char bid[16];
            snprintf(bid, sizeof(bid), "b%d", b);
            if (km_ui_button(&eng.ui, bid, bid))
                clicked_id = b;
        }
        km_ui_end_scroll(&eng.ui);
        km_ui_end_panel(&eng.ui);
        km_engine_end_step(&eng, false);
    }
    SUMMA_TEST_ASSERT(scroll_y > 0.0f);
    SUMMA_TEST_ASSERT_EQ(-1, clicked_id);
    km_engine_inject_mouse(&eng, 60.0f, 185.0f, KM_MOUSE_LEFT, false);
    km_engine_begin_step(&eng, 0.016f);
    km_engine_end_step(&eng, false);

    /* 2. Tabs widget */
    static const char* TABS[3] = {"Audio", "Mixer", "Rack"};
    int                active  = 0;
    km_engine_inject_mouse(&eng, 120.0f, 56.0f, KM_MOUSE_LEFT, true);
    km_engine_begin_step(&eng, 0.016f);
    km_ui_begin_panel(&eng.ui, "TabPanel", (KmRect){10.0f, 10.0f, 220.0f, 120.0f});
    km_ui_row(&eng.ui, 24.0f, 1);
    km_ui_tabs(&eng.ui, "tabs", TABS, 3u, &active);
    km_ui_end_panel(&eng.ui);
    km_engine_end_step(&eng, false);

    km_engine_inject_mouse(&eng, 120.0f, 56.0f, KM_MOUSE_LEFT, false);
    km_engine_begin_step(&eng, 0.016f);
    km_ui_begin_panel(&eng.ui, "TabPanel", (KmRect){10.0f, 10.0f, 220.0f, 120.0f});
    km_ui_row(&eng.ui, 24.0f, 1);
    bool tab_changed = km_ui_tabs(&eng.ui, "tabs", TABS, 3u, &active);
    km_ui_end_panel(&eng.ui);
    km_engine_end_step(&eng, false);
    SUMMA_TEST_ASSERT(tab_changed);
    SUMMA_TEST_ASSERT_EQ(1, active);

    /* 3. Text input caret, Shift+Left selection, Ctrl+C copy, Home, Ctrl+V paste */
    char tbuf[64] = "world";
    km_engine_inject_mouse(&eng, 180.0f, 56.0f, KM_MOUSE_LEFT, true);
    km_engine_begin_step(&eng, 0.016f);
    km_ui_begin_panel(&eng.ui, "TextPanel", (KmRect){10.0f, 10.0f, 220.0f, 100.0f});
    km_ui_row(&eng.ui, 24.0f, 1);
    km_ui_text_input(&eng.ui, "ti", tbuf, sizeof(tbuf));
    km_ui_end_panel(&eng.ui);
    km_engine_end_step(&eng, false);
    km_engine_inject_mouse(&eng, 180.0f, 56.0f, KM_MOUSE_LEFT, false);
    km_engine_begin_step(&eng, 0.016f);
    km_ui_begin_panel(&eng.ui, "TextPanel", (KmRect){10.0f, 10.0f, 220.0f, 100.0f});
    km_ui_row(&eng.ui, 24.0f, 1);
    km_ui_text_input(&eng.ui, "ti", tbuf, sizeof(tbuf));
    km_ui_end_panel(&eng.ui);
    km_engine_end_step(&eng, false);

    /* Shift+Left 5 times -> select "world", then Ctrl+C */
    for (int k = 0; k < 5; ++k) {
        eng.input.mods = KM_MOD_SHIFT;
        km_engine_inject_key(&eng, KM_KEY_LEFT, true);
        km_engine_begin_step(&eng, 0.016f);
        km_ui_begin_panel(&eng.ui, "TextPanel", (KmRect){10.0f, 10.0f, 220.0f, 100.0f});
        km_ui_row(&eng.ui, 24.0f, 1);
        km_ui_text_input(&eng.ui, "ti", tbuf, sizeof(tbuf));
        km_ui_end_panel(&eng.ui);
        km_engine_end_step(&eng, false);
        km_engine_inject_key(&eng, KM_KEY_LEFT, false);
        eng.input.mods = 0;
    }
    eng.input.mods = KM_MOD_CTRL;
    km_engine_inject_key(&eng, 'c', true);
    km_engine_begin_step(&eng, 0.016f);
    km_ui_begin_panel(&eng.ui, "TextPanel", (KmRect){10.0f, 10.0f, 220.0f, 100.0f});
    km_ui_row(&eng.ui, 24.0f, 1);
    km_ui_text_input(&eng.ui, "ti", tbuf, sizeof(tbuf));
    km_ui_end_panel(&eng.ui);
    km_engine_end_step(&eng, false);
    km_engine_inject_key(&eng, 'c', false);
    eng.input.mods = 0;
    SUMMA_TEST_ASSERT_EQ_STR("world", clip.buf);

    /* Move Home, type "hi ", then Ctrl+V pastes "world" */
    km_engine_inject_key(&eng, KM_KEY_HOME, true);
    km_engine_inject_text(&eng, "hi ");
    km_engine_begin_step(&eng, 0.016f);
    km_ui_begin_panel(&eng.ui, "TextPanel", (KmRect){10.0f, 10.0f, 220.0f, 100.0f});
    km_ui_row(&eng.ui, 24.0f, 1);
    km_ui_text_input(&eng.ui, "ti", tbuf, sizeof(tbuf));
    km_ui_end_panel(&eng.ui);
    km_engine_end_step(&eng, false);
    km_engine_inject_key(&eng, KM_KEY_HOME, false);
    SUMMA_TEST_ASSERT_EQ_STR("hi world", tbuf);

    eng.input.mods = KM_MOD_CTRL;
    km_engine_inject_key(&eng, 'v', true);
    km_engine_begin_step(&eng, 0.016f);
    km_ui_begin_panel(&eng.ui, "TextPanel", (KmRect){10.0f, 10.0f, 220.0f, 100.0f});
    km_ui_row(&eng.ui, 24.0f, 1);
    km_ui_text_input(&eng.ui, "ti", tbuf, sizeof(tbuf));
    km_ui_end_panel(&eng.ui);
    km_engine_end_step(&eng, false);
    km_engine_inject_key(&eng, 'v', false);
    eng.input.mods = 0;
    SUMMA_TEST_ASSERT_EQ_STR("hi worldworld", tbuf);

    km_engine_free(&eng);
}

int main(int argc, char** argv) {
    summa_test_begin("komodo_ui", argc, argv);
    SUMMA_TEST_RUN(test_ui_button_and_pointer_consume);
    SUMMA_TEST_RUN(test_ui_checkbox_slider_and_text_input);
    SUMMA_TEST_RUN(test_ui_ellipsis_all_widgets);
    SUMMA_TEST_RUN(test_ui_fit_text_edge_cases_and_disable_ellipsis);
    SUMMA_TEST_RUN(test_ui_text_input_tail_scrolling_and_caret);
    SUMMA_TEST_RUN(test_ui_theme_presets_stack_and_colors);
    SUMMA_TEST_RUN(test_ui_font_store_binding_and_fallback);
    SUMMA_TEST_RUN(test_ui_scroll_tabs_and_rich_text_input);
    return summa_test_end();
}
