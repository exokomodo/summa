#include <bred/bred_dbg.h>
#include <bred/bred_dbg_scheme.h>
#include <bred/bred_dbg_sourcemap.h>
#include <bred/bred_dbg_ui.h>
#include <bred/bred_editor.h>
#include <ctype.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const float SB_TAB_H = 24.0f;
static const float SB_ROW_H = 20.0f;
static const float SB_PAD_X = 6.0f;

typedef enum {
    SB_ROW_SEC_LOCALS = 0,
    SB_ROW_PAIR_BANNER,
    SB_ROW_VAR,
    SB_ROW_VAR_PAGER,
    SB_ROW_SEC_WATCH,
    SB_ROW_WATCH,
    SB_ROW_SEC_STACK,
    SB_ROW_THREAD,
    SB_ROW_FRAME,
    SB_ROW_SEC_BPS,
    SB_ROW_BP,
    SB_ROW_REG,
    SB_ROW_MEM_HDR,
    SB_ROW_MEM_LINE,
    SB_ROW_DISASM,
    SB_ROW_EMPTY,
} SbRowKind;

typedef struct {
    SbRowKind   kind;
    int         depth;
    size_t      index;
    BredDbgVar* var;
    BredDbgVar* parent;
    uint32_t    id;
    char        label[192];
} SbRow;

typedef struct {
    SbRow* items;
    size_t count;
    size_t cap;
} SbRowList;

static void sb_rows_free(SbRowList* list) {
    free(list->items);
    list->items = nullptr;
    list->count = 0u;
    list->cap   = 0u;
}

static void sb_rows_push(SbRowList* list, SbRow row) {
    if (list->count == list->cap) {
        size_t next  = list->cap ? list->cap * 2u : 32u;
        SbRow* grown = realloc(list->items, next * sizeof(*grown));
        if (!grown)
            return;
        list->items = grown;
        list->cap   = next;
    }
    list->items[list->count++] = row;
}

static void sb_collect_var_children(SbRowList* list, const BredDbgState* dbg, BredDbgVar* parent, int depth) {
    if (!parent || depth > 6)
        return;
    size_t psize = bred_dbg_page_size(dbg);
    if (parent->page_offset > 0u || parent->has_more_pages || parent->total_children > psize) {
        sb_rows_push(list, (SbRow){.kind = SB_ROW_VAR_PAGER, .depth = depth, .var = parent, .parent = parent});
    }
    if (!parent->children || parent->child_count == 0u)
        return;
    for (size_t i = 0; i < parent->child_count; ++i) {
        BredDbgVar* c = &parent->children[i];
        sb_rows_push(list, (SbRow){.kind = SB_ROW_VAR, .depth = depth, .index = i, .var = c, .parent = parent});
        if (c->expanded) {
            sb_collect_var_children(list, dbg, c, depth + 1);
        }
    }
}

static void sb_collect_vars(SbRowList* list, const BredDbgState* dbg, BredDbgVar* vars, size_t count, int depth) {
    if (depth > 6)
        return;
    for (size_t i = 0; i < count; ++i) {
        BredDbgVar* v = &vars[i];
        sb_rows_push(list, (SbRow){.kind = SB_ROW_VAR, .depth = depth, .index = i, .var = v, .parent = nullptr});
        if (v->expanded) {
            sb_collect_var_children(list, dbg, v, depth + 1);
        }
    }
}

static void sb_build_rows(BredDbgState* dbg, SbRowList* out) {
    if (!dbg || !out)
        return;
    switch (dbg->sidebar_tab) {
    case BRED_DBG_TAB_INSPECT:
        if (dbg->pair_select_active) {
            sb_rows_push(out, (SbRow){.kind = SB_ROW_PAIR_BANNER});
        }
        sb_rows_push(out, (SbRow){.kind = SB_ROW_SEC_LOCALS});
        if (dbg->sec_open_locals) {
            if (dbg->local_count == 0) {
                sb_rows_push(out, (SbRow){.kind = SB_ROW_EMPTY, .label = "(no locals)"});
            } else {
                sb_collect_vars(out, dbg, dbg->locals, dbg->local_count, 0);
            }
        }
        sb_rows_push(out, (SbRow){.kind = SB_ROW_SEC_WATCH});
        if (dbg->sec_open_watch) {
            if (dbg->watch_count == 0) {
                sb_rows_push(out, (SbRow){.kind = SB_ROW_EMPTY, .label = "(no watches)"});
            } else {
                for (size_t i = 0; i < dbg->watch_count; ++i) {
                    BredDbgWatch* w = &dbg->watches[i];
                    sb_rows_push(out,
                                 (SbRow){.kind   = SB_ROW_WATCH,
                                         .depth  = 0,
                                         .index  = i,
                                         .var    = &w->var,
                                         .parent = nullptr,
                                         .id     = w->id});
                    if (!w->has_error && w->var.expanded) {
                        sb_collect_var_children(out, dbg, &w->var, 1);
                    }
                }
            }
        }
        sb_rows_push(out, (SbRow){.kind = SB_ROW_SEC_STACK});
        if (dbg->sec_open_stack) {
            if (dbg->thread_count > 0) {
                sb_rows_push(out, (SbRow){.kind = SB_ROW_THREAD});
            }
            if (dbg->frame_count == 0) {
                sb_rows_push(out, (SbRow){.kind = SB_ROW_EMPTY, .label = "(no stack frames)"});
            } else {
                for (size_t i = 0; i < dbg->frame_count; ++i) {
                    sb_rows_push(out, (SbRow){.kind = SB_ROW_FRAME, .index = i});
                }
            }
        }
        sb_rows_push(out, (SbRow){.kind = SB_ROW_SEC_BPS});
        if (dbg->sec_open_bps) {
            if (dbg->bp_count == 0) {
                sb_rows_push(out, (SbRow){.kind = SB_ROW_EMPTY, .label = "(no breakpoints)"});
            } else {
                for (size_t i = 0; i < dbg->bp_count; ++i) {
                    sb_rows_push(out, (SbRow){.kind = SB_ROW_BP, .index = i, .id = dbg->bps[i].id});
                }
            }
        }
        break;
    case BRED_DBG_TAB_REGS:
        if (dbg->reg_count == 0) {
            sb_rows_push(out, (SbRow){.kind = SB_ROW_EMPTY, .label = "(no registers)"});
        } else {
            for (size_t i = 0; i < dbg->reg_count; ++i) {
                sb_rows_push(out, (SbRow){.kind = SB_ROW_REG, .index = i});
            }
        }
        break;
    case BRED_DBG_TAB_MEM:
        sb_rows_push(out, (SbRow){.kind = SB_ROW_MEM_HDR});
        if (!dbg->mem.valid || dbg->mem.len == 0 || !dbg->mem.bytes) {
            sb_rows_push(out, (SbRow){.kind = SB_ROW_EMPTY, .label = "(click header to inspect addr)"});
        } else {
            size_t lines = (dbg->mem.len + 7u) / 8u;
            for (size_t i = 0; i < lines; ++i) {
                sb_rows_push(out, (SbRow){.kind = SB_ROW_MEM_LINE, .index = i});
            }
        }
        break;
    case BRED_DBG_TAB_DISASM:
        if (dbg->disasm_count == 0) {
            sb_rows_push(out, (SbRow){.kind = SB_ROW_EMPTY, .label = "(no disassembly)"});
        } else {
            for (size_t i = 0; i < dbg->disasm_count; ++i) {
                sb_rows_push(out, (SbRow){.kind = SB_ROW_DISASM, .index = i});
            }
        }
        break;
    default:
        break;
    }
}

