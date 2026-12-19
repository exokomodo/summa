#ifndef BRED_BRED_BAGIT_H
#define BRED_BRED_BAGIT_H

/*
 * bred/bred_bagit.h — Magit-inspired interactive Git UI for bred with hotkeys and mouse controls.
 */

#include <bred/bred_buffer.h>
#include <bred/bred_editor.h>
#include <komodo/km_types.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    BRED_BAGIT_DIFF_CTX = 0,
    BRED_BAGIT_DIFF_ADD,
    BRED_BAGIT_DIFF_DEL,
    BRED_BAGIT_DIFF_NO_NL,
} BredBagitDiffLineKind;

typedef enum {
    BRED_BAGIT_SEC_NONE = 0,
    BRED_BAGIT_SEC_UNTRACKED,
    BRED_BAGIT_SEC_UNSTAGED,
    BRED_BAGIT_SEC_STAGED,
    BRED_BAGIT_SEC_STASHES,
    BRED_BAGIT_SEC_RECENT,
    BRED_BAGIT_SEC_COUNT,
} BredBagitSectionKind;

typedef enum {
    BRED_BAGIT_ROW_HEADER = 0,
    BRED_BAGIT_ROW_BLANK,
    BRED_BAGIT_ROW_SECTION,
    BRED_BAGIT_ROW_FILE,
    BRED_BAGIT_ROW_HUNK,
    BRED_BAGIT_ROW_DIFF_LINE,
    BRED_BAGIT_ROW_STASH,
    BRED_BAGIT_ROW_COMMIT,
} BredBagitRowKind;

typedef enum {
    BRED_BAGIT_POPUP_NONE = 0,
    BRED_BAGIT_POPUP_HELP,
    BRED_BAGIT_POPUP_COMMIT,
    BRED_BAGIT_POPUP_BRANCH,
    BRED_BAGIT_POPUP_PULL,
    BRED_BAGIT_POPUP_PUSH,
    BRED_BAGIT_POPUP_FETCH,
    BRED_BAGIT_POPUP_LOG,
    BRED_BAGIT_POPUP_DIFF,
    BRED_BAGIT_POPUP_STASH,
    BRED_BAGIT_POPUP_REBASE,
    BRED_BAGIT_POPUP_MERGE,
    BRED_BAGIT_POPUP_RESET,
    BRED_BAGIT_POPUP_CHERRY,
} BredBagitPopupKind;

typedef enum {
    BRED_BAGIT_TB_REFRESH = 0,
    BRED_BAGIT_TB_STAGE_ALL,
    BRED_BAGIT_TB_COMMIT,
    BRED_BAGIT_TB_PULL,
    BRED_BAGIT_TB_PUSH,
    BRED_BAGIT_TB_BRANCH,
    BRED_BAGIT_TB_LOG,
    BRED_BAGIT_TB_STASH,
    BRED_BAGIT_TB_COUNT,
} BredBagitToolbarBtn;

typedef enum {
    BRED_BAGIT_COMMIT_NORMAL = 0,
    BRED_BAGIT_COMMIT_AMEND,
    BRED_BAGIT_COMMIT_EXTEND,
    BRED_BAGIT_COMMIT_REWORD,
} BredBagitCommitMode;

typedef enum {
    BRED_BAGIT_REMOTE_NONE = 0,
    BRED_BAGIT_REMOTE_PULL,
    BRED_BAGIT_REMOTE_PUSH,
    BRED_BAGIT_REMOTE_FETCH,
} BredBagitRemoteOp;

typedef struct {
    BredBagitDiffLineKind kind;
    size_t                old_line; /* 1-based, 0 if N/A */
    size_t                new_line; /* 1-based, 0 if N/A */
    char*                 raw;      /* includes leading +/-/ /\\ without trailing newline */
} BredBagitDiffLine;

typedef struct {
    char               header[256];
    size_t             old_start;
    size_t             old_count;
    size_t             new_start;
    size_t             new_count;
    BredBagitDiffLine* lines;
    size_t             line_count;
    size_t             line_cap;
    bool               folded;
} BredBagitHunk;

