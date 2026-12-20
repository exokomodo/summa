#include <bred/bred_bible.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ── Catalog (verified public-domain USFM ZIPs, excluding ESV) ────────────── */

static const BredBibleCatalogEntry BRED_BIBLE_CATALOG[BRED_BIBLE_CATALOG_MAX] = {
    {
        .id          = "bsb",
        .name        = "Berean Standard Bible",
        .short_label = "BSB",
        .description = "66 books, modern English (public domain)",
        .url         = "https://ebible.org/Scriptures/engbsb_usfm.zip",
        .mirror_url  = "https://bereanbible.com/bsb_usfm.zip",
        .approx_mb   = 2.9f,
        .is_lxx      = false,
    },
    {
        .id          = "kjv",
        .name        = "King James Version (66 books)",
        .short_label = "KJV",
        .description = "1769 Protestant canon with Strong's attributes",
        .url         = "https://ebible.org/Scriptures/eng-kjv2006_usfm.zip",
        .mirror_url  = nullptr,
        .approx_mb   = 2.4f,
        .is_lxx      = false,
    },
    {
        .id          = "kjv-apoc",
        .name        = "King James Version + Apocrypha",
        .short_label = "KJV+A",
        .description = "KJV including Deuterocanonical/Apocrypha books",
        .url         = "https://ebible.org/Scriptures/eng-kjv_usfm.zip",
        .mirror_url  = nullptr,
        .approx_mb   = 2.8f,
        .is_lxx      = false,
    },
    {
        .id          = "brenton",
        .name        = "Brenton Septuagint Translation (1851)",
        .short_label = "LXX",
        .description = "Greek Old Testament + Deuterocanon in English",
        .url         = "https://ebible.org/Scriptures/eng-Brenton_usfm.zip",
        .mirror_url  = nullptr,
        .approx_mb   = 1.4f,
        .is_lxx      = true,
    },
};

/* ── Small String Helpers ─────────────────────────────────────────────────── */

