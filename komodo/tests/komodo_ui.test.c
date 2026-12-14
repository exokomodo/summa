#define SUMMA_TEST_IMPLEMENTATION
#include <komodo/km_engine.h>
#include <komodo/km_ui.h>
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

int main(int argc, char** argv) {
    summa_test_begin("komodo_ui", argc, argv);
    SUMMA_TEST_RUN(test_ui_button_and_pointer_consume);
    SUMMA_TEST_RUN(test_ui_checkbox_slider_and_text_input);
    return summa_test_end();
}
