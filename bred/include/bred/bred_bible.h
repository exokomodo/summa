#ifndef BRED_BRED_BIBLE_H
#define BRED_BRED_BIBLE_H

/*
 * bred/bred_bible.h — Interactive USFM Bible reader with opt-in downloads and
 *                     arbitrary-N linkable parallel translation panes.
 */

#include <bred/bred_buffer.h>
#include <bred/bred_editor.h>
#include <komodo/km_types.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <summa/usfm/usfm.h>

typedef struct {
    const char* id;
    const char* name;
    const char* short_label;
    const char* description;
    const char* url;
    const char* mirror_url;
    float       approx_mb;
    bool        is_lxx;
} BredBibleCatalogEntry;

typedef enum {
    BRED_BIBLE_SEG_TEXT = 0,
    BRED_BIBLE_SEG_VERSE_NUM,
    BRED_BIBLE_SEG_WJ,
    BRED_BIBLE_SEG_ND,
    BRED_BIBLE_SEG_ADD,
    BRED_BIBLE_SEG_QT,
    BRED_BIBLE_SEG_SC,
    BRED_BIBLE_SEG_ITALIC,
    BRED_BIBLE_SEG_BOLD,
    BRED_BIBLE_SEG_SECTION,
    BRED_BIBLE_SEG_REF,
    BRED_BIBLE_SEG_DESC,
    BRED_BIBLE_SEG_FOOTNOTE_REF,
    BRED_BIBLE_SEG_FOOTNOTE_BODY,
    BRED_BIBLE_SEG_NOTICE,
} BredBibleSegKind;

typedef struct {
    uint16_t         start_col;
    uint16_t         len;
    BredBibleSegKind kind;
} BredBibleSeg;

typedef struct {
    char*         text;
    size_t        len;
    uint16_t      verse_start;
    uint16_t      verse_end;
    uint8_t       indent_px;
    bool          is_heading;
    bool          is_footnote;
    BredBibleSeg* segs;
    size_t        seg_count;
    size_t        seg_cap;
} BredBibleDisplayLine;

typedef enum {
    BRED_BIBLE_PILL_TRANSLATION = 0,
    BRED_BIBLE_PILL_BOOK,
    BRED_BIBLE_PILL_PREV_CH,
    BRED_BIBLE_PILL_CHAPTER,
    BRED_BIBLE_PILL_NEXT_CH,
    BRED_BIBLE_PILL_LINK,
    BRED_BIBLE_PILL_ADD_SPLIT,
    BRED_BIBLE_PILL_TOGGLE_FN,
    BRED_BIBLE_PILL_TOGGLE_VNUM,
    BRED_BIBLE_PILL_TOGGLE_WJ,
    BRED_BIBLE_PILL_DOWNLOAD,
    BRED_BIBLE_PILL_COUNT,
} BredBibleHeaderPillKind;

typedef struct {
    char           id[32];
    char           name[128];
    char           short_label[16];
    char           source_path[BRED_PATH_CAP];
    char           zip_sha256[65];
    SummaUsfmBible bible;
    bool           loaded;
    bool           is_local;
} BredBibleTranslation;

typedef struct {
    size_t                buf_idx;
    char                  translation_id[32];
    char                  book_code[4];
    uint16_t              chapter;
    uint16_t              active_verse;
    char                  canonical_book[4];
    uint16_t              canonical_chapter;
    uint16_t              canonical_verse;
    bool                  book_missing;
    char                  missing_msg[192];
    uint8_t               link_group; /* 0 = Unlinked, 1..26 = 'A'..'Z' */
    bool                  show_footnotes;
    bool                  show_verse_numbers;
    bool                  highlight_wj;
    size_t                layout_cols;
    BredBibleDisplayLine* dlines;
    size_t                dline_count;
    size_t                dline_cap;
    KmRect                pill_rects[BRED_BIBLE_PILL_COUNT];
    bool                  pill_visible[BRED_BIBLE_PILL_COUNT];
    size_t                last_synced_scroll_line;
} BredBibleView;

typedef struct {
    size_t              search_buf_idx;
    char                source_translation_id[32];
    size_t              source_view_buf_idx;
    char                query[128];
    SummaUsfmSearchHit* hits;
    size_t              hit_count;
} BredBibleSearchState;

enum {
    BRED_BIBLE_CATALOG_MAX = 4,
};

struct BredBibleDownloadJob;

typedef struct BredBibleState {
    char                         data_dir[BRED_PATH_CAP];
    char                         catalog_url_override[BRED_BIBLE_CATALOG_MAX][BRED_PATH_CAP];
    BredBibleTranslation*        translations;
    size_t                       translation_count;
    size_t                       translation_cap;
    BredBibleView*               views;
    size_t                       view_count;
    size_t                       view_cap;
    BredBibleSearchState         search;
    struct BredBibleDownloadJob* dl_job;
    char                         pending_dl_id[32];
    bool                         pending_dl_split;
    bool                         default_show_footnotes;
    bool                         default_show_verse_numbers;
    bool                         default_highlight_wj;
    bool                         syncing;
} BredBibleState;

