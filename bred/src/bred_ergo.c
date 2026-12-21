#define _POSIX_C_SOURCE 200809L

#include <bred/bred_editor.h>
#include <bred/bred_ergo.h>
#include <bred/bred_project.h>
#include <ctype.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char* bred_ergo_strdup_n(const char* s, size_t n) {
    if (n > (size_t)PTRDIFF_MAX - 1u)
        return nullptr;
    char* copy = malloc(n + 1u);
    if (!copy)
        return nullptr;
    if (s && n > 0)
        memcpy(copy, s, n);
    copy[n] = '\0';
    return copy;
}

static bool bred_ergo_copy(char* dst, size_t cap, const char* src) {
    if (!dst || cap == 0)
        return false;
    if (!src) {
        dst[0] = '\0';
        return true;
    }
    size_t slen = strlen(src);
    if (slen >= cap) {
        memcpy(dst, src, cap - 1u);
        dst[cap - 1u] = '\0';
        return false;
    }
    memcpy(dst, src, slen + 1u);
    return true;
}

typedef struct {
    char*  buf;
    size_t len;
    size_t cap;
} BredErgoText;

static bool bred_et_reserve(BredErgoText* tb, size_t extra) {
    if (extra > (size_t)PTRDIFF_MAX - tb->len - 1u)
        return false;
    size_t need = tb->len + extra + 1u;
    if (need <= tb->cap)
        return true;
    size_t next = tb->cap ? tb->cap * 2u : 512u;
    while (next < need) {
        if (next > (size_t)PTRDIFF_MAX / 2u) {
            next = need;
            break;
        }
        next *= 2u;
    }
    char* grown = realloc(tb->buf, next);
    if (!grown)
        return false;
    tb->buf = grown;
    tb->cap = next;
    return true;
}

static void bred_et_append_n(BredErgoText* tb, const char* s, size_t n) {
    if (!tb || !s || n == 0)
        return;
    if (!bred_et_reserve(tb, n))
        return;
    memcpy(tb->buf + tb->len, s, n);
    tb->len += n;
    tb->buf[tb->len] = '\0';
}

static void bred_et_appendf(BredErgoText* tb, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    char tmp[2048] = {};
    int  n         = vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    if (n <= 0)
        return;
    size_t add = (size_t)n;
    if (add >= sizeof(tmp))
        add = sizeof(tmp) - 1u;
    bred_et_append_n(tb, tmp, add);
}

/* ── Dynamic Abbreviation Expansion (M-/) ──────────────────────────────────── */

static bool bred_dabbrev_word_char(BredMajorMode mode, unsigned char ch) {
    if (mode == BRED_MODE_SCHEME || mode == BRED_MODE_CLOJURE) {
        return ch > ' ' && ch != '(' && ch != ')' && ch != '[' && ch != ']' && ch != '{' && ch != '}' && ch != '"' &&
               ch != ';' && ch != '\'' && ch != '`' && ch != ',';
    }
    return isalnum(ch) || ch == '_';
}

void bred_dabbrev_reset(BredEditor* ed) {
    if (!ed)
        return;
    for (size_t i = 0; i < ed->dabbrev_cand_count; ++i)
        free(ed->dabbrev_cands[i]);
    ed->dabbrev_cand_count = 0;
    ed->dabbrev_cand_idx   = 0;
    ed->dabbrev_active     = false;
    ed->dabbrev_prefix[0]  = '\0';
}

static bool bred_dabbrev_push_cand(BredEditor* ed, const char* word, size_t wlen, size_t plen) {
    if (!ed || !word || wlen <= plen)
        return false;
    if (memcmp(word, ed->dabbrev_prefix, plen) != 0)
        return false;

    for (size_t i = 0; i < ed->dabbrev_cand_count; ++i) {
        if (strlen(ed->dabbrev_cands[i]) == wlen && memcmp(ed->dabbrev_cands[i], word, wlen) == 0)
            return false;
    }
    if (ed->dabbrev_cand_count == ed->dabbrev_cand_cap) {
        size_t next = ed->dabbrev_cand_cap ? (ed->dabbrev_cand_cap * 2u) : 32u;
        if (next > (size_t)PTRDIFF_MAX / sizeof(char*))
            return false;
        char** grown = realloc(ed->dabbrev_cands, next * sizeof(char*));
        if (!grown)
            return false;
        ed->dabbrev_cands    = grown;
        ed->dabbrev_cand_cap = next;
    }
    char* dup = bred_ergo_strdup_n(word, wlen);
    if (!dup)
        return false;
    ed->dabbrev_cands[ed->dabbrev_cand_count++] = dup;
    return true;
}

static void bred_dabbrev_scan_line_range(
    BredEditor* ed, BredMajorMode mode, const char* text, size_t from, size_t to, size_t plen, bool reverse_order) {
    if (!text || to <= from)
        return;
    if (!reverse_order) {
        size_t i = from;
        while (i < to) {
            if (!bred_dabbrev_word_char(mode, (unsigned char)text[i])) {
                i++;
                continue;
            }
            size_t s = i;
            while (i < to && bred_dabbrev_word_char(mode, (unsigned char)text[i]))
                i++;
            bred_dabbrev_push_cand(ed, text + s, i - s, plen);
        }
    } else {
        size_t i = to;
        while (i > from) {
            if (!bred_dabbrev_word_char(mode, (unsigned char)text[i - 1u])) {
                i--;
                continue;
            }
            size_t e = i;
            while (i > from && bred_dabbrev_word_char(mode, (unsigned char)text[i - 1u]))
                i--;
            bred_dabbrev_push_cand(ed, text + i, e - i, plen);
        }
    }
}