static void sb_draw_text(const BredEditor* ed, KmDrawList* dl, const char* s, float x, float y, KmColor col) {
    if (!s || !*s)
        return;
    if (ed && ed->font_id != 0)
        km_draw_text_font(dl, ed->font_id, s, x, y, col);
    else
        km_draw_text(dl, s, x, y, 1.0f, col);
}

static float sb_font_h(const BredEditor* ed) {
    if (ed && ed->font_id != 0 && ed->engine) {
        const KmFont* f = km_font_get(&ed->engine->fonts, ed->font_id);
        if (f && f->line_height > 0.0f)
            return f->line_height;
    }
    return 8.0f;
}

static const char* sb_basename(const char* p) {
    if (!p || !p[0])
        return "";
    const char* s = strrchr(p, '/');
    return s ? (s + 1) : p;
}

static const char* sb_fmt_tag(BredDbgFormat fmt) {
    switch (fmt) {
    case BRED_DBG_FMT_DEC:
        return "d";
    case BRED_DBG_FMT_HEX:
        return "x";
    case BRED_DBG_FMT_BIN:
        return "b";
    case BRED_DBG_FMT_STR:
        return "s";
    case BRED_DBG_FMT_AUTO:
    default:
        return "a";
    }
}

static float sb_tab_width(KmRect sb) {
    return sb.w / 5.0f;
}

static KmRect sb_tab_rect(KmRect sb, int idx) {
    float tw = sb_tab_width(sb);
    return (KmRect){sb.x + tw * (float)idx, sb.y, tw, SB_TAB_H};
}

static KmRect sb_body_rect(KmRect sb) {
    return (KmRect){sb.x, sb.y + SB_TAB_H, sb.w, sb.h > SB_TAB_H ? (sb.h - SB_TAB_H) : 0.0f};
}

static void sb_clamp_scroll(BredDbgState* dbg, size_t row_count, float body_h) {
    float content_h = (float)row_count * SB_ROW_H;
    float max_s     = content_h > body_h ? (content_h - body_h) : 0.0f;
    if (dbg->sidebar_scroll_y < 0.0f)
        dbg->sidebar_scroll_y = 0.0f;
    if (dbg->sidebar_scroll_y > max_s)
        dbg->sidebar_scroll_y = max_s;
}

static void sb_ensure_row_visible(BredDbgState* dbg, int idx, float body_h) {
    if (idx < 0 || body_h <= 0.0f)
        return;
    float ry0 = (float)idx * SB_ROW_H;
    float ry1 = ry0 + SB_ROW_H;
    if (ry0 < dbg->sidebar_scroll_y)
        dbg->sidebar_scroll_y = ry0;
    else if (ry1 > dbg->sidebar_scroll_y + body_h)
        dbg->sidebar_scroll_y = ry1 - body_h;
}

static bool sb_row_btn_rect(KmRect row_r, float w, float right_offset, KmRect* out) {
    float x = row_r.x + row_r.w - right_offset - w;
    if (x < row_r.x + 8.0f)
        return false;
    *out = (KmRect){x, row_r.y + 2.0f, w, row_r.h - 4.0f};
    return true;
}

static void sb_draw_mini_btn(
    const BredEditor* ed, KmDrawList* dl, KmRect r, const char* lbl, const BredTheme* th, KmColor fg, float fh) {
    km_draw_rect(dl, r, th->bg);
    km_draw_rect_lines(dl, r, 1.0f, th->border);
    km_draw_push_clip(dl, r);
    sb_draw_text(ed, dl, lbl, r.x + 3.0f, r.y + (r.h - fh) * 0.5f, fg);
    km_draw_pop_clip(dl);
}

static void bred_dbg_sidebar_render_tabs(BredEditor* ed, KmDrawList* dl, const BredTheme* th, KmRect sb, float fh) {
    static const char* const LABELS[5] = {"Inspect", "Regs", "Mem", "Disasm", "Con"};
    BredDbgState*            dbg       = ed->dbg;
    for (int i = 0; i < 5; ++i) {
        KmRect  tr  = sb_tab_rect(sb, i);
        bool    act = (i < BRED_DBG_TAB_COUNT && (int)dbg->sidebar_tab == i);
        KmColor bg  = act ? th->bg : th->modeline_inactive_bg;
        km_draw_rect(dl, tr, bg);
        if (act)
            km_draw_rect(dl, (KmRect){tr.x, tr.y, tr.w, 2.0f}, th->accent);
        km_draw_rect(dl, (KmRect){tr.x, tr.y + tr.h - 1.0f, tr.w, 1.0f}, th->border);
        km_draw_rect(dl, (KmRect){tr.x + tr.w - 1.0f, tr.y, 1.0f, tr.h}, th->border);
        km_draw_push_clip(dl, (KmRect){tr.x + 2.0f, tr.y, tr.w - 4.0f, tr.h});
        sb_draw_text(ed, dl, LABELS[i], tr.x + 4.0f, tr.y + (tr.h - fh) * 0.5f, act ? th->accent : th->fg);
        km_draw_pop_clip(dl);
    }
}