static bool bible_streq_ci(const char* a, const char* b) {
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

static char* bible_strdup_n(const char* s, size_t n) {
    char* p = malloc(n + 1u);
    if (!p)
        return nullptr;
    if (n > 0u)
        memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

typedef struct {
    char*  data;
    size_t len;
    size_t cap;
} BibleSB;

static void bible_sb_free(BibleSB* sb) {
    free(sb->data);
    sb->data = nullptr;
    sb->len  = 0u;
    sb->cap  = 0u;
}

static bool bible_sb_reserve(BibleSB* sb, size_t extra) {
    size_t need = sb->len + extra + 1u;
    if (need <= sb->cap)
        return true;
    size_t next = sb->cap ? sb->cap : 128u;
    while (next < need)
        next *= 2u;
    char* grown = realloc(sb->data, next);
    if (!grown)
        return false;
    sb->data = grown;
    sb->cap  = next;
    return true;
}

static void bible_sb_append_n(BibleSB* sb, const char* s, size_t n) {
    if (n == 0u || !bible_sb_reserve(sb, n))
        return;
    memcpy(sb->data + sb->len, s, n);
    sb->len += n;
    sb->data[sb->len] = '\0';
}

static void bible_sb_append_cstr(BibleSB* sb, const char* s) {
    if (s)
        bible_sb_append_n(sb, s, strlen(s));
}

/* ── Lifecycle & Catalog ──────────────────────────────────────────────────── */

static void bible_free_dlines(BredBibleView* view) {
    if (!view)
        return;
    for (size_t i = 0u; i < view->dline_count; ++i) {
        free(view->dlines[i].text);
        free(view->dlines[i].segs);
    }
    free(view->dlines);
    view->dlines      = nullptr;
    view->dline_count = 0u;
    view->dline_cap   = 0u;
}

static void bible_resolve_default_data_dir(char out[BRED_PATH_CAP]) {
    const char* env_dir = getenv("BRED_BIBLE_DATA_DIR");
    if (env_dir && env_dir[0]) {
        snprintf(out, BRED_PATH_CAP, "%.511s", env_dir);
        return;
    }
    const char* xdg = getenv("XDG_DATA_HOME");
    if (xdg && xdg[0]) {
        snprintf(out, BRED_PATH_CAP, "%.460s/exokomodo/bred/bible", xdg);
        return;
    }
    const char* home = getenv("HOME");
    if (home && home[0]) {
        snprintf(out, BRED_PATH_CAP, "%.460s/.local/share/exokomodo/bred/bible", home);
        return;
    }
    snprintf(out, BRED_PATH_CAP, ".bred-bible");
}

BredBibleState* bred_bible_ensure(BredEditor* ed) {
    if (!ed)
        return nullptr;
    if (ed->bible)
        return ed->bible;
    BredBibleState* bs = calloc(1u, sizeof(*bs));
    if (!bs)
        return nullptr;
    bible_resolve_default_data_dir(bs->data_dir);
    bs->default_show_footnotes     = true;
    bs->default_show_verse_numbers = true;
    bs->default_highlight_wj       = true;
    bs->search.search_buf_idx      = BRED_INVALID_IDX;
    bs->search.source_view_buf_idx = BRED_INVALID_IDX;
    ed->bible                      = bs;
    return bs;
}

void bred_bible_free(BredEditor* ed) {
    if (!ed || !ed->bible)
        return;
    bred_bible_net_cancel(ed);
    BredBibleState* bs = ed->bible;
    for (size_t i = 0u; i < bs->view_count; ++i)
        bible_free_dlines(&bs->views[i]);
    free(bs->views);
    for (size_t i = 0u; i < bs->translation_count; ++i)
        summa_usfm_bible_free(&bs->translations[i].bible);
    free(bs->translations);
    free(bs->search.hits);
    free(bs);
    ed->bible = nullptr;
}

void bred_bible_poll(BredEditor* ed) {
    if (!ed || !ed->bible)
        return;
    bred_bible_net_poll(ed);
}

void bred_bible_on_buffer_killed(BredEditor* ed, size_t killed_idx) {
    if (!ed || !ed->bible)
        return;
    BredBibleState* bs = ed->bible;
    for (size_t i = 0u; i < bs->view_count;) {
        if (bs->views[i].buf_idx == killed_idx) {
            bible_free_dlines(&bs->views[i]);
            if (i + 1u < bs->view_count) {
                memmove(&bs->views[i], &bs->views[i + 1u], (bs->view_count - i - 1u) * sizeof(BredBibleView));
            }
            bs->view_count--;
            continue;
        }
        if (bs->views[i].buf_idx > killed_idx)
            bs->views[i].buf_idx--;
        i++;
    }
    if (bs->search.search_buf_idx == killed_idx)
        bs->search.search_buf_idx = BRED_INVALID_IDX;
    else if (bs->search.search_buf_idx != BRED_INVALID_IDX && bs->search.search_buf_idx > killed_idx)
        bs->search.search_buf_idx--;

    if (bs->search.source_view_buf_idx == killed_idx)
        bs->search.source_view_buf_idx = BRED_INVALID_IDX;
    else if (bs->search.source_view_buf_idx != BRED_INVALID_IDX && bs->search.source_view_buf_idx > killed_idx)
        bs->search.source_view_buf_idx--;
}

void bred_bible_set_data_dir(BredEditor* ed, const char* dir) {
    BredBibleState* bs = bred_bible_ensure(ed);
    if (!bs)
        return;
    if (dir && dir[0])
        snprintf(bs->data_dir, sizeof(bs->data_dir), "%.511s", dir);
    else
        bible_resolve_default_data_dir(bs->data_dir);
}

const char* bred_bible_data_dir(BredEditor* ed) {
    BredBibleState* bs = bred_bible_ensure(ed);
    return bs ? bs->data_dir : "";
}

size_t bred_bible_catalog_count(void) {
    return BRED_BIBLE_CATALOG_MAX;
}

const BredBibleCatalogEntry* bred_bible_catalog_get(size_t index) {
    return index < BRED_BIBLE_CATALOG_MAX ? &BRED_BIBLE_CATALOG[index] : nullptr;
}

const BredBibleCatalogEntry* bred_bible_catalog_find(const char* id) {
    if (!id || !id[0])
        return nullptr;
    for (size_t i = 0u; i < BRED_BIBLE_CATALOG_MAX; ++i) {
        if (bible_streq_ci(BRED_BIBLE_CATALOG[i].id, id))
            return &BRED_BIBLE_CATALOG[i];
    }
    return nullptr;
}

void bred_bible_set_catalog_url_override(BredEditor* ed, const char* id, const char* url) {
    BredBibleState* bs = bred_bible_ensure(ed);
    if (!bs || !id)
        return;
    for (size_t i = 0u; i < BRED_BIBLE_CATALOG_MAX; ++i) {
        if (bible_streq_ci(BRED_BIBLE_CATALOG[i].id, id)) {
            snprintf(bs->catalog_url_override[i], sizeof(bs->catalog_url_override[i]), "%.511s", url ? url : "");
            return;
        }
    }
}

static const char* bible_catalog_url_override(const BredBibleState* bs, const char* id) {
    if (!bs || !id)
        return nullptr;
    for (size_t i = 0u; i < BRED_BIBLE_CATALOG_MAX; ++i) {
        if (bible_streq_ci(BRED_BIBLE_CATALOG[i].id, id) && bs->catalog_url_override[i][0])
            return bs->catalog_url_override[i];
    }
    return nullptr;
}

BredBibleTranslation* bred_bible_find_translation(BredBibleState* bs, const char* id) {
    if (!bs || !id || !id[0])
        return nullptr;
    for (size_t i = 0u; i < bs->translation_count; ++i) {
        if (bible_streq_ci(bs->translations[i].id, id))
            return &bs->translations[i];
    }
    return nullptr;
}

BredBibleView* bred_bible_find_view_for_buf(BredBibleState* bs, size_t buf_idx) {
    if (!bs)
        return nullptr;
    for (size_t i = 0u; i < bs->view_count; ++i) {
        if (bs->views[i].buf_idx == buf_idx)
            return &bs->views[i];
    }
    return nullptr;
}

BredBibleView* bred_bible_active_view(BredEditor* ed) {
    if (!ed || !ed->bible)
        return nullptr;
    const BredPane* ap = bred_editor_active_pane(ed);
    if (!ap)
        return nullptr;
    return bred_bible_find_view_for_buf(ed->bible, ap->buffer_idx);
}

bool bred_bible_is_installed(BredEditor* ed, const char* id) {
    if (!ed || !id || !id[0])
        return false;
    BredBibleState* bs = bred_bible_ensure(ed);
    if (!bs)
        return false;
    BredBibleTranslation* tr = bred_bible_find_translation(bs, id);
    if (tr && tr->loaded)
        return true;
    return bred_bible_net_is_dir_installed(bs->data_dir, id);
}

bool bred_bible_is_downloading(const BredEditor* ed) {
    return bred_bible_net_is_running(ed);
}

/* ── Translation Loading ──────────────────────────────────────────────────── */

static BredBibleTranslation* bible_ensure_translation_slot(BredBibleState* bs, const char* id) {
    BredBibleTranslation* existing = bred_bible_find_translation(bs, id);
    if (existing)
        return existing;
    if (bs->translation_count >= bs->translation_cap) {
        size_t                next  = bs->translation_cap ? bs->translation_cap * 2u : 4u;
        BredBibleTranslation* grown = realloc(bs->translations, next * sizeof(BredBibleTranslation));
        if (!grown)
            return nullptr;
        bs->translations    = grown;
        bs->translation_cap = next;
    }
    BredBibleTranslation* tr = &bs->translations[bs->translation_count++];
    memset(tr, 0, sizeof(*tr));
    snprintf(tr->id, sizeof(tr->id), "%.31s", id);
    return tr;
}

static BredBibleTranslation* bible_load_cached_translation(BredEditor* ed, const char* id) {
    BredBibleState* bs = bred_bible_ensure(ed);
    if (!bs || !id || !id[0])
        return nullptr;
    BredBibleTranslation* tr = bred_bible_find_translation(bs, id);
    if (tr && tr->loaded)
        return tr;

    if (!bred_bible_net_is_dir_installed(bs->data_dir, id))
        return nullptr;

    char dir[BRED_PATH_CAP + 40];
    snprintf(dir, sizeof(dir), "%.470s/%.31s", bs->data_dir, id);
    tr = bible_ensure_translation_slot(bs, id);
    if (!tr)
        return nullptr;

    summa_usfm_bible_free(&tr->bible);
    tr->loaded    = false;
    char err[256] = "";
    if (!bred_bible_net_load_dir_or_zip(dir, tr, err, sizeof(err))) {
        snprintf(ed->echo, sizeof(ed->echo), "Failed to load %.31s: %.180s", id, err);
        return nullptr;
    }
    const BredBibleCatalogEntry* cat = bred_bible_catalog_find(id);
    if (cat) {
        snprintf(tr->name, sizeof(tr->name), "%.127s", cat->name);
        snprintf(tr->short_label, sizeof(tr->short_label), "%.15s", cat->short_label);
        if (cat->is_lxx)
            tr->bible.is_lxx = true;
    } else if (!tr->name[0]) {
        snprintf(tr->name, sizeof(tr->name), "%.127s", id);
        snprintf(tr->short_label, sizeof(tr->short_label), "%.15s", id);
    }
    return tr;
}

/* ── Word-Wrapping Display Layout Builder ─────────────────────────────────── */

static BredBibleDisplayLine* bible_add_dline(
    BredBibleView* view, uint16_t v_start, uint16_t v_end, uint8_t indent_px, bool is_heading, bool is_footnote) {
    if (view->dline_count >= view->dline_cap) {
        size_t                next  = view->dline_cap ? view->dline_cap * 2u : 64u;
        BredBibleDisplayLine* grown = realloc(view->dlines, next * sizeof(BredBibleDisplayLine));
        if (!grown)
            return nullptr;
        view->dlines    = grown;
        view->dline_cap = next;
    }
    BredBibleDisplayLine* dl = &view->dlines[view->dline_count++];
    memset(dl, 0, sizeof(*dl));
    dl->verse_start = v_start;
    dl->verse_end   = v_end;
    dl->indent_px   = indent_px;
    dl->is_heading  = is_heading;
    dl->is_footnote = is_footnote;
    return dl;
}

static void bible_dline_push_seg(BredBibleDisplayLine* dl, uint16_t start_col, uint16_t len, BredBibleSegKind kind) {
    if (!dl || len == 0u)
        return;
    if (dl->seg_count > 0u) {
        BredBibleSeg* prev = &dl->segs[dl->seg_count - 1u];
        if (prev->kind == kind && (uint32_t)prev->start_col + (uint32_t)prev->len == (uint32_t)start_col) {
            prev->len = (uint16_t)(prev->len + len);
            return;
        }
    }
    if (dl->seg_count >= dl->seg_cap) {
        size_t        next  = dl->seg_cap ? dl->seg_cap * 2u : 8u;
        BredBibleSeg* grown = realloc(dl->segs, next * sizeof(BredBibleSeg));
        if (!grown)
            return;
        dl->segs    = grown;
        dl->seg_cap = next;
    }
    dl->segs[dl->seg_count++] = (BredBibleSeg){.start_col = start_col, .len = len, .kind = kind};
}

typedef struct {
    char*            text;
    size_t           len;
    BredBibleSegKind kind;
    uint16_t         v_start;
    uint16_t         v_end;
    bool             no_break_before;
} BibleAtom;

static void bible_layout_atoms(BredBibleView*   view,
                               const BibleAtom* atoms,
                               size_t           atom_count,
                               size_t           wrap_cols,
                               uint8_t          indent_px,
                               bool             is_heading,
                               bool             is_footnote) {
    if (atom_count == 0u) {
        BredBibleDisplayLine* dl = bible_add_dline(view, 0u, 0u, indent_px, is_heading, is_footnote);
        if (dl) {
            dl->text = bible_strdup_n("", 0u);
            dl->len  = 0u;
        }
        return;
    }
    if (wrap_cols < 20u)
        wrap_cols = 20u;

    BibleSB               cur_txt = {0};
    BredBibleDisplayLine* cur_dl  = nullptr;

    for (size_t i = 0u; i < atom_count; ++i) {
        const BibleAtom* a = &atoms[i];
        if (!cur_dl) {
            cur_dl = bible_add_dline(view, a->v_start, a->v_end, indent_px, is_heading, is_footnote);
            if (!cur_dl)
                break;
            cur_txt.len = 0u;
            if (cur_txt.data)
                cur_txt.data[0] = '\0';
        }
        bool is_space = (a->len == 1u && a->text[0] == ' ');
        if (cur_txt.len > 0u && !is_space && !a->no_break_before && cur_txt.len + a->len > wrap_cols) {
            while (cur_txt.len > 0u && cur_txt.data[cur_txt.len - 1u] == ' ')
                cur_txt.len--;
            cur_dl->text = bible_strdup_n(cur_txt.data ? cur_txt.data : "", cur_txt.len);
            cur_dl->len  = cur_txt.len;
            cur_dl       = bible_add_dline(view, a->v_start, a->v_end, indent_px, is_heading, is_footnote);
            if (!cur_dl)
                break;
            cur_txt.len = 0u;
            if (cur_txt.data)
                cur_txt.data[0] = '\0';
        }
        if (cur_txt.len == 0u && is_space)
            continue;
        size_t col = cur_txt.len;
        bible_sb_append_n(&cur_txt, a->text, a->len);
        if (cur_dl->verse_start == 0u && a->v_start > 0u) {
            cur_dl->verse_start = a->v_start;
            cur_dl->verse_end   = a->v_end;
        } else if (a->v_end > cur_dl->verse_end) {
            cur_dl->verse_end = a->v_end;
        }
        bible_dline_push_seg(cur_dl, (uint16_t)col, (uint16_t)a->len, a->kind);
    }

    if (cur_dl) {
        while (cur_txt.len > 0u && cur_txt.data[cur_txt.len - 1u] == ' ')
            cur_txt.len--;
        cur_dl->text = bible_strdup_n(cur_txt.data ? cur_txt.data : "", cur_txt.len);
        cur_dl->len  = cur_txt.len;
    }
    bible_sb_free(&cur_txt);
}

static void bible_push_atom(BibleAtom**      arr,
                            size_t*          count,
                            size_t*          cap,
                            const char*      text,
                            size_t           len,
                            BredBibleSegKind kind,
                            uint16_t         v_start,
                            uint16_t         v_end,
                            bool             no_break) {
    if (len == 0u)
        return;
    if (*count >= *cap) {
        size_t     next  = *cap ? *cap * 2u : 32u;
        BibleAtom* grown = realloc(*arr, next * sizeof(BibleAtom));
        if (!grown)
            return;
        *arr = grown;
        *cap = next;
    }
    BibleAtom* a       = &(*arr)[(*count)++];
    a->text            = bible_strdup_n(text, len);
    a->len             = len;
    a->kind            = kind;
    a->v_start         = v_start;
    a->v_end           = v_end;
    a->no_break_before = no_break;
}

static void bible_free_atoms(BibleAtom* arr, size_t count) {
    for (size_t i = 0u; i < count; ++i)
        free(arr[i].text);
    free(arr);
}

static void bible_split_span_into_atoms(BibleAtom**      atoms,
                                        size_t*          cnt,
                                        size_t*          cap,
                                        const char*      text,
                                        size_t           len,
                                        BredBibleSegKind kind,
                                        uint16_t         v_start,
                                        uint16_t         v_end,
                                        bool             first_no_break) {
    size_t i   = 0u;
    bool   fnb = first_no_break;
    while (i < len) {
        if (text[i] == ' ') {
            bible_push_atom(atoms, cnt, cap, " ", 1u, kind, v_start, v_end, false);
            while (i < len && text[i] == ' ')
                i++;
            fnb = false;
            continue;
        }
        size_t s = i;
        while (i < len && text[i] != ' ')
            i++;
        bible_push_atom(atoms, cnt, cap, text + s, i - s, kind, v_start, v_end, fnb);
        fnb = false;
    }
}

static BredBibleSegKind bible_seg_kind_for_style(const BredBibleView* view, uint16_t style) {
    if (view->highlight_wj && (style & SUMMA_USFM_STYLE_WJ))
        return BRED_BIBLE_SEG_WJ;
    if (style & SUMMA_USFM_STYLE_ND)
        return BRED_BIBLE_SEG_ND;
    if (style & SUMMA_USFM_STYLE_ADD)
        return BRED_BIBLE_SEG_ADD;
    if (style & SUMMA_USFM_STYLE_QT)
        return BRED_BIBLE_SEG_QT;
    if (style & SUMMA_USFM_STYLE_SC)
        return BRED_BIBLE_SEG_SC;
    if (style & SUMMA_USFM_STYLE_BOLD)
        return BRED_BIBLE_SEG_BOLD;
    if (style & SUMMA_USFM_STYLE_ITALIC)
        return BRED_BIBLE_SEG_ITALIC;
    return BRED_BIBLE_SEG_TEXT;
}

void bred_bible_rebuild_layout(BredEditor* ed, BredBibleView* view, size_t wrap_cols) {
    if (!ed || !ed->bible || !view || view->buf_idx >= ed->buffer_count)
        return;
    if (wrap_cols < 24u)
        wrap_cols = 78u;

    bible_free_dlines(view);
    view->layout_cols = wrap_cols;

    BredBuffer*           buf = &ed->buffers[view->buf_idx];
    BredBibleTranslation* tr  = bred_bible_find_translation(ed->bible, view->translation_id);

    if (!tr || !tr->loaded) {
        BredBibleDisplayLine* dl = bible_add_dline(view, 0u, 0u, 0u, false, false);
        if (dl) {
            const char* msg = "Translation not loaded.";
            dl->text        = bible_strdup_n(msg, strlen(msg));
            dl->len         = strlen(msg);
            bible_dline_push_seg(dl, 0u, (uint16_t)dl->len, BRED_BIBLE_SEG_NOTICE);
        }
        goto sync_buf;
    }

    if (view->book_missing) {
        BredBibleDisplayLine* dl = bible_add_dline(view, 0u, 0u, 0u, false, false);
        if (dl) {
            const char* msg = view->missing_msg[0] ? view->missing_msg : "Passage not present in this translation.";
            dl->text        = bible_strdup_n(msg, strlen(msg));
            dl->len         = strlen(msg);
            bible_dline_push_seg(dl, 0u, (uint16_t)dl->len, BRED_BIBLE_SEG_NOTICE);
        }
        goto sync_buf;
    }

    const SummaUsfmBook*    bk = summa_usfm_bible_find_book(&tr->bible, view->book_code);
    const SummaUsfmChapter* ch = bk ? summa_usfm_book_find_chapter(bk, view->chapter) : nullptr;
    if (!bk || !ch) {
        BredBibleDisplayLine* dl = bible_add_dline(view, 0u, 0u, 0u, false, false);
        if (dl) {
            char msg[160];
            snprintf(msg, sizeof(msg), "Chapter %u not found in %.40s.", (unsigned)view->chapter, tr->name);
            dl->text = bible_strdup_n(msg, strlen(msg));
            dl->len  = strlen(msg);
            bible_dline_push_seg(dl, 0u, (uint16_t)dl->len, BRED_BIBLE_SEG_NOTICE);
        }
        goto sync_buf;
    }

    /* Chapter title line */
    const SummaUsfmBookMeta* meta = summa_usfm_book_meta(bk->code);
    char                     title[160];
    snprintf(title, sizeof(title), "%.96s %u", meta ? meta->name : bk->header, (unsigned)ch->number);
    BredBibleDisplayLine* tdl = bible_add_dline(view, 0u, 0u, 0u, true, false);
    if (tdl) {
        tdl->text = bible_strdup_n(title, strlen(title));
        tdl->len  = strlen(title);
        bible_dline_push_seg(tdl, 0u, (uint16_t)tdl->len, BRED_BIBLE_SEG_SECTION);
    }
    BredBibleDisplayLine* sp0 = bible_add_dline(view, 0u, 0u, 0u, false, false);
    if (sp0)
        sp0->text = bible_strdup_n("", 0u);

    uint16_t last_v_emitted = 0u;
    for (size_t bi = 0u; bi < ch->block_count; ++bi) {
        const SummaUsfmBlock* blk = &ch->blocks[bi];
        if (blk->kind == SUMMA_USFM_BLK_BLANK) {
            BredBibleDisplayLine* bl = bible_add_dline(view, 0u, 0u, 0u, false, false);
            if (bl)
                bl->text = bible_strdup_n("", 0u);
            continue;
        }
        uint8_t indent_px = 0u;
        if (blk->kind == SUMMA_USFM_BLK_POETRY)
            indent_px = (uint8_t)((blk->level > 0u ? blk->level : 1u) * 18u);
        else if (blk->kind == SUMMA_USFM_BLK_LIST)
            indent_px = (uint8_t)(16u + blk->level * 8u);

        size_t eff_cols = wrap_cols;
        if (indent_px > 0u && eff_cols > (size_t)(indent_px / 8u) + 20u)
            eff_cols -= (size_t)(indent_px / 8u);

        BibleAtom* atoms = nullptr;
        size_t     acnt  = 0u;
        size_t     acap  = 0u;

        bool             is_hdr   = (blk->kind == SUMMA_USFM_BLK_SECTION || blk->kind == SUMMA_USFM_BLK_REF ||
                                     blk->kind == SUMMA_USFM_BLK_DESC);
        BredBibleSegKind hdr_kind = blk->kind == SUMMA_USFM_BLK_SECTION
                                        ? BRED_BIBLE_SEG_SECTION
                                        : (blk->kind == SUMMA_USFM_BLK_REF ? BRED_BIBLE_SEG_REF : BRED_BIBLE_SEG_DESC);

        if (blk->kind == SUMMA_USFM_BLK_SECTION && view->dline_count > 2u) {
            BredBibleDisplayLine* sep = bible_add_dline(view, 0u, 0u, 0u, false, false);
            if (sep)
                sep->text = bible_strdup_n("", 0u);
        }

        for (size_t si = 0u; si < blk->span_count; ++si) {
            const SummaUsfmSpan* sp = &blk->spans[si];
            if (sp->footnote_idx > 0u) {
                if (view->show_footnotes) {
                    char fbuf[20];
                    snprintf(fbuf, sizeof(fbuf), "[%u]", (unsigned)sp->footnote_idx);
                    bible_push_atom(&atoms,
                                    &acnt,
                                    &acap,
                                    fbuf,
                                    strlen(fbuf),
                                    BRED_BIBLE_SEG_FOOTNOTE_REF,
                                    sp->verse_start,
                                    sp->verse_end,
                                    true);
                }
                continue;
            }
            if (sp->len == 0u)
                continue;
            if (!is_hdr && view->show_verse_numbers && sp->verse_start > 0u && sp->verse_start != last_v_emitted) {
                char vbuf[24];
                if (sp->verse_label[0])
                    snprintf(vbuf, sizeof(vbuf), "%.15s", sp->verse_label);
                else
                    snprintf(vbuf, sizeof(vbuf), "%u", (unsigned)sp->verse_start);
                if (acnt > 0u && !(atoms[acnt - 1u].len == 1u && atoms[acnt - 1u].text[0] == ' '))
                    bible_push_atom(
                        &atoms, &acnt, &acap, " ", 1u, BRED_BIBLE_SEG_TEXT, sp->verse_start, sp->verse_end, false);
                bible_push_atom(&atoms,
                                &acnt,
                                &acap,
                                vbuf,
                                strlen(vbuf),
                                BRED_BIBLE_SEG_VERSE_NUM,
                                sp->verse_start,
                                sp->verse_end,
                                false);
                bible_push_atom(
                    &atoms, &acnt, &acap, " ", 1u, BRED_BIBLE_SEG_TEXT, sp->verse_start, sp->verse_end, true);
                last_v_emitted = sp->verse_start;
            }
            BredBibleSegKind sk            = is_hdr ? hdr_kind : bible_seg_kind_for_style(view, sp->style);
            bool             prev_fn_no_sp = (si > 0u && blk->spans[si - 1u].footnote_idx > 0u && sp->text[0] != ' ');
            bible_split_span_into_atoms(
                &atoms, &acnt, &acap, sp->text, sp->len, sk, sp->verse_start, sp->verse_end, prev_fn_no_sp);
        }

        if (acnt > 0u) {
            bible_layout_atoms(view, atoms, acnt, eff_cols, indent_px, is_hdr, false);
            bible_free_atoms(atoms, acnt);
        }
        if (blk->kind == SUMMA_USFM_BLK_PARA) {
            BredBibleDisplayLine* sep = bible_add_dline(view, 0u, 0u, 0u, false, false);
            if (sep)
                sep->text = bible_strdup_n("", 0u);
        }
    }

    if (view->show_footnotes && ch->footnote_count > 0u) {
        BredBibleDisplayLine* blank = bible_add_dline(view, 0u, 0u, 0u, false, true);
        if (blank)
            blank->text = bible_strdup_n("", 0u);
        BredBibleDisplayLine* hdr = bible_add_dline(view, 0u, 0u, 0u, true, true);
        if (hdr) {
            const char* label = "Notes";
            hdr->text         = bible_strdup_n(label, strlen(label));
            hdr->len          = strlen(label);
            bible_dline_push_seg(hdr, 0u, (uint16_t)hdr->len, BRED_BIBLE_SEG_SECTION);
        }
        for (size_t fi = 0u; fi < ch->footnote_count; ++fi) {
            const SummaUsfmFootnote* fn = &ch->footnotes[fi];
            BibleAtom*               fa = nullptr;
            size_t                   fc = 0u;
            size_t                   fk = 0u;
            char                     pfx[96];
            snprintf(pfx,
                     sizeof(pfx),
                     "[%zu]%s%s%.48s",
                     fi + 1u,
                     fn->is_crossref ? " (x)" : "",
                     fn->ref[0] ? " " : "",
                     fn->ref);
            bible_push_atom(
                &fa, &fc, &fk, pfx, strlen(pfx), BRED_BIBLE_SEG_FOOTNOTE_REF, fn->verse_num, fn->verse_num, false);
            if (fn->text && fn->len > 0u) {
                bible_push_atom(
                    &fa, &fc, &fk, " ", 1u, BRED_BIBLE_SEG_FOOTNOTE_BODY, fn->verse_num, fn->verse_num, false);
                bible_split_span_into_atoms(&fa,
                                            &fc,
                                            &fk,
                                            fn->text,
                                            fn->len,
                                            BRED_BIBLE_SEG_FOOTNOTE_BODY,
                                            fn->verse_num,
                                            fn->verse_num,
                                            false);
            }
            bible_layout_atoms(view, fa, fc, wrap_cols, 0u, false, true);
            bible_free_atoms(fa, fc);
        }
    }

sync_buf:;
    BibleSB full = {0};
    for (size_t i = 0u; i < view->dline_count; ++i) {
        if (i > 0u)
            bible_sb_append_n(&full, "\n", 1u);
        if (view->dlines[i].text && view->dlines[i].len > 0u)
            bible_sb_append_n(&full, view->dlines[i].text, view->dlines[i].len);
    }
    bool prev_ro   = buf->read_only;
    buf->read_only = false;
    bred_buffer_set_text(buf, full.data ? full.data : "");
    buf->kind      = BRED_BUF_BIBLE;
    buf->read_only = true;
    buf->dirty     = false;
    (void)prev_ro;
    bible_sb_free(&full);
}

static size_t bible_find_line_for_verse(const BredBibleView* view, uint16_t verse) {
    if (!view || view->dline_count == 0u || verse == 0u)
        return 0u;
    size_t best_after = 0u;
    bool   has_after  = false;
    for (size_t i = 0u; i < view->dline_count; ++i) {
        const BredBibleDisplayLine* dl = &view->dlines[i];
        if (dl->is_footnote || dl->verse_start == 0u)
            continue;
        if (dl->verse_start <= verse && dl->verse_end >= verse)
            return i;
        if (!has_after && dl->verse_start > verse) {
            best_after = i;
            has_after  = true;
        }
    }
    return has_after ? best_after : 0u;
}

static void bible_align_panes_to_verse(
    BredEditor* ed, BredBibleView* view, uint16_t verse, size_t viewport_row, bool scroll_top_only) {
    size_t line = bible_find_line_for_verse(view, verse);
    size_t scr  = line;
    if (!scroll_top_only && viewport_row < line)
        scr = line - viewport_row;
    else if (!scroll_top_only)
        scr = 0u;

    for (size_t i = 0u; i < ed->pane_count; ++i) {
        BredPane* p = &ed->panes[i];
        if (p->buffer_idx != view->buf_idx)
            continue;
        p->scroll_line           = scr;
        p->cursor_line           = line;
        p->cursor_col            = 0u;
        p->goal_col              = 0u;
        p->ensure_cursor_visible = false;
        bred_pane_clamp_cursor(&ed->buffers[view->buf_idx], p);
        view->last_synced_scroll_line = p->scroll_line;
    }
    if (view->buf_idx < ed->buffer_count) {
        ed->buffers[view->buf_idx].cursor_line = line;
        ed->buffers[view->buf_idx].cursor_col  = 0u;
        ed->buffers[view->buf_idx].goal_col    = 0u;
    }
}

static size_t bible_pane_viewport_row_for_view(const BredEditor* ed, const BredBibleView* view) {
    for (size_t i = 0u; i < ed->pane_count; ++i) {
        const BredPane* p = &ed->panes[i];
        if (p->buffer_idx == view->buf_idx) {
            return p->cursor_line >= p->scroll_line ? (p->cursor_line - p->scroll_line) : 0u;
        }
    }
    return 0u;
}

/* ── Lock-Step Link Group Sync ────────────────────────────────────────────── */

static uint16_t bible_top_visible_verse(const BredEditor* ed, const BredBibleView* view) {
    size_t scr = 0u;
    for (size_t i = 0u; i < ed->pane_count; ++i) {
        if (ed->panes[i].buffer_idx == view->buf_idx) {
            scr = ed->panes[i].scroll_line;
            break;
        }
    }
    for (size_t i = scr; i < view->dline_count; ++i) {
        if (!view->dlines[i].is_footnote && view->dlines[i].verse_start > 0u)
            return view->dlines[i].verse_start;
    }
    return view->active_verse > 0u ? view->active_verse : 1u;
}

void bred_bible_sync_group(BredEditor* ed, BredBibleView* src, bool sync_scroll_only) {
    if (!ed || !ed->bible || !src || src->link_group == 0u || ed->bible->syncing)
        return;
    BredBibleState*             bs     = ed->bible;
    const BredBibleTranslation* src_tr = bred_bible_find_translation(bs, src->translation_id);
    if (!src_tr || !src_tr->loaded || src->book_missing)
        return;

    uint16_t anchor_v =
        sync_scroll_only ? bible_top_visible_verse(ed, src) : (src->active_verse > 0u ? src->active_verse : 1u);
    size_t src_row = sync_scroll_only ? 0u : bible_pane_viewport_row_for_view(ed, src);

    bs->syncing = true;
    for (size_t i = 0u; i < bs->view_count; ++i) {
        BredBibleView* peer = &bs->views[i];
        if (peer == src || peer->link_group != src->link_group)
            continue;
        const BredBibleTranslation* peer_tr = bred_bible_find_translation(bs, peer->translation_id);
        if (!peer_tr || !peer_tr->loaded)
            continue;

        char     dst_code[4] = {0};
        uint16_t dst_ch      = 1u;
        uint16_t dst_v       = 1u;
        bool     mapped      = summa_usfm_map_anchor(
            &peer_tr->bible, src->book_code, src->chapter, anchor_v, src_tr->bible.is_lxx, dst_code, &dst_ch, &dst_v);

        snprintf(peer->canonical_book, sizeof(peer->canonical_book), "%.3s", src->canonical_book);
        peer->canonical_chapter = src->canonical_chapter;
        peer->canonical_verse   = anchor_v;

        if (!mapped) {
            const SummaUsfmBookMeta* sm = summa_usfm_book_meta(src->book_code);
            peer->book_missing          = true;
            snprintf(peer->missing_msg,
                     sizeof(peer->missing_msg),
                     "%.48s %u:%u is not present in %.64s",
                     sm ? sm->name : src->book_code,
                     (unsigned)src->chapter,
                     (unsigned)anchor_v,
                     peer_tr->name);
            bred_bible_rebuild_layout(ed, peer, peer->layout_cols);
            continue;
        }

        bool need_rebuild    = peer->book_missing || strcmp(peer->book_code, dst_code) != 0 || peer->chapter != dst_ch;
        peer->book_missing   = false;
        peer->missing_msg[0] = '\0';
        memcpy(peer->book_code, dst_code, 4u);
        peer->chapter      = dst_ch;
        peer->active_verse = dst_v;
        if (need_rebuild)
            bred_bible_rebuild_layout(ed, peer, peer->layout_cols);
        bible_align_panes_to_verse(ed, peer, dst_v, src_row, sync_scroll_only);
    }
    bs->syncing = false;
}

/* ── View Creation & Core Reader Operations ───────────────────────────────── */

static size_t bible_create_unique_buffer(BredEditor* ed, const char* translation_id) {
    char base[BRED_NAME_CAP];
    snprintf(base, sizeof(base), "*bible:%.40s*", translation_id);
    char candidate[BRED_NAME_CAP];
    snprintf(candidate, sizeof(candidate), "%.63s", base);
    int n = 2;
    while (bred_editor_find_buffer(ed, candidate) != BRED_INVALID_IDX && n < 64) {
        snprintf(candidate, sizeof(candidate), "%.48s<%d>", base, n++);
    }
    return bred_editor_find_or_create_buffer(ed, candidate);
}

static BredBibleView*
bible_register_view(BredEditor* ed, size_t buf_idx, const BredBibleTranslation* tr, uint8_t link_group) {
    BredBibleState* bs = bred_bible_ensure(ed);
    if (!bs || !tr)
        return nullptr;
    if (bs->view_count >= bs->view_cap) {
        size_t         next  = bs->view_cap ? bs->view_cap * 2u : 4u;
        BredBibleView* grown = realloc(bs->views, next * sizeof(BredBibleView));
        if (!grown)
            return nullptr;
        bs->views    = grown;
        bs->view_cap = next;
    }
    BredBibleView* v = &bs->views[bs->view_count++];
    memset(v, 0, sizeof(*v));
    v->buf_idx = buf_idx;
    snprintf(v->translation_id, sizeof(v->translation_id), "%.31s", tr->id);
    v->link_group         = link_group;
    v->show_footnotes     = bs->default_show_footnotes;
    v->show_verse_numbers = bs->default_show_verse_numbers;
    v->highlight_wj       = bs->default_highlight_wj;

    const SummaUsfmBook* first_bk = tr->bible.book_count > 0u ? &tr->bible.books[0] : nullptr;
    const char*          init_c   = first_bk ? first_bk->code : "GEN";
    uint16_t             init_ch  = (first_bk && first_bk->chapter_count > 0u) ? first_bk->chapters[0].number : 1u;
    memcpy(v->book_code, init_c, 4u);
    v->chapter      = init_ch;
    v->active_verse = 1u;
    memcpy(v->canonical_book, init_c, 4u);
    v->canonical_chapter = init_ch;
    v->canonical_verse   = 1u;
    return v;
}

static bool
bible_open_loaded(BredEditor* ed, const BredBibleTranslation* tr, bool split_right, size_t inherit_buf_idx) {
    size_t buf_idx = bible_create_unique_buffer(ed, tr->id);
    if (buf_idx == BRED_INVALID_IDX)
        return false;

    uint8_t link_grp = 1u;
    if (inherit_buf_idx != BRED_INVALID_IDX) {
        const BredBibleView* inherit_from = bred_bible_find_view_for_buf(ed->bible, inherit_buf_idx);
        if (inherit_from && inherit_from->link_group != 0u)
            link_grp = inherit_from->link_group;
    }
    if (split_right) {
        if (!bred_editor_split_window(ed, BRED_SPLIT_RIGHT))
            return false;
        ed->active_pane = ed->pane_count - 1u;
        bred_editor_load_pane_cursor(ed);
    }
    if (!bred_editor_switch_to_buffer_idx(ed, buf_idx))
        return false;

    BredBibleView* view = bible_register_view(ed, buf_idx, tr, link_grp);
    if (!view)
        return false;

    if (inherit_buf_idx != BRED_INVALID_IDX) {
        BredBibleView* src = bred_bible_find_view_for_buf(ed->bible, inherit_buf_idx);
        if (src && src->link_group == 0u)
            src->link_group = link_grp;
        const BredBibleTranslation* src_tr =
            src ? bred_bible_find_translation(ed->bible, src->translation_id) : nullptr;
        char     dc[4] = {0};
        uint16_t dch   = 1u;
        uint16_t dv    = 1u;
        if (src && src_tr &&
            summa_usfm_map_anchor(&tr->bible,
                                  src->book_code,
                                  src->chapter,
                                  src->active_verse > 0u ? src->active_verse : 1u,
                                  src_tr->bible.is_lxx,
                                  dc,
                                  &dch,
                                  &dv)) {
            memcpy(view->book_code, dc, 4u);
            view->chapter      = dch;
            view->active_verse = dv;
            memcpy(view->canonical_book, src->canonical_book, 4u);
            view->canonical_chapter = src->canonical_chapter;
            view->canonical_verse   = src->canonical_verse;
        } else if (src) {
            const SummaUsfmBookMeta* sm = summa_usfm_book_meta(src->book_code);
            view->book_missing          = true;
            snprintf(view->missing_msg,
                     sizeof(view->missing_msg),
                     "%.48s %u:%u is not present in %.64s",
                     sm ? sm->name : src->book_code,
                     (unsigned)src->chapter,
                     (unsigned)(src->active_verse > 0u ? src->active_verse : 1u),
                     tr->name);
        }
    }

    bred_bible_rebuild_layout(ed, view, 78u);
    bible_align_panes_to_verse(ed, view, view->active_verse, 0u, true);
    snprintf(ed->echo, sizeof(ed->echo), "Bible: %.80s (%s)", tr->name, tr->short_label);
    return true;
}

bool bred_bible_prompt_download(BredEditor* ed, const char* translation_id, bool open_as_split) {
    BredBibleState* bs = bred_bible_ensure(ed);
    if (!bs)
        return false;
    const BredBibleCatalogEntry* cat = bred_bible_catalog_find(translation_id);
    if (!cat) {
        snprintf(ed->echo, sizeof(ed->echo), "Unknown Bible translation: %.40s", translation_id ? translation_id : "");
        ed->bell_triggered = true;
        return false;
    }
    snprintf(bs->pending_dl_id, sizeof(bs->pending_dl_id), "%.31s", cat->id);
    bs->pending_dl_split = open_as_split;
    bred_minibuffer_open(ed, BRED_MINI_BIBLE_CONFIRM_DOWNLOAD, "");
    return true;
}

bool bred_bible_confirm_download(BredEditor* ed) {
    if (!ed || !ed->bible || !ed->bible->pending_dl_id[0])
        return false;
    char id[32];
    bool split = ed->bible->pending_dl_split;
    snprintf(id, sizeof(id), "%.31s", ed->bible->pending_dl_id);
    ed->bible->pending_dl_id[0] = '\0';
    ed->bible->pending_dl_split = false;

    const BredBibleCatalogEntry* cat = bred_bible_catalog_find(id);
    if (!cat)
        return false;
    return bred_bible_net_start_download(ed, cat, bible_catalog_url_override(ed->bible, id), split);
}

void bred_bible_cancel_download(BredEditor* ed) {
    if (!ed || !ed->bible)
        return;
    ed->bible->pending_dl_id[0] = '\0';
    ed->bible->pending_dl_split = false;
    bred_bible_net_cancel(ed);
}

bool bred_bible_activate_downloaded(BredEditor* ed, const char* id, bool open_as_split) {
    BredBibleTranslation* tr = bible_load_cached_translation(ed, id);
    if (!tr)
        return false;
    if (open_as_split) {
        BredBibleView* cur = bred_bible_active_view(ed);
        return bible_open_loaded(ed, tr, true, cur ? cur->buf_idx : BRED_INVALID_IDX);
    }
    BredBibleView* cur = bred_bible_active_view(ed);
    if (cur)
        return bred_bible_switch_translation(ed, id);
    return bible_open_loaded(ed, tr, false, BRED_INVALID_IDX);
}

bool bred_bible_open(BredEditor* ed, const char* translation_id) {
    BredBibleState* bs = bred_bible_ensure(ed);
    if (!bs)
        return false;
    const char* id = (translation_id && translation_id[0]) ? translation_id : "bsb";

    /* If a loaded Bible buffer for this translation already exists, switch to it */
    for (size_t i = 0u; i < bs->view_count; ++i) {
        if (bible_streq_ci(bs->views[i].translation_id, id)) {
            return bred_editor_switch_to_buffer_idx(ed, bs->views[i].buf_idx);
        }
    }

    BredBibleTranslation* tr = bible_load_cached_translation(ed, id);
    if (tr)
        return bible_open_loaded(ed, tr, false, BRED_INVALID_IDX);

    return bred_bible_prompt_download(ed, id, false);
}

bool bred_bible_switch_translation(BredEditor* ed, const char* translation_id) {
    if (!ed || !translation_id || !translation_id[0])
        return false;
    BredBibleView* view = bred_bible_active_view(ed);
    if (!view)
        return bred_bible_open(ed, translation_id);

    BredBibleTranslation* tr = bible_load_cached_translation(ed, translation_id);
    if (!tr)
        return bred_bible_prompt_download(ed, translation_id, false);

    BredBibleTranslation* old_tr  = bred_bible_find_translation(ed->bible, view->translation_id);
    bool                  old_lxx = old_tr ? old_tr->bible.is_lxx : false;
    char                  dc[4]   = {0};
    uint16_t              dch     = 1u;
    uint16_t              dv      = 1u;
    bool                  ok      = summa_usfm_map_anchor(&tr->bible,
                                                          view->book_code,
                                                          view->chapter,
                                                          view->active_verse > 0u ? view->active_verse : 1u,
                                                          old_lxx,
                                                          dc,
                                                          &dch,
                                                          &dv);

    snprintf(view->translation_id, sizeof(view->translation_id), "%.31s", tr->id);
    if (ok) {
        view->book_missing   = false;
        view->missing_msg[0] = '\0';
        memcpy(view->book_code, dc, 4u);
        view->chapter      = dch;
        view->active_verse = dv;
    } else {
        const SummaUsfmBookMeta* sm = summa_usfm_book_meta(view->book_code);
        view->book_missing          = true;
        snprintf(view->missing_msg,
                 sizeof(view->missing_msg),
                 "%.48s %u:%u is not present in %.64s",
                 sm ? sm->name : view->book_code,
                 (unsigned)view->chapter,
                 (unsigned)(view->active_verse > 0u ? view->active_verse : 1u),
                 tr->name);
    }
    bred_bible_rebuild_layout(ed, view, view->layout_cols);
    if (ok)
        bible_align_panes_to_verse(ed, view, dv, 0u, true);
    snprintf(ed->echo, sizeof(ed->echo), "Switched to %.80s (%s)", tr->name, tr->short_label);
    return true;
}

bool bred_bible_add_translation(BredEditor* ed, const char* translation_id) {
    if (!ed || !translation_id || !translation_id[0])
        return false;
    BredBibleTranslation* tr = bible_load_cached_translation(ed, translation_id);
    if (!tr)
        return bred_bible_prompt_download(ed, translation_id, true);
    BredBibleView* cur = bred_bible_active_view(ed);
    return bible_open_loaded(ed, tr, true, cur ? cur->buf_idx : BRED_INVALID_IDX);
}

bool bred_bible_goto(BredEditor* ed, const char* ref_str) {
    if (!ed || !ref_str || !ref_str[0])
        return false;
    BredBibleView* view = bred_bible_active_view(ed);
    if (!view) {
        snprintf(ed->echo, sizeof(ed->echo), "No active Bible buffer (run M-x bible first)");
        return false;
    }
    BredBibleTranslation* tr = bred_bible_find_translation(ed->bible, view->translation_id);
    if (!tr || !tr->loaded)
        return false;

    SummaUsfmRef ref = {0};
    if (!summa_usfm_parse_ref(ref_str, &ref)) {
        snprintf(ed->echo, sizeof(ed->echo), "Unrecognized Bible reference: %.80s", ref_str);
        ed->bell_triggered = true;
        return false;
    }

    memcpy(view->canonical_book, ref.book_code, 4u);
    view->canonical_chapter = ref.chapter;
    view->canonical_verse   = ref.has_verse ? ref.verse_start : 1u;

    char     dc[4] = {0};
    uint16_t dch   = 1u;
    uint16_t dv    = 1u;
    bool     ok    = summa_usfm_map_anchor(
        &tr->bible, ref.book_code, ref.chapter, ref.has_verse ? ref.verse_start : 1u, false, dc, &dch, &dv);
    if (!ok) {
        const SummaUsfmBookMeta* sm = summa_usfm_book_meta(ref.book_code);
        view->book_missing          = true;
        snprintf(view->missing_msg,
                 sizeof(view->missing_msg),
                 "%.48s %u:%u is not present in %.64s",
                 sm ? sm->name : ref.book_code,
                 (unsigned)ref.chapter,
                 (unsigned)(ref.has_verse ? ref.verse_start : 1u),
                 tr->name);
        bred_bible_rebuild_layout(ed, view, view->layout_cols);
        /* Still propagate the canonical reference to linked peers! */
        if (view->link_group != 0u && !ed->bible->syncing) {
            BredBibleState* bs = ed->bible;
            bs->syncing        = true;
            for (size_t i = 0u; i < bs->view_count; ++i) {
                BredBibleView* peer = &bs->views[i];
                if (peer == view || peer->link_group != view->link_group)
                    continue;
                const BredBibleTranslation* ptr = bred_bible_find_translation(bs, peer->translation_id);
                if (!ptr || !ptr->loaded)
                    continue;
                char     pc[4] = {0};
                uint16_t pch = 1u, pv = 1u;
                if (summa_usfm_map_anchor(
                        &ptr->bible, ref.book_code, ref.chapter, view->canonical_verse, false, pc, &pch, &pv)) {
                    peer->book_missing   = false;
                    peer->missing_msg[0] = '\0';
                    memcpy(peer->book_code, pc, 4u);
                    peer->chapter      = pch;
                    peer->active_verse = pv;
                    bred_bible_rebuild_layout(ed, peer, peer->layout_cols);
                    bible_align_panes_to_verse(ed, peer, pv, 0u, true);
                }
            }
            bs->syncing = false;
        }
        return true;
    }

    bool need_rebuild    = view->book_missing || strcmp(view->book_code, dc) != 0 || view->chapter != dch;
    view->book_missing   = false;
    view->missing_msg[0] = '\0';
    memcpy(view->book_code, dc, 4u);
    view->chapter      = dch;
    view->active_verse = dv;
    if (need_rebuild)
        bred_bible_rebuild_layout(ed, view, view->layout_cols);
    bible_align_panes_to_verse(ed, view, dv, 0u, true);
    bred_bible_sync_group(ed, view, false);

    const SummaUsfmBookMeta* m = summa_usfm_book_meta(view->book_code);
    snprintf(ed->echo,
             sizeof(ed->echo),
             "%.48s %u:%u (%s)",
             m ? m->name : view->book_code,
             (unsigned)view->chapter,
             (unsigned)view->active_verse,
             tr->short_label);
    return true;
}

bool bred_bible_step_chapter(BredEditor* ed, int delta) {
    BredBibleView* view = bred_bible_active_view(ed);
    if (!view || delta == 0)
        return false;
    BredBibleTranslation* tr = bred_bible_find_translation(ed->bible, view->translation_id);
    if (!tr || !tr->loaded || tr->bible.book_count == 0u)
        return false;

    size_t bi    = 0u;
    size_t ci    = 0u;
    bool   found = false;
    for (size_t i = 0u; i < tr->bible.book_count; ++i) {
        if (strcmp(tr->bible.books[i].code, view->book_code) == 0) {
            bi = i;
            for (size_t j = 0u; j < tr->bible.books[i].chapter_count; ++j) {
                if (tr->bible.books[i].chapters[j].number == view->chapter) {
                    ci    = j;
                    found = true;
                    break;
                }
            }
            break;
        }
    }
    if (!found)
        return false;

    if (delta > 0) {
        if (ci + 1u < tr->bible.books[bi].chapter_count) {
            ci++;
        } else if (bi + 1u < tr->bible.book_count && tr->bible.books[bi + 1u].chapter_count > 0u) {
            bi++;
            ci = 0u;
        } else {
            snprintf(ed->echo, sizeof(ed->echo), "End of translation");
            return false;
        }
    } else {
        if (ci > 0u) {
            ci--;
        } else if (bi > 0u && tr->bible.books[bi - 1u].chapter_count > 0u) {
            bi--;
            ci = tr->bible.books[bi].chapter_count - 1u;
        } else {
            snprintf(ed->echo, sizeof(ed->echo), "Beginning of translation");
            return false;
        }
    }

    const SummaUsfmBook*    bk = &tr->bible.books[bi];
    const SummaUsfmChapter* ch = &bk->chapters[ci];
    view->book_missing         = false;
    view->missing_msg[0]       = '\0';
    memcpy(view->book_code, bk->code, 4u);
    view->chapter      = ch->number;
    view->active_verse = 1u;
    memcpy(view->canonical_book, bk->code, 4u);
    view->canonical_chapter = ch->number;
    view->canonical_verse   = 1u;
    bred_bible_rebuild_layout(ed, view, view->layout_cols);
    bible_align_panes_to_verse(ed, view, 1u, 0u, true);
    bred_bible_sync_group(ed, view, false);
    const SummaUsfmBookMeta* m = summa_usfm_book_meta(bk->code);
    snprintf(ed->echo, sizeof(ed->echo), "%.48s %u", m ? m->name : bk->code, (unsigned)ch->number);
    return true;
}

bool bred_bible_set_link_group(BredEditor* ed, uint8_t group) {
    BredBibleView* view = bred_bible_active_view(ed);
    if (!view || group > 26u)
        return false;
    view->link_group = group;
    if (group == 0u) {
        snprintf(ed->echo, sizeof(ed->echo), "Bible pane unlinked");
        return true;
    }
    /* If another pane is already in this link group, snap this pane to it */
    BredBibleState* bs = ed->bible;
    for (size_t i = 0u; i < bs->view_count; ++i) {
        BredBibleView* peer = &bs->views[i];
        if (peer != view && peer->link_group == group && !peer->book_missing) {
            bred_bible_sync_group(ed, peer, false);
            break;
        }
    }
    snprintf(ed->echo, sizeof(ed->echo), "Bible pane linked to Group %c", (char)('A' + group - 1u));
    return true;
}

bool bred_bible_unlink(BredEditor* ed) {
    return bred_bible_set_link_group(ed, 0u);
}

bool bred_bible_load_local(BredEditor* ed, const char* id, const char* path, const char* display_name) {
    if (!ed || !id || !id[0] || !path || !path[0])
        return false;
    BredBibleState* bs = bred_bible_ensure(ed);
    if (!bs)
        return false;
    BredBibleTranslation* tr = bible_ensure_translation_slot(bs, id);
    if (!tr)
        return false;
    summa_usfm_bible_free(&tr->bible);
    tr->loaded    = false;
    char err[256] = "";
    if (!bred_bible_net_load_dir_or_zip(path, tr, err, sizeof(err))) {
        snprintf(ed->echo, sizeof(ed->echo), "Failed to load local Bible: %.180s", err);
        ed->bell_triggered = true;
        return false;
    }
    tr->is_local = true;
    snprintf(tr->name, sizeof(tr->name), "%.127s", (display_name && display_name[0]) ? display_name : id);
    char   short_buf[16];
    size_t sl = strlen(id);
    if (sl > 6u)
        sl = 6u;
    for (size_t i = 0u; i < sl; ++i)
        short_buf[i] = (char)toupper((unsigned char)id[i]);
    short_buf[sl] = '\0';
    snprintf(tr->short_label, sizeof(tr->short_label), "%.15s", short_buf);

    BredBibleView* cur = bred_bible_active_view(ed);
    return bible_open_loaded(ed, tr, cur != nullptr, cur ? cur->buf_idx : BRED_INVALID_IDX);
}

bool bred_bible_search(BredEditor* ed, const char* query) {
    if (!ed || !query || !query[0])
        return false;
    BredBibleView* view = bred_bible_active_view(ed);
    if (!view) {
        snprintf(ed->echo, sizeof(ed->echo), "No active Bible buffer");
        return false;
    }
    BredBibleTranslation* tr = bred_bible_find_translation(ed->bible, view->translation_id);
    if (!tr || !tr->loaded)
        return false;

    SummaUsfmSearchHit* hits  = nullptr;
    size_t              count = 0u;
    if (!summa_usfm_bible_search(&tr->bible, query, 500u, &hits, &count))
        return false;

    BredBibleSearchState* ss = &ed->bible->search;
    free(ss->hits);
    ss->hits                = hits;
    ss->hit_count           = count;
    ss->source_view_buf_idx = view->buf_idx;
    snprintf(ss->source_translation_id, sizeof(ss->source_translation_id), "%.31s", tr->id);
    snprintf(ss->query, sizeof(ss->query), "%.127s", query);

    size_t sidx = bred_editor_find_or_create_buffer(ed, "*bible-search*");
    if (sidx == BRED_INVALID_IDX)
        return false;
    ss->search_buf_idx = sidx;

    BibleSB body = {0};
    char    hdr[220];
    snprintf(hdr, sizeof(hdr), "Bible Search (%s) for \"%.80s\" — %zu match(es)\n", tr->short_label, query, count);
    bible_sb_append_cstr(&body, hdr);
    if (count == 0u) {
        bible_sb_append_cstr(&body, "(No matches found)\n");
    } else {
        for (size_t i = 0u; i < count; ++i) {
            const SummaUsfmBookMeta* m = summa_usfm_book_meta(hits[i].book_code);
            char                     line[260];
            snprintf(line,
                     sizeof(line),
                     "%.32s %u:%u  %.150s\n",
                     m ? m->name : hits[i].book_code,
                     (unsigned)hits[i].chapter,
                     (unsigned)hits[i].verse,
                     hits[i].snippet);
            bible_sb_append_cstr(&body, line);
        }
    }

    BredBuffer* sbuf = &ed->buffers[sidx];
    sbuf->read_only  = false;
    bred_buffer_set_text(sbuf, body.data ? body.data : "");
    bible_sb_free(&body);
    sbuf->kind        = BRED_BUF_BIBLE_SEARCH;
    sbuf->read_only   = true;
    sbuf->dirty       = false;
    sbuf->cursor_line = count > 0u ? 1u : 0u;
    sbuf->cursor_col  = 0u;
    bred_editor_switch_to_buffer_idx(ed, sidx);
    snprintf(ed->echo, sizeof(ed->echo), "Bible search: %zu match(es)", count);
    return true;
}

bool bred_bible_search_jump_at_point(BredEditor* ed) {
    if (!ed || !ed->bible)
        return false;
    bred_editor_sync_buf_from_pane(ed);
    const BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!buf || buf->kind != BRED_BUF_BIBLE_SEARCH)
        return false;
    BredBibleSearchState* ss = &ed->bible->search;
    if (buf->cursor_line == 0u || buf->cursor_line - 1u >= ss->hit_count)
        return false;
    const SummaUsfmSearchHit* h = &ss->hits[buf->cursor_line - 1u];
    char                      ref[32];
    snprintf(ref, sizeof(ref), "%s %u:%u", h->book_code, (unsigned)h->chapter, (unsigned)h->verse);

    if (ss->source_view_buf_idx != BRED_INVALID_IDX && ss->source_view_buf_idx < ed->buffer_count &&
        bred_bible_find_view_for_buf(ed->bible, ss->source_view_buf_idx)) {
        bred_editor_switch_to_buffer_idx(ed, ss->source_view_buf_idx);
    } else if (ss->source_translation_id[0]) {
        bred_bible_open(ed, ss->source_translation_id);
    }
    return bred_bible_goto(ed, ref);
}

bool bred_bible_yank_verse(BredEditor* ed) {
    BredBibleView* view = bred_bible_active_view(ed);
    if (!view || view->book_missing)
        return false;
    BredBibleTranslation* tr = bred_bible_find_translation(ed->bible, view->translation_id);
    if (!tr || !tr->loaded)
        return false;
    const SummaUsfmBook*    bk = summa_usfm_bible_find_book(&tr->bible, view->book_code);
    const SummaUsfmChapter* ch = bk ? summa_usfm_book_find_chapter(bk, view->chapter) : nullptr;
    if (!bk || !ch)
        return false;

    uint16_t v0 = view->active_verse > 0u ? view->active_verse : 1u;
    uint16_t v1 = v0;
    char*    vt = nullptr;
    size_t   vl = 0u;
    if (!summa_usfm_format_verse_text(ch, v0, v1, false, &vt, &vl))
        return false;

    const SummaUsfmBookMeta* m   = summa_usfm_book_meta(bk->code);
    size_t                   cap = vl + 128u;
    char*                    out = malloc(cap);
    if (!out) {
        free(vt);
        return false;
    }
    snprintf(out,
             cap,
             "%s — %s %u:%u (%s)",
             vt,
             m ? m->name : bk->code,
             (unsigned)ch->number,
             (unsigned)v0,
             tr->short_label);
    free(vt);

    bred_editor_kill_ring_push(ed, out);
    free(out);
    snprintf(ed->echo,
             sizeof(ed->echo),
             "Yanked %.48s %u:%u (%s)",
             m ? m->name : bk->code,
             (unsigned)ch->number,
             (unsigned)v0,
             tr->short_label);
    return true;
}

bool bred_bible_format_state(BredEditor* ed, char* out, size_t cap) {
    if (!out || cap == 0u)
        return false;
    out[0]              = '\0';
    BredBibleView* view = bred_bible_active_view(ed);
    if (!view)
        return false;
    char grp[16];
    if (view->link_group == 0u)
        snprintf(grp, sizeof(grp), "unlinked");
    else
        snprintf(grp, sizeof(grp), "%c", (char)('A' + view->link_group - 1u));
    snprintf(out,
             cap,
             "(%s %s %u:%u %s)",
             view->translation_id,
             view->book_code,
             (unsigned)view->chapter,
             (unsigned)view->active_verse,
             grp);
    return true;
}