bool bred_dabbrev_expand(BredEditor* ed) {
    if (!ed)
        return false;
    bred_editor_sync_buf_from_pane(ed);
    BredPane*   ap  = bred_editor_active_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!ap || !buf || buf->line_count == 0)
        return false;
    if (buf->read_only) {
        snprintf(ed->echo, sizeof(ed->echo), "Buffer is read-only");
        return false;
    }

    size_t buf_idx = ap->buffer_idx;

    if (ed->prev_cmd_was_dabbrev && ed->dabbrev_active && ed->dabbrev_cand_count > 0 &&
        ed->dabbrev_buf_idx == buf_idx && ed->dabbrev_line == buf->cursor_line) {
        ed->dabbrev_cand_idx = (ed->dabbrev_cand_idx + 1u) % ed->dabbrev_cand_count;
        const char* next     = ed->dabbrev_cands[ed->dabbrev_cand_idx];
        size_t      blines   = buf->line_count;
        size_t      bline    = buf->cursor_line;
        size_t      bcol     = buf->cursor_col;
        size_t      bllen    = buf->lines[bline].len;
        if (!bred_buffer_replace_range(buf,
                                       ed->dabbrev_line,
                                       ed->dabbrev_start_col,
                                       ed->dabbrev_line,
                                       ed->dabbrev_end_col,
                                       next,
                                       strlen(next),
                                       true)) {
            return false;
        }
        ed->dabbrev_end_col      = ed->dabbrev_start_col + strlen(next);
        ed->last_cmd_was_dabbrev = true;
        bred_editor_sync_pane_from_buf(ed);
        bred_editor_adjust_other_panes(ed, buf_idx, blines, bline, bcol, bllen);
        snprintf(ed->echo,
                 sizeof(ed->echo),
                 "Dabbrev [%zu/%zu]: %.120s",
                 ed->dabbrev_cand_idx + 1u,
                 ed->dabbrev_cand_count,
                 next);
        return true;
    }

    bred_dabbrev_reset(ed);

    const BredLine* cur_ln  = &buf->lines[buf->cursor_line];
    size_t          end_c   = buf->cursor_col <= cur_ln->len ? buf->cursor_col : cur_ln->len;
    size_t          start_c = end_c;
    while (start_c > 0 && bred_dabbrev_word_char(bred_buffer_language(buf), (unsigned char)cur_ln->text[start_c - 1u]))
        start_c--;
    size_t plen = end_c - start_c;
    if (plen == 0) {
        snprintf(ed->echo, sizeof(ed->echo), "No prefix before point for dabbrev-expand");
        return false;
    }
    if (plen >= sizeof(ed->dabbrev_prefix))
        plen = sizeof(ed->dabbrev_prefix) - 1u;
    memcpy(ed->dabbrev_prefix, cur_ln->text + start_c, plen);
    ed->dabbrev_prefix[plen] = '\0';

    /* 1. Active buffer backward from point */
    bred_dabbrev_scan_line_range(ed, bred_buffer_language(buf), cur_ln->text, 0u, start_c, plen, true);
    for (size_t li = buf->cursor_line; li > 0; --li) {
        const BredLine* ln = &buf->lines[li - 1u];
        bred_dabbrev_scan_line_range(ed, bred_buffer_language(buf), ln->text, 0u, ln->len, plen, true);
    }

    /* 2. Active buffer forward from point */
    bred_dabbrev_scan_line_range(ed, bred_buffer_language(buf), cur_ln->text, end_c, cur_ln->len, plen, false);
    for (size_t li = buf->cursor_line + 1u; li < buf->line_count; ++li) {
        const BredLine* ln = &buf->lines[li];
        bred_dabbrev_scan_line_range(ed, bred_buffer_language(buf), ln->text, 0u, ln->len, plen, false);
    }

    /* 3. Other open buffers */
    for (size_t bi = 0; bi < ed->buffer_count; ++bi) {
        if (bi == buf_idx)
            continue;
        const BredBuffer* ob = &ed->buffers[bi];
        if (ob->kind != BRED_BUF_NORMAL)
            continue;
        if (strcmp(ob->name, "*messages*") == 0 || strcmp(ob->name, "*help*") == 0 ||
            strcmp(ob->name, "*buffers*") == 0)
            continue;
        for (size_t li = 0; li < ob->line_count; ++li) {
            const BredLine* ln = &ob->lines[li];
            bred_dabbrev_scan_line_range(ed, bred_buffer_language(ob), ln->text, 0u, ln->len, plen, false);
        }
    }

    if (ed->dabbrev_cand_count == 0) {
        snprintf(ed->echo, sizeof(ed->echo), "No dynamic expansion for '%.100s'", ed->dabbrev_prefix);
        bred_dabbrev_reset(ed);
        return false;
    }

    const char* first  = ed->dabbrev_cands[0];
    size_t      blines = buf->line_count;
    size_t      bline  = buf->cursor_line;
    size_t      bcol   = buf->cursor_col;
    size_t      bllen  = buf->lines[bline].len;
    if (!bred_buffer_replace_range(buf, bline, start_c, bline, end_c, first, strlen(first), true)) {
        bred_dabbrev_reset(ed);
        return false;
    }

    ed->dabbrev_active       = true;
    ed->dabbrev_buf_idx      = buf_idx;
    ed->dabbrev_line         = bline;
    ed->dabbrev_start_col    = start_c;
    ed->dabbrev_end_col      = start_c + strlen(first);
    ed->dabbrev_cand_idx     = 0;
    ed->last_cmd_was_dabbrev = true;
    bred_editor_sync_pane_from_buf(ed);
    bred_editor_adjust_other_panes(ed, buf_idx, blines, bline, bcol, bllen);
    snprintf(ed->echo, sizeof(ed->echo), "Dabbrev [1/%zu]: %.120s", ed->dabbrev_cand_count, first);
    return true;
}