void bred_dbg_sidebar_render(BredEditor* ed, KmDrawList* dl, const BredTheme* th) {
    if (!ed || !ed->dbg || !dl || !th)
        return;
    BredDbgState* dbg = ed->dbg;
    KmRect        sb  = dbg->sidebar_rect;
    if (sb.w <= 0.0f || sb.h <= 0.0f)
        return;

    float fh = sb_font_h(ed);
    km_draw_push_clip(dl, sb);
    km_draw_rect(dl, sb, th->bg);
    bred_dbg_sidebar_render_tabs(ed, dl, th, sb, fh);

    KmRect    body = sb_body_rect(sb);
    SbRowList rows = {0};
    sb_build_rows(dbg, &rows);
    sb_clamp_scroll(dbg, rows.count, body.h);
    if (dbg->sidebar_selected_row >= (int)rows.count)
        dbg->sidebar_selected_row = (int)rows.count - 1;

    km_draw_push_clip(dl, body);
    for (size_t i = 0; i < rows.count; ++i) {
        float ry = body.y + (float)i * SB_ROW_H - dbg->sidebar_scroll_y;
        if (ry + SB_ROW_H < body.y || ry > body.y + body.h)
            continue;
        const SbRow* r     = &rows.items[i];
        KmRect       rr    = {body.x, ry, body.w, SB_ROW_H};
        bool         sel   = (dbg->sidebar_focused && (int)i == dbg->sidebar_selected_row);
        float        texty = ry + (SB_ROW_H - fh) * 0.5f;

        if (sel)
            km_draw_rect(dl, rr, th->region_bg);

        switch (r->kind) {
        case SB_ROW_SEC_LOCALS:
        case SB_ROW_SEC_WATCH:
        case SB_ROW_SEC_STACK:
        case SB_ROW_SEC_BPS: {
            bool        open = (r->kind == SB_ROW_SEC_LOCALS)
                                   ? dbg->sec_open_locals
                                   : ((r->kind == SB_ROW_SEC_WATCH)
                                          ? dbg->sec_open_watch
                                          : ((r->kind == SB_ROW_SEC_STACK) ? dbg->sec_open_stack : dbg->sec_open_bps));
            const char* name =
                (r->kind == SB_ROW_SEC_LOCALS)
                    ? "LOCALS"
                    : ((r->kind == SB_ROW_SEC_WATCH) ? "WATCH"
                                                     : ((r->kind == SB_ROW_SEC_STACK) ? "CALL STACK" : "BREAKPOINTS"));
            km_draw_rect(dl, rr, th->modeline_inactive_bg);
            km_draw_rect(dl, (KmRect){rr.x, rr.y + rr.h - 1.0f, rr.w, 1.0f}, th->border);
            char hdr[64];
            snprintf(hdr, sizeof(hdr), "%c %s", open ? 'v' : '>', name);
            sb_draw_text(ed, dl, hdr, rr.x + SB_PAD_X, texty, th->accent);
            if (r->kind == SB_ROW_SEC_WATCH) {
                KmRect br_scm = {0}, br_expr = {0};
                if (sb_row_btn_rect(rr, 40.0f, 4.0f, &br_scm))
                    sb_draw_mini_btn(ed, dl, br_scm, "+Scm", th, th->dbg_pc_fg, fh);
                if (sb_row_btn_rect(rr, 46.0f, 48.0f, &br_expr))
                    sb_draw_mini_btn(ed, dl, br_expr, "+Expr", th, th->fg, fh);
            } else if (r->kind == SB_ROW_SEC_BPS) {
                KmRect br_add = {0};
                if (sb_row_btn_rect(rr, 22.0f, 4.0f, &br_add))
                    sb_draw_mini_btn(ed, dl, br_add, "+", th, th->fg, fh);
            }
            break;
        }
        case SB_ROW_PAIR_BANNER: {
            km_draw_rect(dl, rr, th->modeline_inactive_bg);
            km_draw_rect(dl, (KmRect){rr.x, rr.y + rr.h - 1.0f, rr.w, 1.0f}, th->accent);
            char banner[256];
            if (dbg->pair_has_ptr)
                snprintf(banner, sizeof(banner), "Pair: ptr=%.80s -> pick int", dbg->pair_ptr_name);
            else
                snprintf(banner, sizeof(banner), "Pair: len=%.80s -> pick ptr", dbg->pair_len_name);
            km_draw_push_clip(dl, (KmRect){rr.x, rr.y, rr.w > 36.0f ? (rr.w - 36.0f) : rr.w, rr.h});
            sb_draw_text(ed, dl, banner, rr.x + SB_PAD_X, texty, th->accent);
            km_draw_pop_clip(dl);
            KmRect br_esc = {0};
            if (sb_row_btn_rect(rr, 28.0f, 4.0f, &br_esc))
                sb_draw_mini_btn(ed, dl, br_esc, "Esc", th, th->fg, fh);
            break;
        }
        case SB_ROW_VAR_PAGER: {
            const BredDbgVar* v      = r->var;
            float             indent = SB_PAD_X + (float)r->depth * 12.0f;
            size_t            start  = v ? v->page_offset : 0u;
            size_t            cnt    = v ? v->child_count : 0u;
            size_t            end    = (cnt > 0u) ? (start + cnt - 1u) : start;
            char              plbl[128];
            if (cnt == 0u)
                snprintf(plbl, sizeof(plbl), "[empty]");
            else if (v && v->total_children > 0u)
                snprintf(plbl, sizeof(plbl), "[%zu..%zu / %zu]", start, end, v->total_children);
            else if (v && v->has_more_pages)
                snprintf(plbl, sizeof(plbl), "[%zu..%zu+]", start, end);
            else
                snprintf(plbl, sizeof(plbl), "[%zu..%zu]", start, end);
            km_draw_push_clip(dl, (KmRect){rr.x, rr.y, rr.w > 54.0f ? (rr.w - 54.0f) : rr.w, rr.h});
            sb_draw_text(ed, dl, plbl, rr.x + indent, texty, th->accent);
            km_draw_pop_clip(dl);
            KmRect br_prev = {0}, br_next = {0};
            bool   can_prev = (v && v->page_offset > 0u);
            bool   can_next = (v && v->has_more_pages);
            if (sb_row_btn_rect(rr, 20.0f, 4.0f, &br_next))
                sb_draw_mini_btn(ed, dl, br_next, ">", th, can_next ? th->accent : th->gutter_fg, fh);
            if (sb_row_btn_rect(rr, 20.0f, 27.0f, &br_prev))
                sb_draw_mini_btn(ed, dl, br_prev, "<", th, can_prev ? th->accent : th->gutter_fg, fh);
            break;
        }
        case SB_ROW_VAR: {
            const BredDbgVar* v      = r->var;
            float             indent = SB_PAD_X + (float)r->depth * 12.0f;
            bool              is_ptr = (v->val_kind == BRED_DBG_VAL_POINTER);
            bool              is_int = (v->val_kind == BRED_DBG_VAL_INT || v->val_kind == BRED_DBG_VAL_UINT);
            char              pbuf[BRED_DBG_VALUE_CAP];
            const char*       val_s = v->display_val[0] ? v->display_val : v->raw_val;
            if (v->fmt == BRED_DBG_FMT_AUTO && bred_dbg_format_with_printer(ed, v, pbuf, sizeof(pbuf)))
                val_s = pbuf;
            char line[560];
            char mark = v->has_children ? (v->expanded ? 'v' : '>') : ' ';
            if (v->type_name[0])
                snprintf(line, sizeof(line), "%c %.120s: %.240s (%.120s)", mark, v->name, val_s, v->type_name);
            else
                snprintf(line, sizeof(line), "%c %.120s: %.240s", mark, v->name, val_s);
            bool  want_pair_ptr = (dbg->pair_select_active && !dbg->pair_has_ptr && is_ptr);
            bool  want_pair_len = (dbg->pair_select_active && !dbg->pair_has_len && is_int);
            float reserve       = (want_pair_ptr || want_pair_len) ? 42.0f : (is_ptr ? 78.0f : 54.0f);
            km_draw_push_clip(dl, (KmRect){rr.x, rr.y, rr.w > reserve ? (rr.w - reserve) : rr.w, rr.h});
            sb_draw_text(ed, dl, line, rr.x + indent, texty, v->changed ? th->dbg_changed_fg : th->fg);
            km_draw_pop_clip(dl);
            if (want_pair_ptr || want_pair_len) {
                KmRect br_p = {0};
                if (sb_row_btn_rect(rr, 34.0f, 4.0f, &br_p))
                    sb_draw_mini_btn(ed, dl, br_p, want_pair_ptr ? "ptr" : "len", th, th->accent, fh);
            } else {
                KmRect br_w = {0}, br_f = {0}, br_a = {0};
                if (sb_row_btn_rect(rr, 24.0f, 4.0f, &br_w))
                    sb_draw_mini_btn(ed, dl, br_w, "+W", th, th->fg, fh);
                if (sb_row_btn_rect(rr, 20.0f, 31.0f, &br_f))
                    sb_draw_mini_btn(ed, dl, br_f, sb_fmt_tag(v->fmt), th, th->gutter_fg, fh);
                if (is_ptr && sb_row_btn_rect(rr, 20.0f, 54.0f, &br_a))
                    sb_draw_mini_btn(ed, dl, br_a, "[]", th, v->is_dyn_array ? th->accent : th->gutter_fg, fh);
            }
            break;
        }
        case SB_ROW_WATCH: {
            const BredDbgWatch* w      = &dbg->watches[r->index];
            const BredDbgVar*   v      = &w->var;
            bool                is_scm = (w->kind == BRED_DBG_WATCH_SCHEME);
            bool                is_ptr = (!w->has_error && v->val_kind == BRED_DBG_VAL_POINTER);
            bool is_int = (!w->has_error && (v->val_kind == BRED_DBG_VAL_INT || v->val_kind == BRED_DBG_VAL_UINT));
            char mark   = (!w->has_error && v->has_children) ? (v->expanded ? 'v' : '>') : ' ';
            char pbuf[BRED_DBG_VALUE_CAP];
            const char* val_s = w->value;
            if (!w->has_error) {
                val_s = v->display_val[0] ? v->display_val : w->value;
                if (v->fmt == BRED_DBG_FMT_AUTO && bred_dbg_format_with_printer(ed, v, pbuf, sizeof(pbuf)))
                    val_s = pbuf;
            }
            char line[640];
            if (w->has_error)
                snprintf(line,
                         sizeof(line),
                         "%c %s%.220s: %.220s",
                         mark,
                         is_scm ? "[SCM] " : "",
                         w->expr,
                         w->error_msg[0] ? w->error_msg : w->value);
            else if (w->type_name[0])
                snprintf(line,
                         sizeof(line),
                         "%c %s%.200s: %.220s (%.100s)",
                         mark,
                         is_scm ? "[SCM] " : "",
                         w->expr,
                         val_s,
                         w->type_name);
            else
                snprintf(line, sizeof(line), "%c %s%.220s: %.220s", mark, is_scm ? "[SCM] " : "", w->expr, val_s);
            KmColor col           = w->has_error ? th->diag_error_fg : (w->changed ? th->dbg_changed_fg : th->fg);
            bool    want_pair_ptr = (dbg->pair_select_active && !dbg->pair_has_ptr && is_ptr);
            bool    want_pair_len = (dbg->pair_select_active && !dbg->pair_has_len && is_int);
            float   reserve       = (want_pair_ptr || want_pair_len) ? 42.0f : (is_ptr ? 72.0f : 50.0f);
            km_draw_push_clip(dl, (KmRect){rr.x, rr.y, rr.w > reserve ? (rr.w - reserve) : rr.w, rr.h});
            sb_draw_text(ed, dl, line, rr.x + SB_PAD_X, texty, col);
            km_draw_pop_clip(dl);
            if (want_pair_ptr || want_pair_len) {
                KmRect br_p = {0};
                if (sb_row_btn_rect(rr, 34.0f, 4.0f, &br_p))
                    sb_draw_mini_btn(ed, dl, br_p, want_pair_ptr ? "ptr" : "len", th, th->accent, fh);
            } else {
                KmRect br_x = {0}, br_f = {0}, br_a = {0};
                if (sb_row_btn_rect(rr, 18.0f, 4.0f, &br_x))
                    sb_draw_mini_btn(ed, dl, br_x, "x", th, th->diag_error_fg, fh);
                if (!w->has_error && sb_row_btn_rect(rr, 20.0f, 25.0f, &br_f))
                    sb_draw_mini_btn(ed, dl, br_f, sb_fmt_tag(w->fmt), th, th->gutter_fg, fh);
                if (is_ptr && sb_row_btn_rect(rr, 20.0f, 48.0f, &br_a))
                    sb_draw_mini_btn(ed, dl, br_a, "[]", th, v->is_dyn_array ? th->accent : th->gutter_fg, fh);
            }
            break;
        }
        case SB_ROW_THREAD: {
            const BredDbgThread* active_t = &dbg->threads[0];
            for (size_t t = 0; t < dbg->thread_count; ++t) {
                if (dbg->threads[t].id == dbg->active_thread_id) {
                    active_t = &dbg->threads[t];
                    break;
                }
            }
            char line[192];
            snprintf(line,
                     sizeof(line),
                     "Thread %" PRId64 ": %s (%zu)",
                     active_t->id,
                     active_t->name[0] ? active_t->name : "main",
                     dbg->thread_count);
            sb_draw_text(ed, dl, line, rr.x + SB_PAD_X, texty, th->gutter_fg);
            break;
        }
        case SB_ROW_FRAME: {
            const BredDbgFrame* f   = &dbg->frames[r->index];
            bool                act = (r->index == dbg->active_frame_idx);
            if (act)
                km_draw_rect(dl, rr, th->dbg_frame_bg);
            const char* file = sb_basename(f->mapped_file[0] ? f->mapped_file : f->raw_file);
            char        loc[208];
            if (f->col > 0u)
                snprintf(loc, sizeof(loc), "%.160s:%zu:%zu", file[0] ? file : "?", f->line, f->col);
            else
                snprintf(loc, sizeof(loc), "%.160s:%zu", file[0] ? file : "?", f->line);
            char tail_tag[32] = {0};
            if (f->is_tail) {
                if (f->tail_count > 1u)
                    snprintf(tail_tag, sizeof(tail_tag), " [tail x%u]", f->tail_count);
                else
                    snprintf(tail_tag, sizeof(tail_tag), " [tail]");
            }
            char line[384];
            snprintf(line, sizeof(line), "#%zu %.80s() %s%s", f->index, f->func[0] ? f->func : "?", loc, tail_tag);
            sb_draw_text(ed, dl, line, rr.x + SB_PAD_X, texty, act ? th->dbg_pc_fg : th->fg);
            break;
        }
        case SB_ROW_BP: {
            const BredDbgBreakpoint* bp = &dbg->bps[r->index];
            char                     line[512];
            const char*              fn = sb_basename(bp->file);
            if (bp->condition[0])
                snprintf(line,
                         sizeof(line),
                         "[%c] %.180s:%zu [%s:%.220s]",
                         bp->enabled ? 'x' : ' ',
                         fn,
                         bp->line,
                         bp->is_scheme_cond ? "scm" : "cond",
                         bp->condition);
            else
                snprintf(line, sizeof(line), "[%c] %.180s:%zu", bp->enabled ? 'x' : ' ', fn, bp->line);
            KmColor col =
                !bp->enabled ? th->dbg_bp_disabled_fg : (bp->condition[0] ? th->dbg_bp_cond_fg : th->dbg_bp_fg);
            km_draw_push_clip(dl, (KmRect){rr.x, rr.y, rr.w > 26.0f ? (rr.w - 26.0f) : rr.w, rr.h});
            sb_draw_text(ed, dl, line, rr.x + SB_PAD_X, texty, col);
            km_draw_pop_clip(dl);
            KmRect br_x = {0};
            if (sb_row_btn_rect(rr, 18.0f, 4.0f, &br_x))
                sb_draw_mini_btn(ed, dl, br_x, "x", th, th->diag_error_fg, fh);
            break;
        }
        case SB_ROW_REG: {
            const BredDbgRegister* reg = &dbg->regs[r->index];
            char                   line[128];
            snprintf(line, sizeof(line), "%-8s %s", reg->name, reg->value);
            sb_draw_text(ed, dl, line, rr.x + SB_PAD_X, texty, reg->changed ? th->dbg_changed_fg : th->fg);
            break;
        }
        case SB_ROW_MEM_HDR: {
            km_draw_rect(dl, rr, th->modeline_inactive_bg);
            char line[192];
            snprintf(line,
                     sizeof(line),
                     "Addr: %s (0x%" PRIx64 ") [click]",
                     dbg->mem.addr_expr[0] ? dbg->mem.addr_expr : "<unset>",
                     dbg->mem.base_addr);
            sb_draw_text(ed, dl, line, rr.x + SB_PAD_X, texty, th->accent);
            break;
        }
        case SB_ROW_MEM_LINE: {
            size_t off = r->index * 8u;
            char   line[192];
            int    pos = snprintf(line, sizeof(line), "%08" PRIx64 ": ", dbg->mem.base_addr + (uint64_t)off);
            for (size_t b = 0; b < 8u && pos > 0 && (size_t)pos + 4u < sizeof(line); ++b) {
                if (off + b < dbg->mem.len)
                    pos += snprintf(line + pos, sizeof(line) - (size_t)pos, "%02x ", dbg->mem.bytes[off + b]);
                else
                    pos += snprintf(line + pos, sizeof(line) - (size_t)pos, "   ");
            }
            for (size_t b = 0; b < 8u && off + b < dbg->mem.len && pos > 0 && (size_t)pos + 2u < sizeof(line); ++b) {
                unsigned char c = dbg->mem.bytes[off + b];
                line[pos++]     = (c >= 32 && c < 127) ? (char)c : '.';
                line[pos]       = '\0';
            }
            sb_draw_text(ed, dl, line, rr.x + SB_PAD_X, texty, th->fg);
            break;
        }
        case SB_ROW_DISASM: {
            const BredDbgDisasmLine* dl_item = &dbg->disasm[r->index];
            if (dl_item->is_pc)
                km_draw_rect(dl, rr, th->dbg_pc_bg);
            char line[320];
            snprintf(
                line, sizeof(line), "%c %08" PRIx64 " %s", dl_item->is_pc ? '>' : ' ', dl_item->addr, dl_item->text);
            sb_draw_text(ed, dl, line, rr.x + SB_PAD_X, texty, dl_item->is_pc ? th->dbg_pc_fg : th->fg);
            break;
        }
        case SB_ROW_EMPTY:
            sb_draw_text(ed, dl, r->label, rr.x + SB_PAD_X + 8.0f, texty, th->gutter_fg);
            break;
        }
    }
    km_draw_pop_clip(dl);
    sb_rows_free(&rows);

    /* Outer border and resize divider */
    float div_x = dbg->sidebar_dock_left ? (sb.x + sb.w - 1.0f) : sb.x;
    km_draw_rect(dl,
                 (KmRect){div_x, sb.y, dbg->sidebar_dragging_divider ? 2.0f : 1.0f, sb.h},
                 (dbg->sidebar_dragging_divider || dbg->sidebar_focused) ? th->accent : th->border);
    km_draw_pop_clip(dl);
}

