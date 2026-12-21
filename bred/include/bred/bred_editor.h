#ifndef BRED_BRED_EDITOR_H
#define BRED_BRED_EDITOR_H

/*
 * bred/bred_editor.h — multi-buffer, split-tree graphical mini-Emacs powered by Komodo + summa/scheme.
 */

#include <bred/bred_buffer.h>
#include <bred/bred_ergo.h>
#include <bred/bred_face.h>
#include <bred/bred_keymap.h>
#include <bred/bred_macro.h>
#include <bred/bred_make.h>
#include <bred/bred_mode.h>
#include <bred/bred_project.h>
#include <bred/bred_split.h>
#include <bred/bred_syntax.h>
#include <bred/bred_xref.h>
#include <komodo/km_cartridge.h>
#include <komodo/km_engine.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define BRED_INVALID_IDX ((size_t)-1)

enum {
    BRED_ECHO_CAP         = 256,
    BRED_MINI_HISTORY_CAP = 32,
    BRED_KILL_RING_CAP    = 32,
};

typedef enum {
    BRED_MINI_NONE = 0,
    BRED_MINI_MX,
    BRED_MINI_SWITCH_BUFFER,
    BRED_MINI_FIND_FILE,
    BRED_MINI_WRITE_FILE,
    BRED_MINI_KILL_BUFFER,
    BRED_MINI_DESCRIBE_CMD,
    BRED_MINI_APROPOS,
    BRED_MINI_CONFIRM_QUIT,
    BRED_MINI_CONFIRM_KILL,
    BRED_MINI_ISEARCH_FWD,
    BRED_MINI_ISEARCH_BWD,
    BRED_MINI_QREPL_FROM,
    BRED_MINI_QREPL_TO,
    BRED_MINI_QREPL_ACT,
    BRED_MINI_GOTO_LINE,
    BRED_MINI_LOAD_FILE,
    BRED_MINI_EVAL_EXPR,
    BRED_MINI_DIRED,
    BRED_MINI_DIRED_MKDIR,
    BRED_MINI_CONFIRM_DIRED_DELETE,
    BRED_MINI_PROJECT_FIND_FILE,
    BRED_MINI_GREP,
    BRED_MINI_GREP_REGEXP,
    BRED_MINI_COMPILE,
    BRED_MINI_COMPILE_DIR,
    BRED_MINI_CONFIRM_COMPILE_SAVE,
    BRED_MINI_ASYNC_SHELL,
    BRED_MINI_STRING_RECTANGLE,
    BRED_MINI_XREF_SELECT,
    BRED_MINI_IMENU,
    BRED_MINI_OCCUR,
    BRED_MINI_REGEX_OCCUR,
    BRED_MINI_REG_POINT,
    BRED_MINI_REG_JUMP,
    BRED_MINI_REG_COPY,
    BRED_MINI_REG_INSERT,
    BRED_MINI_DBG_LAUNCH,
    BRED_MINI_DBG_ATTACH,
    BRED_MINI_DBG_BP_COND,
    BRED_MINI_DBG_WATCH,
    BRED_MINI_DBG_SCHEME_WATCH,
    BRED_MINI_DBG_EVAL,
    BRED_MINI_DBG_MEM_ADDR,
    BRED_MINI_DBG_PAIR_ARRAY,
    BRED_MINI_DBG_GOTO_INDEX,
    BRED_MINI_DBG_PAGE_SIZE,
    BRED_MINI_MAKE_TARGET,
    BRED_MINI_MAKE_VAR,
    BRED_MINI_PROJECT_TRANSIENT_DIR,
    BRED_MINI_BAGIT_CONFIRM_DISCARD,
    BRED_MINI_BAGIT_BRANCH_CHECKOUT,
    BRED_MINI_BAGIT_BRANCH_CREATE,
    BRED_MINI_BAGIT_BRANCH_NEW,
    BRED_MINI_BAGIT_BRANCH_DELETE,
    BRED_MINI_BAGIT_BRANCH_RENAME,
    BRED_MINI_BAGIT_STASH_PUSH,
    BRED_MINI_BAGIT_DIFF_RANGE,
    BRED_MINI_BAGIT_REBASE,
    BRED_MINI_BAGIT_MERGE,
    BRED_MINI_BAGIT_RESET,
    BRED_MINI_BAGIT_CHERRY_PICK,
    BRED_MINI_BAGIT_REMOTE_BRANCH,
    BRED_MINI_BIBLE_GOTO,
    BRED_MINI_BIBLE_TRANSLATION,
    BRED_MINI_BIBLE_ADD_TRANSLATION,
    BRED_MINI_BIBLE_LINK,
    BRED_MINI_BIBLE_DOWNLOAD,
    BRED_MINI_BIBLE_CONFIRM_DOWNLOAD,
    BRED_MINI_BIBLE_SEARCH,
    BRED_MINI_BIBLE_LOAD_LOCAL,
    BRED_MINI_SCHEME, /* any prompt opened from Scheme; see BredPrompt */
    BRED_MINI_EXT_LOAD,
    BRED_MINI_EXT_RELOAD,
    BRED_MINI_EXT_UNLOAD,
    BRED_MINI_MODE_COUNT,
} BredMinibufferMode;