/* ── Occur (*occur* clickable search results) ──────────────────────────────── */

bool bred_occur_show_buffer(
    BredEditor* ed, const char* header, const char* body, const char* src_buf_name, const char* src_path) {
    if (!ed)
        return false;

    const BredPane*   ap      = bred_editor_active_pane(ed);
    const BredBuffer* cur_buf = bred_editor_active_buffer(ed);
    const char*       sname   = (src_buf_name && *src_buf_name) ? src_buf_name : (cur_buf ? cur_buf->name : "");
    const char*       spath   = (src_path && *src_path) ? src_path : (cur_buf ? cur_buf->path : "");

    bred_ergo_copy(ed->occur_source_name, sizeof(ed->occur_source_name), sname);
    bred_ergo_copy(ed->occur_source_path, sizeof(ed->occur_source_path), spath);

    size_t oidx = bred_editor_find_or_create_buffer(ed, "*occur*");
    if (oidx == BRED_INVALID_IDX)
        return false;
    if (ap && ap->buffer_idx != oidx) {
        const BredBuffer* prev = &ed->buffers[ap->buffer_idx];
        if (prev->kind == BRED_BUF_NORMAL && strcmp(prev->name, "*help*") != 0 && strcmp(prev->name, "*buffers*") != 0)
            ed->help_prev_buffer_idx = ap->buffer_idx;
    }

    BredErgoText tb = {};
    if (header && *header) {
        bred_et_appendf(&tb, "%s", header);
        if (tb.len == 0 || tb.buf[tb.len - 1u] != '\n')
            bred_et_append_n(&tb, "\n", 1u);
    }
    if (body && *body) {
        bred_et_appendf(&tb, "%s", body);
    } else {
        bred_et_appendf(&tb, "(No matches found)\n");
    }

    BredBuffer* obuf = &ed->buffers[oidx];
    obuf->read_only  = false;
    bred_buffer_set_text(obuf, tb.buf ? tb.buf : "");
    free(tb.buf);
    obuf->kind      = BRED_BUF_OCCUR;
    obuf->mode      = BRED_MODE_FUNDAMENTAL;
    obuf->read_only = true;
    obuf->dirty     = false;

    obuf->cursor_line = (header && *header && obuf->line_count > 1u) ? 1u : 0u;
    obuf->cursor_col  = 0;
    obuf->goal_col    = 0;

    bred_editor_switch_to_buffer_idx(ed, oidx);
    bred_editor_sync_pane_from_buf(ed);
    return true;
}

bool bred_occur_run(BredEditor* ed, const char* query) {
    if (!ed || !query || !*query) {
        if (ed) {
            snprintf(ed->echo, sizeof(ed->echo), "Occur query is empty");
            ed->bell_triggered = true;
        }
        return false;
    }

    bred_editor_sync_buf_from_pane(ed);
    const BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!buf)
        return false;

    char src_name[BRED_NAME_CAP] = {};
    char src_path[BRED_PATH_CAP] = {};
    bred_ergo_copy(src_name, sizeof(src_name), buf->name);
    bred_ergo_copy(src_path, sizeof(src_path), buf->path);

    BredErgoText body  = {};
    size_t       count = 0;
    for (size_t li = 0; li < buf->line_count; ++li) {
        const BredLine* ln = &buf->lines[li];
        if (ln->text && strstr(ln->text, query) != nullptr) {
            bred_et_appendf(&body, "%s:%zu: %s\n", src_name, li + 1u, ln->text);
            count++;
        }
    }

    char header[512] = {};
    snprintf(header,
             sizeof(header),
             "; *occur* - \"%.120s\" in %.64s (%zu match(es))  (RET jump, n/p step, q quit)",
             query,
             src_name,
             count);

    bool ok = bred_occur_show_buffer(ed, header, body.buf, src_name, src_path);
    free(body.buf);
    if (ok)
        snprintf(ed->echo, sizeof(ed->echo), "Occur: %zu match(es) for \"%.100s\"", count, query);
    return ok;
}