static void sb_activate_row(BredEditor* ed, const SbRow* r) {
    BredDbgState* dbg = ed->dbg;
    switch (r->kind) {
    case SB_ROW_SEC_LOCALS:
        dbg->sec_open_locals = !dbg->sec_open_locals;
        break;
    case SB_ROW_SEC_WATCH:
        dbg->sec_open_watch = !dbg->sec_open_watch;
        break;
    case SB_ROW_SEC_STACK:
        dbg->sec_open_stack = !dbg->sec_open_stack;
        break;
    case SB_ROW_SEC_BPS:
        dbg->sec_open_bps = !dbg->sec_open_bps;
        break;
    case SB_ROW_PAIR_BANNER:
        bred_dbg_pair_select_cancel(ed);
        snprintf(ed->echo, sizeof(ed->echo), "Array pairing canceled");
        break;
    case SB_ROW_VAR:
        if (r->var)
            (void)bred_dbg_toggle_var_expand(ed, r->var);
        break;
    case SB_ROW_WATCH:
        if (r->index < dbg->watch_count && !dbg->watches[r->index].has_error)
            (void)bred_dbg_toggle_var_expand(ed, &dbg->watches[r->index].var);
        break;
    case SB_ROW_VAR_PAGER:
        if (r->var) {
            snprintf(dbg->goto_index_var_path, sizeof(dbg->goto_index_var_path), "%.255s", r->var->ui_path);
            bred_minibuffer_open(ed, BRED_MINI_DBG_GOTO_INDEX, "");
        }
        break;
    case SB_ROW_THREAD:
        if (dbg->thread_count > 1u) {
            size_t cur = 0u;
            for (size_t i = 0; i < dbg->thread_count; ++i) {
                if (dbg->threads[i].id == dbg->active_thread_id) {
                    cur = i;
                    break;
                }
            }
            size_t next = (cur + 1u) % dbg->thread_count;
            (void)bred_dbg_select_thread(ed, dbg->threads[next].id);
        }
        break;
    case SB_ROW_FRAME:
        (void)bred_dbg_select_frame(ed, r->index);
        break;
    case SB_ROW_BP:
        if (r->index < dbg->bp_count) {
            const BredDbgBreakpoint* bp = &dbg->bps[r->index];
            (void)bred_dbg_jump_to_location(ed, bp->file, bp->line);
        }
        break;
    case SB_ROW_MEM_HDR:
        bred_minibuffer_open(ed, BRED_MINI_DBG_MEM_ADDR, dbg->mem.addr_expr);
        break;
    default:
        break;
    }
}

