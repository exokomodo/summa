#include <bred/bred_dbg.h>
#include <bred/bred_dbg_ui.h>
#include <bred/bred_editor.h>
#include <stdio.h>
#include <string.h>

static const float BRED_DBG_TOOLBAR_H = 30.0f;
static const float BRED_DBG_BTN_W     = 26.0f;
static const float BRED_DBG_BTN_H     = 22.0f;
static const float BRED_DBG_BTN_GAP   = 4.0f;
static const float BRED_DBG_GROUP_GAP = 6.0f;

static const char* bred_dbg_toolbar_tooltip(const BredDbgState* dbg, int idx) {
    switch (idx) {
    case BRED_DBG_BTN_CONTINUE_PAUSE:
        return (dbg && dbg->state == BRED_DBG_RUNNING) ? "Pause (F6)" : "Continue (F5)";
    case BRED_DBG_BTN_STEP_OVER:
        return "Step Over (F10)";
    case BRED_DBG_BTN_STEP_INTO:
        return "Step Into (F11)";
    case BRED_DBG_BTN_STEP_OUT:
        return "Step Out (S-F11)";
    case BRED_DBG_BTN_RESTART:
        return "Restart (C-S-F5)";
    case BRED_DBG_BTN_STOP:
        return "Stop (S-F5)";
    case BRED_DBG_BTN_SIDEBAR:
        return "Toggle Sidebar (C-c d v)";
    default:
        return "";
    }
}

static const char* bred_dbg_path_basename(const char* path) {
    if (!path || !path[0])
        return "";
    const char* slash = strrchr(path, '/');
    return slash ? (slash + 1) : path;
}

static void bred_dbg_ui_draw_text(const BredEditor* ed, KmDrawList* dl, const char* s, float x, float y, KmColor col) {
    if (!s || !*s)
        return;
    if (ed && ed->font_id != 0)
        km_draw_text_font(dl, ed->font_id, s, x, y, col);
    else
        km_draw_text(dl, s, x, y, 1.0f, col);
}

static float bred_dbg_ui_text_w(const BredEditor* ed, const char* s) {
    if (!s || !*s)
        return 0.0f;
    if (ed && ed->font_id != 0 && ed->engine)
        return km_font_measure_text(&ed->engine->fonts, ed->font_id, s).x;
    return km_measure_text(s, 1.0f).x;
}

void bred_dbg_ui_compute_layout(BredEditor* ed, KmRect bounds, float echo_h, KmRect* out_work_rect) {
    KmRect work = {
        bounds.x,
        bounds.y,
        bounds.w,
        bounds.h > echo_h ? (bounds.h - echo_h) : bounds.h,
    };
    if (ed && ed->dbg) {
        BredDbgState* dbg    = ed->dbg;
        bool          tb_vis = (!dbg->toolbar_manual_override && bred_dbg_is_active(ed)) || dbg->toolbar_visible;
        if (tb_vis && work.h > 64.0f) {
            dbg->toolbar_rect = (KmRect){work.x, work.y, work.w, BRED_DBG_TOOLBAR_H};
            work.y += BRED_DBG_TOOLBAR_H;
            work.h -= BRED_DBG_TOOLBAR_H;
        } else {
            dbg->toolbar_rect = (KmRect){0};
        }

        if (dbg->sidebar_visible && work.w > 240.0f) {
            if (dbg->sidebar_ratio < 0.15f)
                dbg->sidebar_ratio = 0.15f;
            if (dbg->sidebar_ratio > 0.60f)
                dbg->sidebar_ratio = 0.60f;
            float sb_w  = work.w * dbg->sidebar_ratio;
            float max_w = work.w - 120.0f;
            if (sb_w < 180.0f)
                sb_w = 180.0f;
            if (sb_w > max_w)
                sb_w = max_w;
            if (dbg->sidebar_dock_left) {
                dbg->sidebar_rect         = (KmRect){work.x, work.y, sb_w, work.h};
                dbg->sidebar_divider_rect = (KmRect){work.x + sb_w - 2.0f, work.y, 5.0f, work.h};
                work.x += sb_w;
                work.w -= sb_w;
            } else {
                dbg->sidebar_rect         = (KmRect){work.x + work.w - sb_w, work.y, sb_w, work.h};
                dbg->sidebar_divider_rect = (KmRect){dbg->sidebar_rect.x - 2.0f, work.y, 5.0f, work.h};
                work.w -= sb_w;
            }
        } else {
            dbg->sidebar_rect         = (KmRect){0};
            dbg->sidebar_divider_rect = (KmRect){0};
        }
    }
    if (out_work_rect)
        *out_work_rect = work;
}

int bred_dbg_toolbar_button_count(void) {
    return BRED_DBG_BTN_COUNT;
}