/* ── Lifecycle & Polling ──────────────────────────────────────────────────── */

BredBibleState* bred_bible_ensure(BredEditor* ed);
void            bred_bible_free(BredEditor* ed);
void            bred_bible_poll(BredEditor* ed);
void            bred_bible_on_buffer_killed(BredEditor* ed, size_t killed_idx);

/* ── Config & Catalog ─────────────────────────────────────────────────────── */

void                         bred_bible_set_data_dir(BredEditor* ed, const char* dir);
const char*                  bred_bible_data_dir(BredEditor* ed);
size_t                       bred_bible_catalog_count(void);
const BredBibleCatalogEntry* bred_bible_catalog_get(size_t index);
const BredBibleCatalogEntry* bred_bible_catalog_find(const char* id);
void                         bred_bible_set_catalog_url_override(BredEditor* ed, const char* id, const char* url);
bool                         bred_bible_is_installed(BredEditor* ed, const char* id);
bool                         bred_bible_is_downloading(const BredEditor* ed);

/* ── Core Reader API ──────────────────────────────────────────────────────── */

bool bred_bible_open(BredEditor* ed, const char* translation_id);
bool bred_bible_goto(BredEditor* ed, const char* ref_str);
bool bred_bible_switch_translation(BredEditor* ed, const char* translation_id);
bool bred_bible_add_translation(BredEditor* ed, const char* translation_id);
bool bred_bible_set_link_group(BredEditor* ed, uint8_t group);
bool bred_bible_unlink(BredEditor* ed);
bool bred_bible_prompt_download(BredEditor* ed, const char* translation_id, bool open_as_split);
bool bred_bible_confirm_download(BredEditor* ed);
void bred_bible_cancel_download(BredEditor* ed);
bool bred_bible_load_local(BredEditor* ed, const char* id, const char* path, const char* display_name);
bool bred_bible_search(BredEditor* ed, const char* query);
bool bred_bible_yank_verse(BredEditor* ed);
bool bred_bible_step_chapter(BredEditor* ed, int delta);
bool bred_bible_format_state(BredEditor* ed, char* out, size_t cap);

/* ── Internal Helpers Shared Between bred_bible*.c ────────────────────────── */

BredBibleTranslation* bred_bible_find_translation(BredBibleState* bs, const char* id);
BredBibleView*        bred_bible_find_view_for_buf(BredBibleState* bs, size_t buf_idx);
BredBibleView*        bred_bible_active_view(BredEditor* ed);
void                  bred_bible_rebuild_layout(BredEditor* ed, BredBibleView* view, size_t wrap_cols);
void                  bred_bible_sync_group(BredEditor* ed, BredBibleView* src, bool sync_scroll_only);
bool                  bred_bible_activate_downloaded(BredEditor* ed, const char* id, bool open_as_split);

/* Networking / storage helpers (bred_bible_net.c) */
bool bred_bible_net_start_download(BredEditor*                  ed,
                                   const BredBibleCatalogEntry* entry,
                                   const char*                  url_override,
                                   bool                         open_as_split);
void bred_bible_net_poll(BredEditor* ed);
void bred_bible_net_cancel(BredEditor* ed);
bool bred_bible_net_is_running(const BredEditor* ed);
bool bred_bible_net_status_text(const BredEditor* ed, char* out, size_t cap);
bool bred_bible_net_load_dir_or_zip(const char* path, BredBibleTranslation* out_tr, char* err, size_t err_cap);
bool bred_bible_net_is_dir_installed(const char* data_dir, const char* id);

/* ── UI / Input / Minibuffer Hooks ────────────────────────────────────────── */

bool bred_bible_is_minibuffer_mode(BredMinibufferMode mode);
void bred_bible_minibuffer_prompt(const BredEditor* ed, char* out, size_t cap, bool* out_show_cursor);
void bred_bible_minibuffer_populate_candidates(BredEditor* ed);
void bred_bible_minibuffer_complete(BredEditor* ed);
void bred_bible_minibuffer_submit(BredEditor* ed, BredMinibufferMode mode, const char* arg);
bool bred_bible_handle_key(BredEditor* ed, const KmInputState* input);
bool bred_bible_pane_handle_mouse(BredEditor* ed, const KmInputState* input);
void bred_bible_render_pane(BredEditor* ed, KmDrawList* dl, const BredTheme* th, size_t pane_idx, KmRect rect);
bool bred_bible_search_jump_at_point(BredEditor* ed);

#endif /* BRED_BRED_BIBLE_H */