static void sb_switch_tab(BredEditor* ed, int idx) {
    BredDbgState* dbg = ed->dbg;
    if (idx == 4) {
        (void)bred_dbg_open_console(ed);
        return;
    }
    if (idx < 0 || idx >= BRED_DBG_TAB_COUNT)
        return;
    dbg->sidebar_tab          = (BredDbgSidebarTab)idx;
    dbg->sidebar_scroll_y     = 0.0f;
    dbg->sidebar_selected_row = 0;
    if (dbg->state == BRED_DBG_STOPPED) {
        if (dbg->sidebar_tab == BRED_DBG_TAB_REGS && dbg->reg_count == 0)
            (void)bred_dbg_refresh_registers(ed);
        else if (dbg->sidebar_tab == BRED_DBG_TAB_DISASM && dbg->disasm_count == 0) {
            uint64_t addr = (dbg->active_frame_idx < dbg->frame_count) ? dbg->frames[dbg->active_frame_idx].addr : 0u;
            (void)bred_dbg_refresh_disasm(ed, addr, 16u);
        }
    }
}

bool bred_dbg_sidebar_handle_mouse(BredEditor* ed, const KmInputState* input) {
    if (!ed || !ed->dbg || !input)
        return false;
    BredDbgState* dbg = ed->dbg;
    if (!dbg->sidebar_visible || dbg->sidebar_rect.w <= 0.0f || dbg->sidebar_rect.h <= 0.0f)
        return false;

    float mx = input->mouse_x;
    float my = input->mouse_y;

    if (dbg->sidebar_dragging_divider) {
        if (input->mouse_down[KM_MOUSE_LEFT]) {
            float x0 = ed->has_viewport_bounds ? ed->viewport_bounds.x : 0.0f;
            float w =
                ed->has_viewport_bounds ? ed->viewport_bounds.w : (ed->engine ? (float)ed->engine->width : 900.0f);
            if (w > 1.0f) {
                float ratio = dbg->sidebar_dock_left ? ((mx - x0) / w) : (((x0 + w) - mx) / w);
                if (ratio < 0.15f)
                    ratio = 0.15f;
                if (ratio > 0.60f)
                    ratio = 0.60f;
                dbg->sidebar_ratio = ratio;
                bred_editor_ensure_layout(ed);
            }
            return true;
        }
        dbg->sidebar_dragging_divider = false;
    }

    if (input->mouse_pressed[KM_MOUSE_LEFT] && km_rect_contains(dbg->sidebar_divider_rect, mx, my)) {
        dbg->sidebar_dragging_divider = true;
        return true;
    }

    KmRect sb = dbg->sidebar_rect;
    if (!km_rect_contains(sb, mx, my))
        return false;

    if (input->scroll_y != 0.0f) {
        KmRect    body = sb_body_rect(sb);
        SbRowList rows = {0};
        sb_build_rows(dbg, &rows);
        dbg->sidebar_scroll_y -= input->scroll_y * SB_ROW_H * 2.0f;
        sb_clamp_scroll(dbg, rows.count, body.h);
        sb_rows_free(&rows);
        return true;
    }

    if (!input->mouse_pressed[KM_MOUSE_LEFT])
        return false;

    dbg->sidebar_focused = true;

    if (my < sb.y + SB_TAB_H) {
        float tw  = sb_tab_width(sb);
        int   idx = (int)((mx - sb.x) / (tw > 1.0f ? tw : 1.0f));
        sb_switch_tab(ed, idx);
        return true;
    }

    KmRect    body = sb_body_rect(sb);
    SbRowList rows = {0};
    sb_build_rows(dbg, &rows);
    int ridx = (int)((my - body.y + dbg->sidebar_scroll_y) / SB_ROW_H);
    if (ridx >= 0 && (size_t)ridx < rows.count) {
        dbg->sidebar_selected_row = ridx;
        const SbRow* r            = &rows.items[ridx];
        float        ry           = body.y + (float)ridx * SB_ROW_H - dbg->sidebar_scroll_y;
        KmRect       rr           = {body.x, ry, body.w, SB_ROW_H};

        if (r->kind == SB_ROW_SEC_WATCH) {
            KmRect br_scm = {0}, br_expr = {0};
            if (sb_row_btn_rect(rr, 40.0f, 4.0f, &br_scm) && km_rect_contains(br_scm, mx, my)) {
                bred_minibuffer_open(ed, BRED_MINI_DBG_SCHEME_WATCH, "");
                sb_rows_free(&rows);
                return true;
            }
            if (sb_row_btn_rect(rr, 46.0f, 48.0f, &br_expr) && km_rect_contains(br_expr, mx, my)) {
                bred_minibuffer_open(ed, BRED_MINI_DBG_WATCH, "");
                sb_rows_free(&rows);
                return true;
            }
        } else if (r->kind == SB_ROW_SEC_BPS) {
            KmRect br_add = {0};
            if (sb_row_btn_rect(rr, 22.0f, 4.0f, &br_add) && km_rect_contains(br_add, mx, my)) {
                (void)bred_editor_exec_command(ed, "dbg-toggle-breakpoint");
                sb_rows_free(&rows);
                return true;
            }
        } else if (r->kind == SB_ROW_PAIR_BANNER) {
            KmRect br_esc = {0};
            if (sb_row_btn_rect(rr, 28.0f, 4.0f, &br_esc) && km_rect_contains(br_esc, mx, my)) {
                bred_dbg_pair_select_cancel(ed);
                snprintf(ed->echo, sizeof(ed->echo), "Array pairing canceled");
                sb_rows_free(&rows);
                return true;
            }
        } else if (r->kind == SB_ROW_VAR_PAGER && r->var) {
            KmRect br_prev = {0}, br_next = {0};
            if (sb_row_btn_rect(rr, 20.0f, 4.0f, &br_next) && km_rect_contains(br_next, mx, my)) {
                (void)bred_dbg_var_next_page(ed, r->var);
                sb_rows_free(&rows);
                return true;
            }
            if (sb_row_btn_rect(rr, 20.0f, 27.0f, &br_prev) && km_rect_contains(br_prev, mx, my)) {
                (void)bred_dbg_var_prev_page(ed, r->var);
                sb_rows_free(&rows);
                return true;
            }
        } else if (r->kind == SB_ROW_VAR && r->var) {
            bool is_ptr = (r->var->val_kind == BRED_DBG_VAL_POINTER);
            bool is_int = (r->var->val_kind == BRED_DBG_VAL_INT || r->var->val_kind == BRED_DBG_VAL_UINT);
            if (dbg->pair_select_active && ((!dbg->pair_has_ptr && is_ptr) || (!dbg->pair_has_len && is_int))) {
                (void)bred_dbg_pair_select_var(ed, r->var, r->parent);
                sb_rows_free(&rows);
                return true;
            }
            KmRect br_w = {0}, br_f = {0}, br_a = {0};
            if (sb_row_btn_rect(rr, 24.0f, 4.0f, &br_w) && km_rect_contains(br_w, mx, my)) {
                const char* expr = r->var->eval_expr[0] ? r->var->eval_expr : r->var->name;
                (void)bred_dbg_add_watch(ed, BRED_DBG_WATCH_NATIVE, expr);
                sb_rows_free(&rows);
                return true;
            }
            if (sb_row_btn_rect(rr, 20.0f, 31.0f, &br_f) && km_rect_contains(br_f, mx, my)) {
                (void)bred_dbg_var_cycle_format(ed, r->var);
                sb_rows_free(&rows);
                return true;
            }
            if (is_ptr && sb_row_btn_rect(rr, 20.0f, 54.0f, &br_a) && km_rect_contains(br_a, mx, my)) {
                if (r->var->is_dyn_array)
                    (void)bred_dbg_unpair_array(ed, r->var->dyn_assoc_id);
                else
                    (void)bred_dbg_pair_select_var(ed, r->var, r->parent);
                sb_rows_free(&rows);
                return true;
            }
        } else if (r->kind == SB_ROW_WATCH && r->index < dbg->watch_count) {
            BredDbgWatch* w      = &dbg->watches[r->index];
            bool          is_ptr = (!w->has_error && w->var.val_kind == BRED_DBG_VAL_POINTER);
            bool          is_int =
                (!w->has_error && (w->var.val_kind == BRED_DBG_VAL_INT || w->var.val_kind == BRED_DBG_VAL_UINT));
            if (dbg->pair_select_active && ((!dbg->pair_has_ptr && is_ptr) || (!dbg->pair_has_len && is_int))) {
                (void)bred_dbg_pair_select_var(ed, &w->var, nullptr);
                sb_rows_free(&rows);
                return true;
            }
            KmRect br_x = {0}, br_f = {0}, br_a = {0};
            if (sb_row_btn_rect(rr, 18.0f, 4.0f, &br_x) && km_rect_contains(br_x, mx, my)) {
                (void)bred_dbg_remove_watch(ed, r->id);
                sb_rows_free(&rows);
                return true;
            }
            if (!w->has_error && sb_row_btn_rect(rr, 20.0f, 25.0f, &br_f) && km_rect_contains(br_f, mx, my)) {
                (void)bred_dbg_cycle_watch_format(ed, r->id);
                sb_rows_free(&rows);
                return true;
            }
            if (is_ptr && sb_row_btn_rect(rr, 20.0f, 48.0f, &br_a) && km_rect_contains(br_a, mx, my)) {
                if (w->var.is_dyn_array)
                    (void)bred_dbg_unpair_array(ed, w->var.dyn_assoc_id);
                else
                    (void)bred_dbg_pair_select_var(ed, &w->var, nullptr);
                sb_rows_free(&rows);
                return true;
            }
        } else if (r->kind == SB_ROW_BP && r->index < dbg->bp_count) {
            KmRect br_x = {0};
            if (sb_row_btn_rect(rr, 18.0f, 4.0f, &br_x) && km_rect_contains(br_x, mx, my)) {
                (void)bred_dbg_remove_breakpoint(ed, r->id);
                sb_rows_free(&rows);
                return true;
            }
            if (mx < rr.x + SB_PAD_X + 28.0f) {
                (void)bred_dbg_set_breakpoint_enabled(ed, r->id, !dbg->bps[r->index].enabled);
                sb_rows_free(&rows);
                return true;
            }
        }

        sb_activate_row(ed, r);
    }
    sb_rows_free(&rows);
    return true;
}