typedef enum {
    BRED_HOOK_AFTER_SAVE = 0,
    BRED_HOOK_FIND_FILE,
    BRED_HOOK_MODE,
    BRED_HOOK_PRE_COMMAND,
    BRED_HOOK_POST_COMMAND,
    BRED_HOOK_AFTER_CHANGE,
    BRED_HOOK_BEFORE_SAVE,
    BRED_HOOK_BUFFER_SWITCH,
    BRED_HOOK_KILL_BUFFER,
    BRED_HOOK_WINDOW_CHANGE,
    BRED_HOOK_EXIT,
    BRED_HOOK_COUNT,
} BredHookKind;

typedef struct {
    KmHostValue action;    /* procedure, or legacy expression string */
    uint32_t    init_gen;  /* init load that added the hook; 0 when added outside init */
    uint32_t    owner;     /* extension that added the hook (bred_extension.h), or 0 */
    uint32_t    failures;  /* in a row */
    uint64_t    buffer_id; /* 0 for a global hook */
} BredHook;

typedef struct {
    BredHook* items;
    size_t    count;
    size_t    cap;
} BredHookList;

typedef struct {
    const char* init_file;
    bool        no_init;
    const char* lisp_dir;
} BredInitOptions;

typedef struct {
    char*  items[BRED_MINI_HISTORY_CAP];
    size_t count;
} BredMiniHistory;

/* Transient list drawn over the panes; open while `lines` is not empty. */
typedef struct {
    KmHostValue lines;     /* list of strings */
    KmHostValue on_select; /* procedure of the chosen index, or nil for plain text */
    size_t      index;     /* highlighted line */
    size_t      top;       /* first visible line */
    size_t      pane_id;
    bool        at_point; /* below the pane's cursor, rather than centered over the pane */
} BredPopup;

typedef struct {
    char            name[64];
    BredMiniHistory entries;
} BredNamedHistory;

typedef enum {
    BRED_PROMPT_TEXT = 0,
    BRED_PROMPT_FILE,
    BRED_PROMPT_YES_NO,
} BredPromptStyle;

/* A prompt driven from Scheme. The procedures are owned references; on_accept is set while the prompt is open. */
typedef struct {
    BredPromptStyle style;
    char            text[128];
    char            history[64];
    KmHostValue     candidates; /* list of strings, procedure from the input to such a list, or nil */
    KmHostValue     on_accept;
    KmHostValue     on_cancel; /* procedure or nil */
    uint64_t        serial;
} BredPrompt;

typedef struct {
    size_t buf_idx;
    KmRect rect;       /* visible tab hit/draw rect clipped to tab strip */
    KmRect close_rect; /* visible close button rect clipped to tab strip */
    bool   active;     /* matches active pane's buffer */
    bool   modified;   /* buffer has unsaved edits */
    bool   visible;    /* intersects visible tab strip */
} BredTabRect;