bool bred_occur_jump_at_point(BredEditor* ed) {
    if (!ed)
        return false;
    bred_editor_sync_buf_from_pane(ed);
    const BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!buf || buf->kind != BRED_BUF_OCCUR || buf->cursor_line >= buf->line_count)
        return false;

    const char* line_txt                   = buf->lines[buf->cursor_line].text;
    char        target_name[BRED_PATH_CAP] = {};
    size_t      line_no                    = 0;
    size_t      col_no                     = 0;
    bool        parsed                     = false;

    if (ed->occur_source_name[0]) {
        size_t slen = strlen(ed->occur_source_name);
        if (strncmp(line_txt, ed->occur_source_name, slen) == 0 && line_txt[slen] == ':' &&
            isdigit((unsigned char)line_txt[slen + 1u])) {
            const char* lp = line_txt + slen + 1u;
            size_t      v  = 0;
            while (isdigit((unsigned char)*lp)) {
                v = v * 10u + (size_t)(*lp - '0');
                lp++;
            }
            if (*lp == ':' && v > 0) {
                bred_ergo_copy(target_name, sizeof(target_name), ed->occur_source_name);
                line_no = v;
                parsed  = true;
            }
        }
    }
    if (!parsed) {
        parsed = bred_parse_diagnostic_line(line_txt, target_name, sizeof(target_name), &line_no, &col_no);
    }
    if (!parsed || line_no == 0) {
        snprintf(ed->echo, sizeof(ed->echo), "No occurrence on current line");
        ed->bell_triggered = true;
        return false;
    }

    size_t idx = BRED_INVALID_IDX;
    if (ed->occur_source_path[0]) {
        for (size_t i = 0; i < ed->buffer_count; ++i) {
            if (strcmp(ed->buffers[i].path, ed->occur_source_path) == 0) {
                idx = i;
                break;
            }
        }
    }
    if (idx == BRED_INVALID_IDX)
        idx = bred_editor_find_buffer(ed, target_name);
    if (idx == BRED_INVALID_IDX && ed->occur_source_name[0])
        idx = bred_editor_find_buffer(ed, ed->occur_source_name);
    if (idx == BRED_INVALID_IDX && ed->occur_source_path[0])
        idx = bred_editor_open_file(ed, ed->occur_source_path);
    if (idx == BRED_INVALID_IDX) {
        snprintf(ed->echo, sizeof(ed->echo), "Source buffer '%.120s' not found", target_name);
        ed->bell_triggered = true;
        return false;
    }

    bred_editor_switch_to_buffer_idx(ed, idx);
    BredBuffer* tbuf = bred_editor_active_buffer(ed);
    BredPane*   ap   = bred_editor_active_pane(ed);
    if (tbuf && ap && tbuf->line_count > 0) {
        size_t l = line_no - 1u;
        if (l >= tbuf->line_count)
            l = tbuf->line_count - 1u;
        tbuf->cursor_line         = l;
        tbuf->cursor_col          = 0;
        tbuf->goal_col            = 0;
        ap->cursor_line           = l;
        ap->cursor_col            = 0;
        ap->goal_col              = 0;
        ap->ensure_cursor_visible = true;
        bred_editor_load_pane_cursor(ed);
    }
    snprintf(ed->echo, sizeof(ed->echo), "Jumped to %.64s:%zu", tbuf ? tbuf->name : target_name, line_no);
    return true;
}

/* ── Emacs Registers (C-x r SPC / j / s / i) ───────────────────────────────── */

static BredRegisterSlot* bred_reg_find_slot(BredEditor* ed, char key, bool create) {
    if (!ed)
        return nullptr;
    for (size_t i = 0; i < ed->reg_count; ++i) {
        if (ed->registers[i].key == key)
            return &ed->registers[i];
    }
    if (!create)
        return nullptr;
    if (ed->reg_count == ed->reg_cap) {
        size_t next = ed->reg_cap ? (ed->reg_cap * 2u) : 8u;
        if (next > (size_t)PTRDIFF_MAX / sizeof(BredRegisterSlot))
            return nullptr;
        BredRegisterSlot* grown = realloc(ed->registers, next * sizeof(BredRegisterSlot));
        if (!grown)
            return nullptr;
        ed->registers = grown;
        ed->reg_cap   = next;
    }
    BredRegisterSlot* slot = &ed->registers[ed->reg_count++];
    memset(slot, 0, sizeof(*slot));
    slot->key = key;
    return slot;
}

bool bred_reg_point_to(BredEditor* ed, char key) {
    if (!ed)
        return false;
    bred_editor_sync_buf_from_pane(ed);
    const BredBuffer* buf = bred_editor_active_buffer(ed);
    const BredPane*   ap  = bred_editor_active_pane(ed);
    if (!buf || !ap)
        return false;

    BredRegisterSlot* slot = bred_reg_find_slot(ed, key, true);
    if (!slot)
        return false;
    free(slot->text);
    slot->text = nullptr;
    slot->kind = BRED_REG_POINT;
    bred_ergo_copy(slot->path, sizeof(slot->path), buf->path);
    bred_ergo_copy(slot->buf_name, sizeof(slot->buf_name), buf->name);
    slot->line = ap->cursor_line;
    slot->col  = ap->cursor_col;
    snprintf(ed->echo, sizeof(ed->echo), "Saved point to register '%c'", key);
    return true;
}