typedef struct {
    char           path[BRED_PATH_CAP];
    char           orig_path[BRED_PATH_CAP];
    char           status_code[32];
    char*          diff_header;
    BredBagitHunk* hunks;
    size_t         hunk_count;
    size_t         hunk_cap;
    bool           folded;
    bool           is_binary;
} BredBagitFileEntry;

typedef struct {
    char ref[32];
    char message[256];
} BredBagitStash;

typedef struct {
    char short_hash[16];
    char full_hash[64];
    char refs[128];
    char subject[256];
    char author[64];
    char date[32];
} BredBagitCommit;

typedef struct {
    BredBagitRowKind      kind;
    BredBagitSectionKind  section;
    size_t                item_idx;
    size_t                hunk_idx;
    size_t                diff_idx;
    BredBagitDiffLineKind diff_kind;
    size_t                target_line; /* 1-based line when visiting */
    bool                  foldable;
    bool                  folded;
    uint8_t               indent_level;
} BredBagitRow;

typedef struct {
    char*  data;
    size_t len;
    size_t cap;
} BredBagitStrBuf;

struct BredBagitProc;

typedef struct BredBagitState {
    char repo_root[BRED_PATH_CAP];
    char head_branch[128];
    char head_oid[64];
    char head_subject[256];
    bool detached;
    bool unborn;
    char upstream_name[128];
    char upstream_oid[64];
    char upstream_subject[256];
    int  ahead;
    int  behind;
    char push_remote[128];
    char push_oid[64];
    char push_subject[256];
    bool in_rebase;
    bool in_merge;
    bool in_cherry_pick;
    char state_label[128];

    BredBagitFileEntry* untracked;
    size_t              untracked_count;
    size_t              untracked_cap;
    BredBagitFileEntry* unstaged;
    size_t              unstaged_count;
    size_t              unstaged_cap;
    BredBagitFileEntry* staged;
    size_t              staged_count;
    size_t              staged_cap;
    BredBagitStash*     stashes;
    size_t              stash_count;
    size_t              stash_cap;
    BredBagitCommit*    recent;
    size_t              recent_count;
    size_t              recent_cap;

    bool sec_folded[BRED_BAGIT_SEC_COUNT];
    int  visibility_level;

    BredBagitRow* rows;
    size_t        row_count;
    size_t        row_cap;

    BredBagitPopupKind  popup;
    bool                popup_waiting_switch;
    bool                flag_commit_all;
    bool                flag_commit_signoff;
    bool                flag_commit_no_verify;
    bool                flag_branch_force;
    bool                flag_pull_rebase;
    bool                flag_pull_ff_only;
    bool                flag_push_force_lease;
    bool                flag_push_set_upstream;
    bool                flag_push_tags;
    bool                flag_fetch_prune;
    bool                flag_fetch_tags;
    bool                flag_log_graph;
    bool                flag_log_decorate;
    bool                flag_log_stat;
    bool                flag_diff_ignore_ws;
    bool                flag_diff_stat;
    bool                flag_stash_untracked;
    bool                flag_stash_keep_index;
    bool                flag_merge_no_ff;
    bool                flag_merge_squash;
    bool                flag_cherry_origin;
    bool                flag_cherry_no_commit;
    BredBagitCommitMode commit_mode;
    char                pending_reset_mode[16];
    BredBagitRemoteOp   pending_remote_op;
    char                pending_branch_orig[128];

    BredBagitSectionKind discard_section;
    char                 discard_path[BRED_PATH_CAP];
    size_t               discard_hunk_idx;
    size_t               discard_sel_l0;
    size_t               discard_sel_l1;
    bool                 discard_has_region;
    bool                 discard_is_hunk;
    char                 discard_stash_ref[32];
    char                 discard_desc[256];
    bool                 discard_is_hard_reset;
    char                 discard_reset_ref[128];

    size_t status_prev_buf_idx;
    size_t commit_return_buf_idx;

    int    hover_toolbar_btn;
    size_t hover_row;
    int    hover_row_action;
    int    hover_popup_item;
    KmRect popup_rect;

    struct BredBagitProc* proc;
    bool                  last_cmd_ok;
    int                   last_exit_code;
} BredBagitState;

