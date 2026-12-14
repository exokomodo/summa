#ifndef BRED_BRED_BUFFER_H
#define BRED_BRED_BUFFER_H

/*
 * bred/bred_buffer.h — line-array text buffer with undo snapshots and s-expr scanner.
 */

#include <stdbool.h>
#include <stddef.h>

enum {
    BRED_MAX_UNDO = 64,
    BRED_NAME_CAP = 64,
    BRED_PATH_CAP = 512,
};

typedef struct {
    char*  text;
    size_t len;
    size_t cap;
} BredLine;

typedef struct {
    BredLine* lines;
    size_t    line_count;
    size_t    cursor_line;
    size_t    cursor_col;
} BredUndoSnap;

typedef struct {
    char         name[BRED_NAME_CAP];
    char         path[BRED_PATH_CAP];
    BredLine*    lines;
    size_t       line_count;
    size_t       line_cap;
    size_t       cursor_line;
    size_t       cursor_col;
    bool         dirty;
    BredUndoSnap undo[BRED_MAX_UNDO];
    size_t       undo_count;
} BredBuffer;

bool bred_buffer_init(BredBuffer* buf, const char* name);
void bred_buffer_free(BredBuffer* buf);

bool  bred_buffer_set_text(BredBuffer* buf, const char* text);
char* bred_buffer_to_string(const BredBuffer* buf, size_t* out_len);
bool  bred_buffer_load_file(BredBuffer* buf, const char* path);
bool  bred_buffer_save_file(BredBuffer* buf, const char* path_override);

void bred_buffer_push_undo(BredBuffer* buf);
bool bred_buffer_undo(BredBuffer* buf);

bool  bred_buffer_insert_char(BredBuffer* buf, char ch, bool record_undo);
bool  bred_buffer_insert_text(BredBuffer* buf, const char* text, size_t len, bool record_undo);
bool  bred_buffer_backspace(BredBuffer* buf, bool record_undo);
bool  bred_buffer_delete_char(BredBuffer* buf, bool record_undo);
char* bred_buffer_kill_line(BredBuffer* buf, bool record_undo);

void bred_buffer_move(BredBuffer* buf, int dline, int dcol);
void bred_buffer_move_bol(BredBuffer* buf);
void bred_buffer_move_eol(BredBuffer* buf);
void bred_buffer_move_bob(BredBuffer* buf);
void bred_buffer_move_eob(BredBuffer* buf);

char* bred_buffer_extract_sexpr_before_point(const BredBuffer* buf);

#endif /* BRED_BRED_BUFFER_H */
