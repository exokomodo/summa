#include <bred/bred_bible.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const float BRED_BIBLE_TOP_BAR_H  = 28.0f;
static const float BRED_BIBLE_SB_W       = 6.0f;
static const float BRED_BIBLE_PILL_H     = 18.0f;
static const float BRED_BIBLE_PILL_PAD_X = 6.0f;
static const float BRED_BIBLE_PILL_GAP   = 4.0f;

static bool bible_rect_contains(KmRect r, float x, float y) {
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

static void bible_draw_text_n(
    const BredEditor* ed, KmDrawList* dl, const char* s, size_t n, float x, float y, float scale, KmColor col) {
    if (!s || n == 0u)
        return;
    char  stack[512];
    char* tmp = n < sizeof(stack) ? stack : malloc(n + 1u);
    if (!tmp)
        return;
    memcpy(tmp, s, n);
    tmp[n] = '\0';
    if (ed && ed->font_id != 0u)
        km_draw_text_font(dl, ed->font_id, tmp, x, y, col);
    else
        km_draw_text(dl, tmp, x, y, scale, col);
    if (tmp != stack)
        free(tmp);
}

static void
bible_draw_text(const BredEditor* ed, KmDrawList* dl, const char* s, float x, float y, float scale, KmColor col) {
    if (s && *s)
        bible_draw_text_n(ed, dl, s, strlen(s), x, y, scale, col);
}

static float bible_text_w(const BredEditor* ed, const char* s) {
    if (!s || !*s)
        return 0.0f;
    if (ed && ed->font_id != 0u && ed->engine)
        return km_font_measure_text(&ed->engine->fonts, ed->font_id, s).x;
    float scale = (ed && ed->font_scale > 0.5f) ? ed->font_scale : 2.0f;
    return km_measure_text(s, scale).x;
}

static KmColor bible_seg_color(const BredEditor* ed, const BredTheme* th, BredBibleSegKind kind) {
    bool dark = ed ? ed->dark_theme : true;
    switch (kind) {
    case BRED_BIBLE_SEG_VERSE_NUM:
        return th->gutter_fg;
    case BRED_BIBLE_SEG_WJ:
        return dark ? (KmColor){236, 118, 118, 255} : (KmColor){170, 34, 34, 255};
    case BRED_BIBLE_SEG_ND:
        return dark ? (KmColor){232, 198, 116, 255} : (KmColor){132, 86, 12, 255};
    case BRED_BIBLE_SEG_ADD:
    case BRED_BIBLE_SEG_ITALIC:
        return th->comment_fg;
    case BRED_BIBLE_SEG_QT:
        return dark ? (KmColor){166, 206, 232, 255} : (KmColor){30, 88, 130, 255};
    case BRED_BIBLE_SEG_SC:
    case BRED_BIBLE_SEG_BOLD:
        return th->keyword_fg;
    case BRED_BIBLE_SEG_SECTION:
        return th->accent;
    case BRED_BIBLE_SEG_REF:
    case BRED_BIBLE_SEG_DESC:
        return th->comment_fg;
    case BRED_BIBLE_SEG_FOOTNOTE_REF:
        return dark ? (KmColor){118, 186, 255, 255} : (KmColor){24, 92, 178, 255};
    case BRED_BIBLE_SEG_FOOTNOTE_BODY:
        return th->comment_fg;
    case BRED_BIBLE_SEG_NOTICE:
        return dark ? (KmColor){240, 176, 98, 255} : (KmColor){160, 92, 12, 255};
    case BRED_BIBLE_SEG_TEXT:
    default:
        return th->fg;
    }
}

/* ── Rendering ────────────────────────────────────────────────────────────── */

static void bible_draw_pill(const BredEditor*       ed,
                            KmDrawList*             dl,
                            const BredTheme*        th,
                            BredBibleView*          view,
                            BredBibleHeaderPillKind kind,
                            float*                  px,
                            float                   py,
                            float                   max_x,
                            const char*             label,
                            bool                    active_style) {
    float tw = bible_text_w(ed, label);
    float w  = tw + BRED_BIBLE_PILL_PAD_X * 2.0f;
    if (*px + w > max_x) {
        view->pill_visible[kind] = false;
        return;
    }
    KmRect r                 = {*px, py, w, BRED_BIBLE_PILL_H};
    view->pill_rects[kind]   = r;
    view->pill_visible[kind] = true;
    KmColor bg = active_style ? (KmColor){th->accent.r, th->accent.g, th->accent.b, 55} : th->modeline_inactive_bg;
    KmColor bd = active_style ? th->accent : th->border;
    KmColor fg = active_style ? th->accent : th->fg;
    km_draw_rect(dl, r, bg);
    km_draw_rect_lines(dl, r, 1.0f, bd);
    float scale = ed->font_scale > 0.5f ? ed->font_scale : 2.0f;
    bible_draw_text(ed, dl, label, r.x + BRED_BIBLE_PILL_PAD_X, r.y + 2.0f, scale, fg);
    *px += w + BRED_BIBLE_PILL_GAP;
}

void bred_bible_render_pane(BredEditor* ed, KmDrawList* dl, const BredTheme* th, size_t pane_idx, KmRect rect) {
    if (!ed || !ed->bible || !dl || !th || pane_idx >= ed->pane_count)
        return;
    BredPane*   pane = &ed->panes[pane_idx];
    BredBuffer* buf  = pane->buffer_idx < ed->buffer_count ? &ed->buffers[pane->buffer_idx] : nullptr;
    if (!buf)
        return;
    BredBibleView* view = bred_bible_find_view_for_buf(ed->bible, pane->buffer_idx);
    if (!view)
        return;

    bool              active = (pane_idx == ed->active_pane);
    BredGutterMetrics gm     = bred_editor_gutter_metrics(ed, buf);
    float             char_w = gm.char_w > 1.0f ? gm.char_w : 8.0f;
    float             line_h = gm.line_h > 4.0f ? gm.line_h : 18.0f;
    float             ml_h   = gm.modeline_h;
    float             scale  = gm.scale;

    km_draw_rect(dl, rect, th->bg);

    /* Top header pill bar */
    KmRect bar = {rect.x, rect.y, rect.w, BRED_BIBLE_TOP_BAR_H};
    km_draw_push_clip(dl, bar);
    km_draw_rect(dl, bar, th->gutter_bg);
    km_draw_rect(dl, (KmRect){bar.x, bar.y + bar.h - 1.0f, bar.w, 1.0f}, th->border);

    for (int i = 0; i < BRED_BIBLE_PILL_COUNT; ++i)
        view->pill_visible[i] = false;

    const BredBibleTranslation* tr   = bred_bible_find_translation(ed->bible, view->translation_id);
    const SummaUsfmBookMeta*    meta = summa_usfm_book_meta(view->book_code);
    float                       px   = bar.x + 8.0f;
    float                       py   = bar.y + (BRED_BIBLE_TOP_BAR_H - BRED_BIBLE_PILL_H) * 0.5f;
    float                       mx   = bar.x + bar.w - 8.0f;

    char tr_lbl[24], ch_lbl[24], link_lbl[24];
    snprintf(tr_lbl, sizeof(tr_lbl), "%.15s", tr ? tr->short_label : view->translation_id);
    snprintf(ch_lbl, sizeof(ch_lbl), "Ch %u", (unsigned)view->chapter);
    if (view->link_group == 0u)
        snprintf(link_lbl, sizeof(link_lbl), "Unlinked");
    else
        snprintf(link_lbl, sizeof(link_lbl), "Link: %c", (char)('A' + view->link_group - 1u));

    bible_draw_pill(ed, dl, th, view, BRED_BIBLE_PILL_TRANSLATION, &px, py, mx, tr_lbl, true);
    bible_draw_pill(ed, dl, th, view, BRED_BIBLE_PILL_BOOK, &px, py, mx, meta ? meta->name : view->book_code, false);
    bible_draw_pill(ed, dl, th, view, BRED_BIBLE_PILL_PREV_CH, &px, py, mx, "<", false);
    bible_draw_pill(ed, dl, th, view, BRED_BIBLE_PILL_CHAPTER, &px, py, mx, ch_lbl, false);
    bible_draw_pill(ed, dl, th, view, BRED_BIBLE_PILL_NEXT_CH, &px, py, mx, ">", false);
    bible_draw_pill(ed, dl, th, view, BRED_BIBLE_PILL_LINK, &px, py, mx, link_lbl, view->link_group != 0u);
    bible_draw_pill(ed, dl, th, view, BRED_BIBLE_PILL_ADD_SPLIT, &px, py, mx, "+Split", false);
    bible_draw_pill(ed, dl, th, view, BRED_BIBLE_PILL_TOGGLE_FN, &px, py, mx, "fn", view->show_footnotes);
    bible_draw_pill(ed, dl, th, view, BRED_BIBLE_PILL_TOGGLE_VNUM, &px, py, mx, "#", view->show_verse_numbers);
    bible_draw_pill(ed, dl, th, view, BRED_BIBLE_PILL_TOGGLE_WJ, &px, py, mx, "WJ", view->highlight_wj);

    char dl_status[96];
    if (bred_bible_net_status_text(ed, dl_status, sizeof(dl_status))) {
        float sw = bible_text_w(ed, dl_status);
        if (px + sw < mx)
            bible_draw_text(ed, dl, dl_status, mx - sw, py + 2.0f, scale, th->accent);
    }
    km_draw_pop_clip(dl);

    /* Body area */
    KmRect body = {rect.x, rect.y + BRED_BIBLE_TOP_BAR_H, rect.w, rect.h - BRED_BIBLE_TOP_BAR_H - ml_h};
    if (body.h < line_h)
        body.h = line_h;
    float  text_x    = body.x + 16.0f;
    float  text_w    = body.w - 32.0f - BRED_BIBLE_SB_W;
    size_t vis_cols  = text_w > char_w * 20.0f ? (size_t)(text_w / char_w) : 20u;
    size_t vis_lines = (size_t)(body.h / line_h);
    if (vis_lines < 1u)
        vis_lines = 1u;
    pane->visible_cols  = vis_cols;
    pane->visible_lines = vis_lines;
    pane->gutter_w      = 0.0f;

    if (view->layout_cols != vis_cols) {
        uint16_t keep_v = view->active_verse > 0u ? view->active_verse : 1u;
        bred_bible_rebuild_layout(ed, view, vis_cols);
        size_t nl = 0u;
        for (size_t i = 0u; i < view->dline_count; ++i) {
            if (!view->dlines[i].is_footnote && view->dlines[i].verse_start <= keep_v &&
                view->dlines[i].verse_end >= keep_v) {
                nl = i;
                break;
            }
        }
        pane->cursor_line = nl;
        bred_pane_clamp_cursor(buf, pane);
    }

    if (pane->scroll_line >= view->dline_count && view->dline_count > 0u)
        pane->scroll_line = view->dline_count - 1u;

    km_draw_push_clip(dl, body);
    float y = body.y + 4.0f;
    for (size_t i = 0u; i < vis_lines && pane->scroll_line + i < view->dline_count; ++i) {
        size_t                      li = pane->scroll_line + i;
        const BredBibleDisplayLine* d  = &view->dlines[li];
        if (!d->is_footnote && view->active_verse > 0u && d->verse_start > 0u &&
            d->verse_start <= view->active_verse && d->verse_end >= view->active_verse) {
            km_draw_rect(dl,
                         (KmRect){body.x + 1.0f, y - 1.0f, body.w - 2.0f - BRED_BIBLE_SB_W, line_h},
                         (KmColor){th->accent.r, th->accent.g, th->accent.b, 24});
            km_draw_rect(dl, (KmRect){body.x + 1.0f, y - 1.0f, 3.0f, line_h}, th->accent);
        }
        float lx = text_x + (float)d->indent_px;
        if (d->text && d->len > 0u) {
            for (size_t si = 0u; si < d->seg_count; ++si) {
                const BredBibleSeg* sg = &d->segs[si];
                if (sg->start_col >= d->len)
                    continue;
                size_t slen = sg->len;
                if (sg->start_col + slen > d->len)
                    slen = d->len - sg->start_col;
                KmColor col = bible_seg_color(ed, th, sg->kind);
                bible_draw_text_n(
                    ed, dl, d->text + sg->start_col, slen, lx + (float)sg->start_col * char_w, y, scale, col);
            }
        }
        y += line_h;
    }
    km_draw_pop_clip(dl);

    /* Scrollbar */
    if (view->dline_count > vis_lines) {
        KmRect track = {body.x + body.w - BRED_BIBLE_SB_W, body.y, BRED_BIBLE_SB_W, body.h};
        km_draw_rect(dl, track, th->scrollbar_bg);
        float frac_h  = (float)vis_lines / (float)view->dline_count;
        float thumb_h = body.h * frac_h;
        if (thumb_h < 20.0f)
            thumb_h = 20.0f;
        size_t max_scr = view->dline_count - vis_lines;
        float  frac    = max_scr > 0u ? (float)pane->scroll_line / (float)max_scr : 0.0f;
        if (frac > 1.0f)
            frac = 1.0f;
        float thumb_y = body.y + (body.h - thumb_h) * frac;
        km_draw_rect(dl, (KmRect){track.x + 1.0f, thumb_y, BRED_BIBLE_SB_W - 2.0f, thumb_h}, th->scrollbar_fg);
    }

    /* Modeline */
    KmRect ml = {rect.x, rect.y + rect.h - ml_h, rect.w, ml_h};
    km_draw_push_clip(dl, ml);
    km_draw_rect(dl, ml, active ? th->modeline_active_bg : th->modeline_inactive_bg);
    char status[256];
    snprintf(status,
             sizeof(status),
             "-uu-%%- %.48s  %.40s %u:%u  [%s]  (Bible:%.12s)",
             buf->name,
             meta ? meta->name : view->book_code,
             (unsigned)view->chapter,
             (unsigned)view->active_verse,
             link_lbl,
             tr ? tr->short_label : view->translation_id);
    bible_draw_text(ed, dl, status, ml.x + 8.0f, ml.y + 4.0f, 2.0f, th->modeline_fg);
    km_draw_pop_clip(dl);

    km_draw_rect_lines(dl, rect, 1.0f, active ? th->accent : th->border);
}

/* ── Minibuffer Integration ───────────────────────────────────────────────── */

bool bred_bible_is_minibuffer_mode(BredMinibufferMode mode) {
    return mode >= BRED_MINI_BIBLE_GOTO && mode <= BRED_MINI_BIBLE_LOAD_LOCAL;
}

void bred_bible_minibuffer_prompt(const BredEditor* ed, char* out, size_t cap, bool* out_show_cursor) {
    if (!out || cap == 0u)
        return;
    if (out_show_cursor)
        *out_show_cursor = true;
    switch (ed->mini_mode) {
    case BRED_MINI_BIBLE_GOTO:
        snprintf(out, cap, "Bible goto (e.g. Gen 1, Psalm 23:1-6): ");
        break;
    case BRED_MINI_BIBLE_TRANSLATION:
        snprintf(out, cap, "Switch Bible translation: ");
        break;
    case BRED_MINI_BIBLE_ADD_TRANSLATION:
        snprintf(out, cap, "Open side-by-side Bible translation: ");
        break;
    case BRED_MINI_BIBLE_LINK:
        snprintf(out, cap, "Bible link group (Unlinked or A-Z): ");
        break;
    case BRED_MINI_BIBLE_DOWNLOAD:
        snprintf(out, cap, "Download Bible translation: ");
        break;
    case BRED_MINI_BIBLE_CONFIRM_DOWNLOAD: {
        if (out_show_cursor)
            *out_show_cursor = false;
        const char*                  id  = (ed->bible && ed->bible->pending_dl_id[0]) ? ed->bible->pending_dl_id : "";
        const BredBibleCatalogEntry* cat = bred_bible_catalog_find(id);
        if (cat) {
            snprintf(out, cap, "Download %.48s (~%.1f MB) to data dir? (y/n) ", cat->name, cat->approx_mb);
        } else {
            snprintf(out, cap, "Download Bible translation? (y/n) ");
        }
        break;
    }
    case BRED_MINI_BIBLE_SEARCH:
        snprintf(out, cap, "Bible search: ");
        break;
    case BRED_MINI_BIBLE_LOAD_LOCAL:
        snprintf(out, cap, "Load local USFM/zip/VPL path: ");
        break;
    default:
        out[0] = '\0';
        break;
    }
}

void bred_bible_minibuffer_populate_candidates(BredEditor* ed) {
    if (!ed || !ed->bible)
        return;
    bred_minibuffer_clear_candidates(ed);
    if (ed->mini_mode == BRED_MINI_BIBLE_GOTO) {
        const BredBibleView*        v  = bred_bible_active_view(ed);
        const BredBibleTranslation* tr = v ? bred_bible_find_translation(ed->bible, v->translation_id) : nullptr;
        if (tr && tr->loaded) {
            for (size_t i = 0u; i < tr->bible.book_count; ++i) {
                const SummaUsfmBookMeta* m = summa_usfm_book_meta(tr->bible.books[i].code);
                bred_minibuffer_push_candidate(ed, m ? m->name : tr->bible.books[i].code);
            }
        } else {
            for (size_t i = 0u; i < summa_usfm_book_meta_count(); ++i) {
                bred_minibuffer_push_candidate(ed, summa_usfm_book_meta_by_index(i)->name);
            }
        }
    } else if (ed->mini_mode == BRED_MINI_BIBLE_TRANSLATION || ed->mini_mode == BRED_MINI_BIBLE_ADD_TRANSLATION) {
        for (size_t i = 0u; i < bred_bible_catalog_count(); ++i) {
            const BredBibleCatalogEntry* cat = bred_bible_catalog_get(i);
            char                         lbl[96];
            if (bred_bible_is_installed(ed, cat->id))
                snprintf(lbl, sizeof(lbl), "%s [installed]", cat->id);
            else
                snprintf(lbl, sizeof(lbl), "%s [download ~%.1f MB]", cat->id, cat->approx_mb);
            bred_minibuffer_push_candidate(ed, lbl);
        }
        for (size_t i = 0u; i < ed->bible->translation_count; ++i) {
            const BredBibleTranslation* tr = &ed->bible->translations[i];
            if (tr->is_local && tr->loaded)
                bred_minibuffer_push_candidate(ed, tr->id);
        }
    } else if (ed->mini_mode == BRED_MINI_BIBLE_LINK) {
        bred_minibuffer_push_candidate(ed, "Unlinked");
        for (int g = 0; g < 6; ++g) {
            char gl[4] = {(char)('A' + g), '\0'};
            bred_minibuffer_push_candidate(ed, gl);
        }
    } else if (ed->mini_mode == BRED_MINI_BIBLE_DOWNLOAD) {
        for (size_t i = 0u; i < bred_bible_catalog_count(); ++i) {
            const BredBibleCatalogEntry* cat = bred_bible_catalog_get(i);
            bred_minibuffer_push_candidate(ed, cat->id);
        }
    }
}

static bool bible_ui_streq_ci(const char* a, const char* b) {
    if (!a || !b)
        return false;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return false;
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

static void bible_extract_first_token(const char* in, char* out, size_t cap) {
    size_t i = 0u;
    while (in[i] && in[i] != ' ' && i + 1u < cap) {
        out[i] = in[i];
        i++;
    }
    out[i] = '\0';
}

void bred_bible_minibuffer_submit(BredEditor* ed, BredMinibufferMode mode, const char* arg) {
    if (!ed)
        return;
    const char* s = (arg && arg[0]) ? arg : "";
    switch (mode) {
    case BRED_MINI_BIBLE_GOTO:
        if (s[0])
            bred_bible_goto(ed, s);
        break;
    case BRED_MINI_BIBLE_TRANSLATION: {
        char id[32];
        bible_extract_first_token(s, id, sizeof(id));
        if (id[0])
            bred_bible_switch_translation(ed, id);
        break;
    }
    case BRED_MINI_BIBLE_ADD_TRANSLATION: {
        char id[32];
        bible_extract_first_token(s, id, sizeof(id));
        if (id[0])
            bred_bible_add_translation(ed, id);
        break;
    }
    case BRED_MINI_BIBLE_LINK: {
        if (!s[0] || bible_ui_streq_ci(s, "unlinked") || strcmp(s, "0") == 0 || bible_ui_streq_ci(s, "none")) {
            bred_bible_unlink(ed);
        } else {
            char c = (char)toupper((unsigned char)s[0]);
            if (c >= 'A' && c <= 'Z')
                bred_bible_set_link_group(ed, (uint8_t)(c - 'A' + 1));
        }
        break;
    }
    case BRED_MINI_BIBLE_DOWNLOAD: {
        char id[32];
        bible_extract_first_token(s, id, sizeof(id));
        if (id[0])
            bred_bible_prompt_download(ed, id, false);
        break;
    }
    case BRED_MINI_BIBLE_SEARCH:
        if (s[0])
            bred_bible_search(ed, s);
        break;
    case BRED_MINI_BIBLE_LOAD_LOCAL:
        if (s[0]) {
            const char* slash = strrchr(s, '/');
            const char* base  = slash ? slash + 1 : s;
            char        id[32];
            size_t      n = 0u;
            while (base[n] && base[n] != '.' && n + 1u < sizeof(id)) {
                id[n] = (char)tolower((unsigned char)base[n]);
                n++;
            }
            id[n] = '\0';
            if (!id[0])
                snprintf(id, sizeof(id), "local");
            bred_bible_load_local(ed, id, s, base);
        }
        break;
    default:
        break;
    }
}

void bred_bible_minibuffer_complete(BredEditor* ed) {
    if (!ed || !ed->bible)
        return;
    const char* pfx  = ed->mini_input;
    size_t      plen = strlen(pfx);
    bred_minibuffer_clear_candidates(ed);
    if (ed->mini_mode == BRED_MINI_BIBLE_GOTO) {
        const BredBibleView*        v  = bred_bible_active_view(ed);
        const BredBibleTranslation* tr = v ? bred_bible_find_translation(ed->bible, v->translation_id) : nullptr;
        size_t                      n  = (tr && tr->loaded) ? tr->bible.book_count : summa_usfm_book_meta_count();
        for (size_t i = 0u; i < n; ++i) {
            const SummaUsfmBookMeta* m =
                (tr && tr->loaded) ? summa_usfm_book_meta(tr->bible.books[i].code) : summa_usfm_book_meta_by_index(i);
            const char* name  = m ? m->name : ((tr && tr->loaded) ? tr->bible.books[i].code : "");
            bool        match = true;
            for (size_t j = 0u; j < plen; ++j) {
                if (!name[j] || tolower((unsigned char)name[j]) != tolower((unsigned char)pfx[j])) {
                    match = false;
                    break;
                }
            }
            if (match && name[0])
                bred_minibuffer_push_candidate(ed, name);
        }
    } else if (ed->mini_mode == BRED_MINI_BIBLE_TRANSLATION || ed->mini_mode == BRED_MINI_BIBLE_ADD_TRANSLATION ||
               ed->mini_mode == BRED_MINI_BIBLE_DOWNLOAD) {
        for (size_t i = 0u; i < bred_bible_catalog_count(); ++i) {
            const BredBibleCatalogEntry* cat = bred_bible_catalog_get(i);
            if (plen == 0u || strncmp(cat->id, pfx, plen) == 0)
                bred_minibuffer_push_candidate(ed, cat->id);
        }
    } else if (ed->mini_mode == BRED_MINI_BIBLE_LINK) {
        if (plen == 0u || tolower((unsigned char)pfx[0]) == 'u')
            bred_minibuffer_push_candidate(ed, "Unlinked");
        for (int g = 0; g < 6; ++g) {
            char gl[4] = {(char)('A' + g), '\0'};
            if (plen == 0u || tolower((unsigned char)pfx[0]) == tolower((unsigned char)gl[0]))
                bred_minibuffer_push_candidate(ed, gl);
        }
    }
}

/* ── Mouse & Keyboard Input ───────────────────────────────────────────────── */

static void bible_cycle_link_group(BredEditor* ed, BredBibleView* view) {
    uint8_t next = (uint8_t)((view->link_group + 1u) % 5u); /* Unlinked -> A -> B -> C -> D -> Unlinked */
    bred_bible_set_link_group(ed, next);
}

static bool bible_activate_pill(BredEditor* ed, BredBibleView* view, BredBibleHeaderPillKind kind) {
    switch (kind) {
    case BRED_BIBLE_PILL_TRANSLATION:
        bred_minibuffer_open(ed, BRED_MINI_BIBLE_TRANSLATION, "");
        return true;
    case BRED_BIBLE_PILL_BOOK:
    case BRED_BIBLE_PILL_CHAPTER:
        bred_minibuffer_open(ed, BRED_MINI_BIBLE_GOTO, "");
        return true;
    case BRED_BIBLE_PILL_PREV_CH:
        return bred_bible_step_chapter(ed, -1);
    case BRED_BIBLE_PILL_NEXT_CH:
        return bred_bible_step_chapter(ed, 1);
    case BRED_BIBLE_PILL_LINK:
        bible_cycle_link_group(ed, view);
        return true;
    case BRED_BIBLE_PILL_ADD_SPLIT:
        bred_minibuffer_open(ed, BRED_MINI_BIBLE_ADD_TRANSLATION, "");
        return true;
    case BRED_BIBLE_PILL_TOGGLE_FN:
        view->show_footnotes = !view->show_footnotes;
        bred_bible_rebuild_layout(ed, view, view->layout_cols);
        snprintf(ed->echo, sizeof(ed->echo), "Footnotes: %s", view->show_footnotes ? "ON" : "OFF");
        return true;
    case BRED_BIBLE_PILL_TOGGLE_VNUM:
        view->show_verse_numbers = !view->show_verse_numbers;
        bred_bible_rebuild_layout(ed, view, view->layout_cols);
        snprintf(ed->echo, sizeof(ed->echo), "Verse numbers: %s", view->show_verse_numbers ? "ON" : "OFF");
        return true;
    case BRED_BIBLE_PILL_TOGGLE_WJ:
        view->highlight_wj = !view->highlight_wj;
        bred_bible_rebuild_layout(ed, view, view->layout_cols);
        snprintf(ed->echo, sizeof(ed->echo), "Words of Jesus highlight: %s", view->highlight_wj ? "ON" : "OFF");
        return true;
    default:
        return false;
    }
}

bool bred_bible_pane_handle_mouse(BredEditor* ed, const KmInputState* input) {
    if (!ed || !ed->bible || !input)
        return false;
    float mx = input->mouse_x;
    float my = input->mouse_y;

    for (size_t pi = 0u; pi < ed->pane_count; ++pi) {
        BredPane* pane = &ed->panes[pi];
        if (!bible_rect_contains(pane->rect, mx, my))
            continue;
        if (pane->buffer_idx >= ed->buffer_count)
            continue;
        BredBuffer* buf = &ed->buffers[pane->buffer_idx];

        if (buf->kind == BRED_BUF_BIBLE_SEARCH && input->mouse_pressed[KM_MOUSE_LEFT]) {
            ed->active_pane      = pi;
            BredGutterMetrics gm = bred_editor_gutter_metrics(ed, buf);
            float             lh = gm.line_h > 4.0f ? gm.line_h : 18.0f;
            if (my >= pane->rect.y && my < pane->rect.y + pane->rect.h - gm.modeline_h) {
                size_t row = pane->scroll_line + (size_t)((my - pane->rect.y) / lh);
                if (row < buf->line_count) {
                    pane->cursor_line = row;
                    pane->cursor_col  = 0u;
                    bred_editor_load_pane_cursor(ed);
                    (void)bred_bible_search_jump_at_point(ed);
                    return true;
                }
            }
            return false;
        }

        if (buf->kind != BRED_BUF_BIBLE)
            continue;
        BredBibleView* view = bred_bible_find_view_for_buf(ed->bible, pane->buffer_idx);
        if (!view)
            continue;

        /* Wheel scrolling on any Bible pane scrolls it and syncs linked peers */
        if (input->scroll_y != 0.0f) {
            int delta = input->scroll_y > 0.0f ? -3 : 3;
            if (delta < 0) {
                size_t sub        = (size_t)(-delta);
                pane->scroll_line = pane->scroll_line > sub ? pane->scroll_line - sub : 0u;
            } else {
                size_t max_scr =
                    view->dline_count > pane->visible_lines ? view->dline_count - pane->visible_lines : 0u;
                size_t next       = pane->scroll_line + (size_t)delta;
                pane->scroll_line = next > max_scr ? max_scr : next;
            }
            view->last_synced_scroll_line = pane->scroll_line;
            bred_bible_sync_group(ed, view, true);
            return true;
        }

        if (!input->mouse_pressed[KM_MOUSE_LEFT])
            return false;

        ed->active_pane = pi;
        bred_editor_load_pane_cursor(ed);

        /* Header pills */
        if (my >= pane->rect.y && my < pane->rect.y + BRED_BIBLE_TOP_BAR_H) {
            for (int k = 0; k < BRED_BIBLE_PILL_COUNT; ++k) {
                if (view->pill_visible[k] && bible_rect_contains(view->pill_rects[k], mx, my)) {
                    (void)bible_activate_pill(ed, view, (BredBibleHeaderPillKind)k);
                    return true;
                }
            }
            return true;
        }

        /* Body click sets active verse & syncs link group */
        BredGutterMetrics gm = bred_editor_gutter_metrics(ed, buf);
        float             lh = gm.line_h > 4.0f ? gm.line_h : 18.0f;
        float             by = pane->rect.y + BRED_BIBLE_TOP_BAR_H + 4.0f;
        if (my >= by && my < pane->rect.y + pane->rect.h - gm.modeline_h) {
            size_t li = pane->scroll_line + (size_t)((my - by) / lh);
            if (li < view->dline_count) {
                pane->cursor_line = li;
                pane->cursor_col  = 0u;
                bred_editor_load_pane_cursor(ed);
                if (!view->dlines[li].is_footnote && view->dlines[li].verse_start > 0u) {
                    view->active_verse    = view->dlines[li].verse_start;
                    view->canonical_verse = view->active_verse;
                    bred_bible_sync_group(ed, view, false);
                }
            }
            return true;
        }
    }
    return false;
}

static void bible_move_lines(BredEditor* ed, BredBibleView* view, int delta) {
    BredPane*   ap  = bred_editor_active_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!ap || !buf || view->dline_count == 0u)
        return;
    long nl = (long)ap->cursor_line + (long)delta;
    if (nl < 0)
        nl = 0;
    if ((size_t)nl >= view->dline_count)
        nl = (long)(view->dline_count - 1u);
    ap->cursor_line           = (size_t)nl;
    ap->cursor_col            = 0u;
    ap->ensure_cursor_visible = true;
    size_t vis                = ap->visible_lines > 0u ? ap->visible_lines : 20u;
    if (ap->cursor_line < ap->scroll_line)
        ap->scroll_line = ap->cursor_line;
    if (ap->cursor_line >= ap->scroll_line + vis)
        ap->scroll_line = ap->cursor_line - vis + 1u;
    bred_editor_load_pane_cursor(ed);

    if (!view->dlines[ap->cursor_line].is_footnote && view->dlines[ap->cursor_line].verse_start > 0u) {
        uint16_t nv = view->dlines[ap->cursor_line].verse_start;
        if (nv != view->active_verse) {
            view->active_verse    = nv;
            view->canonical_verse = nv;
            bred_bible_sync_group(ed, view, false);
        }
    }
}

bool bred_bible_handle_key(BredEditor* ed, const KmInputState* input) {
    if (!ed || !ed->bible || !input || ed->has_prefix)
        return false;
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!buf)
        return false;

    bool ctrl = (input->mods & KM_MOD_CTRL) != 0u;
    bool alt  = (input->mods & KM_MOD_ALT) != 0u;
    bool gui  = (input->mods & KM_MOD_GUI) != 0u;
    if (ctrl || alt || gui)
        return false;

    if (buf->kind == BRED_BUF_BIBLE_SEARCH) {
        BredPane* ap = bred_editor_active_pane(ed);
        if (!ap)
            return false;
        if (input->keys_pressed[KM_KEY_ENTER])
            return bred_bible_search_jump_at_point(ed);
        if (input->keys_pressed[KM_KEY_DOWN] || input->keys_pressed['n'] || input->keys_pressed['j']) {
            if (ap->cursor_line + 1u < buf->line_count)
                ap->cursor_line++;
            bred_editor_load_pane_cursor(ed);
            return true;
        }
        if (input->keys_pressed[KM_KEY_UP] || input->keys_pressed['p'] || input->keys_pressed['k']) {
            if (ap->cursor_line > 0u)
                ap->cursor_line--;
            bred_editor_load_pane_cursor(ed);
            return true;
        }
        if (input->keys_pressed['q']) {
            bred_editor_exec_command(ed, "quit-window");
            return true;
        }
        return false;
    }

    if (buf->kind != BRED_BUF_BIBLE)
        return false;
    BredBibleView* view = bred_bible_active_view(ed);
    if (!view)
        return false;

    bool shift = (input->mods & KM_MOD_SHIFT) != 0u;
    char ch    = (input->text_len == 1u) ? input->text_input[0] : '\0';

    if (input->keys_pressed[KM_KEY_DOWN] || (!shift && input->keys_pressed['j'])) {
        bible_move_lines(ed, view, 1);
        return true;
    }
    if (input->keys_pressed[KM_KEY_UP] || (!shift && input->keys_pressed['k'])) {
        bible_move_lines(ed, view, -1);
        return true;
    }
    if (input->keys_pressed[KM_KEY_PGDN] || ch == ' ') {
        BredPane* ap = bred_editor_active_pane(ed);
        bible_move_lines(ed, view, ap && ap->visible_lines > 2u ? (int)(ap->visible_lines - 2u) : 16);
        return true;
    }
    if (input->keys_pressed[KM_KEY_PGUP] || input->keys_pressed[KM_KEY_BACKSPACE]) {
        BredPane* ap = bred_editor_active_pane(ed);
        bible_move_lines(ed, view, -(ap && ap->visible_lines > 2u ? (int)(ap->visible_lines - 2u) : 16));
        return true;
    }
    if (input->keys_pressed[KM_KEY_HOME]) {
        bible_move_lines(ed, view, -(int)view->dline_count);
        return true;
    }
    if (input->keys_pressed[KM_KEY_END]) {
        bible_move_lines(ed, view, (int)view->dline_count);
        return true;
    }
    if (ch == 'n' || ch == ']' || (!shift && input->keys_pressed['n']) || input->keys_pressed[']']) {
        bred_bible_step_chapter(ed, 1);
        return true;
    }
    if (ch == 'p' || ch == '[' || (!shift && input->keys_pressed['p']) || input->keys_pressed['[']) {
        bred_bible_step_chapter(ed, -1);
        return true;
    }
    if (ch == 'g' || (!shift && input->keys_pressed['g'])) {
        bred_minibuffer_open(ed, BRED_MINI_BIBLE_GOTO, "");
        return true;
    }
    if (ch == 't' || (!shift && input->keys_pressed['t'])) {
        bred_minibuffer_open(ed, BRED_MINI_BIBLE_TRANSLATION, "");
        return true;
    }
    if (ch == 'v' || (!shift && input->keys_pressed['v'])) {
        bred_minibuffer_open(ed, BRED_MINI_BIBLE_ADD_TRANSLATION, "");
        return true;
    }
    if (ch == 'L' || (shift && input->keys_pressed['l'])) {
        bred_minibuffer_open(ed, BRED_MINI_BIBLE_LINK, "");
        return true;
    }
    if (ch == 'U' || (shift && input->keys_pressed['u'])) {
        bred_bible_unlink(ed);
        return true;
    }
    if (ch == '/' || (!shift && input->keys_pressed['/'])) {
        bred_minibuffer_open(ed, BRED_MINI_BIBLE_SEARCH, "");
        return true;
    }
    if (ch == 'y' || (!shift && input->keys_pressed['y'])) {
        bred_bible_yank_verse(ed);
        return true;
    }
    if (ch == 'f' || (!shift && input->keys_pressed['f'])) {
        bible_activate_pill(ed, view, BRED_BIBLE_PILL_TOGGLE_FN);
        return true;
    }
    if (ch == '#') {
        bible_activate_pill(ed, view, BRED_BIBLE_PILL_TOGGLE_VNUM);
        return true;
    }
    if (ch == 'w' || (!shift && input->keys_pressed['w'])) {
        bible_activate_pill(ed, view, BRED_BIBLE_PILL_TOGGLE_WJ);
        return true;
    }
    if (ch == 'd' || (!shift && input->keys_pressed['d'])) {
        bred_minibuffer_open(ed, BRED_MINI_BIBLE_DOWNLOAD, "");
        return true;
    }
    if (ch == 'q' || (!shift && input->keys_pressed['q'])) {
        bred_editor_exec_command(ed, "quit-window");
        return true;
    }
    return false;
}