/* ── Lifecycle & Async Polling ──────────────────────────────────────────────── */

BredBagitState* bred_bagit_ensure_state(BredEditor* ed);
void            bred_bagit_free(BredEditor* ed);
bool            bred_bagit_poll(BredEditor* ed);
bool            bred_bagit_wait(BredEditor* ed, uint32_t timeout_ms);
bool            bred_bagit_is_running(const BredEditor* ed);
bool            bred_bagit_kill_proc(BredEditor* ed);
void            bred_bagit_on_buffer_killed(BredEditor* ed, size_t killed_idx);

/* ── Entry Points & Views ───────────────────────────────────────────────────── */

bool bred_bagit_status(BredEditor* ed, const char* dir_override);
bool bred_bagit_refresh(BredEditor* ed);
bool bred_bagit_open_process_log(BredEditor* ed);
bool bred_bagit_show_log(BredEditor* ed, bool all_branches, bool oneline);
bool bred_bagit_show_diff(BredEditor* ed, const char* mode_or_range);
bool bred_bagit_show_commit(BredEditor* ed, const char* ref);

/* ── Staging, Discard & Commit Operations ───────────────────────────────────── */

bool bred_bagit_stage_at_point(BredEditor* ed);
bool bred_bagit_unstage_at_point(BredEditor* ed);
bool bred_bagit_stage_file(BredEditor* ed, BredBagitSectionKind sec, const char* path);
bool bred_bagit_unstage_file(BredEditor* ed, const char* path);
bool bred_bagit_stage_all(BredEditor* ed);
bool bred_bagit_unstage_all(BredEditor* ed);
bool bred_bagit_request_discard_at_point(BredEditor* ed);
bool bred_bagit_request_discard_row(BredEditor* ed, size_t line_idx);
bool bred_bagit_confirm_discard(BredEditor* ed);
bool bred_bagit_commit_open(BredEditor* ed, BredBagitCommitMode mode);
bool bred_bagit_commit_finish(BredEditor* ed);
bool bred_bagit_commit_abort(BredEditor* ed);

/* ── Git Operations Used by UI/Menus ────────────────────────────────────────── */

bool bred_bagit_stash_push(BredEditor* ed, const char* message, bool staged_only);
bool bred_bagit_stash_apply_or_pop(BredEditor* ed, const char* ref, bool pop);
bool bred_bagit_request_stash_drop(BredEditor* ed, const char* ref);
bool bred_bagit_branch_checkout(BredEditor* ed, const char* name);
bool bred_bagit_branch_create(BredEditor* ed, const char* name, bool checkout);
bool bred_bagit_branch_delete(BredEditor* ed, const char* name);
bool bred_bagit_branch_rename(BredEditor* ed, const char* old_name, const char* new_name);
bool bred_bagit_fetch(BredEditor* ed, bool all_remotes);
bool bred_bagit_pull(BredEditor* ed, const char* remote, const char* branch);
bool bred_bagit_push(BredEditor* ed, const char* remote, const char* branch);
bool bred_bagit_merge(BredEditor* ed, const char* ref);
bool bred_bagit_merge_abort(BredEditor* ed);
bool bred_bagit_merge_continue(BredEditor* ed);
bool bred_bagit_rebase(BredEditor* ed, const char* ref);
bool bred_bagit_rebase_op(BredEditor* ed, const char* op);
bool bred_bagit_cherry_pick(BredEditor* ed, const char* ref);
bool bred_bagit_cherry_pick_op(BredEditor* ed, const char* op);
bool bred_bagit_reset(BredEditor* ed, const char* mode, const char* ref);
bool bred_bagit_request_hard_reset(BredEditor* ed, const char* ref);
bool bred_bagit_visit_row(BredEditor* ed, size_t line_idx, bool prefer_diff_line);
bool bred_bagit_stage_row(BredEditor* ed, size_t line_idx, bool has_region, size_t l0, size_t l1);
bool bred_bagit_unstage_row(BredEditor* ed, size_t line_idx, bool has_region, size_t l0, size_t l1);