bool bred_reg_jump_to(BredEditor* ed, char key) {
    if (!ed)
        return false;
    const BredRegisterSlot* slot = bred_reg_find_slot(ed, key, false);
    if (!slot || slot->kind != BRED_REG_POINT) {
        snprintf(ed->echo, sizeof(ed->echo), "Register '%c' does not contain a position", key);
        ed->bell_triggered = true;
        return false;
    }

    size_t idx = BRED_INVALID_IDX;
    if (slot->path[0]) {
        for (size_t i = 0; i < ed->buffer_count; ++i) {
            if (strcmp(ed->buffers[i].path, slot->path) == 0) {
                idx = i;
                break;
            }
        }
    }
    if (idx == BRED_INVALID_IDX && slot->buf_name[0])
        idx = bred_editor_find_buffer(ed, slot->buf_name);
    if (idx == BRED_INVALID_IDX && slot->path[0])
        idx = bred_editor_open_file(ed, slot->path);
    else if (idx != BRED_INVALID_IDX)
        bred_editor_switch_to_buffer_idx(ed, idx);

    if (idx == BRED_INVALID_IDX) {
        snprintf(ed->echo, sizeof(ed->echo), "Buffer for register '%c' no longer exists", key);
        ed->bell_triggered = true;
        return false;
    }

    BredBuffer* buf = bred_editor_active_buffer(ed);
    BredPane*   ap  = bred_editor_active_pane(ed);
    if (buf && ap && buf->line_count > 0) {
        size_t l                  = slot->line < buf->line_count ? slot->line : (buf->line_count - 1u);
        size_t c                  = slot->col <= buf->lines[l].len ? slot->col : buf->lines[l].len;
        buf->cursor_line          = l;
        buf->cursor_col           = c;
        buf->goal_col             = c;
        ap->cursor_line           = l;
        ap->cursor_col            = c;
        ap->goal_col              = c;
        ap->ensure_cursor_visible = true;
        bred_editor_load_pane_cursor(ed);
    }
    snprintf(ed->echo, sizeof(ed->echo), "Jumped to register '%c'", key);
    return true;
}

bool bred_reg_copy_to(BredEditor* ed, char key) {
    if (!ed)
        return false;
    bred_editor_sync_buf_from_pane(ed);
    BredPane*   ap  = bred_editor_active_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!ap || !buf)
        return false;

    size_t l0 = 0, c0 = 0, l1 = 0, c1 = 0;
    if (!bred_pane_ordered_region(ap, &l0, &c0, &l1, &c1) || (l0 == l1 && c0 == c1)) {
        snprintf(ed->echo, sizeof(ed->echo), "The mark is not set now");
        ed->bell_triggered = true;
        return false;
    }

    char* txt = bred_buffer_get_range(buf, l0, c0, l1, c1, nullptr);
    if (!txt)
        return false;
    BredRegisterSlot* slot = bred_reg_find_slot(ed, key, true);
    if (!slot) {
        free(txt);
        return false;
    }
    free(slot->text);
    slot->text          = txt;
    slot->kind          = BRED_REG_TEXT;
    ap->mark_active     = false;
    ap->mark_from_shift = false;
    snprintf(ed->echo, sizeof(ed->echo), "Copied region to register '%c'", key);
    return true;
}

bool bred_reg_insert(BredEditor* ed, char key) {
    if (!ed)
        return false;
    bred_editor_sync_buf_from_pane(ed);
    BredPane*   ap  = bred_editor_active_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!ap || !buf)
        return false;
    if (buf->read_only) {
        snprintf(ed->echo, sizeof(ed->echo), "Buffer is read-only");
        ed->bell_triggered = true;
        return false;
    }

    const BredRegisterSlot* slot = bred_reg_find_slot(ed, key, false);
    if (!slot || slot->kind != BRED_REG_TEXT || !slot->text) {
        snprintf(ed->echo, sizeof(ed->echo), "Register '%c' does not contain text", key);
        ed->bell_triggered = true;
        return false;
    }

    size_t buf_idx = ap->buffer_idx;
    size_t blines  = buf->line_count;
    size_t bline   = buf->cursor_line;
    size_t bcol    = buf->cursor_col;
    size_t bllen   = buf->lines[bline].len;

    bool ok = bred_buffer_insert_text(buf, slot->text, strlen(slot->text), true);
    bred_editor_sync_pane_from_buf(ed);
    bred_editor_adjust_other_panes(ed, buf_idx, blines, bline, bcol, bllen);
    if (ok)
        snprintf(ed->echo, sizeof(ed->echo), "Inserted register '%c'", key);
    return ok;
}

/* ── Smart TAB Indentation (C/C23 and Scheme) ──────────────────────────────── */

static size_t bred_detect_c_indent_step(const BredBuffer* buf) {
    int depth = 0;
    for (size_t li = 0; li < buf->line_count; ++li) {
        const BredLine* ln = &buf->lines[li];
        size_t          ws = 0;
        while (ws < ln->len && ln->text[ws] == ' ')
            ws++;
        if (depth == 1 && ws > 0 && ws < ln->len && ln->text[ws] != '*' && ln->text[ws] != '}') {
            if (ws == 2u)
                return 2u;
            if (ws >= 4u)
                return 4u;
        }
        bool in_str = false;
        char delim  = '"';
        for (size_t c = 0; c < ln->len; ++c) {
            char ch = ln->text[c];
            if (in_str) {
                if (ch == '\\' && c + 1u < ln->len)
                    c++;
                else if (ch == delim)
                    in_str = false;
                continue;
            }
            if (c + 1u < ln->len && ch == '/' && ln->text[c + 1u] == '/')
                break;
            if (ch == '"' || ch == '\'') {
                in_str = true;
                delim  = ch;
                continue;
            }
            if (ch == '{')
                depth++;
            else if (ch == '}' && depth > 0)
                depth--;
        }
    }
    return 4u;
}