bool bred_dbg_toolbar_button_rect(const BredEditor* ed, int idx, KmRect* out_rect) {
    if (!ed || !ed->dbg || idx < 0 || idx >= BRED_DBG_BTN_COUNT)
        return false;
    KmRect tb = ed->dbg->toolbar_rect;
    if (tb.w <= 0.0f || tb.h <= 0.0f)
        return false;
    float x = tb.x + 8.0f;
    float y = tb.y + (tb.h - BRED_DBG_BTN_H) * 0.5f;
    for (int i = 0; i < idx; ++i) {
        x += BRED_DBG_BTN_W + BRED_DBG_BTN_GAP;
        if (i == BRED_DBG_BTN_STEP_OUT || i == BRED_DBG_BTN_STOP)
            x += BRED_DBG_GROUP_GAP;
    }
    if (x + BRED_DBG_BTN_W > tb.x + tb.w - 4.0f)
        return false;
    if (out_rect)
        *out_rect = (KmRect){x, y, BRED_DBG_BTN_W, BRED_DBG_BTN_H};
    return true;
}

bool bred_dbg_toolbar_button_enabled(const BredEditor* ed, int idx) {
    if (!ed || !ed->dbg || idx < 0 || idx >= BRED_DBG_BTN_COUNT)
        return false;
    const BredDbgState* dbg    = ed->dbg;
    bool                active = bred_dbg_is_active(ed);
    switch (idx) {
    case BRED_DBG_BTN_CONTINUE_PAUSE:
        return dbg->state == BRED_DBG_STOPPED || dbg->state == BRED_DBG_RUNNING || dbg->state == BRED_DBG_IDLE ||
               dbg->state == BRED_DBG_EXITED || dbg->state == BRED_DBG_ERROR;
    case BRED_DBG_BTN_STEP_OVER:
    case BRED_DBG_BTN_STEP_INTO:
    case BRED_DBG_BTN_STEP_OUT:
        return dbg->state == BRED_DBG_STOPPED;
    case BRED_DBG_BTN_RESTART:
        return active || dbg->launch_cfg.program[0] != '\0';
    case BRED_DBG_BTN_STOP:
        return active;
    case BRED_DBG_BTN_SIDEBAR:
        return true;
    default:
        return false;
    }
}

static void
bred_dbg_draw_btn_icon(KmDrawList* dl, const BredDbgState* dbg, int idx, KmRect r, const BredTheme* th, bool enabled) {
    float   cx  = r.x + r.w * 0.5f;
    float   cy  = r.y + r.h * 0.5f;
    KmColor col = th->fg;
    switch (idx) {
    case BRED_DBG_BTN_CONTINUE_PAUSE:
        col = (dbg->state == BRED_DBG_RUNNING) ? km_color_rgb(240, 186, 86) : km_color_rgb(104, 212, 134);
        break;
    case BRED_DBG_BTN_STEP_OVER:
    case BRED_DBG_BTN_STEP_INTO:
    case BRED_DBG_BTN_STEP_OUT:
        col = km_color_rgb(112, 188, 255);
        break;
    case BRED_DBG_BTN_RESTART:
        col = km_color_rgb(122, 224, 152);
        break;
    case BRED_DBG_BTN_STOP:
        col = km_color_rgb(236, 98, 104);
        break;
    case BRED_DBG_BTN_SIDEBAR:
        col = dbg->sidebar_visible ? th->accent : th->fg;
        break;
    default:
        break;
    }
    if (!enabled)
        col = km_color_lerp(col, th->bg, 0.65f);

    switch (idx) {
    case BRED_DBG_BTN_CONTINUE_PAUSE:
        if (dbg->state == BRED_DBG_RUNNING) {
            km_draw_rect(dl, (KmRect){cx - 4.5f, cy - 5.5f, 3.0f, 11.0f}, col);
            km_draw_rect(dl, (KmRect){cx + 1.5f, cy - 5.5f, 3.0f, 11.0f}, col);
        } else {
            km_draw_triangle(dl, cx - 4.0f, cy - 5.5f, cx + 5.5f, cy, cx - 4.0f, cy + 5.5f, col);
        }
        break;
    case BRED_DBG_BTN_STEP_OVER:
        km_draw_circle(dl, cx, cy + 4.5f, 2.0f, col);
        km_draw_line(dl, cx - 6.0f, cy - 0.5f, cx - 2.5f, cy - 4.5f, 1.6f, col);
        km_draw_line(dl, cx - 2.5f, cy - 4.5f, cx + 2.5f, cy - 4.5f, 1.6f, col);
        km_draw_line(dl, cx + 2.5f, cy - 4.5f, cx + 6.0f, cy - 0.5f, 1.6f, col);
        km_draw_triangle(dl, cx + 6.5f, cy + 0.5f, cx + 2.5f, cy - 0.8f, cx + 6.2f, cy - 4.0f, col);
        break;
    case BRED_DBG_BTN_STEP_INTO:
        km_draw_line(dl, cx, cy - 6.0f, cx, cy + 1.5f, 1.8f, col);
        km_draw_triangle(dl, cx - 4.0f, cy - 1.5f, cx + 4.0f, cy - 1.5f, cx, cy + 3.0f, col);
        km_draw_circle(dl, cx, cy + 5.5f, 1.8f, col);
        break;
    case BRED_DBG_BTN_STEP_OUT:
        km_draw_line(dl, cx, cy + 2.5f, cx, cy - 5.0f, 1.8f, col);
        km_draw_triangle(dl, cx - 4.0f, cy - 1.5f, cx + 4.0f, cy - 1.5f, cx, cy - 6.0f, col);
        km_draw_circle(dl, cx, cy + 5.5f, 1.8f, col);
        break;
    case BRED_DBG_BTN_RESTART:
        km_draw_circle_lines(dl, cx, cy, 4.8f, 1.6f, col);
        km_draw_triangle(dl, cx + 2.0f, cy - 6.8f, cx + 6.5f, cy - 3.5f, cx + 1.8f, cy - 1.8f, col);
        break;
    case BRED_DBG_BTN_STOP:
        km_draw_rect(dl, (KmRect){cx - 4.5f, cy - 4.5f, 9.0f, 9.0f}, col);
        break;
    case BRED_DBG_BTN_SIDEBAR:
        km_draw_rect_lines(dl, (KmRect){cx - 6.0f, cy - 4.5f, 12.0f, 9.0f}, 1.3f, col);
        km_draw_rect(dl, (KmRect){cx + 1.5f, cy - 3.5f, 3.5f, 7.0f}, col);
        break;
    default:
        break;
    }
}

