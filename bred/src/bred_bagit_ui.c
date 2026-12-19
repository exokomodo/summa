#include <bred/bred_bagit.h>
#include <bred/bred_project.h>
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const float BRED_BAGIT_TOP_BAR_H     = 28.0f;
static const float BRED_BAGIT_CHEVRON_GUT_W = 24.0f;
static const float BRED_BAGIT_SB_W          = 6.0f;
static const float BRED_BAGIT_PILL_H        = 18.0f;
static const float BRED_BAGIT_PILL_PAD_X    = 6.0f;
static const float BRED_BAGIT_PILL_GAP      = 4.0f;

static bool bagit_rect_contains(KmRect r, float x, float y) {
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

static void bagit_draw_text_n(
    const BredEditor* ed, KmDrawList* dl, const char* s, size_t n, float x, float y, float scale, KmColor col) {
    if (!s || n == 0u)
        return;
    if (ed && ed->font_id != 0u) {
        char  stack[512];
        char* tmp = n < sizeof(stack) ? stack : malloc(n + 1u);
        if (!tmp)
            return;
        memcpy(tmp, s, n);
        tmp[n] = '\0';
        km_draw_text_font(dl, ed->font_id, tmp, x, y, col);
        if (tmp != stack)
            free(tmp);
    } else {
        char  stack[512];
        char* tmp = n < sizeof(stack) ? stack : malloc(n + 1u);
        if (!tmp)
            return;
        memcpy(tmp, s, n);
        tmp[n] = '\0';
        km_draw_text(dl, tmp, x, y, scale, col);
        if (tmp != stack)
            free(tmp);
    }
}

static void
bagit_draw_text(const BredEditor* ed, KmDrawList* dl, const char* s, float x, float y, float scale, KmColor col) {
    if (!s || !*s)
        return;
    if (ed && ed->font_id != 0u)
        km_draw_text_font(dl, ed->font_id, s, x, y, col);
    else
        km_draw_text(dl, s, x, y, scale, col);
}

static float bagit_text_w(const BredEditor* ed, const char* s) {
    if (!s || !*s)
        return 0.0f;
    if (ed && ed->font_id != 0u && ed->engine)
        return km_font_measure_text(&ed->engine->fonts, ed->font_id, s).x;
    float scale = (ed && ed->font_scale > 0.5f) ? ed->font_scale : 2.0f;
    return km_measure_text(s, scale).x;
}

static void bagit_metrics(const BredEditor* ed,
                          float*            out_char_w,
                          float*            out_line_h,
                          float*            out_glyph_h,
                          float*            out_modeline_h,
                          float*            out_scale) {
    BredGutterMetrics gm = bred_editor_gutter_metrics(ed, nullptr);
    if (out_char_w)
        *out_char_w = gm.char_w;
    if (out_line_h)
        *out_line_h = gm.line_h;
    if (out_glyph_h)
        *out_glyph_h = gm.glyph_h;
    if (out_modeline_h)
        *out_modeline_h = gm.modeline_h;
    if (out_scale)
        *out_scale = gm.scale;
}

static size_t bagit_pane_vis_lines(const BredEditor* ed, const BredPane* pane) {
    float line_h = 18.0f, modeline_h = 22.0f;
    bagit_metrics(ed, nullptr, &line_h, nullptr, &modeline_h, nullptr);
    float h = pane->rect.h - modeline_h - BRED_BAGIT_TOP_BAR_H;
    if (h < line_h)
        h = line_h;
    size_t vis = (size_t)(h / line_h);
    return vis > 0u ? vis : 1u;
}

/* ── Row Array & Status Buffer Builder ──────────────────────────────────────── */

static bool bagit_push_row(BredBagitState* bg, BredBagitRow row) {
    if (bg->row_count >= bg->row_cap) {
        size_t        next  = bg->row_cap ? bg->row_cap * 2u : 64u;
        BredBagitRow* grown = realloc(bg->rows, next * sizeof(BredBagitRow));
        if (!grown)
            return false;
        bg->rows    = grown;
        bg->row_cap = next;
    }
    bg->rows[bg->row_count++] = row;
    return true;
}

static void bagit_append_line(BredBagitStrBuf* sb, BredBagitState* bg, const char* text, BredBagitRow row) {
    bred_bagit_strbuf_append_cstr(sb, text ? text : "");
    bred_bagit_strbuf_append_n(sb, "\n", 1u);
    (void)bagit_push_row(bg, row);
}

static void bagit_append_file_section(BredBagitStrBuf*          sb,
                                      BredBagitState*           bg,
                                      BredBagitSectionKind      sec,
                                      const char*               title,
                                      const BredBagitFileEntry* files,
                                      size_t                    count) {
    if (count == 0u)
        return;
    char sec_line[160];
    snprintf(sec_line, sizeof(sec_line), "%s (%zu)", title, count);
    bagit_append_line(sb,
                      bg,
                      sec_line,
                      (BredBagitRow){
                          .kind         = BRED_BAGIT_ROW_SECTION,
                          .section      = sec,
                          .foldable     = true,
                          .folded       = bg->sec_folded[sec],
                          .indent_level = 0u,
                      });
    if (!bg->sec_folded[sec]) {
        for (size_t i = 0u; i < count; ++i) {
            const BredBagitFileEntry* fe = &files[i];
            char                      fline[BRED_PATH_CAP + 80u];
            if (fe->orig_path[0]) {
                snprintf(fline, sizeof(fline), "  %-10s %.220s -> %.220s", fe->status_code, fe->orig_path, fe->path);
            } else if (sec == BRED_BAGIT_SEC_UNTRACKED) {
                snprintf(fline, sizeof(fline), "  %.460s", fe->path);
            } else {
                snprintf(fline, sizeof(fline), "  %-10s %.440s", fe->status_code, fe->path);
            }
            bool has_hunks = (fe->hunk_count > 0u);
            bagit_append_line(sb,
                              bg,
                              fline,
                              (BredBagitRow){
                                  .kind         = BRED_BAGIT_ROW_FILE,
                                  .section      = sec,
                                  .item_idx     = i,
                                  .target_line  = 1u,
                                  .foldable     = has_hunks,
                                  .folded       = fe->folded,
                                  .indent_level = 1u,
                              });
            if (has_hunks && !fe->folded) {
                for (size_t h = 0u; h < fe->hunk_count; ++h) {
                    const BredBagitHunk* hk = &fe->hunks[h];
                    char                 hline[300];
                    snprintf(hline, sizeof(hline), "    %.250s", hk->header);
                    size_t hk_line = hk->new_start > 0u ? hk->new_start : (hk->old_start > 0u ? hk->old_start : 1u);
                    bagit_append_line(sb,
                                      bg,
                                      hline,
                                      (BredBagitRow){
                                          .kind         = BRED_BAGIT_ROW_HUNK,
                                          .section      = sec,
                                          .item_idx     = i,
                                          .hunk_idx     = h,
                                          .target_line  = hk_line,
                                          .foldable     = (hk->line_count > 0u),
                                          .folded       = hk->folded,
                                          .indent_level = 2u,
                                      });
                    if (!hk->folded) {
                        for (size_t d = 0u; d < hk->line_count; ++d) {
                            const BredBagitDiffLine* dl = &hk->lines[d];
                            size_t                   tline =
                                dl->new_line > 0u ? dl->new_line : (dl->old_line > 0u ? dl->old_line : hk_line);
                            BredBagitStrBuf lbuf = {};
                            bred_bagit_strbuf_append_cstr(&lbuf, "    ");
                            bred_bagit_strbuf_append_cstr(&lbuf, dl->raw ? dl->raw : "");
                            bagit_append_line(sb,
                                              bg,
                                              lbuf.data ? lbuf.data : "",
                                              (BredBagitRow){
                                                  .kind         = BRED_BAGIT_ROW_DIFF_LINE,
                                                  .section      = sec,
                                                  .item_idx     = i,
                                                  .hunk_idx     = h,
                                                  .diff_idx     = d,
                                                  .diff_kind    = dl->kind,
                                                  .target_line  = tline,
                                                  .foldable     = false,
                                                  .folded       = false,
                                                  .indent_level = 3u,
                                              });
                            bred_bagit_strbuf_free(&lbuf);
                        }
                    }
                }
            }
        }
    }
    bagit_append_line(sb, bg, "", (BredBagitRow){.kind = BRED_BAGIT_ROW_BLANK});
}

bool bred_bagit_rebuild_status_buffer(BredEditor* ed) {
    if (!ed || !ed->bagit)
        return false;
    BredBagitState* bg  = ed->bagit;
    size_t          idx = bred_editor_find_or_create_buffer(ed, "*bagit*");
    if (idx == BRED_INVALID_IDX)
        return false;

    size_t saved_line = ed->buffers[idx].cursor_line;
    size_t saved_scroll[16];
    size_t saved_pane_line[16];
    for (size_t i = 0u; i < ed->pane_count && i < 16u; ++i) {
        saved_scroll[i]    = ed->panes[i].scroll_line;
        saved_pane_line[i] = ed->panes[i].cursor_line;
    }

    bg->row_count      = 0u;
    BredBagitStrBuf sb = {};

    /* Header block */
    char line[512];
    if (bg->unborn) {
        snprintf(line, sizeof(line), "Head:     (unborn) %.120s", bg->head_branch[0] ? bg->head_branch : "HEAD");
    } else if (bg->detached) {
        snprintf(line, sizeof(line), "Head:     (detached) %.12s %.200s", bg->head_oid, bg->head_subject);
    } else {
        snprintf(line,
                 sizeof(line),
                 "Head:     %.100s %.12s %.200s",
                 bg->head_branch[0] ? bg->head_branch : "HEAD",
                 bg->head_oid,
                 bg->head_subject);
    }
    bagit_append_line(&sb, bg, line, (BredBagitRow){.kind = BRED_BAGIT_ROW_HEADER});

    if (bg->upstream_name[0]) {
        snprintf(line,
                 sizeof(line),
                 "Merge:    %.100s (+%d/-%d) %.180s",
                 bg->upstream_name,
                 bg->ahead,
                 bg->behind,
                 bg->upstream_subject);
        bagit_append_line(&sb, bg, line, (BredBagitRow){.kind = BRED_BAGIT_ROW_HEADER});
    }
    if (bg->push_remote[0]) {
        snprintf(line, sizeof(line), "Push:     %.100s %.200s", bg->push_remote, bg->push_subject);
        bagit_append_line(&sb, bg, line, (BredBagitRow){.kind = BRED_BAGIT_ROW_HEADER});
    }
    if (bg->state_label[0]) {
        snprintf(line, sizeof(line), "State:    %.120s", bg->state_label);
        bagit_append_line(&sb, bg, line, (BredBagitRow){.kind = BRED_BAGIT_ROW_HEADER});
    }
    if (bg->untracked_count == 0u && bg->unstaged_count == 0u && bg->staged_count == 0u && !bg->state_label[0]) {
        bagit_append_line(&sb, bg, "Status:   Working tree clean", (BredBagitRow){.kind = BRED_BAGIT_ROW_HEADER});
    }
    bagit_append_line(&sb, bg, "", (BredBagitRow){.kind = BRED_BAGIT_ROW_BLANK});

    /* Collapsible file sections */
    bagit_append_file_section(
        &sb, bg, BRED_BAGIT_SEC_UNTRACKED, "Untracked files", bg->untracked, bg->untracked_count);
    bagit_append_file_section(&sb, bg, BRED_BAGIT_SEC_UNSTAGED, "Unstaged changes", bg->unstaged, bg->unstaged_count);
    bagit_append_file_section(&sb, bg, BRED_BAGIT_SEC_STAGED, "Staged changes", bg->staged, bg->staged_count);

    /* Stashes */
    if (bg->stash_count > 0u) {
        char shdr[96];
        snprintf(shdr, sizeof(shdr), "Stashes (%zu)", bg->stash_count);
        bagit_append_line(&sb,
                          bg,
                          shdr,
                          (BredBagitRow){
                              .kind     = BRED_BAGIT_ROW_SECTION,
                              .section  = BRED_BAGIT_SEC_STASHES,
                              .foldable = true,
                              .folded   = bg->sec_folded[BRED_BAGIT_SEC_STASHES],
                          });
        if (!bg->sec_folded[BRED_BAGIT_SEC_STASHES]) {
            for (size_t i = 0u; i < bg->stash_count; ++i) {
                snprintf(line, sizeof(line), "  %.24s %.240s", bg->stashes[i].ref, bg->stashes[i].message);
                bagit_append_line(&sb,
                                  bg,
                                  line,
                                  (BredBagitRow){
                                      .kind         = BRED_BAGIT_ROW_STASH,
                                      .section      = BRED_BAGIT_SEC_STASHES,
                                      .item_idx     = i,
                                      .indent_level = 1u,
                                  });
            }
        }
        bagit_append_line(&sb, bg, "", (BredBagitRow){.kind = BRED_BAGIT_ROW_BLANK});
    }

    /* Recent commits */
    if (bg->recent_count > 0u) {
        char rhdr[96];
        snprintf(rhdr, sizeof(rhdr), "Recent commits (%zu)", bg->recent_count);
        bagit_append_line(&sb,
                          bg,
                          rhdr,
                          (BredBagitRow){
                              .kind     = BRED_BAGIT_ROW_SECTION,
                              .section  = BRED_BAGIT_SEC_RECENT,
                              .foldable = true,
                              .folded   = bg->sec_folded[BRED_BAGIT_SEC_RECENT],
                          });
        if (!bg->sec_folded[BRED_BAGIT_SEC_RECENT]) {
            for (size_t i = 0u; i < bg->recent_count; ++i) {
                const BredBagitCommit* cm = &bg->recent[i];
                if (cm->refs[0]) {
                    snprintf(line, sizeof(line), "  %.12s (%.80s) %.200s", cm->short_hash, cm->refs, cm->subject);
                } else {
                    snprintf(line, sizeof(line), "  %.12s %.240s", cm->short_hash, cm->subject);
                }
                bagit_append_line(&sb,
                                  bg,
                                  line,
                                  (BredBagitRow){
                                      .kind         = BRED_BAGIT_ROW_COMMIT,
                                      .section      = BRED_BAGIT_SEC_RECENT,
                                      .item_idx     = i,
                                      .indent_level = 1u,
                                  });
            }
        }
    }

    /* Strip final trailing newline so line_count matches row_count exactly. */
    if (sb.len > 0u && sb.data && sb.data[sb.len - 1u] == '\n') {
        sb.data[--sb.len] = '\0';
    }

    BredBuffer* buf = &ed->buffers[idx];
    buf->kind       = BRED_BUF_BAGIT;
    buf->read_only  = true;
    buf->mode       = BRED_MODE_FUNDAMENTAL;
    bred_buffer_set_text(buf, sb.data ? sb.data : "");
    bred_bagit_strbuf_free(&sb);

    if (saved_line >= buf->line_count)
        saved_line = buf->line_count > 0u ? (buf->line_count - 1u) : 0u;
    buf->cursor_line    = saved_line;
    buf->cursor_col     = 0u;
    buf->dirty          = false;
    buf->saved_revision = buf->revision;

    for (size_t i = 0u; i < ed->pane_count && i < 16u; ++i) {
        if (ed->panes[i].buffer_idx == idx) {
            size_t pl = saved_pane_line[i];
            if (pl >= buf->line_count)
                pl = buf->line_count > 0u ? (buf->line_count - 1u) : 0u;
            ed->panes[i].cursor_line = pl;
            ed->panes[i].cursor_col  = 0u;
            ed->panes[i].scroll_line = saved_scroll[i] < buf->line_count ? saved_scroll[i] : 0u;
            bred_pane_clamp_cursor(buf, &ed->panes[i]);
        }
    }
    if (ed->pane_count > 0u && ed->panes[ed->active_pane].buffer_idx == idx) {
        bred_editor_load_pane_cursor(ed);
    }
    return true;
}

/* ── Folding ────────────────────────────────────────────────────────────────── */

bool bred_bagit_toggle_fold_at_line(BredEditor* ed, size_t line_idx) {
    BredBagitState* bg = bred_bagit_ensure_state(ed);
    if (!bg || line_idx >= bg->row_count)
        return false;
    const BredBagitRow* r = &bg->rows[line_idx];
    if (r->kind == BRED_BAGIT_ROW_SECTION && r->section > BRED_BAGIT_SEC_NONE && r->section < BRED_BAGIT_SEC_COUNT) {
        bg->sec_folded[r->section] = !bg->sec_folded[r->section];
        return bred_bagit_rebuild_status_buffer(ed);
    }
    BredBagitFileEntry* files = nullptr;
    size_t              fc    = 0u;
    if (r->section == BRED_BAGIT_SEC_UNSTAGED) {
        files = bg->unstaged;
        fc    = bg->unstaged_count;
    } else if (r->section == BRED_BAGIT_SEC_STAGED) {
        files = bg->staged;
        fc    = bg->staged_count;
    }
    if (!files || r->item_idx >= fc)
        return false;
    BredBagitFileEntry* fe = &files[r->item_idx];
    if (r->kind == BRED_BAGIT_ROW_FILE && fe->hunk_count > 0u) {
        fe->folded = !fe->folded;
        return bred_bagit_rebuild_status_buffer(ed);
    }
    if ((r->kind == BRED_BAGIT_ROW_HUNK || r->kind == BRED_BAGIT_ROW_DIFF_LINE) && r->hunk_idx < fe->hunk_count) {
        size_t               target_item = r->item_idx;
        size_t               target_hunk = r->hunk_idx;
        BredBagitSectionKind target_sec  = r->section;
        bool                 move_to_hk  = (r->kind == BRED_BAGIT_ROW_DIFF_LINE);
        fe->hunks[target_hunk].folded    = !fe->hunks[target_hunk].folded;
        bool ok                          = bred_bagit_rebuild_status_buffer(ed);
        if (ok && move_to_hk) {
            BredPane* ap = bred_editor_active_pane(ed);
            for (size_t i = 0u; i < bg->row_count; ++i) {
                const BredBagitRow* hr = &bg->rows[i];
                if (hr->kind == BRED_BAGIT_ROW_HUNK && hr->section == target_sec && hr->item_idx == target_item &&
                    hr->hunk_idx == target_hunk) {
                    if (ap) {
                        ap->cursor_line           = i;
                        ap->cursor_col            = 0u;
                        ap->ensure_cursor_visible = true;
                        bred_editor_load_pane_cursor(ed);
                    }
                    break;
                }
            }
        }
        return ok;
    }
    return false;
}

bool bred_bagit_set_visibility(BredEditor* ed, int level) {
    BredBagitState* bg = bred_bagit_ensure_state(ed);
    if (!bg)
        return false;
    if (level < 1)
        level = 1;
    if (level > 4)
        level = 4;
    bg->visibility_level = level;

    bool sec_f  = (level == 1);
    bool file_f = (level <= 2);
    bool hunk_f = (level <= 3);
    for (int s = 1; s < BRED_BAGIT_SEC_COUNT; ++s) {
        bg->sec_folded[s] = sec_f;
    }
    for (size_t i = 0u; i < bg->unstaged_count; ++i) {
        bg->unstaged[i].folded = file_f;
        for (size_t h = 0u; h < bg->unstaged[i].hunk_count; ++h)
            bg->unstaged[i].hunks[h].folded = hunk_f;
    }
    for (size_t i = 0u; i < bg->staged_count; ++i) {
        bg->staged[i].folded = file_f;
        for (size_t h = 0u; h < bg->staged[i].hunk_count; ++h)
            bg->staged[i].hunks[h].folded = hunk_f;
    }
    bool ok = bred_bagit_rebuild_status_buffer(ed);
    snprintf(ed->echo, sizeof(ed->echo), "Bagit visibility level %d", level);
    return ok;
}

bool bred_bagit_cycle_visibility(BredEditor* ed) {
    BredBagitState* bg = bred_bagit_ensure_state(ed);
    if (!bg)
        return false;
    int next = bg->visibility_level + 1;
    if (next > 4)
        next = 1;
    return bred_bagit_set_visibility(ed, next);
}

/* ── Minibuffer Integration ─────────────────────────────────────────────────── */

bool bred_bagit_is_minibuffer_mode(BredMinibufferMode mode) {
    return mode >= BRED_MINI_BAGIT_CONFIRM_DISCARD && mode <= BRED_MINI_BAGIT_REMOTE_BRANCH;
}

void bred_bagit_minibuffer_prompt(const BredEditor* ed, char* out, size_t cap, bool* out_show_cursor) {
    if (!ed || !out || cap == 0u)
        return;
    const BredBagitState* bg = ed->bagit;
    switch (ed->mini_mode) {
    case BRED_MINI_BAGIT_CONFIRM_DISCARD:
        if (out_show_cursor)
            *out_show_cursor = false;
        snprintf(out, cap, "%.180s? (y/n) ", (bg && bg->discard_desc[0]) ? bg->discard_desc : "Discard");
        break;
    case BRED_MINI_BAGIT_BRANCH_CHECKOUT:
        snprintf(out, cap, "Checkout branch/ref: ");
        break;
    case BRED_MINI_BAGIT_BRANCH_CREATE:
        snprintf(out, cap, "Create & checkout branch: ");
        break;
    case BRED_MINI_BAGIT_BRANCH_NEW:
        snprintf(out, cap, "New branch name: ");
        break;
    case BRED_MINI_BAGIT_BRANCH_DELETE:
        snprintf(out, cap, "Delete branch: ");
        break;
    case BRED_MINI_BAGIT_BRANCH_RENAME:
        snprintf(
            out, cap, "Rename %.48s to: ", (bg && bg->pending_branch_orig[0]) ? bg->pending_branch_orig : "branch");
        break;
    case BRED_MINI_BAGIT_STASH_PUSH:
        snprintf(out, cap, "Stash message (optional): ");
        break;
    case BRED_MINI_BAGIT_DIFF_RANGE:
        snprintf(out, cap, "Diff range (e.g. HEAD~1..HEAD): ");
        break;
    case BRED_MINI_BAGIT_REBASE:
        snprintf(out, cap, "Rebase onto branch/ref: ");
        break;
    case BRED_MINI_BAGIT_MERGE:
        snprintf(out, cap, "Merge branch/ref: ");
        break;
    case BRED_MINI_BAGIT_RESET:
        snprintf(out, cap, "Reset %.16s to: ", (bg && bg->pending_reset_mode[0]) ? bg->pending_reset_mode : "--mixed");
        break;
    case BRED_MINI_BAGIT_CHERRY_PICK:
        snprintf(out, cap, "Cherry-pick commit/ref: ");
        break;
    case BRED_MINI_BAGIT_REMOTE_BRANCH:
        snprintf(out, cap, "Remote branch (empty = default): ");
        break;
    default:
        out[0] = '\0';
        break;
    }
}

void bred_bagit_minibuffer_populate_candidates(BredEditor* ed) {
    if (!ed || !ed->bagit)
        return;
    BredMinibufferMode mode = ed->mini_mode;
    bool want_branches      = (mode == BRED_MINI_BAGIT_BRANCH_CHECKOUT || mode == BRED_MINI_BAGIT_BRANCH_DELETE ||
                               mode == BRED_MINI_BAGIT_REBASE || mode == BRED_MINI_BAGIT_MERGE ||
                               mode == BRED_MINI_BAGIT_RESET || mode == BRED_MINI_BAGIT_CHERRY_PICK);
    if (!want_branches)
        return;
    const char* argv[5];
    size_t      argc = 0u;
    argv[argc++]     = "git";
    argv[argc++]     = "branch";
    if (mode != BRED_MINI_BAGIT_BRANCH_DELETE)
        argv[argc++] = "-a";
    argv[argc++]         = "--format=%(refname:short)";
    BredBagitStrBuf so   = {};
    int             code = -1;
    if (bred_bagit_run_sync_pub(ed, argv, argc, nullptr, 0u, &so, nullptr, &code, false) && so.data) {
        const char* p = so.data;
        while (*p) {
            const char* nl   = strchr(p, '\n');
            size_t      llen = nl ? (size_t)(nl - p) : strlen(p);
            if (llen > 0u && p[llen - 1u] == '\r')
                llen--;
            if (llen > 0u && llen < 160u) {
                char cand[160];
                memcpy(cand, p, llen);
                cand[llen] = '\0';
                (void)bred_minibuffer_push_candidate(ed, cand);
            }
            if (!nl)
                break;
            p = nl + 1;
        }
    }
    bred_bagit_strbuf_free(&so);
    if (mode == BRED_MINI_BAGIT_RESET) {
        (void)bred_minibuffer_push_candidate(ed, "HEAD");
        (void)bred_minibuffer_push_candidate(ed, "HEAD~1");
    }
}

void bred_bagit_minibuffer_submit(BredEditor* ed, BredMinibufferMode mode, const char* arg) {
    if (!ed || !ed->bagit)
        return;
    BredBagitState* bg = ed->bagit;
    switch (mode) {
    case BRED_MINI_BAGIT_BRANCH_CHECKOUT:
        (void)bred_bagit_branch_checkout(ed, arg);
        break;
    case BRED_MINI_BAGIT_BRANCH_CREATE:
        (void)bred_bagit_branch_create(ed, arg, true);
        break;
    case BRED_MINI_BAGIT_BRANCH_NEW:
        (void)bred_bagit_branch_create(ed, arg, false);
        break;
    case BRED_MINI_BAGIT_BRANCH_DELETE:
        (void)bred_bagit_branch_delete(ed, arg);
        break;
    case BRED_MINI_BAGIT_BRANCH_RENAME:
        (void)bred_bagit_branch_rename(ed, bg->pending_branch_orig, arg);
        break;
    case BRED_MINI_BAGIT_STASH_PUSH:
        (void)bred_bagit_stash_push(ed, arg, false);
        break;
    case BRED_MINI_BAGIT_DIFF_RANGE:
        (void)bred_bagit_show_diff(ed, arg && arg[0] ? arg : "unstaged");
        break;
    case BRED_MINI_BAGIT_REBASE:
        (void)bred_bagit_rebase(ed, arg);
        break;
    case BRED_MINI_BAGIT_MERGE:
        (void)bred_bagit_merge(ed, arg);
        break;
    case BRED_MINI_BAGIT_RESET:
        if (strcmp(bg->pending_reset_mode, "--hard") == 0)
            (void)bred_bagit_request_hard_reset(ed, arg);
        else
            (void)bred_bagit_reset(ed, bg->pending_reset_mode[0] ? bg->pending_reset_mode : "--mixed", arg);
        break;
    case BRED_MINI_BAGIT_CHERRY_PICK:
        (void)bred_bagit_cherry_pick(ed, arg);
        break;
    case BRED_MINI_BAGIT_REMOTE_BRANCH: {
        char        remote[128] = {};
        const char* branch      = nullptr;
        if (arg && arg[0]) {
            const char* sp = strchr(arg, ' ');
            if (sp) {
                size_t rl = (size_t)(sp - arg);
                if (rl < sizeof(remote)) {
                    memcpy(remote, arg, rl);
                    remote[rl] = '\0';
                }
                while (*sp == ' ')
                    sp++;
                branch = *sp ? sp : nullptr;
            } else {
                branch = arg;
                snprintf(remote, sizeof(remote), "origin");
            }
        }
        if (bg->pending_remote_op == BRED_BAGIT_REMOTE_PUSH)
            (void)bred_bagit_push(ed, remote[0] ? remote : nullptr, branch);
        else if (bg->pending_remote_op == BRED_BAGIT_REMOTE_PULL)
            (void)bred_bagit_pull(ed, remote[0] ? remote : nullptr, branch);
        break;
    }
    default:
        break;
    }
}

/* ── Shared Popup Descriptor Table ──────────────────────────────────────────── */

typedef struct {
    bool        is_switch;
    int         key;       /* ASCII char; negative = special/flag-only */
    const char* key_label; /* e.g. "-s", "c", "--no-verify" */
    const char* label;
    int         id;
} BagitPopupItem;

enum {
    BP_SW_COMMIT_ALL = 1,
    BP_SW_COMMIT_SIGNOFF,
    BP_SW_COMMIT_NOVERIFY,
    BP_ACT_COMMIT_NEW,
    BP_ACT_COMMIT_AMEND,
    BP_ACT_COMMIT_EXTEND,
    BP_ACT_COMMIT_REWORD,

    BP_SW_BRANCH_FORCE,
    BP_ACT_BRANCH_CHECKOUT,
    BP_ACT_BRANCH_CREATE,
    BP_ACT_BRANCH_NEW,
    BP_ACT_BRANCH_DELETE,
    BP_ACT_BRANCH_RENAME,

    BP_SW_PULL_REBASE,
    BP_SW_PULL_FF_ONLY,
    BP_ACT_PULL_UPSTREAM,
    BP_ACT_PULL_ELSEWHERE,

    BP_SW_PUSH_LEASE,
    BP_SW_PUSH_SET_UP,
    BP_SW_PUSH_TAGS,
    BP_ACT_PUSH_UPSTREAM,
    BP_ACT_PUSH_ELSEWHERE,

    BP_SW_FETCH_PRUNE,
    BP_SW_FETCH_TAGS,
    BP_ACT_FETCH_ALL,
    BP_ACT_FETCH_ORIGIN,

    BP_SW_LOG_GRAPH,
    BP_SW_LOG_DECORATE,
    BP_SW_LOG_STAT,
    BP_ACT_LOG_CURRENT,
    BP_ACT_LOG_ALL,
    BP_ACT_LOG_ONELINE,

    BP_SW_DIFF_WS,
    BP_SW_DIFF_STAT,
    BP_ACT_DIFF_UNSTAGED,
    BP_ACT_DIFF_STAGED,
    BP_ACT_DIFF_HEAD,
    BP_ACT_DIFF_RANGE,

    BP_SW_STASH_UNTRACKED,
    BP_SW_STASH_KEEP_IDX,
    BP_ACT_STASH_PUSH,
    BP_ACT_STASH_INDEX,
    BP_ACT_STASH_WORKTREE,
    BP_ACT_STASH_POP,
    BP_ACT_STASH_APPLY,
    BP_ACT_STASH_DROP,

    BP_ACT_REBASE_ONTO,
    BP_ACT_REBASE_CONT,
    BP_ACT_REBASE_ABORT,
    BP_ACT_REBASE_SKIP,

    BP_SW_MERGE_NOFF,
    BP_SW_MERGE_SQUASH,
    BP_ACT_MERGE_REF,
    BP_ACT_MERGE_CONT,
    BP_ACT_MERGE_ABORT,

    BP_ACT_RESET_SOFT,
    BP_ACT_RESET_MIXED,
    BP_ACT_RESET_HARD,

    BP_SW_CHERRY_ORIGIN,
    BP_SW_CHERRY_NOCOMMIT,
    BP_ACT_CHERRY_PICK,
    BP_ACT_CHERRY_CONT,
    BP_ACT_CHERRY_ABORT,

    BP_ACT_HELP_COMMIT,
    BP_ACT_HELP_BRANCH,
    BP_ACT_HELP_PULL,
    BP_ACT_HELP_PUSH,
    BP_ACT_HELP_FETCH,
    BP_ACT_HELP_LOG,
    BP_ACT_HELP_DIFF,
    BP_ACT_HELP_STASH,
    BP_ACT_HELP_REBASE,
    BP_ACT_HELP_MERGE,
    BP_ACT_HELP_RESET,
    BP_ACT_HELP_CHERRY,
};

static const BagitPopupItem* bagit_popup_items(BredBagitPopupKind kind, size_t* out_count, const char** out_title) {
    static const BagitPopupItem COMMIT_ITEMS[] = {
        {true, 'a', "-a", "all (--all)", BP_SW_COMMIT_ALL},
        {true, 's', "-s", "signoff (DCO)", BP_SW_COMMIT_SIGNOFF},
        {true, 'n', "-n", "--no-verify", BP_SW_COMMIT_NOVERIFY},
        {false, 'c', "c", "Commit", BP_ACT_COMMIT_NEW},
        {false, 'a', "a", "Amend", BP_ACT_COMMIT_AMEND},
        {false, 'e', "e", "Extend (no-edit)", BP_ACT_COMMIT_EXTEND},
        {false, 'w', "w", "Reword", BP_ACT_COMMIT_REWORD},
    };
    static const BagitPopupItem BRANCH_ITEMS[] = {
        {true, 'f', "-f", "force delete (-D)", BP_SW_BRANCH_FORCE},
        {false, 'b', "b", "Checkout", BP_ACT_BRANCH_CHECKOUT},
        {false, 'c', "c", "Create & checkout", BP_ACT_BRANCH_CREATE},
        {false, 'n', "n", "New branch", BP_ACT_BRANCH_NEW},
        {false, 'k', "k", "Delete", BP_ACT_BRANCH_DELETE},
        {false, 'r', "r", "Rename", BP_ACT_BRANCH_RENAME},
    };
    static const BagitPopupItem PULL_ITEMS[] = {
        {true, 'r', "-r", "--rebase", BP_SW_PULL_REBASE},
        {true, 'f', "-f", "--ff-only", BP_SW_PULL_FF_ONLY},
        {false, 'u', "u", "Pull default", BP_ACT_PULL_UPSTREAM},
        {false, 'p', "p", "Pull branch...", BP_ACT_PULL_ELSEWHERE},
        {false, 'e', "e", "Pull elsewhere...", BP_ACT_PULL_ELSEWHERE},
    };
    static const BagitPopupItem PUSH_ITEMS[] = {
        {true, 'f', "-f", "--force-with-lease", BP_SW_PUSH_LEASE},
        {true, 'u', "-u", "--set-upstream", BP_SW_PUSH_SET_UP},
        {true, 't', "-t", "--tags", BP_SW_PUSH_TAGS},
        {false, 'p', "p", "Push default", BP_ACT_PUSH_UPSTREAM},
        {false, 'u', "u", "Push upstream...", BP_ACT_PUSH_ELSEWHERE},
        {false, 'e', "e", "Push elsewhere...", BP_ACT_PUSH_ELSEWHERE},
    };
    static const BagitPopupItem FETCH_ITEMS[] = {
        {true, 'p', "-p", "--prune", BP_SW_FETCH_PRUNE},
        {true, 't', "-t", "--tags", BP_SW_FETCH_TAGS},
        {false, 'a', "a", "Fetch all", BP_ACT_FETCH_ALL},
        {false, 'p', "p", "Fetch default", BP_ACT_FETCH_ORIGIN},
    };
    static const BagitPopupItem LOG_ITEMS[] = {
        {true, 'g', "-g", "--graph", BP_SW_LOG_GRAPH},
        {true, 'd', "-d", "--decorate", BP_SW_LOG_DECORATE},
        {true, 's', "-s", "--stat", BP_SW_LOG_STAT},
        {false, 'l', "l", "Log current", BP_ACT_LOG_CURRENT},
        {false, 'a', "a", "Log all", BP_ACT_LOG_ALL},
        {false, 'o', "o", "Log oneline", BP_ACT_LOG_ONELINE},
    };
    static const BagitPopupItem DIFF_ITEMS[] = {
        {true, 'w', "-w", "ignore whitespace", BP_SW_DIFF_WS},
        {true, 's', "-s", "--stat", BP_SW_DIFF_STAT},
        {false, 'u', "u", "Unstaged diff", BP_ACT_DIFF_UNSTAGED},
        {false, 's', "s", "Staged diff", BP_ACT_DIFF_STAGED},
        {false, 'w', "w", "Worktree vs HEAD", BP_ACT_DIFF_HEAD},
        {false, 'r', "r", "Diff range...", BP_ACT_DIFF_RANGE},
    };
    static const BagitPopupItem STASH_ITEMS[] = {
        {true, 'u', "-u", "--include-untracked", BP_SW_STASH_UNTRACKED},
        {true, 'k', "-k", "--keep-index", BP_SW_STASH_KEEP_IDX},
        {false, 'z', "z", "Push stash...", BP_ACT_STASH_PUSH},
        {false, 'i', "i", "Stash staged", BP_ACT_STASH_INDEX},
        {false, 'w', "w", "Stash worktree", BP_ACT_STASH_WORKTREE},
        {false, 'p', "p", "Pop top", BP_ACT_STASH_POP},
        {false, 'a', "a", "Apply top", BP_ACT_STASH_APPLY},
        {false, 'k', "k", "Drop top", BP_ACT_STASH_DROP},
    };
    static const BagitPopupItem REBASE_ITEMS[] = {
        {false, 'r', "r", "Rebase onto...", BP_ACT_REBASE_ONTO},
        {false, 'c', "c", "Continue", BP_ACT_REBASE_CONT},
        {false, 'a', "a", "Abort", BP_ACT_REBASE_ABORT},
        {false, 's', "s", "Skip", BP_ACT_REBASE_SKIP},
    };
    static const BagitPopupItem MERGE_ITEMS[] = {
        {true, 'n', "-n", "--no-ff", BP_SW_MERGE_NOFF},
        {true, 's', "-s", "--squash", BP_SW_MERGE_SQUASH},
        {false, 'm', "m", "Merge branch...", BP_ACT_MERGE_REF},
        {false, 'c', "c", "Continue", BP_ACT_MERGE_CONT},
        {false, 'a', "a", "Abort", BP_ACT_MERGE_ABORT},
    };
    static const BagitPopupItem RESET_ITEMS[] = {
        {false, 's', "s", "Soft reset...", BP_ACT_RESET_SOFT},
        {false, 'm', "m", "Mixed reset...", BP_ACT_RESET_MIXED},
        {false, 'h', "h", "Hard reset...", BP_ACT_RESET_HARD},
    };
    static const BagitPopupItem CHERRY_ITEMS[] = {
        {true, 'x', "-x", "add cherry-pick ref", BP_SW_CHERRY_ORIGIN},
        {true, 'n', "-n", "--no-commit", BP_SW_CHERRY_NOCOMMIT},
        {false, 'A', "A", "Cherry-pick...", BP_ACT_CHERRY_PICK},
        {false, 'c', "c", "Continue", BP_ACT_CHERRY_CONT},
        {false, 'a', "a", "Abort", BP_ACT_CHERRY_ABORT},
    };
    static const BagitPopupItem HELP_ITEMS[] = {
        {false, 'c', "c", "Commit menu", BP_ACT_HELP_COMMIT},
        {false, 'b', "b", "Branch menu", BP_ACT_HELP_BRANCH},
        {false, 'F', "F", "Pull menu", BP_ACT_HELP_PULL},
        {false, 'P', "P", "Push menu", BP_ACT_HELP_PUSH},
        {false, 'f', "f", "Fetch menu", BP_ACT_HELP_FETCH},
        {false, 'l', "l", "Log menu", BP_ACT_HELP_LOG},
        {false, 'd', "d", "Diff menu", BP_ACT_HELP_DIFF},
        {false, 'z', "z", "Stash menu", BP_ACT_HELP_STASH},
        {false, 'r', "r", "Rebase menu", BP_ACT_HELP_REBASE},
        {false, 'm', "m", "Merge menu", BP_ACT_HELP_MERGE},
        {false, 'x', "x", "Reset menu", BP_ACT_HELP_RESET},
        {false, 'A', "A", "Cherry-pick menu", BP_ACT_HELP_CHERRY},
    };

#define RET_ITEMS(arr, title)                            \
    do {                                                 \
        if (out_count)                                   \
            *out_count = sizeof(arr) / sizeof((arr)[0]); \
        if (out_title)                                   \
            *out_title = title;                          \
        return arr;                                      \
    } while (0)

    switch (kind) {
    case BRED_BAGIT_POPUP_COMMIT:
        RET_ITEMS(COMMIT_ITEMS, "Commit (-a/-s/-n switch, c/a/e/w action, q close)");
    case BRED_BAGIT_POPUP_BRANCH:
        RET_ITEMS(BRANCH_ITEMS, "Branch (-f switch, b/c/n/k/r action, q close)");
    case BRED_BAGIT_POPUP_PULL:
        RET_ITEMS(PULL_ITEMS, "Pull (-r/-f switch, u/p/e action, q close)");
    case BRED_BAGIT_POPUP_PUSH:
        RET_ITEMS(PUSH_ITEMS, "Push (-f/-u/-t switch, p/u/e action, q close)");
    case BRED_BAGIT_POPUP_FETCH:
        RET_ITEMS(FETCH_ITEMS, "Fetch (-p/-t switch, a/p action, q close)");
    case BRED_BAGIT_POPUP_LOG:
        RET_ITEMS(LOG_ITEMS, "Log (-g/-d/-s switch, l/a/o action, q close)");
    case BRED_BAGIT_POPUP_DIFF:
        RET_ITEMS(DIFF_ITEMS, "Diff (-w/-s switch, u/s/w/r action, q close)");
    case BRED_BAGIT_POPUP_STASH:
        RET_ITEMS(STASH_ITEMS, "Stash (-u/-k switch, z/i/w/p/a/k action, q close)");
    case BRED_BAGIT_POPUP_REBASE:
        RET_ITEMS(REBASE_ITEMS, "Rebase (r/c/a/s action, q close)");
    case BRED_BAGIT_POPUP_MERGE:
        RET_ITEMS(MERGE_ITEMS, "Merge (-n/-s switch, m/c/a action, q close)");
    case BRED_BAGIT_POPUP_RESET:
        RET_ITEMS(RESET_ITEMS, "Reset (s/m/h action, q close)");
    case BRED_BAGIT_POPUP_CHERRY:
        RET_ITEMS(CHERRY_ITEMS, "Cherry-pick (-x/-n switch, A/c/a action, q close)");
    case BRED_BAGIT_POPUP_HELP:
        RET_ITEMS(HELP_ITEMS, "Bagit Dispatch — s/u/S/U/k stage, n/p/TAB/1-4 nav, g refresh, $ log");
    default:
        if (out_count)
            *out_count = 0u;
        if (out_title)
            *out_title = "";
        return nullptr;
    }
#undef RET_ITEMS
}

static bool bagit_switch_get(const BredBagitState* bg, int id) {
    switch (id) {
    case BP_SW_COMMIT_ALL:
        return bg->flag_commit_all;
    case BP_SW_COMMIT_SIGNOFF:
        return bg->flag_commit_signoff;
    case BP_SW_COMMIT_NOVERIFY:
        return bg->flag_commit_no_verify;
    case BP_SW_BRANCH_FORCE:
        return bg->flag_branch_force;
    case BP_SW_PULL_REBASE:
        return bg->flag_pull_rebase;
    case BP_SW_PULL_FF_ONLY:
        return bg->flag_pull_ff_only;
    case BP_SW_PUSH_LEASE:
        return bg->flag_push_force_lease;
    case BP_SW_PUSH_SET_UP:
        return bg->flag_push_set_upstream;
    case BP_SW_PUSH_TAGS:
        return bg->flag_push_tags;
    case BP_SW_FETCH_PRUNE:
        return bg->flag_fetch_prune;
    case BP_SW_FETCH_TAGS:
        return bg->flag_fetch_tags;
    case BP_SW_LOG_GRAPH:
        return bg->flag_log_graph;
    case BP_SW_LOG_DECORATE:
        return bg->flag_log_decorate;
    case BP_SW_LOG_STAT:
        return bg->flag_log_stat;
    case BP_SW_DIFF_WS:
        return bg->flag_diff_ignore_ws;
    case BP_SW_DIFF_STAT:
        return bg->flag_diff_stat;
    case BP_SW_STASH_UNTRACKED:
        return bg->flag_stash_untracked;
    case BP_SW_STASH_KEEP_IDX:
        return bg->flag_stash_keep_index;
    case BP_SW_MERGE_NOFF:
        return bg->flag_merge_no_ff;
    case BP_SW_MERGE_SQUASH:
        return bg->flag_merge_squash;
    case BP_SW_CHERRY_ORIGIN:
        return bg->flag_cherry_origin;
    case BP_SW_CHERRY_NOCOMMIT:
        return bg->flag_cherry_no_commit;
    default:
        return false;
    }
}

static void bagit_switch_toggle(BredBagitState* bg, int id) {
    switch (id) {
    case BP_SW_COMMIT_ALL:
        bg->flag_commit_all = !bg->flag_commit_all;
        break;
    case BP_SW_COMMIT_SIGNOFF:
        bg->flag_commit_signoff = !bg->flag_commit_signoff;
        break;
    case BP_SW_COMMIT_NOVERIFY:
        bg->flag_commit_no_verify = !bg->flag_commit_no_verify;
        break;
    case BP_SW_BRANCH_FORCE:
        bg->flag_branch_force = !bg->flag_branch_force;
        break;
    case BP_SW_PULL_REBASE:
        bg->flag_pull_rebase = !bg->flag_pull_rebase;
        if (bg->flag_pull_rebase)
            bg->flag_pull_ff_only = false;
        break;
    case BP_SW_PULL_FF_ONLY:
        bg->flag_pull_ff_only = !bg->flag_pull_ff_only;
        if (bg->flag_pull_ff_only)
            bg->flag_pull_rebase = false;
        break;
    case BP_SW_PUSH_LEASE:
        bg->flag_push_force_lease = !bg->flag_push_force_lease;
        break;
    case BP_SW_PUSH_SET_UP:
        bg->flag_push_set_upstream = !bg->flag_push_set_upstream;
        break;
    case BP_SW_PUSH_TAGS:
        bg->flag_push_tags = !bg->flag_push_tags;
        break;
    case BP_SW_FETCH_PRUNE:
        bg->flag_fetch_prune = !bg->flag_fetch_prune;
        break;
    case BP_SW_FETCH_TAGS:
        bg->flag_fetch_tags = !bg->flag_fetch_tags;
        break;
    case BP_SW_LOG_GRAPH:
        bg->flag_log_graph = !bg->flag_log_graph;
        break;
    case BP_SW_LOG_DECORATE:
        bg->flag_log_decorate = !bg->flag_log_decorate;
        break;
    case BP_SW_LOG_STAT:
        bg->flag_log_stat = !bg->flag_log_stat;
        break;
    case BP_SW_DIFF_WS:
        bg->flag_diff_ignore_ws = !bg->flag_diff_ignore_ws;
        break;
    case BP_SW_DIFF_STAT:
        bg->flag_diff_stat = !bg->flag_diff_stat;
        break;
    case BP_SW_STASH_UNTRACKED:
        bg->flag_stash_untracked = !bg->flag_stash_untracked;
        break;
    case BP_SW_STASH_KEEP_IDX:
        bg->flag_stash_keep_index = !bg->flag_stash_keep_index;
        break;
    case BP_SW_MERGE_NOFF:
        bg->flag_merge_no_ff = !bg->flag_merge_no_ff;
        if (bg->flag_merge_no_ff)
            bg->flag_merge_squash = false;
        break;
    case BP_SW_MERGE_SQUASH:
        bg->flag_merge_squash = !bg->flag_merge_squash;
        if (bg->flag_merge_squash)
            bg->flag_merge_no_ff = false;
        break;
    case BP_SW_CHERRY_ORIGIN:
        bg->flag_cherry_origin = !bg->flag_cherry_origin;
        break;
    case BP_SW_CHERRY_NOCOMMIT:
        bg->flag_cherry_no_commit = !bg->flag_cherry_no_commit;
        break;
    default:
        break;
    }
}

static void bagit_exec_popup_action(BredEditor* ed, int id) {
    BredBagitState* bg = bred_bagit_ensure_state(ed);
    if (!bg)
        return;
    bg->popup                = BRED_BAGIT_POPUP_NONE;
    bg->popup_waiting_switch = false;
    switch (id) {
    case BP_ACT_COMMIT_NEW:
        (void)bred_bagit_commit_open(ed, BRED_BAGIT_COMMIT_NORMAL);
        break;
    case BP_ACT_COMMIT_AMEND:
        (void)bred_bagit_commit_open(ed, BRED_BAGIT_COMMIT_AMEND);
        break;
    case BP_ACT_COMMIT_EXTEND:
        (void)bred_bagit_commit_open(ed, BRED_BAGIT_COMMIT_EXTEND);
        break;
    case BP_ACT_COMMIT_REWORD:
        (void)bred_bagit_commit_open(ed, BRED_BAGIT_COMMIT_REWORD);
        break;
    case BP_ACT_BRANCH_CHECKOUT:
        bred_minibuffer_open(ed, BRED_MINI_BAGIT_BRANCH_CHECKOUT, "");
        break;
    case BP_ACT_BRANCH_CREATE:
        bred_minibuffer_open(ed, BRED_MINI_BAGIT_BRANCH_CREATE, "");
        break;
    case BP_ACT_BRANCH_NEW:
        bred_minibuffer_open(ed, BRED_MINI_BAGIT_BRANCH_NEW, "");
        break;
    case BP_ACT_BRANCH_DELETE:
        bred_minibuffer_open(ed, BRED_MINI_BAGIT_BRANCH_DELETE, "");
        break;
    case BP_ACT_BRANCH_RENAME:
        snprintf(bg->pending_branch_orig,
                 sizeof(bg->pending_branch_orig),
                 "%.127s",
                 bg->head_branch[0] ? bg->head_branch : "HEAD");
        bred_minibuffer_open(ed, BRED_MINI_BAGIT_BRANCH_RENAME, bg->pending_branch_orig);
        break;
    case BP_ACT_PULL_UPSTREAM:
        (void)bred_bagit_pull(ed, nullptr, nullptr);
        break;
    case BP_ACT_PULL_ELSEWHERE:
        bg->pending_remote_op = BRED_BAGIT_REMOTE_PULL;
        bred_minibuffer_open(ed, BRED_MINI_BAGIT_REMOTE_BRANCH, "");
        break;
    case BP_ACT_PUSH_UPSTREAM:
        (void)bred_bagit_push(ed, nullptr, nullptr);
        break;
    case BP_ACT_PUSH_ELSEWHERE:
        bg->pending_remote_op = BRED_BAGIT_REMOTE_PUSH;
        bred_minibuffer_open(ed, BRED_MINI_BAGIT_REMOTE_BRANCH, "");
        break;
    case BP_ACT_FETCH_ALL:
        (void)bred_bagit_fetch(ed, true);
        break;
    case BP_ACT_FETCH_ORIGIN:
        (void)bred_bagit_fetch(ed, false);
        break;
    case BP_ACT_LOG_CURRENT:
        (void)bred_bagit_show_log(ed, false, false);
        break;
    case BP_ACT_LOG_ALL:
        (void)bred_bagit_show_log(ed, true, false);
        break;
    case BP_ACT_LOG_ONELINE:
        (void)bred_bagit_show_log(ed, false, true);
        break;
    case BP_ACT_DIFF_UNSTAGED:
        (void)bred_bagit_show_diff(ed, "unstaged");
        break;
    case BP_ACT_DIFF_STAGED:
        (void)bred_bagit_show_diff(ed, "staged");
        break;
    case BP_ACT_DIFF_HEAD:
        (void)bred_bagit_show_diff(ed, "head");
        break;
    case BP_ACT_DIFF_RANGE:
        bred_minibuffer_open(ed, BRED_MINI_BAGIT_DIFF_RANGE, "HEAD~1..HEAD");
        break;
    case BP_ACT_STASH_PUSH:
        bred_minibuffer_open(ed, BRED_MINI_BAGIT_STASH_PUSH, "");
        break;
    case BP_ACT_STASH_INDEX:
        (void)bred_bagit_stash_push(ed, "", true);
        break;
    case BP_ACT_STASH_WORKTREE: {
        bool saved_u             = bg->flag_stash_untracked;
        bg->flag_stash_untracked = false;
        (void)bred_bagit_stash_push(ed, "", false);
        bg->flag_stash_untracked = saved_u;
        break;
    }
    case BP_ACT_STASH_POP: {
        const char* ref = "stash@{0}";
        BredPane*   ap  = bred_editor_active_pane(ed);
        if (ap && ap->cursor_line < bg->row_count && bg->rows[ap->cursor_line].kind == BRED_BAGIT_ROW_STASH &&
            bg->rows[ap->cursor_line].item_idx < bg->stash_count) {
            ref = bg->stashes[bg->rows[ap->cursor_line].item_idx].ref;
        }
        (void)bred_bagit_stash_apply_or_pop(ed, ref, true);
        break;
    }
    case BP_ACT_STASH_APPLY: {
        const char* ref = "stash@{0}";
        BredPane*   ap  = bred_editor_active_pane(ed);
        if (ap && ap->cursor_line < bg->row_count && bg->rows[ap->cursor_line].kind == BRED_BAGIT_ROW_STASH &&
            bg->rows[ap->cursor_line].item_idx < bg->stash_count) {
            ref = bg->stashes[bg->rows[ap->cursor_line].item_idx].ref;
        }
        (void)bred_bagit_stash_apply_or_pop(ed, ref, false);
        break;
    }
    case BP_ACT_STASH_DROP: {
        const char* ref = "stash@{0}";
        BredPane*   ap  = bred_editor_active_pane(ed);
        if (ap && ap->cursor_line < bg->row_count && bg->rows[ap->cursor_line].kind == BRED_BAGIT_ROW_STASH &&
            bg->rows[ap->cursor_line].item_idx < bg->stash_count) {
            ref = bg->stashes[bg->rows[ap->cursor_line].item_idx].ref;
        }
        (void)bred_bagit_request_stash_drop(ed, ref);
        break;
    }
    case BP_ACT_REBASE_ONTO:
        bred_minibuffer_open(ed, BRED_MINI_BAGIT_REBASE, "");
        break;
    case BP_ACT_REBASE_CONT:
        (void)bred_bagit_rebase_op(ed, "--continue");
        break;
    case BP_ACT_REBASE_ABORT:
        (void)bred_bagit_rebase_op(ed, "--abort");
        break;
    case BP_ACT_REBASE_SKIP:
        (void)bred_bagit_rebase_op(ed, "--skip");
        break;
    case BP_ACT_MERGE_REF:
        bred_minibuffer_open(ed, BRED_MINI_BAGIT_MERGE, "");
        break;
    case BP_ACT_MERGE_CONT:
        (void)bred_bagit_merge_continue(ed);
        break;
    case BP_ACT_MERGE_ABORT:
        (void)bred_bagit_merge_abort(ed);
        break;
    case BP_ACT_RESET_SOFT: {
        const char* init = "HEAD~1";
        BredPane*   ap   = bred_editor_active_pane(ed);
        if (ap && ap->cursor_line < bg->row_count && bg->rows[ap->cursor_line].kind == BRED_BAGIT_ROW_COMMIT &&
            bg->rows[ap->cursor_line].item_idx < bg->recent_count) {
            init = bg->recent[bg->rows[ap->cursor_line].item_idx].short_hash;
        }
        snprintf(bg->pending_reset_mode, sizeof(bg->pending_reset_mode), "--soft");
        bred_minibuffer_open(ed, BRED_MINI_BAGIT_RESET, init);
        break;
    }
    case BP_ACT_RESET_MIXED: {
        const char* init = "HEAD";
        BredPane*   ap   = bred_editor_active_pane(ed);
        if (ap && ap->cursor_line < bg->row_count && bg->rows[ap->cursor_line].kind == BRED_BAGIT_ROW_COMMIT &&
            bg->rows[ap->cursor_line].item_idx < bg->recent_count) {
            init = bg->recent[bg->rows[ap->cursor_line].item_idx].short_hash;
        }
        snprintf(bg->pending_reset_mode, sizeof(bg->pending_reset_mode), "--mixed");
        bred_minibuffer_open(ed, BRED_MINI_BAGIT_RESET, init);
        break;
    }
    case BP_ACT_RESET_HARD: {
        const char* init = "HEAD";
        BredPane*   ap   = bred_editor_active_pane(ed);
        if (ap && ap->cursor_line < bg->row_count && bg->rows[ap->cursor_line].kind == BRED_BAGIT_ROW_COMMIT &&
            bg->rows[ap->cursor_line].item_idx < bg->recent_count) {
            init = bg->recent[bg->rows[ap->cursor_line].item_idx].short_hash;
        }
        snprintf(bg->pending_reset_mode, sizeof(bg->pending_reset_mode), "--hard");
        bred_minibuffer_open(ed, BRED_MINI_BAGIT_RESET, init);
        break;
    }
    case BP_ACT_CHERRY_PICK: {
        const char* init = "";
        BredPane*   ap   = bred_editor_active_pane(ed);
        if (ap && ap->cursor_line < bg->row_count && bg->rows[ap->cursor_line].kind == BRED_BAGIT_ROW_COMMIT &&
            bg->rows[ap->cursor_line].item_idx < bg->recent_count) {
            init = bg->recent[bg->rows[ap->cursor_line].item_idx].short_hash;
        }
        bred_minibuffer_open(ed, BRED_MINI_BAGIT_CHERRY_PICK, init);
        break;
    }
    case BP_ACT_CHERRY_CONT:
        (void)bred_bagit_cherry_pick_op(ed, "--continue");
        break;
    case BP_ACT_CHERRY_ABORT:
        (void)bred_bagit_cherry_pick_op(ed, "--abort");
        break;
    case BP_ACT_HELP_COMMIT:
        bg->popup = BRED_BAGIT_POPUP_COMMIT;
        break;
    case BP_ACT_HELP_BRANCH:
        bg->popup = BRED_BAGIT_POPUP_BRANCH;
        break;
    case BP_ACT_HELP_PULL:
        bg->popup = BRED_BAGIT_POPUP_PULL;
        break;
    case BP_ACT_HELP_PUSH:
        bg->popup = BRED_BAGIT_POPUP_PUSH;
        break;
    case BP_ACT_HELP_FETCH:
        bg->popup = BRED_BAGIT_POPUP_FETCH;
        break;
    case BP_ACT_HELP_LOG:
        bg->popup = BRED_BAGIT_POPUP_LOG;
        break;
    case BP_ACT_HELP_DIFF:
        bg->popup = BRED_BAGIT_POPUP_DIFF;
        break;
    case BP_ACT_HELP_STASH:
        bg->popup = BRED_BAGIT_POPUP_STASH;
        break;
    case BP_ACT_HELP_REBASE:
        bg->popup = BRED_BAGIT_POPUP_REBASE;
        break;
    case BP_ACT_HELP_MERGE:
        bg->popup = BRED_BAGIT_POPUP_MERGE;
        break;
    case BP_ACT_HELP_RESET:
        bg->popup = BRED_BAGIT_POPUP_RESET;
        break;
    case BP_ACT_HELP_CHERRY:
        bg->popup = BRED_BAGIT_POPUP_CHERRY;
        break;
    default:
        break;
    }
}

/* ── Shared Geometry Helpers (single source of truth for render + mouse) ───── */

bool bred_bagit_popup_active(const BredEditor* ed) {
    return ed && ed->bagit && ed->bagit->popup != BRED_BAGIT_POPUP_NONE;
}

float bred_bagit_top_bar_height(const BredEditor* ed, const BredBuffer* buf) {
    (void)ed;
    if (!buf)
        return 0.0f;
    if (buf->kind == BRED_BUF_BAGIT || buf->kind == BRED_BUF_BAGIT_COMMIT)
        return BRED_BAGIT_TOP_BAR_H;
    return 0.0f;
}

bool bred_bagit_toolbar_button_rect(
    const BredEditor* ed, const BredPane* pane, int idx, KmRect* out_rect, const char** out_label) {
    static const char* const LABELS[BRED_BAGIT_TB_COUNT] = {
        "Refresh",
        "Stage All",
        "Commit",
        "Pull",
        "Push",
        "Branch",
        "Log",
        "Stash",
    };
    if (!ed || !pane || idx < 0 || idx >= BRED_BAGIT_TB_COUNT)
        return false;
    float x = pane->rect.x + 6.0f;
    float y = pane->rect.y + 4.0f;
    for (int i = 0; i < BRED_BAGIT_TB_COUNT; ++i) {
        float w = bagit_text_w(ed, LABELS[i]) + 12.0f;
        if (w < 38.0f)
            w = 38.0f;
        if (x + w > pane->rect.x + pane->rect.w - 4.0f)
            return false;
        if (i == idx) {
            if (out_rect)
                *out_rect = (KmRect){x, y, w, BRED_BAGIT_TOP_BAR_H - 8.0f};
            if (out_label)
                *out_label = LABELS[i];
            return true;
        }
        x += w + 4.0f;
    }
    return false;
}

bool bred_bagit_commit_bar_button_rect(
    const BredEditor* ed, const BredPane* pane, int idx, KmRect* out_rect, const char** out_label) {
    static const char* const LABELS[5] = {
        "Commit (C-c C-c)",
        "Abort (C-c C-k)",
        "-a",
        "-s",
        "--no-verify",
    };
    if (!ed || !pane || idx < 0 || idx >= 5)
        return false;
    float x = pane->rect.x + 6.0f;
    float y = pane->rect.y + 4.0f;
    for (int i = 0; i < 5; ++i) {
        float w = bagit_text_w(ed, LABELS[i]) + 12.0f;
        if (i == 1)
            x += 4.0f;
        if (i == 2)
            x += 8.0f;
        if (x + w > pane->rect.x + pane->rect.w - 4.0f)
            return false;
        if (i == idx) {
            if (out_rect)
                *out_rect = (KmRect){x, y, w, BRED_BAGIT_TOP_BAR_H - 8.0f};
            if (out_label)
                *out_label = LABELS[i];
            return true;
        }
        x += w + 4.0f;
    }
    return false;
}

typedef struct {
    const char* label;
    int         op;
} BagitRowAction;

enum {
    BRA_STAGE = 1,
    BRA_UNSTAGE,
    BRA_DISCARD,
    BRA_OPEN,
    BRA_POP,
    BRA_APPLY,
    BRA_DROP,
    BRA_SHOW,
};

static size_t bagit_row_actions_for(const BredBagitState* bg, size_t line_idx, BagitRowAction out[4]) {
    if (!bg || line_idx >= bg->row_count)
        return 0u;
    const BredBagitRow* r = &bg->rows[line_idx];
    if (r->kind == BRED_BAGIT_ROW_FILE || r->kind == BRED_BAGIT_ROW_HUNK) {
        if (r->section == BRED_BAGIT_SEC_UNTRACKED || r->section == BRED_BAGIT_SEC_UNSTAGED) {
            out[0] = (BagitRowAction){"Stage", BRA_STAGE};
            out[1] = (BagitRowAction){"Discard", BRA_DISCARD};
            out[2] = (BagitRowAction){"Open", BRA_OPEN};
            return 3u;
        }
        if (r->section == BRED_BAGIT_SEC_STAGED) {
            out[0] = (BagitRowAction){"Unstage", BRA_UNSTAGE};
            out[1] = (BagitRowAction){"Open", BRA_OPEN};
            return 2u;
        }
    } else if (r->kind == BRED_BAGIT_ROW_STASH) {
        out[0] = (BagitRowAction){"Pop", BRA_POP};
        out[1] = (BagitRowAction){"Apply", BRA_APPLY};
        out[2] = (BagitRowAction){"Drop", BRA_DROP};
        return 3u;
    } else if (r->kind == BRED_BAGIT_ROW_COMMIT) {
        out[0] = (BagitRowAction){"Show", BRA_SHOW};
        return 1u;
    }
    return 0u;
}

size_t bred_bagit_row_action_count(const BredBagitState* bg, size_t line_idx) {
    BagitRowAction tmp[4];
    return bagit_row_actions_for(bg, line_idx, tmp);
}

bool bred_bagit_row_action_rect(const BredEditor* ed,
                                const BredPane*   pane,
                                size_t            line_idx,
                                size_t            action_idx,
                                KmRect*           out_rect,
                                const char**      out_label) {
    if (!ed || !ed->bagit || !pane)
        return false;
    BagitRowAction acts[4];
    size_t         cnt = bagit_row_actions_for(ed->bagit, line_idx, acts);
    if (action_idx >= cnt)
        return false;
    if (line_idx < pane->scroll_line)
        return false;
    float line_h = 18.0f, modeline_h = 22.0f;
    bagit_metrics(ed, nullptr, &line_h, nullptr, &modeline_h, nullptr);
    size_t vis_row = line_idx - pane->scroll_line;
    float  text_y  = pane->rect.y + BRED_BAGIT_TOP_BAR_H + 4.0f;
    float  ly      = text_y + (float)vis_row * line_h;
    if (ly + line_h > pane->rect.y + pane->rect.h - modeline_h + 2.0f)
        return false;

    float right_x = pane->rect.x + pane->rect.w - BRED_BAGIT_SB_W - 8.0f;
    float pill_y  = ly + (line_h - BRED_BAGIT_PILL_H) * 0.5f;
    if (pill_y < pane->rect.y + BRED_BAGIT_TOP_BAR_H)
        pill_y = pane->rect.y + BRED_BAGIT_TOP_BAR_H;
    for (size_t i = cnt; i > 0u; --i) {
        size_t idx = i - 1u;
        float  pw  = bagit_text_w(ed, acts[idx].label) + BRED_BAGIT_PILL_PAD_X * 2.0f;
        right_x -= pw;
        if (idx == action_idx) {
            if (right_x < pane->rect.x + BRED_BAGIT_CHEVRON_GUT_W + 40.0f)
                return false;
            if (out_rect)
                *out_rect = (KmRect){right_x, pill_y, pw, BRED_BAGIT_PILL_H};
            if (out_label)
                *out_label = acts[idx].label;
            return true;
        }
        right_x -= BRED_BAGIT_PILL_GAP;
    }
    return false;
}

static KmRect bagit_compute_popup_bounds(const BredEditor* ed, KmRect bounds, float echo_h) {
    size_t                count = 0u;
    const BagitPopupItem* items =
        bagit_popup_items(ed->bagit ? ed->bagit->popup : BRED_BAGIT_POPUP_NONE, &count, nullptr);
    size_t sw_cnt = 0u, act_cnt = 0u;
    for (size_t i = 0u; i < count; ++i) {
        if (items[i].is_switch)
            sw_cnt++;
        else
            act_cnt++;
    }
    float  row_h    = 22.0f;
    float  hdr_h    = 26.0f;
    float  pad      = 10.0f;
    size_t act_rows = (act_cnt + 2u) / 3u;
    size_t rows     = (sw_cnt > 0u ? 1u : 0u) + act_rows;
    if (rows < 1u)
        rows = 1u;
    float ph = hdr_h + (float)rows * row_h + pad * 2.0f;
    float py = bounds.y + bounds.h - echo_h - ph;
    if (py < bounds.y)
        py = bounds.y;
    return (KmRect){bounds.x, py, bounds.w, ph};
}

size_t bred_bagit_popup_item_count(const BredEditor* ed) {
    if (!ed || !ed->bagit || ed->bagit->popup == BRED_BAGIT_POPUP_NONE)
        return 0u;
    size_t cnt = 0u;
    (void)bagit_popup_items(ed->bagit->popup, &cnt, nullptr);
    return cnt;
}

bool bred_bagit_popup_item_rect(const BredEditor* ed,
                                size_t            idx,
                                KmRect*           out_rect,
                                const char**      out_label,
                                bool*             out_is_switch,
                                bool*             out_switch_on) {
    if (!ed || !ed->bagit || ed->bagit->popup == BRED_BAGIT_POPUP_NONE)
        return false;
    size_t                cnt   = 0u;
    const BagitPopupItem* items = bagit_popup_items(ed->bagit->popup, &cnt, nullptr);
    if (!items || idx >= cnt)
        return false;

    KmRect pop = ed->bagit->popup_rect;
    if (pop.w <= 0.0f || pop.h <= 0.0f) {
        KmRect        bounds = ed->has_viewport_bounds ? ed->viewport_bounds
                                                       : (KmRect){0.0f,
                                                                  0.0f,
                                                                  ed->engine ? (float)ed->engine->width : 900.0f,
                                                                  ed->engine ? (float)ed->engine->height : 600.0f};
        const KmFont* ttf = (ed->font_id != 0u && ed->engine) ? km_font_get(&ed->engine->fonts, ed->font_id) : nullptr;
        float         echo_h = (ttf && ttf->line_height > 20.0f) ? ttf->line_height + 6.0f : 24.0f;
        pop                  = bagit_compute_popup_bounds(ed, bounds, echo_h);
    }

    float pad    = 10.0f;
    float hdr_h  = 26.0f;
    float row_h  = 22.0f;
    bool  has_sw = false;
    for (size_t i = 0u; i < cnt; ++i) {
        if (items[i].is_switch) {
            has_sw = true;
            break;
        }
    }

    const BagitPopupItem* it = &items[idx];
    if (it->is_switch) {
        float sx = pop.x + pad;
        float sy = pop.y + hdr_h + 4.0f;
        for (size_t i = 0u; i < cnt; ++i) {
            if (!items[i].is_switch)
                continue;
            char txt[96];
            snprintf(txt, sizeof(txt), "[%s] %s", items[i].key_label, items[i].label);
            float w = bagit_text_w(ed, txt) + 14.0f;
            if (i == idx) {
                if (out_rect)
                    *out_rect = (KmRect){sx, sy, w, row_h - 2.0f};
                if (out_label)
                    *out_label = items[i].label;
                if (out_is_switch)
                    *out_is_switch = true;
                if (out_switch_on)
                    *out_switch_on = bagit_switch_get(ed->bagit, items[i].id);
                return true;
            }
            sx += w + 8.0f;
        }
        return false;
    }

    size_t act_i = 0u;
    for (size_t i = 0u; i < idx; ++i) {
        if (!items[i].is_switch)
            act_i++;
    }
    size_t col   = act_i % 3u;
    size_t row   = act_i / 3u;
    float  col_w = (pop.w - pad * 2.0f) / 3.0f;
    float  ax    = pop.x + pad + (float)col * col_w;
    float  ay    = pop.y + hdr_h + 4.0f + (has_sw ? row_h : 0.0f) + (float)row * row_h;
    if (out_rect)
        *out_rect = (KmRect){ax, ay, col_w - 8.0f, row_h - 2.0f};
    if (out_label)
        *out_label = it->label;
    if (out_is_switch)
        *out_is_switch = false;
    if (out_switch_on)
        *out_switch_on = false;
    return true;
}

/* ── Rendering ──────────────────────────────────────────────────────────────── */

void bred_bagit_view_line_color(
    const BredTheme* th, const char* line, size_t len, KmColor* out_fg, bool* out_has_bg, KmColor* out_bg) {
    *out_fg     = th->fg;
    *out_has_bg = false;
    *out_bg     = th->bg;
    if (!line || len == 0u)
        return;
    if (strncmp(line, "+++ ", 4) == 0 || strncmp(line, "--- ", 4) == 0 || strncmp(line, "diff --git ", 11) == 0 ||
        strncmp(line, "index ", 6) == 0) {
        *out_fg = th->accent;
        return;
    }
    if (line[0] == '+' && !(len >= 3u && line[1] == '+' && line[2] == '+')) {
        *out_fg     = km_color_rgb(122, 224, 152);
        *out_has_bg = true;
        *out_bg     = km_color_lerp(th->bg, km_color_rgb(40, 120, 65), 0.22f);
        return;
    }
    if (line[0] == '-' && !(len >= 3u && line[1] == '-' && line[2] == '-')) {
        *out_fg     = km_color_rgb(245, 122, 126);
        *out_has_bg = true;
        *out_bg     = km_color_lerp(th->bg, km_color_rgb(150, 45, 50), 0.22f);
        return;
    }
    if (len >= 3u && strncmp(line, "@@ ", 3) == 0) {
        *out_fg     = km_color_rgb(112, 196, 255);
        *out_has_bg = true;
        *out_bg     = km_color_lerp(th->bg, km_color_rgb(46, 98, 148), 0.25f);
        return;
    }
    if (len >= 6u && (strncmp(line, "Bagit ", 6) == 0 || strncmp(line, "commit ", 7) == 0 || line[0] == '$')) {
        *out_fg = th->accent;
        return;
    }
}

void bred_bagit_render_commit_bar(
    BredEditor* ed, KmDrawList* dl, const BredTheme* th, const BredPane* pane, KmRect bar_rect) {
    if (!ed || !dl || !th || !pane)
        return;
    BredBagitState* bg = ed->bagit;
    km_draw_push_clip(dl, bar_rect);
    km_draw_rect(dl, bar_rect, th->modeline_inactive_bg);
    km_draw_rect(dl, (KmRect){bar_rect.x, bar_rect.y + bar_rect.h - 1.0f, bar_rect.w, 1.0f}, th->border);
    float text_h = (ed->font_id != 0u && ed->engine && km_font_get(&ed->engine->fonts, ed->font_id))
                       ? km_font_get(&ed->engine->fonts, ed->font_id)->line_height
                       : 12.0f;
    for (int i = 0; i < 5; ++i) {
        KmRect      br  = {0};
        const char* lbl = nullptr;
        if (!bred_bagit_commit_bar_button_rect(ed, pane, i, &br, &lbl))
            continue;
        bool    on   = (bg && ((i == 2 && bg->flag_commit_all) || (i == 3 && bg->flag_commit_signoff) ||
                               (i == 4 && bg->flag_commit_no_verify)));
        KmColor fill = (i == 0) ? km_color_lerp(th->modeline_inactive_bg, km_color_rgb(60, 170, 96), 0.35f)
                                : (on ? km_color_lerp(th->modeline_inactive_bg, th->accent, 0.35f) : th->bg);
        km_draw_rect(dl, br, fill);
        km_draw_rect_lines(dl, br, 1.0f, on || i == 0 ? th->accent : th->border);
        float tx = br.x + 6.0f;
        float ty = br.y + (br.h - text_h) * 0.5f;
        bagit_draw_text(ed, dl, lbl, tx, ty, 1.0f, on || i == 0 ? th->fg : th->gutter_fg);
    }
    km_draw_pop_clip(dl);
}

void bred_bagit_render_pane(BredEditor* ed, KmDrawList* dl, const BredTheme* th, size_t pane_idx, KmRect rect) {
    if (!ed || !dl || !th || pane_idx >= ed->pane_count)
        return;
    BredPane*       pane   = &ed->panes[pane_idx];
    size_t          b_idx  = pane->buffer_idx < ed->buffer_count ? pane->buffer_idx : 0u;
    BredBuffer*     buf    = &ed->buffers[b_idx];
    BredBagitState* bg     = ed->bagit;
    bool            active = (pane_idx == ed->active_pane);
    bred_pane_clamp_cursor(buf, pane);

    float char_w = 10.0f, line_h = 18.0f, glyph_h = 14.0f, modeline_h = 22.0f, scale = 2.0f;
    bagit_metrics(ed, &char_w, &line_h, &glyph_h, &modeline_h, &scale);
    (void)char_w;
    (void)glyph_h;

    KmRect bar_r  = {rect.x, rect.y, rect.w, BRED_BAGIT_TOP_BAR_H};
    KmRect body_r = {rect.x,
                     rect.y + BRED_BAGIT_TOP_BAR_H,
                     rect.w,
                     rect.h > modeline_h + BRED_BAGIT_TOP_BAR_H ? (rect.h - modeline_h - BRED_BAGIT_TOP_BAR_H)
                                                                : line_h};
    KmRect ml_r   = {rect.x, rect.y + rect.h - modeline_h, rect.w, modeline_h};

    size_t vis_lines = (size_t)(body_r.h / line_h);
    if (vis_lines < 1u)
        vis_lines = 1u;
    pane->visible_lines = vis_lines;
    pane->gutter_w      = BRED_BAGIT_CHEVRON_GUT_W;

    if (active && pane->ensure_cursor_visible) {
        if (pane->cursor_line < pane->scroll_line)
            pane->scroll_line = pane->cursor_line;
        if (pane->cursor_line >= pane->scroll_line + vis_lines)
            pane->scroll_line = pane->cursor_line - vis_lines + 1u;
        pane->ensure_cursor_visible = false;
    }

    /* Top toolbar */
    km_draw_push_clip(dl, bar_r);
    km_draw_rect(dl, bar_r, th->modeline_inactive_bg);
    km_draw_rect(dl, (KmRect){bar_r.x, bar_r.y + bar_r.h - 1.0f, bar_r.w, 1.0f}, th->border);
    float text_h = (ed->font_id != 0u && ed->engine && km_font_get(&ed->engine->fonts, ed->font_id))
                       ? km_font_get(&ed->engine->fonts, ed->font_id)->line_height
                       : 12.0f;
    float last_x = bar_r.x + 6.0f;
    for (int i = 0; i < BRED_BAGIT_TB_COUNT; ++i) {
        KmRect      br  = {0};
        const char* lbl = nullptr;
        if (!bred_bagit_toolbar_button_rect(ed, pane, i, &br, &lbl))
            continue;
        bool hov = (bg && bg->hover_toolbar_btn == i);
        km_draw_rect(dl, br, hov ? th->region_bg : th->bg);
        km_draw_rect_lines(dl, br, 1.0f, hov ? th->accent : th->border);
        bagit_draw_text(ed, dl, lbl, br.x + 6.0f, br.y + (br.h - text_h) * 0.5f, 1.0f, th->fg);
        last_x = br.x + br.w + 8.0f;
    }
    if (bred_bagit_is_running(ed) && last_x + 70.0f < bar_r.x + bar_r.w) {
        bagit_draw_text(ed, dl, "[Running...]", last_x, bar_r.y + (bar_r.h - text_h) * 0.5f, 1.0f, th->accent);
    }
    km_draw_pop_clip(dl);

    /* Body & chevron gutter */
    km_draw_rect(dl, body_r, active ? th->bg : th->bg_inactive);
    km_draw_rect(dl, (KmRect){body_r.x, body_r.y, BRED_BAGIT_CHEVRON_GUT_W, body_r.h}, th->gutter_bg);

    size_t rl0 = 0u, rc0 = 0u, rl1 = 0u, rc1 = 0u;
    bool   has_reg = bred_pane_ordered_region(pane, &rl0, &rc0, &rl1, &rc1);
    (void)rc0;
    (void)rc1;

    km_draw_push_clip(dl, body_r);
    size_t vis_row = 0u;
    for (size_t li = pane->scroll_line; li < buf->line_count && vis_row < vis_lines; ++li, ++vis_row) {
        float               ly  = body_r.y + 4.0f + (float)vis_row * line_h;
        const BredLine*     ln  = &buf->lines[li];
        const BredBagitRow* row = (bg && li < bg->row_count) ? &bg->rows[li] : nullptr;

        bool is_cursor = active && (li == pane->cursor_line);
        bool in_region = has_reg && li >= rl0 && li <= rl1;
        if (in_region) {
            km_draw_rect(
                dl,
                (KmRect){body_r.x + BRED_BAGIT_CHEVRON_GUT_W, ly - 1.0f, body_r.w - BRED_BAGIT_CHEVRON_GUT_W, line_h},
                th->region_bg);
        } else if (is_cursor) {
            km_draw_rect(
                dl,
                (KmRect){body_r.x + BRED_BAGIT_CHEVRON_GUT_W, ly - 1.0f, body_r.w - BRED_BAGIT_CHEVRON_GUT_W, line_h},
                km_color_lerp(th->bg, th->accent, 0.14f));
        }

        KmColor fg = th->fg;
        if (row) {
            if (row->kind == BRED_BAGIT_ROW_SECTION) {
                fg = th->accent;
            } else if (row->kind == BRED_BAGIT_ROW_HEADER) {
                fg = (strncmp(ln->text, "State:", 6) == 0) ? km_color_rgb(245, 196, 92) : th->fg;
            } else if (row->kind == BRED_BAGIT_ROW_HUNK) {
                fg = km_color_rgb(112, 196, 255);
                if (!in_region && !is_cursor) {
                    km_draw_rect(dl,
                                 (KmRect){body_r.x + BRED_BAGIT_CHEVRON_GUT_W,
                                          ly - 1.0f,
                                          body_r.w - BRED_BAGIT_CHEVRON_GUT_W,
                                          line_h},
                                 km_color_lerp(th->bg, km_color_rgb(46, 98, 148), 0.20f));
                }
            } else if (row->kind == BRED_BAGIT_ROW_DIFF_LINE) {
                if (row->diff_kind == BRED_BAGIT_DIFF_ADD) {
                    fg = km_color_rgb(122, 224, 152);
                    if (!in_region && !is_cursor) {
                        km_draw_rect(dl,
                                     (KmRect){body_r.x + BRED_BAGIT_CHEVRON_GUT_W,
                                              ly - 1.0f,
                                              body_r.w - BRED_BAGIT_CHEVRON_GUT_W,
                                              line_h},
                                     km_color_lerp(th->bg, km_color_rgb(40, 120, 65), 0.20f));
                    }
                } else if (row->diff_kind == BRED_BAGIT_DIFF_DEL) {
                    fg = km_color_rgb(245, 122, 126);
                    if (!in_region && !is_cursor) {
                        km_draw_rect(dl,
                                     (KmRect){body_r.x + BRED_BAGIT_CHEVRON_GUT_W,
                                              ly - 1.0f,
                                              body_r.w - BRED_BAGIT_CHEVRON_GUT_W,
                                              line_h},
                                     km_color_lerp(th->bg, km_color_rgb(150, 45, 50), 0.20f));
                    }
                } else {
                    fg = th->gutter_fg;
                }
            } else if (row->kind == BRED_BAGIT_ROW_FILE) {
                size_t                    fc    = 0u;
                const BredBagitFileEntry* files = bred_bagit_section_files(bg, row->section, &fc);
                if (files && row->item_idx < fc) {
                    const char* sc = files[row->item_idx].status_code;
                    if (strcmp(sc, "modified") == 0)
                        fg = km_color_rgb(242, 200, 102);
                    else if (strcmp(sc, "new file") == 0 || strcmp(sc, "untracked") == 0)
                        fg = km_color_rgb(122, 224, 152);
                    else if (strcmp(sc, "deleted") == 0 || strcmp(sc, "unmerged") == 0)
                        fg = km_color_rgb(245, 122, 126);
                    else if (strcmp(sc, "renamed") == 0)
                        fg = km_color_rgb(112, 196, 255);
                }
            } else if (row->kind == BRED_BAGIT_ROW_COMMIT) {
                fg = km_color_lerp(th->fg, th->gutter_fg, 0.20f);
            } else if (row->kind == BRED_BAGIT_ROW_STASH) {
                fg = km_color_rgb(196, 160, 255);
            }

            if (row->foldable) {
                float   cx   = body_r.x + 12.0f;
                float   cy   = ly + text_h * 0.5f;
                KmColor ccol = is_cursor ? th->accent : th->gutter_fg;
                if (row->folded) {
                    km_draw_triangle(dl, cx - 3.0f, cy - 4.0f, cx + 4.0f, cy, cx - 3.0f, cy + 4.0f, ccol);
                } else {
                    km_draw_triangle(dl, cx - 4.0f, cy - 3.0f, cx + 4.0f, cy - 3.0f, cx, cy + 4.0f, ccol);
                }
            }
        }

        float text_x = body_r.x + BRED_BAGIT_CHEVRON_GUT_W + 6.0f;
        bagit_draw_text_n(ed, dl, ln->text, ln->len, text_x, ly, scale, fg);

        /* Right-aligned inline row action pills */
        size_t acnt = bred_bagit_row_action_count(bg, li);
        for (size_t a = 0u; a < acnt; ++a) {
            KmRect      pr  = {0};
            const char* lbl = nullptr;
            if (!bred_bagit_row_action_rect(ed, pane, li, a, &pr, &lbl))
                continue;
            bool hov = (bg && bg->hover_row == li && bg->hover_row_action == (int)a);
            km_draw_rect(dl, pr, hov ? th->accent : th->modeline_inactive_bg);
            km_draw_rect_lines(dl, pr, 1.0f, hov ? th->accent : th->border);
            bagit_draw_text(
                ed, dl, lbl, pr.x + BRED_BAGIT_PILL_PAD_X, pr.y + (pr.h - text_h) * 0.5f, 1.0f, hov ? th->bg : th->fg);
        }
    }
    km_draw_pop_clip(dl);

    /* Scrollbar */
    if (buf->line_count > vis_lines) {
        KmRect track = {body_r.x + body_r.w - BRED_BAGIT_SB_W, body_r.y, BRED_BAGIT_SB_W, body_r.h};
        km_draw_rect(dl, track, th->scrollbar_bg);
        float thumb_h = body_r.h * ((float)vis_lines / (float)buf->line_count);
        if (thumb_h < 16.0f)
            thumb_h = 16.0f;
        size_t max_scroll = buf->line_count - vis_lines;
        float  frac       = max_scroll > 0u ? (float)pane->scroll_line / (float)max_scroll : 0.0f;
        if (frac > 1.0f)
            frac = 1.0f;
        km_draw_rect(dl,
                     (KmRect){track.x + 1.0f, body_r.y + (body_r.h - thumb_h) * frac, BRED_BAGIT_SB_W - 2.0f, thumb_h},
                     th->scrollbar_fg);
    }

    /* Modeline */
    km_draw_push_clip(dl, ml_r);
    km_draw_rect(dl, ml_r, active ? th->modeline_active_bg : th->modeline_inactive_bg);
    char status[256];
    snprintf(status,
             sizeof(status),
             "-uu-%%- *bagit*  L%zu  (%s)  %.80s",
             pane->cursor_line + 1u,
             bred_bagit_is_running(ed) ? "Bagit:run" : "Bagit",
             (bg && bg->head_branch[0]) ? bg->head_branch : "");
    bagit_draw_text(ed, dl, status, ml_r.x + 8.0f, ml_r.y + 4.0f, scale, th->modeline_fg);
    km_draw_pop_clip(dl);

    km_draw_rect_lines(dl, rect, 1.0f, active ? th->accent : th->border);
}

void bred_bagit_render_popup(BredEditor* ed, KmDrawList* dl, const BredTheme* th, KmRect bounds, float echo_h) {
    if (!ed || !ed->bagit || !dl || !th || ed->bagit->popup == BRED_BAGIT_POPUP_NONE)
        return;
    BredBagitState*       bg    = ed->bagit;
    size_t                count = 0u;
    const char*           title = "";
    const BagitPopupItem* items = bagit_popup_items(bg->popup, &count, &title);
    if (!items)
        return;

    KmRect pop     = bagit_compute_popup_bounds(ed, bounds, echo_h);
    bg->popup_rect = pop;

    km_draw_push_clip(dl, pop);
    km_draw_rect(dl, pop, th->modeline_inactive_bg);
    km_draw_rect_lines(dl, pop, 1.5f, th->accent);
    km_draw_rect(dl, (KmRect){pop.x, pop.y, pop.w, 24.0f}, th->gutter_bg);

    float text_h = (ed->font_id != 0u && ed->engine && km_font_get(&ed->engine->fonts, ed->font_id))
                       ? km_font_get(&ed->engine->fonts, ed->font_id)->line_height
                       : 12.0f;
    bagit_draw_text(ed, dl, title, pop.x + 10.0f, pop.y + (24.0f - text_h) * 0.5f, 1.0f, th->accent);

    for (size_t i = 0u; i < count; ++i) {
        KmRect      ir    = {0};
        const char* lbl   = nullptr;
        bool        is_sw = false, sw_on = false;
        if (!bred_bagit_popup_item_rect(ed, i, &ir, &lbl, &is_sw, &sw_on))
            continue;
        bool hov = (bg->hover_popup_item == (int)i);
        if (is_sw) {
            KmColor bgc = sw_on ? km_color_lerp(th->bg, th->accent, 0.35f) : (hov ? th->region_bg : th->bg);
            km_draw_rect(dl, ir, bgc);
            km_draw_rect_lines(dl, ir, 1.0f, sw_on ? th->accent : th->border);
            char txt[96];
            snprintf(txt, sizeof(txt), "[%s] %s", items[i].key_label, items[i].label);
            bagit_draw_text(
                ed, dl, txt, ir.x + 6.0f, ir.y + (ir.h - text_h) * 0.5f, 1.0f, sw_on ? th->fg : th->gutter_fg);
        } else {
            if (hov)
                km_draw_rect(dl, ir, th->region_bg);
            float kw = bagit_text_w(ed, items[i].key_label);
            bagit_draw_text(ed, dl, items[i].key_label, ir.x + 4.0f, ir.y + (ir.h - text_h) * 0.5f, 1.0f, th->accent);
            bagit_draw_text(ed, dl, lbl, ir.x + kw + 12.0f, ir.y + (ir.h - text_h) * 0.5f, 1.0f, th->fg);
        }
    }
    km_draw_pop_clip(dl);
}

/* ── Mouse Controls ─────────────────────────────────────────────────────────── */

bool bred_bagit_popup_handle_mouse(BredEditor* ed, const KmInputState* input) {
    if (!ed || !ed->bagit || !input || ed->bagit->popup == BRED_BAGIT_POPUP_NONE)
        return false;
    BredBagitState* bg = ed->bagit;
    float           mx = input->mouse_x, my = input->mouse_y;

    bg->hover_popup_item = -1;
    size_t count         = bred_bagit_popup_item_count(ed);
    for (size_t i = 0u; i < count; ++i) {
        KmRect ir = {0};
        if (bred_bagit_popup_item_rect(ed, i, &ir, nullptr, nullptr, nullptr) && bagit_rect_contains(ir, mx, my)) {
            bg->hover_popup_item = (int)i;
            break;
        }
    }

    if (input->mouse_pressed[KM_MOUSE_LEFT]) {
        const BagitPopupItem* items = bagit_popup_items(bg->popup, &count, nullptr);
        if (bg->hover_popup_item >= 0 && (size_t)bg->hover_popup_item < count && items) {
            const BagitPopupItem* it = &items[bg->hover_popup_item];
            if (it->is_switch)
                bagit_switch_toggle(bg, it->id);
            else
                bagit_exec_popup_action(ed, it->id);
            return true;
        }
        if (!bagit_rect_contains(bg->popup_rect, mx, my)) {
            bg->popup                = BRED_BAGIT_POPUP_NONE;
            bg->popup_waiting_switch = false;
            return true;
        }
        return true;
    }
    return false;
}

static void bagit_exec_row_action(BredEditor* ed, size_t line_idx, int op) {
    BredBagitState* bg = ed->bagit;
    if (!bg || line_idx >= bg->row_count)
        return;
    const BredBagitRow* r = &bg->rows[line_idx];
    switch (op) {
    case BRA_STAGE:
        (void)bred_bagit_stage_row(ed, line_idx, false, line_idx, line_idx);
        break;
    case BRA_UNSTAGE:
        (void)bred_bagit_unstage_row(ed, line_idx, false, line_idx, line_idx);
        break;
    case BRA_DISCARD:
        (void)bred_bagit_request_discard_row(ed, line_idx);
        break;
    case BRA_OPEN:
        (void)bred_bagit_visit_row(ed, line_idx, true);
        break;
    case BRA_POP:
        if (r->item_idx < bg->stash_count)
            (void)bred_bagit_stash_apply_or_pop(ed, bg->stashes[r->item_idx].ref, true);
        break;
    case BRA_APPLY:
        if (r->item_idx < bg->stash_count)
            (void)bred_bagit_stash_apply_or_pop(ed, bg->stashes[r->item_idx].ref, false);
        break;
    case BRA_DROP:
        if (r->item_idx < bg->stash_count)
            (void)bred_bagit_request_stash_drop(ed, bg->stashes[r->item_idx].ref);
        break;
    case BRA_SHOW:
        if (r->item_idx < bg->recent_count)
            (void)bred_bagit_show_commit(ed, bg->recent[r->item_idx].short_hash);
        break;
    default:
        break;
    }
}

bool bred_bagit_pane_handle_mouse(BredEditor* ed, const KmInputState* input) {
    if (!ed || !input)
        return false;
    float mx = input->mouse_x, my = input->mouse_y;

    size_t p_idx = BRED_INVALID_IDX;
    for (size_t i = 0u; i < ed->pane_count; ++i) {
        if (bagit_rect_contains(ed->panes[i].rect, mx, my)) {
            p_idx = i;
            break;
        }
    }
    if (p_idx == BRED_INVALID_IDX)
        return false;
    BredPane* pane = &ed->panes[p_idx];
    if (pane->buffer_idx >= ed->buffer_count)
        return false;
    BredBuffer* buf = &ed->buffers[pane->buffer_idx];

    /* Commit buffer top bar clicks */
    if (buf->kind == BRED_BUF_BAGIT_COMMIT) {
        if (input->mouse_pressed[KM_MOUSE_LEFT] && my < pane->rect.y + BRED_BAGIT_TOP_BAR_H) {
            ed->active_pane = p_idx;
            for (int i = 0; i < 5; ++i) {
                KmRect br = {0};
                if (bred_bagit_commit_bar_button_rect(ed, pane, i, &br, nullptr) && bagit_rect_contains(br, mx, my)) {
                    BredBagitState* bg = bred_bagit_ensure_state(ed);
                    if (i == 0)
                        (void)bred_bagit_commit_finish(ed);
                    else if (i == 1)
                        (void)bred_bagit_commit_abort(ed);
                    else if (i == 2 && bg)
                        bg->flag_commit_all = !bg->flag_commit_all;
                    else if (i == 3 && bg)
                        bg->flag_commit_signoff = !bg->flag_commit_signoff;
                    else if (i == 4 && bg)
                        bg->flag_commit_no_verify = !bg->flag_commit_no_verify;
                    return true;
                }
            }
            return true;
        }
        return false;
    }

    if (buf->kind != BRED_BUF_BAGIT)
        return false;

    BredBagitState* bg = bred_bagit_ensure_state(ed);
    if (!bg)
        return false;

    bg->hover_toolbar_btn = -1;
    bg->hover_row         = BRED_INVALID_IDX;
    bg->hover_row_action  = -1;

    float line_h = 18.0f, modeline_h = 22.0f;
    bagit_metrics(ed, nullptr, &line_h, nullptr, &modeline_h, nullptr);

    /* Hover tracking on top bar */
    if (my < pane->rect.y + BRED_BAGIT_TOP_BAR_H) {
        for (int i = 0; i < BRED_BAGIT_TB_COUNT; ++i) {
            KmRect br = {0};
            if (bred_bagit_toolbar_button_rect(ed, pane, i, &br, nullptr) && bagit_rect_contains(br, mx, my)) {
                bg->hover_toolbar_btn = i;
                break;
            }
        }
        if (input->mouse_pressed[KM_MOUSE_LEFT]) {
            ed->active_pane = p_idx;
            if (bg->hover_toolbar_btn >= 0) {
                switch (bg->hover_toolbar_btn) {
                case BRED_BAGIT_TB_REFRESH:
                    (void)bred_bagit_refresh(ed);
                    break;
                case BRED_BAGIT_TB_STAGE_ALL:
                    (void)bred_bagit_stage_all(ed);
                    break;
                case BRED_BAGIT_TB_COMMIT:
                    bg->popup = BRED_BAGIT_POPUP_COMMIT;
                    break;
                case BRED_BAGIT_TB_PULL:
                    bg->popup = BRED_BAGIT_POPUP_PULL;
                    break;
                case BRED_BAGIT_TB_PUSH:
                    bg->popup = BRED_BAGIT_POPUP_PUSH;
                    break;
                case BRED_BAGIT_TB_BRANCH:
                    bg->popup = BRED_BAGIT_POPUP_BRANCH;
                    break;
                case BRED_BAGIT_TB_LOG:
                    bg->popup = BRED_BAGIT_POPUP_LOG;
                    break;
                case BRED_BAGIT_TB_STASH:
                    bg->popup = BRED_BAGIT_POPUP_STASH;
                    break;
                default:
                    break;
                }
            }
            return true;
        }
        return false;
    }

    /* Mouse wheel scrolling */
    if (input->scroll_y != 0.0f && buf->line_count > 0u) {
        size_t vis        = bagit_pane_vis_lines(ed, pane);
        size_t max_scroll = buf->line_count > vis ? (buf->line_count - vis) : 0u;
        int    delta      = (int)(input->scroll_y * 3.0f);
        if (delta == 0)
            delta = input->scroll_y > 0.0f ? 1 : -1;
        if (delta > 0)
            pane->scroll_line = pane->scroll_line > (size_t)delta ? (pane->scroll_line - (size_t)delta) : 0u;
        else {
            pane->scroll_line += (size_t)(-delta);
            if (pane->scroll_line > max_scroll)
                pane->scroll_line = max_scroll;
        }
        pane->ensure_cursor_visible = false;
        return true;
    }

    if (my >= pane->rect.y + pane->rect.h - modeline_h)
        return false;

    float  text_y  = pane->rect.y + BRED_BAGIT_TOP_BAR_H + 4.0f;
    size_t vis_row = (my <= text_y) ? 0u : (size_t)((my - text_y) / line_h);
    size_t li      = pane->scroll_line + vis_row;
    if (li < buf->line_count) {
        BagitRowAction acts[4];
        size_t         acnt = bagit_row_actions_for(bg, li, acts);
        for (size_t a = 0u; a < acnt; ++a) {
            KmRect pr = {0};
            if (bred_bagit_row_action_rect(ed, pane, li, a, &pr, nullptr) && bagit_rect_contains(pr, mx, my)) {
                bg->hover_row        = li;
                bg->hover_row_action = (int)a;
                if (input->mouse_pressed[KM_MOUSE_LEFT]) {
                    ed->active_pane   = p_idx;
                    pane->cursor_line = li;
                    pane->cursor_col  = 0u;
                    pane->mark_active = false;
                    bred_editor_load_pane_cursor(ed);
                    bagit_exec_row_action(ed, li, acts[a].op);
                    return true;
                }
                break;
            }
        }
    }

    if (input->mouse_pressed[KM_MOUSE_LEFT]) {
        ed->active_pane = p_idx;
        if (li >= buf->line_count)
            li = buf->line_count > 0u ? (buf->line_count - 1u) : 0u;
        uint8_t clicks = input->mouse_clicks[KM_MOUSE_LEFT];
        if (clicks < 2u) {
            if ((ed->update_tick - ed->last_click_tick) <= 25u && fabsf(mx - ed->last_click_x) <= 6.0f &&
                fabsf(my - ed->last_click_y) <= 6.0f) {
                ed->click_streak = (uint8_t)((ed->click_streak % 3u) + 1u);
            } else {
                ed->click_streak = 1u;
            }
            clicks = ed->click_streak;
        }
        ed->last_click_tick = ed->update_tick;
        ed->last_click_x    = mx;
        ed->last_click_y    = my;

        pane->cursor_line = li;
        pane->cursor_col  = 0u;
        pane->mark_active = false;
        bred_editor_load_pane_cursor(ed);

        if (mx < pane->rect.x + BRED_BAGIT_CHEVRON_GUT_W) {
            (void)bred_bagit_toggle_fold_at_line(ed, li);
            return true;
        }
        if (clicks >= 2u && li < bg->row_count) {
            const BredBagitRow* r = &bg->rows[li];
            if (r->kind == BRED_BAGIT_ROW_SECTION) {
                (void)bred_bagit_toggle_fold_at_line(ed, li);
            } else if (r->kind == BRED_BAGIT_ROW_DIFF_LINE || r->kind == BRED_BAGIT_ROW_FILE ||
                       r->kind == BRED_BAGIT_ROW_HUNK || r->kind == BRED_BAGIT_ROW_COMMIT ||
                       r->kind == BRED_BAGIT_ROW_STASH) {
                (void)bred_bagit_visit_row(ed, li, true);
            }
        }
        return true;
    }
    return false;
}

/* ── Keyboard Dispatch ──────────────────────────────────────────────────────── */

static bool bagit_view_visit_at_point(BredEditor* ed, BredBuffer* buf, size_t line_idx) {
    if (!ed || !buf || line_idx >= buf->line_count)
        return false;
    BredBagitState* bg = bred_bagit_ensure_state(ed);
    if (!bg)
        return false;
    const BredLine* ln = &buf->lines[line_idx];
    if (strcmp(buf->name, "*bagit-log*") == 0) {
        const char* p = ln->text;
        while (*p && (*p == '*' || *p == '|' || *p == '/' || *p == '\\' || *p == ' ' || *p == '_' || *p == '.'))
            p++;
        char   hash[64] = {};
        size_t n        = 0u;
        while (*p && isxdigit((unsigned char)*p) && n + 1u < sizeof(hash))
            hash[n++] = *p++;
        hash[n] = '\0';
        if (n >= 7u)
            return bred_bagit_show_commit(ed, hash);
        return false;
    }
    if (strcmp(buf->name, "*bagit-diff*") == 0) {
        char   file[BRED_PATH_CAP] = {};
        size_t hunk_new            = 1u;
        bool   found_hunk          = false;
        size_t lines_after         = 0u;
        for (size_t i = line_idx + 1u; i > 0u; --i) {
            size_t          idx = i - 1u;
            const BredLine* l   = &buf->lines[idx];
            if (!found_hunk) {
                if (strncmp(l->text, "@@ ", 3) == 0) {
                    const char* plus = strchr(l->text, '+');
                    if (plus)
                        hunk_new = (size_t)strtoul(plus + 1, nullptr, 10);
                    found_hunk = true;
                } else if (idx < line_idx && l->len > 0u && (l->text[0] == ' ' || l->text[0] == '+')) {
                    lines_after++;
                }
            }
            if (strncmp(l->text, "+++ b/", 6) == 0) {
                snprintf(file, sizeof(file), "%.500s", l->text + 6);
                break;
            }
        }
        if (file[0] && bg->repo_root[0]) {
            char abs[BRED_PATH_CAP] = {};
            if (bred_project_path_join(bg->repo_root, file, abs, sizeof(abs))) {
                size_t opened = bred_editor_open_file(ed, abs);
                if (opened != BRED_INVALID_IDX) {
                    BredPane* ap = bred_editor_active_pane(ed);
                    if (ap) {
                        size_t t        = hunk_new + lines_after;
                        ap->cursor_line = t > 0u ? (t - 1u) : 0u;
                        if (ap->cursor_line >= ed->buffers[opened].line_count)
                            ap->cursor_line = ed->buffers[opened].line_count - 1u;
                        ap->cursor_col            = 0u;
                        ap->ensure_cursor_visible = true;
                        bred_editor_load_pane_cursor(ed);
                    }
                    return true;
                }
            }
        }
    }
    return false;
}

static bool bagit_handle_popup_key(BredEditor* ed, const KmInputState* input) {
    BredBagitState* bg   = ed->bagit;
    bool            ctrl = (input->mods & KM_MOD_CTRL) != 0u;
    bool            alt  = (input->mods & KM_MOD_ALT) != 0u;

    if (input->keys_pressed[KM_KEY_ESCAPE] || (ctrl && input->keys_pressed['g'])) {
        bg->popup                = BRED_BAGIT_POPUP_NONE;
        bg->popup_waiting_switch = false;
        return true;
    }

    int ch = 0;
    if (!ctrl && !alt && input->text_len == 1u) {
        ch = (unsigned char)input->text_input[0];
    } else if (!ctrl && !alt) {
        for (int k = 32; k < 127; ++k) {
            if (input->keys_pressed[k]) {
                ch = (input->mods & KM_MOD_SHIFT) ? toupper(k) : k;
                break;
            }
        }
    }
    if (ch == 0)
        return false;

    if (ch == 'q' && !bg->popup_waiting_switch) {
        bg->popup = BRED_BAGIT_POPUP_NONE;
        return true;
    }
    if (ch == '-' && !bg->popup_waiting_switch) {
        bg->popup_waiting_switch = true;
        snprintf(ed->echo, sizeof(ed->echo), "Bagit switch: -...");
        return true;
    }

    size_t                cnt   = 0u;
    const BagitPopupItem* items = bagit_popup_items(bg->popup, &cnt, nullptr);
    if (bg->popup_waiting_switch) {
        bg->popup_waiting_switch = false;
        for (size_t i = 0u; i < cnt; ++i) {
            if (items[i].is_switch && items[i].key == ch) {
                bagit_switch_toggle(bg, items[i].id);
                snprintf(ed->echo,
                         sizeof(ed->echo),
                         "Bagit: toggled %s %s",
                         items[i].key_label,
                         bagit_switch_get(bg, items[i].id) ? "ON" : "OFF");
                return true;
            }
        }
        return true;
    }

    for (size_t i = 0u; i < cnt; ++i) {
        if (!items[i].is_switch && items[i].key == ch) {
            bagit_exec_popup_action(ed, items[i].id);
            return true;
        }
    }
    return true;
}

static void bagit_move_item(BredEditor* ed, int dir) {
    BredPane*       ap = bred_editor_active_pane(ed);
    BredBagitState* bg = ed->bagit;
    if (!ap || !bg || bg->row_count == 0u)
        return;
    size_t cur = ap->cursor_line;
    for (;;) {
        if (dir < 0) {
            if (cur == 0u)
                break;
            cur--;
        } else {
            if (cur + 1u >= bg->row_count)
                break;
            cur++;
        }
        if (bg->rows[cur].kind != BRED_BAGIT_ROW_BLANK) {
            ap->cursor_line           = cur;
            ap->cursor_col            = 0u;
            ap->ensure_cursor_visible = true;
            bred_editor_load_pane_cursor(ed);
            break;
        }
    }
}

static void bagit_move_section(BredEditor* ed, int dir) {
    BredPane*       ap = bred_editor_active_pane(ed);
    BredBagitState* bg = ed->bagit;
    if (!ap || !bg || bg->row_count == 0u)
        return;
    size_t cur = ap->cursor_line;
    for (;;) {
        if (dir < 0) {
            if (cur == 0u)
                break;
            cur--;
        } else {
            if (cur + 1u >= bg->row_count)
                break;
            cur++;
        }
        if (bg->rows[cur].kind == BRED_BAGIT_ROW_SECTION) {
            ap->cursor_line           = cur;
            ap->cursor_col            = 0u;
            ap->ensure_cursor_visible = true;
            bred_editor_load_pane_cursor(ed);
            break;
        }
    }
}

bool bred_bagit_handle_key(BredEditor* ed, const KmInputState* input) {
    if (!ed || !input)
        return false;
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!buf)
        return false;

    bool ctrl  = (input->mods & KM_MOD_CTRL) != 0u;
    bool alt   = (input->mods & KM_MOD_ALT) != 0u;
    bool gui   = (input->mods & KM_MOD_GUI) != 0u;
    bool shift = (input->mods & KM_MOD_SHIFT) != 0u;

    /* 1. Active transient popup consumes keys first. */
    if (bred_bagit_popup_active(ed)) {
        return bagit_handle_popup_key(ed, input);
    }

    /* 2. *bagit-commit*: handle C-c C-c (finish) and C-c C-k (abort). */
    if (buf->kind == BRED_BUF_BAGIT_COMMIT) {
        if (ed->has_prefix && ed->pending_len == 1u && ed->pending_strokes[0].key == 'c' &&
            (ed->pending_strokes[0].mods & KM_MOD_CTRL) != 0u) {
            if (ctrl && !alt && !gui && input->keys_pressed['c']) {
                ed->has_prefix  = false;
                ed->prefix_cx   = false;
                ed->pending_len = 0u;
                (void)bred_bagit_commit_finish(ed);
                return true;
            }
            if (ctrl && !alt && !gui && input->keys_pressed['k']) {
                ed->has_prefix  = false;
                ed->prefix_cx   = false;
                ed->pending_len = 0u;
                (void)bred_bagit_commit_abort(ed);
                return true;
            }
            return false;
        }
        if (!ed->has_prefix && ctrl && !alt && !gui && input->keys_pressed['c']) {
            ed->has_prefix         = true;
            ed->prefix_cx          = false;
            ed->pending_len        = 1u;
            ed->pending_strokes[0] = (BredKeyStroke){.key = 'c', .mods = KM_MOD_CTRL};
            snprintf(ed->echo, sizeof(ed->echo), "C-c-");
            return true;
        }
        return false;
    }

    if (buf->kind != BRED_BUF_BAGIT && buf->kind != BRED_BUF_BAGIT_VIEW)
        return false;

    /* Let global bred chords pass through. */
    if (ed->has_prefix || (ctrl && input->keys_pressed['x']) || (alt && input->keys_pressed['x']) ||
        (ctrl && input->keys_pressed['h']) || (ctrl && input->keys_pressed[KM_KEY_TAB])) {
        return false;
    }

    if (buf->kind == BRED_BUF_BAGIT_VIEW) {
        if (!ctrl && !alt && !gui && input->keys_pressed[KM_KEY_ENTER]) {
            BredPane* ap = bred_editor_active_pane(ed);
            if (ap && bagit_view_visit_at_point(ed, buf, ap->cursor_line))
                return true;
        }
        if (!ctrl && !alt && !gui && input->text_len == 1u) {
            char c = input->text_input[0];
            if (c == 'q') {
                bred_editor_exec_command(ed, "quit-window");
                return true;
            }
            if (c == 'g') {
                if (strcmp(buf->name, "*bagit-log*") == 0)
                    (void)bred_bagit_show_log(ed, false, false);
                else if (strcmp(buf->name, "*bagit-diff*") == 0)
                    (void)bred_bagit_show_diff(ed, "unstaged");
                return true;
            }
            if (c == '$') {
                (void)bred_bagit_open_process_log(ed);
                return true;
            }
        }
        return false;
    }

    /* *bagit* status buffer hotkeys */
    BredBagitState* bg = bred_bagit_ensure_state(ed);
    BredPane*       ap = bred_editor_active_pane(ed);
    if (!bg || !ap)
        return false;

    if (alt && !ctrl && !gui) {
        if (input->keys_pressed['n'] || (input->text_len == 1u && input->text_input[0] == 'n')) {
            bagit_move_section(ed, 1);
            return true;
        }
        if (input->keys_pressed['p'] || (input->text_len == 1u && input->text_input[0] == 'p')) {
            bagit_move_section(ed, -1);
            return true;
        }
        return false;
    }

    if (!ctrl && !alt && !gui) {
        if (input->keys_pressed[KM_KEY_TAB]) {
            if (shift)
                (void)bred_bagit_cycle_visibility(ed);
            else
                (void)bred_bagit_toggle_fold_at_line(ed, ap->cursor_line);
            return true;
        }
        if (input->keys_pressed[KM_KEY_ENTER]) {
            (void)bred_bagit_visit_row(ed, ap->cursor_line, true);
            return true;
        }
        if (input->keys_pressed[KM_KEY_DOWN]) {
            bagit_move_item(ed, 1);
            return true;
        }
        if (input->keys_pressed[KM_KEY_UP]) {
            bagit_move_item(ed, -1);
            return true;
        }

        int ch = 0;
        if (input->text_len == 1u) {
            ch = (unsigned char)input->text_input[0];
        } else {
            for (int k = 32; k < 127; ++k) {
                if (input->keys_pressed[k]) {
                    ch = shift ? toupper(k) : k;
                    break;
                }
            }
        }
        switch (ch) {
        case 'n':
            bagit_move_item(ed, 1);
            return true;
        case 'p':
            bagit_move_item(ed, -1);
            return true;
        case '1':
        case '2':
        case '3':
        case '4':
            (void)bred_bagit_set_visibility(ed, ch - '0');
            return true;
        case 'g':
            (void)bred_bagit_refresh(ed);
            snprintf(ed->echo, sizeof(ed->echo), "Bagit refreshed");
            return true;
        case 'q': {
            size_t sidx = bred_editor_find_buffer(ed, "*bagit*");
            size_t prev = bg->status_prev_buf_idx;
            if (prev != BRED_INVALID_IDX && prev < ed->buffer_count && prev != sidx)
                bred_editor_switch_to_buffer_idx(ed, prev);
            else
                bred_editor_exec_command(ed, "quit-window");
            return true;
        }
        case '$':
            (void)bred_bagit_open_process_log(ed);
            return true;
        case '?':
            bg->popup = BRED_BAGIT_POPUP_HELP;
            return true;
        case 's':
            (void)bred_bagit_stage_at_point(ed);
            return true;
        case 'u':
            (void)bred_bagit_unstage_at_point(ed);
            return true;
        case 'S':
            (void)bred_bagit_stage_all(ed);
            return true;
        case 'U':
            (void)bred_bagit_unstage_all(ed);
            return true;
        case 'k':
            (void)bred_bagit_request_discard_at_point(ed);
            return true;
        case 'c':
            bg->popup = BRED_BAGIT_POPUP_COMMIT;
            return true;
        case 'b':
            bg->popup = BRED_BAGIT_POPUP_BRANCH;
            return true;
        case 'F':
            bg->popup = BRED_BAGIT_POPUP_PULL;
            return true;
        case 'P':
            bg->popup = BRED_BAGIT_POPUP_PUSH;
            return true;
        case 'f':
            bg->popup = BRED_BAGIT_POPUP_FETCH;
            return true;
        case 'l':
            bg->popup = BRED_BAGIT_POPUP_LOG;
            return true;
        case 'd':
            bg->popup = BRED_BAGIT_POPUP_DIFF;
            return true;
        case 'z':
            bg->popup = BRED_BAGIT_POPUP_STASH;
            return true;
        case 'r':
            bg->popup = BRED_BAGIT_POPUP_REBASE;
            return true;
        case 'm':
            bg->popup = BRED_BAGIT_POPUP_MERGE;
            return true;
        case 'x':
            bg->popup = BRED_BAGIT_POPUP_RESET;
            return true;
        case 'A':
            bg->popup = BRED_BAGIT_POPUP_CHERRY;
            return true;
        default:
            break;
        }
    }
    return false;
}