static size_t bred_compute_c_line_indent(const BredBuffer* buf, size_t target_line, size_t step) {
    int  brace_depth = 0;
    int  paren_depth = 0;
    bool in_blk_cmt  = false;
    bool in_str      = false;
    char str_delim   = '"';

    for (size_t li = 0; li < target_line && li < buf->line_count; ++li) {
        const BredLine* ln = &buf->lines[li];
        size_t          c  = 0;
        while (c < ln->len && (ln->text[c] == ' ' || ln->text[c] == '\t'))
            c++;
        if (!in_blk_cmt && !in_str && c < ln->len && ln->text[c] == '#')
            continue;
        for (; c < ln->len; ++c) {
            char ch = ln->text[c];
            if (in_blk_cmt) {
                if (c + 1u < ln->len && ch == '*' && ln->text[c + 1u] == '/') {
                    in_blk_cmt = false;
                    c++;
                }
                continue;
            }
            if (in_str) {
                if (ch == '\\' && c + 1u < ln->len)
                    c++;
                else if (ch == str_delim)
                    in_str = false;
                continue;
            }
            if (c + 1u < ln->len && ch == '/' && ln->text[c + 1u] == '/')
                break;
            if (c + 1u < ln->len && ch == '/' && ln->text[c + 1u] == '*') {
                in_blk_cmt = true;
                c++;
                continue;
            }
            if (ch == '"' || ch == '\'') {
                in_str    = true;
                str_delim = ch;
                continue;
            }
            if (ch == '{')
                brace_depth++;
            else if (ch == '}' && brace_depth > 0)
                brace_depth--;
            else if (ch == '(')
                paren_depth++;
            else if (ch == ')' && paren_depth > 0)
                paren_depth--;
        }
    }

    const BredLine* cur = &buf->lines[target_line];
    size_t          ws  = 0;
    while (ws < cur->len && (cur->text[ws] == ' ' || cur->text[ws] == '\t'))
        ws++;

    if (in_blk_cmt) {
        size_t base = (size_t)brace_depth * step;
        return (ws < cur->len && cur->text[ws] == '*') ? (base + 1u) : base;
    }
    if (ws < cur->len && cur->text[ws] == '#')
        return 0u;

    int eff_depth = brace_depth;
    if (ws < cur->len && cur->text[ws] == '}' && eff_depth > 0)
        eff_depth--;
    else if ((cur->len - ws >= 5u && memcmp(cur->text + ws, "case", 4u) == 0 &&
              (cur->text[ws + 4u] == ' ' || cur->text[ws + 4u] == '\t')) ||
             (cur->len - ws >= 8u && memcmp(cur->text + ws, "default:", 8u) == 0)) {
        if (eff_depth > 0)
            eff_depth--;
    }
    size_t indent = (size_t)eff_depth * step;
    if (paren_depth > 0 && !(ws < cur->len && cur->text[ws] == '}'))
        indent += step;
    return indent;
}

typedef struct {
    size_t open_col;
    bool   has_head;
    bool   is_body_form;
    bool   saw_first_arg;
    size_t first_arg_col;
    bool   reading_head;
    char   head[32];
    size_t head_len;
} BredScmIndentFrame;

static bool bred_scm_is_body_kw(const char* head) {
    static const char* const BODY[] = {
        "define",
        "define-syntax",
        "define-library",
        "define-record-type",
        "lambda",
        "case-lambda",
        "let",
        "let*",
        "letrec",
        "letrec*",
        "let-values",
        "let*-values",
        "when",
        "unless",
        "begin",
        "cond",
        "case",
        "do",
        "parameterize",
        "guard",
        "syntax-rules",
        "defcmd",
        "export",
        "import",
    };
    for (size_t i = 0; i < sizeof(BODY) / sizeof(BODY[0]); ++i) {
        if (strcmp(head, BODY[i]) == 0)
            return true;
    }
    return false;
}