void bred_dbg_toolbar_render(BredEditor* ed, KmDrawList* dl, const BredTheme* th) {
    if (!ed || !ed->dbg || !dl || !th)
        return;
    const BredDbgState* dbg = ed->dbg;
    KmRect              tb  = dbg->toolbar_rect;
    if (tb.w <= 0.0f || tb.h <= 0.0f)
        return;

    km_draw_push_clip(dl, tb);
    km_draw_rect(dl, tb, th->modeline_inactive_bg);
    km_draw_rect(dl, (KmRect){tb.x, tb.y + tb.h - 1.0f, tb.w, 1.0f}, th->border);

    float last_btn_right = tb.x + 8.0f;
    for (int i = 0; i < BRED_DBG_BTN_COUNT; ++i) {
        KmRect br = {0};
        if (!bred_dbg_toolbar_button_rect(ed, i, &br))
            continue;
        bool en      = bred_dbg_toolbar_button_enabled(ed, i);
        bool hovered = en && (dbg->toolbar_hover_idx == i);
        bool pressed = en && (dbg->toolbar_pressed_idx == i);
        if (pressed)
            km_draw_rect(dl, br, th->accent);
        else if (hovered)
            km_draw_rect(dl, br, th->region_bg);
        else if (i == BRED_DBG_BTN_SIDEBAR && dbg->sidebar_visible)
            km_draw_rect(dl, br, km_color_lerp(th->modeline_inactive_bg, th->accent, 0.25f));
        km_draw_rect_lines(dl, br, 1.0f, hovered ? th->accent : th->border);
        bred_dbg_draw_btn_icon(dl, dbg, i, br, th, en);

        if (i == BRED_DBG_BTN_STEP_OUT || i == BRED_DBG_BTN_STOP) {
            float sx = br.x + br.w + (BRED_DBG_BTN_GAP + BRED_DBG_GROUP_GAP) * 0.5f;
            km_draw_rect(dl, (KmRect){sx, tb.y + 6.0f, 1.0f, tb.h - 12.0f}, th->border);
        }
        last_btn_right = br.x + br.w;
    }

    float pill_x = last_btn_right + 14.0f;
    if (pill_x + 48.0f < tb.x + tb.w - 8.0f) {
        const char* be_lbl =
            dbg->backend_label[0] ? dbg->backend_label : bred_dbg_backend_name(dbg->active_backend_kind);
        const char* tgt    = bred_dbg_path_basename(dbg->launch_cfg.program);
        const char* st_lbl = bred_dbg_state_name(dbg->state);
        const char* reason = bred_dbg_stop_reason_name(dbg->stop_reason);
        char        pill[256];
        if (tgt[0] && reason[0] && dbg->state == BRED_DBG_STOPPED)
            snprintf(pill, sizeof(pill), "%.31s | %.120s | %.31s (%.31s)", be_lbl, tgt, st_lbl, reason);
        else if (tgt[0])
            snprintf(pill, sizeof(pill), "%.31s | %.120s | %.31s", be_lbl, tgt, st_lbl);
        else
            snprintf(pill, sizeof(pill), "%.31s | %.31s", be_lbl, st_lbl);

        float text_h = (ed->font_id != 0 && ed->engine && km_font_get(&ed->engine->fonts, ed->font_id))
                           ? km_font_get(&ed->engine->fonts, ed->font_id)->line_height
                           : 8.0f;
        float tw     = bred_dbg_ui_text_w(ed, pill) + 16.0f;
        float max_pw = (tb.x + tb.w - 8.0f) - pill_x;
        if (tw > max_pw)
            tw = max_pw;
        KmRect pr = {pill_x, tb.y + 4.0f, tw, tb.h - 8.0f};
        km_draw_rect(dl, pr, th->bg);
        km_draw_rect_lines(dl, pr, 1.0f, th->border);
        KmColor scol = dbg->state == BRED_DBG_STOPPED
                           ? th->dbg_pc_fg
                           : (dbg->state == BRED_DBG_RUNNING
                                  ? km_color_rgb(104, 212, 134)
                                  : (dbg->state == BRED_DBG_ERROR ? th->diag_error_fg : th->gutter_fg));
        km_draw_push_clip(dl, (KmRect){pr.x + 6.0f, pr.y, pr.w - 12.0f, pr.h});
        bred_dbg_ui_draw_text(ed, dl, pill, pr.x + 8.0f, pr.y + (pr.h - text_h) * 0.5f, scol);
        km_draw_pop_clip(dl);
    }

    km_draw_pop_clip(dl);
}