bool bred_dbg_sidebar_handle_key(BredEditor* ed, const KmInputState* input) {
    if (!ed || !ed->dbg || !input)
        return false;
    BredDbgState* dbg = ed->dbg;
    if (!dbg->sidebar_visible || !dbg->sidebar_focused)
        return false;

    /* Never swallow global F5-F11 stepping/session hotkeys */
    for (int fk = KM_KEY_F5; fk <= KM_KEY_F11; ++fk) {
        if (input->keys_pressed[fk])
            return false;
    }
    if ((input->mods & KM_MOD_CTRL) != 0u && input->keys_pressed[KM_KEY_TAB])
        return false;
    if ((input->mods & KM_MOD_GUI) != 0u && input->keys_pressed['w'])
        return false;

    bool ctrl = (input->mods & KM_MOD_CTRL) != 0u;
    if (input->keys_pressed[KM_KEY_ESCAPE] || (ctrl && input->keys_pressed['g'])) {
        if (dbg->pair_select_active) {
            bred_dbg_pair_select_cancel(ed);
            snprintf(ed->echo, sizeof(ed->echo), "Array pairing canceled");
            return true;
        }
        dbg->sidebar_focused = false;
        snprintf(ed->echo, sizeof(ed->echo), "Editor focused");
        return true;
    }

    char ch = (input->text_len == 1u && !ctrl && (input->mods & KM_MOD_ALT) == 0u) ? input->text_input[0] : '\0';
    if (ch >= '1' && ch <= '4') {
        sb_switch_tab(ed, ch - '1');
        return true;
    }
    if (ch == '+') {
        bred_minibuffer_open(ed, BRED_MINI_DBG_WATCH, "");
        return true;
    }
    if (ch == 'S') {
        bred_minibuffer_open(ed, BRED_MINI_DBG_SCHEME_WATCH, "");
        return true;
    }

    SbRowList rows = {0};
    sb_build_rows(dbg, &rows);
    bool   handled = false;
    KmRect body    = sb_body_rect(dbg->sidebar_rect);

    if (input->keys_pressed[KM_KEY_DOWN] || ch == 'n') {
        if (rows.count > 0) {
            dbg->sidebar_selected_row++;
            if (dbg->sidebar_selected_row >= (int)rows.count)
                dbg->sidebar_selected_row = (int)rows.count - 1;
            sb_ensure_row_visible(dbg, dbg->sidebar_selected_row, body.h);
        }
        handled = true;
    } else if (input->keys_pressed[KM_KEY_UP] || ch == 'p') {
        if (rows.count > 0) {
            dbg->sidebar_selected_row--;
            if (dbg->sidebar_selected_row < 0)
                dbg->sidebar_selected_row = 0;
            sb_ensure_row_visible(dbg, dbg->sidebar_selected_row, body.h);
        }
        handled = true;
    } else if (input->keys_pressed[KM_KEY_ENTER] || input->keys_pressed[KM_KEY_TAB] || ch == ' ') {
        if (dbg->sidebar_selected_row >= 0 && (size_t)dbg->sidebar_selected_row < rows.count) {
            const SbRow* r = &rows.items[dbg->sidebar_selected_row];
            if (dbg->pair_select_active &&
                (r->kind == SB_ROW_VAR ||
                 (r->kind == SB_ROW_WATCH && r->index < dbg->watch_count && !dbg->watches[r->index].has_error))) {
                (void)bred_dbg_pair_select_var(ed, r->var, r->parent);
            } else {
                sb_activate_row(ed, r);
            }
        }
        handled = true;
    } else if (ch == 'a') {
        if (dbg->sidebar_selected_row >= 0 && (size_t)dbg->sidebar_selected_row < rows.count) {
            const SbRow* r = &rows.items[dbg->sidebar_selected_row];
            if (r->kind == SB_ROW_VAR && r->var) {
                (void)bred_dbg_pair_select_var(ed, r->var, r->parent);
            } else if (r->kind == SB_ROW_WATCH && r->index < dbg->watch_count && !dbg->watches[r->index].has_error) {
                (void)bred_dbg_pair_select_var(ed, &dbg->watches[r->index].var, nullptr);
            }
        }
        handled = true;
    } else if (ch == 'u' || ch == 'A') {
        if (dbg->sidebar_selected_row >= 0 && (size_t)dbg->sidebar_selected_row < rows.count) {
            const SbRow* r = &rows.items[dbg->sidebar_selected_row];
            if (r->var && r->var->is_dyn_array) {
                (void)bred_dbg_unpair_array(ed, r->var->dyn_assoc_id);
            }
        }
        handled = true;
    } else if (input->keys_pressed[KM_KEY_LEFT] || ch == '[') {
        if (dbg->sidebar_selected_row >= 0 && (size_t)dbg->sidebar_selected_row < rows.count) {
            const SbRow* r = &rows.items[dbg->sidebar_selected_row];
            if ((r->kind == SB_ROW_VAR_PAGER || r->kind == SB_ROW_VAR || r->kind == SB_ROW_WATCH) && r->var) {
                (void)bred_dbg_var_prev_page(ed, r->var);
            }
        }
        handled = true;
    } else if (input->keys_pressed[KM_KEY_RIGHT] || ch == ']') {
        if (dbg->sidebar_selected_row >= 0 && (size_t)dbg->sidebar_selected_row < rows.count) {
            const SbRow* r = &rows.items[dbg->sidebar_selected_row];
            if ((r->kind == SB_ROW_VAR_PAGER || r->kind == SB_ROW_VAR || r->kind == SB_ROW_WATCH) && r->var) {
                (void)bred_dbg_var_next_page(ed, r->var);
            }
        }
        handled = true;
    } else if (ch == '/') {
        if (dbg->sidebar_selected_row >= 0 && (size_t)dbg->sidebar_selected_row < rows.count) {
            const SbRow* r = &rows.items[dbg->sidebar_selected_row];
            if (r->kind == SB_ROW_VAR && r->var) {
                (void)bred_dbg_var_cycle_format(ed, r->var);
            } else if (r->kind == SB_ROW_WATCH) {
                (void)bred_dbg_cycle_watch_format(ed, r->id);
            }
        }
        handled = true;
    } else if (ch == 'd' || input->keys_pressed[KM_KEY_DELETE] || input->keys_pressed[KM_KEY_BACKSPACE]) {
        if (dbg->sidebar_selected_row >= 0 && (size_t)dbg->sidebar_selected_row < rows.count) {
            const SbRow* r = &rows.items[dbg->sidebar_selected_row];
            if (r->kind == SB_ROW_WATCH)
                (void)bred_dbg_remove_watch(ed, r->id);
            else if (r->kind == SB_ROW_BP)
                (void)bred_dbg_remove_breakpoint(ed, r->id);
        }
        handled = true;
    }

    sb_rows_free(&rows);
    return handled;
}