static size_t bred_compute_scheme_line_indent(const BredBuffer* buf, size_t target_line) {
    BredScmIndentFrame stack[64]     = {};
    int                sp            = 0;
    int                blk_cmt_depth = 0;
    bool               in_str        = false;

    for (size_t li = 0; li < target_line && li < buf->line_count; ++li) {
        const BredLine* ln = &buf->lines[li];
        for (size_t c = 0; c < ln->len; ++c) {
            char ch = ln->text[c];
            if (blk_cmt_depth > 0) {
                if (c + 1u < ln->len && ch == '#' && ln->text[c + 1u] == '|') {
                    blk_cmt_depth++;
                    c++;
                } else if (c + 1u < ln->len && ch == '|' && ln->text[c + 1u] == '#') {
                    blk_cmt_depth--;
                    c++;
                }
                continue;
            }
            if (in_str) {
                if (ch == '\\' && c + 1u < ln->len)
                    c++;
                else if (ch == '"')
                    in_str = false;
                continue;
            }
            if (ch == ';')
                break;
            if (c + 1u < ln->len && ch == '#' && ln->text[c + 1u] == '|') {
                blk_cmt_depth = 1;
                c++;
                continue;
            }
            if (c + 1u < ln->len && ch == '#' && ln->text[c + 1u] == '\\') {
                c++;
                if (c + 1u < ln->len)
                    c++;
                continue;
            }
            if (ch == '"') {
                if (sp > 0) {
                    BredScmIndentFrame* top = &stack[sp - 1];
                    if (top->has_head && !top->saw_first_arg) {
                        top->saw_first_arg = true;
                        top->first_arg_col = c;
                    }
                }
                in_str = true;
                continue;
            }
            if (ch == '(' || ch == '[') {
                if (sp > 0) {
                    BredScmIndentFrame* parent = &stack[sp - 1];
                    if (!parent->has_head) {
                        parent->has_head     = true;
                        parent->reading_head = false;
                    } else if (!parent->saw_first_arg) {
                        parent->saw_first_arg = true;
                        parent->first_arg_col = c;
                    }
                }
                if (sp < 64) {
                    stack[sp++] = (BredScmIndentFrame){.open_col = c};
                }
                continue;
            }
            if (ch == ')' || ch == ']') {
                if (sp > 0)
                    sp--;
                continue;
            }
            if (ch <= ' ') {
                if (sp > 0 && stack[sp - 1].reading_head) {
                    stack[sp - 1].reading_head = false;
                    stack[sp - 1].is_body_form = bred_scm_is_body_kw(stack[sp - 1].head);
                }
                continue;
            }
            if (sp > 0) {
                BredScmIndentFrame* top = &stack[sp - 1];
                if (!top->has_head) {
                    top->has_head     = true;
                    top->reading_head = true;
                    top->head_len     = 0;
                }
                if (top->reading_head) {
                    if (top->head_len + 1u < sizeof(top->head)) {
                        top->head[top->head_len++] = ch;
                        top->head[top->head_len]   = '\0';
                    }
                } else if (!top->saw_first_arg) {
                    top->saw_first_arg = true;
                    top->first_arg_col = c;
                }
            }
        }
        if (sp > 0 && stack[sp - 1].reading_head) {
            stack[sp - 1].reading_head = false;
            stack[sp - 1].is_body_form = bred_scm_is_body_kw(stack[sp - 1].head);
        }
    }

    if (sp == 0)
        return 0u;
    const BredScmIndentFrame* top = &stack[sp - 1];
    if (top->is_body_form)
        return top->open_col + 2u;
    if (top->head_len == 0)
        return top->open_col + 1u;
    if (top->saw_first_arg)
        return top->first_arg_col;
    return top->open_col + 2u;
}

static bool bred_apply_line_indent(BredBuffer* buf, size_t line, size_t target_indent, bool adjust_cursor) {
    if (!buf || line >= buf->line_count)
        return false;
    const BredLine* ln = &buf->lines[line];
    size_t          ws = 0;
    while (ws < ln->len && (ln->text[ws] == ' ' || ln->text[ws] == '\t'))
        ws++;

    bool same = (ws == target_indent);
    if (same) {
        for (size_t i = 0; i < ws; ++i) {
            if (ln->text[i] != ' ') {
                same = false;
                break;
            }
        }
    }

    if (!same) {
        char* spaces = malloc(target_indent + 1u);
        if (!spaces)
            return false;
        if (target_indent > 0)
            memset(spaces, ' ', target_indent);
        spaces[target_indent] = '\0';

        size_t old_col = buf->cursor_col;
        if (!bred_buffer_replace_range(buf, line, 0u, line, ws, spaces, target_indent, true)) {
            free(spaces);
            return false;
        }
        free(spaces);

        if (adjust_cursor) {
            if (old_col <= ws) {
                buf->cursor_col = target_indent;
            } else {
                buf->cursor_col = target_indent + (old_col - ws);
            }
            if (buf->cursor_col > buf->lines[line].len)
                buf->cursor_col = buf->lines[line].len;
            buf->goal_col = buf->cursor_col;
        }
    } else if (adjust_cursor && buf->cursor_line == line && buf->cursor_col < ws) {
        buf->cursor_col = ws;
        buf->goal_col   = ws;
    }
    return true;
}

bool bred_indent_for_tab(BredEditor* ed) {
    if (!ed)
        return false;
    bred_editor_sync_buf_from_pane(ed);
    BredPane*   ap  = bred_editor_active_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!ap || !buf || buf->line_count == 0)
        return false;
    if (buf->read_only) {
        snprintf(ed->echo, sizeof(ed->echo), "Buffer is read-only");
        return false;
    }

    size_t buf_idx = ap->buffer_idx;
    size_t blines  = buf->line_count;
    size_t bline   = buf->cursor_line;
    size_t bcol    = buf->cursor_col;
    size_t bllen   = buf->lines[bline].len;

    const BredMajorMode lang    = bred_buffer_language(buf);
    bool                is_lisp = (lang == BRED_MODE_SCHEME || lang == BRED_MODE_CLOJURE);
    bool                is_cbrace =
        (lang == BRED_MODE_C || lang == BRED_MODE_RUST || lang == BRED_MODE_GO || lang == BRED_MODE_TYPESCRIPT ||
         lang == BRED_MODE_JAVASCRIPT || lang == BRED_MODE_CSS || lang == BRED_MODE_JSON);

    if (!is_cbrace && !is_lisp) {
        bool ok = bred_buffer_insert_text(buf, "  ", 2u, true);
        bred_editor_sync_pane_from_buf(ed);
        bred_editor_adjust_other_panes(ed, buf_idx, blines, bline, bcol, bllen);
        return ok;
    }

    size_t l0 = buf->cursor_line, c0 = 0, l1 = buf->cursor_line, c1 = 0;
    bool   has_reg = bred_pane_ordered_region(ap, &l0, &c0, &l1, &c1);
    if (has_reg && l1 > l0 && c1 == 0)
        l1--;

    size_t c_step = is_cbrace ? bred_detect_c_indent_step(buf) : 2u;

    bred_buffer_undo_begin_group(buf);
    for (size_t li = l0; li <= l1 && li < buf->line_count; ++li) {
        size_t indent =
            is_cbrace ? bred_compute_c_line_indent(buf, li, c_step) : bred_compute_scheme_line_indent(buf, li);
        bred_apply_line_indent(buf, li, indent, !has_reg && li == bline);
    }
    bred_buffer_undo_end_group(buf);

    if (has_reg) {
        buf->cursor_line    = l1;
        buf->cursor_col     = buf->lines[l1].len;
        buf->goal_col       = buf->cursor_col;
        ap->mark_active     = false;
        ap->mark_from_shift = false;
    }
    bred_editor_sync_pane_from_buf(ed);
    bred_editor_adjust_other_panes(ed, buf_idx, blines, bline, bcol, bllen);
    return true;
}