typedef struct BredEditor {
    BredBuffer*    buffers;
    size_t         buffer_count;
    size_t         buffer_cap;
    uint64_t       last_buffer_id;
    BredPane*      panes;
    size_t         pane_count;
    size_t         pane_cap;
    size_t         next_pane_id;
    size_t         active_pane;
    size_t         last_main_pane_id; /* ordinary window that was active most recently */
    BredSplitNode* split_root;
    bool           has_viewport_bounds;
    KmRect         viewport_bounds;
    bool           show_tab_bar;
    KmRect         tab_bar_rect;
    float          tab_bar_scroll_x;
    size_t         tab_bar_hover_idx;
    bool           tab_bar_hover_close;

    size_t synced_buf_idx;
    size_t synced_cursor_line;
    size_t synced_cursor_col;
    size_t help_prev_buffer_idx;

    bool          prefix_cx;
    bool          has_prefix;
    BredKeyStroke pending_prefix;
    BredKeyStroke pending_strokes[BRED_KEY_CHORD_MAX];
    uint8_t       pending_len;
    bool          describe_key_mode;
    bool          describe_key_has_prefix;
    BredKeyStroke describe_key_prefix;
    BredKeyStroke describe_key_strokes[BRED_KEY_CHORD_MAX];
    uint8_t       describe_key_len;
    bool          uarg_active;
    bool          uarg_reading_digits;
    bool          uarg_has_digits;
    size_t        uarg_count;
    bool          bell_triggered;
    bool          quit_requested;
    bool          dark_theme;
    bool          show_paren_mode;
    bool          soft_wrap;
    bool          pane_unfocused;
    float         font_scale;
    uint8_t       recenter_cycle;

    BredMinibufferMode mini_mode;
    char               mini_input[BRED_PATH_CAP];
    size_t             mini_cursor;
    bool               mini_select_all;
    BredMiniHistory    mini_history[BRED_MINI_MODE_COUNT];
    int                mini_hist_pos;
    char               mini_hist_draft[BRED_PATH_CAP];
    char**             mini_candidates;
    size_t             mini_cand_count;
    size_t             mini_cand_cap;
    size_t             mini_cand_index;
    bool               mini_cand_cycled;
    size_t             confirm_buf_idx;
    BredPrompt         prompt;
    uint64_t           prompt_serial;
    BredNamedHistory*  prompt_histories;
    size_t             prompt_history_count;

    BredPopup popup;

    char   last_search[BRED_PATH_CAP];
    size_t isearch_orig_line;
    size_t isearch_orig_col;
    size_t isearch_orig_scroll_line;
    size_t isearch_orig_scroll_col;
    bool   isearch_found;
    bool   isearch_wrapped;
    size_t isearch_match_line;
    size_t isearch_match_col;
    size_t isearch_match_len;
    size_t isearch_match_idx;
    size_t isearch_match_total;
    bool   isearch_regex;
    bool   isearch_error;
    bool   qrepl_regex;
    char   qrepl_from[BRED_PATH_CAP];
    char   qrepl_to[BRED_PATH_CAP];
    size_t qrepl_replaced_count;

    char   echo[BRED_ECHO_CAP];
    char*  kill_ring[BRED_KILL_RING_CAP];
    size_t kill_ring_len;
    size_t kill_ring_head;
    bool   last_cmd_was_kill;
    bool   prev_cmd_was_kill;
    bool   last_cmd_was_yank;
    bool   prev_cmd_was_yank;
    size_t yank_start_line;
    size_t yank_start_col;
    size_t yank_end_line;
    size_t yank_end_col;
    size_t yank_ring_offset;
    char*  last_clipboard_pushed;

    bool           mouse_dragging_text;
    bool           mouse_dragging_scrollbar;
    size_t         mouse_scroll_pane_id;
    size_t         mouse_drag_pane_id;
    size_t         mouse_drag_anchor_line;
    size_t         mouse_drag_anchor_col;
    BredSplitNode* mouse_drag_divider;
    uint64_t       update_tick;
    uint64_t       last_click_tick;
    float          last_click_x;
    float          last_click_y;
    uint8_t        click_streak;

    BredCommand*    cmds;
    size_t          cmd_count;
    size_t          cmd_cap;
    BredKeyBinding* binds; /* global keymap */
    size_t          bind_count;
    size_t          bind_cap;

    BredModeRegistry modes;
    BredFaces        faces;

    char**                 load_paths;
    size_t                 load_path_count;
    size_t                 load_path_cap;
    char                   lisp_dir[BRED_PATH_CAP];
    char                   user_init_path[BRED_PATH_CAP];
    bool                   no_user_init;
    BredTheme              custom_dark;
    BredTheme              custom_light;
    bool                   has_custom_theme;
    BredHookList           hooks[BRED_HOOK_COUNT];
    int                    hook_depth;
    int                    command_depth;
    char                   hook_report[BRED_ECHO_CAP]; /* callback error to show again once the step is over */
    uint64_t               seen_buffer_id;             /* active buffer and window layout when their hooks last ran */
    uint64_t               seen_windows;
    struct BredTimer*      timers;
    int64_t                last_timer_id;
    double                 last_input_s;
    double                 test_clock_s; /* when positive, timers read this instead of the system clock */
    uint32_t               init_gen;
    bool                   loading_init;
    BredMiniHistory        repl_history;
    int                    repl_hist_pos;
    char                   repl_hist_draft[BRED_PATH_CAP];
    struct BredShellState* shells;
    struct BredDbgState*   dbg;
    struct BredBagitState* bagit;
    struct BredBibleState* bible;
    struct BredExtState*   ext;
    uint32_t               dbg_cond_bp_id;
    bool                   windmove_shift_arrows;

    char                    project_root[BRED_PATH_CAP];
    char                    transient_project_dir[BRED_PATH_CAP];
    BredMakeVar*            make_vars;
    size_t                  make_var_count;
    size_t                  make_var_cap;
    BredMakeTargetList      make_picker_targets;
    size_t*                 make_picker_filtered;
    size_t                  make_picker_filtered_count;
    size_t                  make_picker_filtered_cap;
    BredMakeFilterMode      make_picker_filter;
    bool                    make_picker_set_compile;
    char                    make_picker_dir[BRED_PATH_CAP];
    char                    make_picker_file[BRED_PATH_CAP];
    char                    project_active_root[BRED_PATH_CAP];
    char**                  project_files;
    size_t                  project_file_count;
    char                    dired_action_dir[BRED_PATH_CAP];
    char                    dired_delete_path[BRED_PATH_CAP];
    bool                    dired_delete_is_dir;
    char                    last_grep_query[BRED_PATH_CAP];
    char                    last_compile_cmd[BRED_PATH_CAP];
    char                    last_compile_dir[BRED_PATH_CAP];
    int                     last_compile_status;
    char                    compile_pending_cmd[BRED_PATH_CAP];
    char                    compile_pending_dir[BRED_PATH_CAP];
    bool                    compile_save_all;
    bool                    compile_prompt_save;
    struct BredCompileProc* compile_proc;
    struct BredProcess*     processes; /* started from Scheme, oldest first */
    int64_t                 last_process_id;
    BredErrorLoc*           error_locs;
    size_t                  error_loc_count;
    size_t                  error_loc_cap;
    size_t                  error_loc_next;
    char                    error_base_dir[BRED_PATH_CAP];

    bool            kmacro_recording;
    bool            kmacro_replaying;
    bool            kmacro_from_mx;
    uint8_t         kmacro_trigger_strokes;
    size_t          kmacro_pre_mx_len;
    BredMacroEvent* kmacro_rec;
    size_t          kmacro_rec_len;
    size_t          kmacro_rec_cap;
    BredMacroEvent* kmacro_saved;
    size_t          kmacro_saved_len;

    char** rect_kill_lines;
    size_t rect_kill_count;
    size_t rect_min_line;
    size_t rect_max_line;
    size_t rect_min_col;
    size_t rect_max_col;

    BredXrefMarker* xref_stack;
    size_t          xref_stack_len;
    size_t          xref_stack_cap;
    BredSymbolDef*  xref_matches;
    size_t          xref_match_count;
    size_t          xref_match_cap;
    size_t*         xref_filtered;
    size_t          xref_filtered_count;
    size_t          xref_filtered_cap;
    BredSymbolDef*  imenu_items;
    size_t          imenu_count;
    size_t          imenu_cap;
    size_t*         imenu_filtered;
    size_t          imenu_filtered_count;
    size_t          imenu_filtered_cap;

    bool   last_cmd_was_dabbrev;
    bool   prev_cmd_was_dabbrev;
    bool   dabbrev_active;
    size_t dabbrev_buf_idx;
    size_t dabbrev_line;
    size_t dabbrev_start_col;
    size_t dabbrev_end_col;
    char   dabbrev_prefix[128];
    char** dabbrev_cands;
    size_t dabbrev_cand_count;
    size_t dabbrev_cand_cap;
    size_t dabbrev_cand_idx;

    char occur_source_name[BRED_NAME_CAP];
    char occur_source_path[BRED_PATH_CAP];
    char last_occur_query[BRED_PATH_CAP];
    char last_regex_occur_query[BRED_PATH_CAP];

    BredRegisterSlot* registers;
    size_t            reg_count;
    size_t            reg_cap;

    KmEngine*    engine;
    KmCartridge* scheme;
    KmFontId     font_id;
    float        font_size;
    char         font_path[BRED_PATH_CAP];
    float        base_font_size;
} BredEditor;

