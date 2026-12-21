#ifndef BRED_BRED_BUFFER_H
#define BRED_BRED_BUFFER_H

/*
 * bred/bred_buffer.h — line-array text buffer with delta undo/redo and s-expr scanner.
 */

#include <bred/bred_mode.h>
#include <bred/bred_props.h>
#include <bred/bred_syntax.h>
#include <komodo/km_cartridge.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    BRED_NAME_CAP = 64,
    BRED_PATH_CAP = 512,
};

typedef struct {
    char*  text;
    size_t len;
    size_t cap;
} BredLine;

typedef enum {
    BRED_EDIT_INSERT = 0,
    BRED_EDIT_DELETE,
} BredEditKind;

typedef struct {
    BredEditKind kind;
    size_t       line;
    size_t       col;
    size_t       end_line;
    size_t       end_col;
    char*        text;
    size_t       len;
    size_t       cursor_before_line;
    size_t       cursor_before_col;
    size_t       cursor_after_line;
    size_t       cursor_after_col;
    uint64_t     rev_before;
    uint64_t     rev_after;
    uint64_t     group_id;
    BredPropList props; /* what the text had when it was last deleted */
} BredEditOp;

typedef enum {
    BRED_BUF_NORMAL = 0,
    BRED_BUF_DIRED,
    BRED_BUF_GREP,
    BRED_BUF_COMPILE,
    BRED_BUF_OCCUR,
    BRED_BUF_SHELL,
    BRED_BUF_TERM,
    BRED_BUF_DBG_CONSOLE,
    BRED_BUF_BAGIT,
    BRED_BUF_BAGIT_COMMIT,
    BRED_BUF_BAGIT_VIEW,
    BRED_BUF_BIBLE,
    BRED_BUF_BIBLE_SEARCH,
} BredBufferKind;

struct TerminalKernelState;

/* Clickable text: the bytes [start, end) of one line. */
typedef struct {
    size_t      line;
    size_t      start;
    size_t      end;
    KmHostValue action; /* owned Scheme procedure */
} BredButton;

typedef struct {
    char     name[256];
    bool     is_dir;
    uint64_t size;
    uint32_t mode;
} BredDiredEntry;

/* Edits since the change hooks last ran, merged: lines start..old_end became start..end. 0-based, inclusive. */
typedef struct {
    bool   pending;
    size_t start;
    size_t end;
    size_t old_end;
} BredChange;

typedef struct BredBuffer {
    BredChange      change;
    char            name[BRED_NAME_CAP];
    char            path[BRED_PATH_CAP];
    char            project_dir[BRED_PATH_CAP];
    BredMajorMode   mode; /* index in `modes` */
    BredBufferKind  kind;
    BredDiredEntry* dired_entries;
    size_t          dired_entry_count;
    size_t          dired_entry_cap;
    BredLine*       lines;
    size_t          line_count;
    size_t          line_cap;
    size_t          cursor_line;
    size_t          cursor_col;
    size_t          goal_col;
    bool            dirty;
    bool            read_only;
    bool            is_repl;
    size_t          repl_prompt_line;
    size_t          repl_prompt_col;

    BredEditOp*                 undo_ops;
    size_t                      undo_len;
    size_t                      undo_cap;
    size_t                      undo_cursor;
    uint64_t                    revision;
    uint64_t                    saved_revision;
    uint64_t                    next_revision;
    uint64_t                    active_group_id;
    uint64_t                    next_group_id;
    uint32_t                    group_depth;
    bool                        in_group;
    bool                        undo_can_coalesce;
    BredEditKind                undo_last_kind;
    bool                        undo_last_was_space;
    uint64_t                    undo_last_time_ms;
    uint64_t                    current_time_ms;
    BredSyntaxCache             syntax_cache;
    struct TerminalKernelState* term;

    BredPropList props;    /* text properties */
    BredPropList overlays; /* latest last */
    BredPropList cut;      /* properties of the text deleted last */
    size_t       next_overlay_id;
    bool         edit_refused; /* read-only text stopped an edit; the editor reports and clears it */

    BredButton* buttons;
    size_t      button_count;
    size_t      button_cap;
    char*       mode_line;   /* replaces the default status text when set */
    char*       header_line; /* shown above the text when set */

    uint64_t                id;     /* unique within the editor, unlike the name and the index */
    const BredModeRegistry* modes;  /* the editor's; null outside one */
    BredMajorMode*          minors; /* enabled minor modes, latest last */
    size_t                  minor_count;
    BredLocal*              locals;
    size_t                  local_count;
    KmHostValue             revert;  /* owned Scheme procedure that fills the buffer, or nil */
    bool                    special; /* made by bred/create-special-buffer! */
    bool                    dying;   /* being killed; its modes have been left */
} BredBuffer;