static void bred_dbg_toolbar_exec(BredEditor* ed, int idx) {
    BredDbgState* dbg = ed->dbg;
    switch (idx) {
    case BRED_DBG_BTN_CONTINUE_PAUSE:
        if (dbg->state == BRED_DBG_RUNNING)
            (void)bred_dbg_pause(ed);
        else if (dbg->state == BRED_DBG_STOPPED)
            (void)bred_dbg_continue(ed);
        else if (dbg->launch_cfg.program[0] != '\0')
            (void)bred_dbg_restart(ed);
        else
            bred_minibuffer_open(ed, BRED_MINI_DBG_LAUNCH, "");
        break;
    case BRED_DBG_BTN_STEP_OVER:
        (void)bred_dbg_step_over(ed);
        break;
    case BRED_DBG_BTN_STEP_INTO:
        (void)bred_dbg_step_into(ed);
        break;
    case BRED_DBG_BTN_STEP_OUT:
        (void)bred_dbg_step_out(ed);
        break;
    case BRED_DBG_BTN_RESTART:
        (void)bred_dbg_restart(ed);
        break;
    case BRED_DBG_BTN_STOP:
        (void)bred_dbg_stop(ed);
        break;
    case BRED_DBG_BTN_SIDEBAR:
        dbg->sidebar_visible = !dbg->sidebar_visible;
        bred_editor_ensure_layout(ed);
        break;
    default:
        break;
    }
}

bool bred_dbg_toolbar_handle_mouse(BredEditor* ed, const KmInputState* input) {
    if (!ed || !ed->dbg || !input)
        return false;
    BredDbgState* dbg = ed->dbg;
    if (dbg->toolbar_rect.w <= 0.0f || dbg->toolbar_rect.h <= 0.0f)
        return false;

    float mx        = input->mouse_x;
    float my        = input->mouse_y;
    bool  in_bar    = km_rect_contains(dbg->toolbar_rect, mx, my);
    int   prev_hov  = dbg->toolbar_hover_idx;
    int   hover_idx = -1;
    if (in_bar) {
        for (int i = 0; i < BRED_DBG_BTN_COUNT; ++i) {
            KmRect br = {0};
            if (bred_dbg_toolbar_button_rect(ed, i, &br) && km_rect_contains(br, mx, my)) {
                hover_idx = i;
                break;
            }
        }
    }
    dbg->toolbar_hover_idx = hover_idx;
    if (hover_idx >= 0 && hover_idx != prev_hov) {
        snprintf(ed->echo, sizeof(ed->echo), "%s", bred_dbg_toolbar_tooltip(dbg, hover_idx));
    }
    if (!input->mouse_down[KM_MOUSE_LEFT])
        dbg->toolbar_pressed_idx = -1;

    if (in_bar && input->mouse_pressed[KM_MOUSE_LEFT]) {
        dbg->toolbar_pressed_idx = hover_idx;
        if (hover_idx >= 0 && bred_dbg_toolbar_button_enabled(ed, hover_idx)) {
            bred_dbg_toolbar_exec(ed, hover_idx);
        }
        return true;
    }
    return false;
}