bool bred_editor_init(BredEditor* ed, KmEngine* engine);
bool bred_editor_init_with_options(BredEditor* ed, KmEngine* engine, const BredInitOptions* opts);
void bred_editor_free(BredEditor* ed);
bool bred_editor_load_font(BredEditor* ed, KmEngine* engine, const char* ttf_path, float pixel_height);

size_t bred_editor_open_file(BredEditor* ed, const char* path);
size_t bred_editor_find_or_create_buffer(BredEditor* ed, const char* name);
size_t bred_editor_find_buffer(const BredEditor* ed, const char* name);
bool   bred_editor_kill_buffer(BredEditor* ed, size_t idx);
bool   bred_editor_switch_to_buffer_idx(BredEditor* ed, size_t idx);
/* 0 when there is no such buffer. */
uint64_t bred_editor_buffer_id(const BredEditor* ed, size_t idx);
size_t   bred_editor_buffer_index(const BredEditor* ed, uint64_t buffer_id);

/* Calls a procedure of no arguments with the given buffer active. The selected window shows it meanwhile, then goes
 * back to what it had unless the procedure moved it on. */
bool bred_editor_run_in_buffer(BredEditor* ed, uint64_t buffer_id, const KmHostValue* proc, char* err, size_t err_cap);

float       bred_tab_bar_height(const BredEditor* ed);
bool        bred_tab_bar_rect(const BredEditor* ed, KmRect* out_rect);
bool        bred_tab_bar_item_rect(const BredEditor* ed, size_t buf_idx, BredTabRect* out_tab);
bool        bred_tab_bar_scroll_buttons(const BredEditor* ed, KmRect* out_left_btn, KmRect* out_right_btn);
void        bred_tab_bar_scroll_by(BredEditor* ed, float delta_x);
void        bred_tab_bar_ensure_active_visible(BredEditor* ed);
bool        bred_editor_next_tab(BredEditor* ed);
bool        bred_editor_previous_tab(BredEditor* ed);
bool        bred_editor_close_tab(BredEditor* ed, size_t idx);
BredBuffer* bred_editor_active_buffer(BredEditor* ed);
size_t      bred_editor_active_buffer_idx(BredEditor* ed);
BredPane*   bred_editor_active_pane(BredEditor* ed);