bool bred_buffer_init(BredBuffer* buf, const char* name);
void bred_buffer_free(BredBuffer* buf);

bool bred_buffer_set_text(BredBuffer* buf, const char* text);
/* Buttons follow edits made around them. One is dropped when an edit lands inside it, and all when the text is
 * replaced. The action is cloned. */
bool bred_buffer_add_button(BredBuffer* buf, size_t line, size_t start, size_t end, const KmHostValue* action);
const BredButton* bred_buffer_button_at(const BredBuffer* buf, size_t line, size_t col);
void              bred_buffer_clear_buttons(BredBuffer* buf);

char* bred_buffer_to_string(const BredBuffer* buf, size_t* out_len);
bool  bred_buffer_load_file(BredBuffer* buf, const char* path);
bool  bred_buffer_save_file(BredBuffer* buf, const char* path_override);

/* Attach a clone of `prop` to its range, clamped to the text. They work in read-only buffers and are not undo steps,
 * but undoing a deletion brings back the properties of its text. Replacing all text drops both. */
bool bred_buffer_put_property(BredBuffer* buf, const BredProp* prop);
/* Returns the overlay's id, or 0 for an empty range. */
size_t bred_buffer_add_overlay(BredBuffer* buf, size_t l0, size_t c0, size_t l1, size_t c1, unsigned face);

void bred_buffer_set_time_ms(BredBuffer* buf, uint64_t now_ms);
void bred_buffer_break_undo_coalesce(BredBuffer* buf);
void bred_buffer_undo_begin_group(BredBuffer* buf);
void bred_buffer_undo_end_group(BredBuffer* buf);
bool bred_buffer_undo(BredBuffer* buf);
bool bred_buffer_redo(BredBuffer* buf);

char* bred_buffer_get_range(const BredBuffer* buf, size_t l0, size_t c0, size_t l1, size_t c1, size_t* out_len);
bool  bred_buffer_delete_range(BredBuffer* buf, size_t l0, size_t c0, size_t l1, size_t c1, bool record_undo);
bool  bred_buffer_replace_range(
    BredBuffer* buf, size_t l0, size_t c0, size_t l1, size_t c1, const char* text, size_t len, bool record_undo);

/* Byte offset one codepoint after / before `off` in `text[0..len)`. An offset inside a character
 * steps to that character's end / start. Invalid bytes step one at a time. */
size_t bred_utf8_next(const char* text, size_t len, size_t off);
size_t bred_utf8_prev(const char* text, size_t len, size_t off);

bool  bred_buffer_insert_char(BredBuffer* buf, char ch, bool record_undo);
bool  bred_buffer_insert_text(BredBuffer* buf, const char* text, size_t len, bool record_undo);
bool  bred_buffer_backspace(BredBuffer* buf, bool record_undo);
bool  bred_buffer_delete_char(BredBuffer* buf, bool record_undo);
char* bred_buffer_kill_line(BredBuffer* buf, bool record_undo);

void bred_buffer_move(BredBuffer* buf, int dline, int dcol);
void bred_buffer_move_vert(BredBuffer* buf, int dline);
void bred_buffer_move_bol(BredBuffer* buf);
void bred_buffer_move_eol(BredBuffer* buf);
void bred_buffer_move_bob(BredBuffer* buf);
void bred_buffer_move_eob(BredBuffer* buf);

void  bred_buffer_move_word_forward(BredBuffer* buf);
void  bred_buffer_move_word_backward(BredBuffer* buf);
char* bred_buffer_kill_word_forward(BredBuffer* buf, bool record_undo);
char* bred_buffer_kill_word_backward(BredBuffer* buf, bool record_undo);
void  bred_buffer_word_bounds_at(
    const BredBuffer* buf, size_t line, size_t col, size_t* out_start_col, size_t* out_end_col);

void  bred_buffer_move_sexp_forward(BredBuffer* buf);
void  bred_buffer_move_sexp_backward(BredBuffer* buf);
char* bred_buffer_kill_sexp(BredBuffer* buf, bool record_undo);

bool bred_buffer_newline_and_indent(BredBuffer* buf, bool record_undo);
bool bred_buffer_open_line(BredBuffer* buf, bool record_undo);

char* bred_buffer_extract_sexpr_before_point(const BredBuffer* buf);
bool  bred_sexpr_is_complete(const char* text, size_t len);

#endif /* BRED_BRED_BUFFER_H */