/* ── Folding & Status Buffer Builder ────────────────────────────────────────── */

bool bred_bagit_toggle_fold_at_line(BredEditor* ed, size_t line_idx);
bool bred_bagit_cycle_visibility(BredEditor* ed);
bool bred_bagit_set_visibility(BredEditor* ed, int level);
bool bred_bagit_rebuild_status_buffer(BredEditor* ed);

/* ── Minibuffer Hooks ───────────────────────────────────────────────────────── */

bool bred_bagit_is_minibuffer_mode(BredMinibufferMode mode);
void bred_bagit_minibuffer_prompt(const BredEditor* ed, char* out, size_t cap, bool* out_show_cursor);
void bred_bagit_minibuffer_populate_candidates(BredEditor* ed);
void bred_bagit_minibuffer_submit(BredEditor* ed, BredMinibufferMode mode, const char* arg);

/* ── Input, Rendering & Geometry ────────────────────────────────────────────── */

bool  bred_bagit_popup_active(const BredEditor* ed);
bool  bred_bagit_handle_key(BredEditor* ed, const KmInputState* input);
bool  bred_bagit_popup_handle_mouse(BredEditor* ed, const KmInputState* input);
bool  bred_bagit_pane_handle_mouse(BredEditor* ed, const KmInputState* input);
float bred_bagit_top_bar_height(const BredEditor* ed, const BredBuffer* buf);
bool  bred_bagit_toolbar_button_rect(
    const BredEditor* ed, const BredPane* pane, int idx, KmRect* out_rect, const char** out_label);
bool bred_bagit_commit_bar_button_rect(
    const BredEditor* ed, const BredPane* pane, int idx, KmRect* out_rect, const char** out_label);
size_t bred_bagit_row_action_count(const BredBagitState* bg, size_t line_idx);
bool   bred_bagit_row_action_rect(const BredEditor* ed,
                                  const BredPane*   pane,
                                  size_t            line_idx,
                                  size_t            action_idx,
                                  KmRect*           out_rect,
                                  const char**      out_label);
size_t bred_bagit_popup_item_count(const BredEditor* ed);
bool   bred_bagit_popup_item_rect(const BredEditor* ed,
                                  size_t            idx,
                                  KmRect*           out_rect,
                                  const char**      out_label,
                                  bool*             out_is_switch,
                                  bool*             out_switch_on);
void   bred_bagit_render_pane(BredEditor* ed, KmDrawList* dl, const BredTheme* th, size_t pane_idx, KmRect rect);
void   bred_bagit_render_commit_bar(
    BredEditor* ed, KmDrawList* dl, const BredTheme* th, const BredPane* pane, KmRect bar_rect);
void bred_bagit_render_popup(BredEditor* ed, KmDrawList* dl, const BredTheme* th, KmRect bounds, float echo_h);
void bred_bagit_view_line_color(
    const BredTheme* th, const char* line, size_t len, KmColor* out_fg, bool* out_has_bg, KmColor* out_bg);

/* ── Internal Helpers Shared with bred_bagit_ui.c ───────────────────────────── */

const BredBagitFileEntry*
bred_bagit_section_files(const BredBagitState* bg, BredBagitSectionKind sec, size_t* out_count);
bool bred_bagit_exec_view_cmd(
    BredEditor* ed, const char* buf_name, const char* const* argv, size_t argc, const char* title);
bool bred_bagit_run_sync_pub(BredEditor*        ed,
                             const char* const* argv,
                             size_t             argc,
                             const char*        stdin_data,
                             size_t             stdin_len,
                             BredBagitStrBuf*   out_stdout,
                             BredBagitStrBuf*   out_stderr,
                             int*               out_exit_code,
                             bool               log_always);
void bred_bagit_strbuf_free(BredBagitStrBuf* sb);
bool bred_bagit_strbuf_append_n(BredBagitStrBuf* sb, const char* s, size_t n);
bool bred_bagit_strbuf_append_cstr(BredBagitStrBuf* sb, const char* s);

#endif /* BRED_BRED_BAGIT_H */