void        bred_editor_ensure_layout(BredEditor* ed);
void        bred_editor_sync_for_render(BredEditor* ed);
void        bred_editor_sync_buf_from_pane(BredEditor* ed);
void        bred_editor_sync_pane_from_buf(BredEditor* ed);
void        bred_editor_load_pane_cursor(BredEditor* ed);
void        bred_editor_adjust_other_panes(BredEditor* ed,
                                           size_t      buf_idx,
                                           size_t      before_lines,
                                           size_t      before_line,
                                           size_t      before_col,
                                           size_t      before_line_len);
bool        bred_editor_set_active_mode(BredEditor* ed, BredMajorMode mode);
bool        bred_editor_save_active_buffer(BredEditor* ed, const char* path_override);
void        bred_editor_finish_edit_step(BredEditor* ed,
                                         size_t      before_pane_id,
                                         size_t      before_buf_idx,
                                         size_t      before_lines,
                                         size_t      before_line,
                                         size_t      before_col,
                                         size_t      before_line_len);
void        bred_pane_clamp_cursor(const BredBuffer* buf, BredPane* p);
bool        bred_pane_ordered_region(const BredPane* p, size_t* l0, size_t* c0, size_t* l1, size_t* c1);
size_t      bred_editor_pane_index_by_id(const BredEditor* ed, size_t pane_id);
const char* bred_editor_kill_newest(const BredEditor* ed);
void        bred_editor_kill_ring_push(BredEditor* ed, const char* text);
bool        bred_editor_split_window(BredEditor* ed, BredSplitDir dir);
bool        bred_editor_delete_window(BredEditor* ed);
bool        bred_editor_delete_window_id(BredEditor* ed, size_t pane_id);
bool        bred_editor_delete_other_windows(BredEditor* ed);
bool        bred_editor_select_window(BredEditor* ed, size_t pane_idx);
void        bred_editor_set_window_buffer(BredEditor* ed, size_t pane_idx, size_t buf_idx);
/* Shows a buffer in the side window docked at `side`, creating it if needed, without selecting it. `size` counts text
 * columns (left, right) or lines (top, bottom); 0 keeps the current size. Returns the pane id, or 0. */