bool bred_dedent_for_tab(BredEditor* ed) {
    if (!ed)
        return false;
    bred_editor_sync_buf_from_pane(ed);
    BredPane*   ap  = bred_editor_active_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!ap || !buf || buf->line_count == 0)
        return false;
    if (buf->read_only) {
        snprintf(ed->echo, sizeof(ed->echo), "Buffer is read-only");
        return false;
    }

    size_t l0 = buf->cursor_line, c0 = 0, l1 = buf->cursor_line, c1 = 0;
    bool   has_reg = bred_pane_ordered_region(ap, &l0, &c0, &l1, &c1);
    if (has_reg && l1 > l0 && c1 == 0)
        l1--;

    bool any = false;
    for (size_t li = l0; li <= l1 && li < buf->line_count; ++li) {
        const BredLine* ln = &buf->lines[li];
        if (ln->len > 0u && (ln->text[0] == ' ' || ln->text[0] == '\t')) {
            any = true;
            break;
        }
    }
    if (!any)
        return true;

    size_t step = (bred_buffer_language(buf) == BRED_MODE_C) ? bred_detect_c_indent_step(buf) : 2u;
    if (step == 0u)
        step = 2u;

    size_t buf_idx        = ap->buffer_idx;
    size_t blines         = buf->line_count;
    size_t bline          = buf->cursor_line;
    size_t bcol           = buf->cursor_col;
    size_t bllen          = buf->lines[bline].len;
    size_t orig_line      = buf->cursor_line;
    size_t orig_col       = buf->cursor_col;
    size_t orig_mark_line = ap->mark_line;
    size_t orig_mark_col  = ap->mark_col;
    size_t new_col        = orig_col;
    size_t new_mark_col   = orig_mark_col;

    bred_buffer_undo_begin_group(buf);
    for (size_t li = l0; li <= l1 && li < buf->line_count; ++li) {
        const BredLine* ln  = &buf->lines[li];
        size_t          del = 0u;
        if (ln->len > 0u) {
            if (ln->text[0] == '\t') {
                del = 1u;
            } else if (ln->text[0] == ' ') {
                size_t sp = 0u;
                while (sp < ln->len && ln->text[sp] == ' ')
                    sp++;
                size_t rem = sp % step;
                del        = (rem != 0u) ? rem : step;
                if (del > sp)
                    del = sp;
            }
        }
        if (del == 0u)
            continue;
        bred_buffer_replace_range(buf, li, 0u, li, del, "", 0u, true);
        if (li == orig_line)
            new_col = (orig_col > del) ? (orig_col - del) : 0u;
        if (has_reg && li == orig_mark_line)
            new_mark_col = (orig_mark_col > del) ? (orig_mark_col - del) : 0u;
    }
    bred_buffer_undo_end_group(buf);

    buf->cursor_line = orig_line;
    buf->cursor_col  = (new_col <= buf->lines[orig_line].len) ? new_col : buf->lines[orig_line].len;
    buf->goal_col    = buf->cursor_col;
    if (has_reg && orig_mark_line < buf->line_count) {
        ap->mark_line = orig_mark_line;
        ap->mark_col =
            (new_mark_col <= buf->lines[orig_mark_line].len) ? new_mark_col : buf->lines[orig_mark_line].len;
        ap->mark_active = true;
    }
    bred_editor_sync_pane_from_buf(ed);
    bred_editor_adjust_other_panes(ed, buf_idx, blines, bline, bcol, bllen);
    return true;
}

void bred_ergo_free(struct BredEditor* ed) {
    if (!ed)
        return;
    bred_dabbrev_reset(ed);
    free(ed->dabbrev_cands);
    ed->dabbrev_cands    = nullptr;
    ed->dabbrev_cand_cap = 0;

    for (size_t i = 0; i < ed->reg_count; ++i) {
        free(ed->registers[i].text);
        ed->registers[i].text = nullptr;
    }
    free(ed->registers);
    ed->registers = nullptr;
    ed->reg_count = 0;
    ed->reg_cap   = 0;
}