size_t bred_editor_display_side_buffer(BredEditor* ed, size_t buf_idx, BredSide side, size_t size);
/* Whole text columns and lines that fit in a pane. */
void bred_editor_window_size(BredEditor* ed, size_t pane_idx, size_t* out_cols, size_t* out_lines);
bool bred_editor_other_window(BredEditor* ed);
bool bred_editor_windmove(BredEditor* ed, int dx, int dy);
bool bred_editor_swap_window(BredEditor* ed);
bool bred_editor_rotate_window(BredEditor* ed);
bool bred_editor_transpose_frame(BredEditor* ed);
bool bred_editor_shrink_window(BredEditor* ed);
void bred_editor_tick(BredEditor* ed);

void bred_editor_log(BredEditor* ed, const char* msg);
enum {
    BRED_MESSAGES_DEFAULT = 50
};
/* ((echo . str) (messages str ...)): the echo area and the last `count` lines of *messages*, oldest first. */
KmHostValue bred_editor_messages(const BredEditor* ed, size_t count);
bool        bred_editor_eval_cstr(BredEditor* ed, const char* expr, char* out_buf, size_t out_cap);
bool        bred_editor_eval_before_point(BredEditor* ed);
bool        bred_editor_eval_buffer(BredEditor* ed);
bool        bred_editor_exec_command(BredEditor* ed, const char* cmd_name);
/* Runs a command without waiting for the user: each prompt it opens takes the next of `answers` (strings, or
 * booleans for yes/no). A prompt left without a usable answer is canceled and reported in err_buf. */
bool bred_editor_exec_command_with_answers(
    BredEditor* ed, const char* cmd_name, const KmHostValue* answers, size_t count, char* err_buf, size_t err_cap);
bool bred_editor_open_term(BredEditor* ed);
/* Horizontal space in a pane, beside the gutter, that text never uses: left pad, scrollbar, right pad. */
static const float BRED_PANE_TEXT_PAD = 18.0f;

typedef struct {
    int   digits;
    float scale;
    float char_w;
    float line_h;
    float glyph_h;
    float modeline_h;
    float bp_r;
    float bp_pad;
    float bp_cx_off;
    float bp_col_w;
    float lnum_x_off;
    float diag_x_off;
    float gutter_w;
} BredGutterMetrics;

BredGutterMetrics bred_editor_gutter_metrics(const BredEditor* ed, const BredBuffer* buf);
/* Height taken above the text by the header line or a built-in toolbar. */
float bred_pane_top_inset(const BredEditor* ed, const BredPane* pane, const BredBuffer* buf);
/* Screen rectangle of the character cell at the pane's cursor. */
KmRect bred_pane_point_rect(const BredEditor* ed, const BredPane* pane);

void bred_editor_render_to_list(BredEditor* ed, KmEngine* engine, KmDrawList* dl, KmRect bounds);

void bred_minibuffer_open(BredEditor* ed, BredMinibufferMode mode, const char* initial);
void bred_minibuffer_history_push(BredEditor* ed, BredMinibufferMode mode, const char* entry);
bool bred_minibuffer_push_candidate(BredEditor* ed, const char* s);
/* Opens a prompt that calls back into Scheme, taking ownership of the procedures in `prompt`. */
void bred_prompt_open(BredEditor* ed, BredPrompt prompt, const char* initial);
bool bred_minibuffer_complete(BredEditor* ed);
void bred_minibuffer_clear_candidates(BredEditor* ed);
void bred_minibuffer_free(BredEditor* ed);
void bred_minibuffer_handle(BredEditor* ed, const KmInputState* input);
void bred_minibuffer_prompt(const BredEditor* ed, char* out, size_t cap, bool* out_show_cursor);
/* True while a command waits for input: an open minibuffer, or describe-key waiting for a chord. */
bool bred_minibuffer_waiting(const BredEditor* ed);
/* Answers the open prompt as if `text` replaced its contents and RET was pressed. Single-key prompts take the first
 * character, describe-key takes a chord. False when nothing waits or `text` is too long for the minibuffer. */
bool bred_minibuffer_answer(BredEditor* ed, const char* text);
/* Leaves the open prompt as Escape would, and never leaves another one open. */
void bred_minibuffer_cancel(BredEditor* ed);
bool bred_search_find_on_line(const char* text, size_t len, const char* query, size_t start_col, size_t* out_col);

bool bred_show_help_text(BredEditor* ed, char* owned_text);
/* Advances shells, compiles, debuggers, terminals and downloads. bred_editor_update calls it every frame. */
void bred_editor_poll(BredEditor* ed);
void bred_editor_update(BredEditor* ed, const KmInputState* input);
void bred_editor_render(BredEditor* ed, KmEngine* engine);

#endif /* BRED_BRED_EDITOR_H */
