#ifndef BRED_BRED_ERGO_H
#define BRED_BRED_ERGO_H

/*
 * bred/bred_ergo.h — dabbrev-expand, occur, Emacs registers, and smart TAB indentation.
 */

#include <bred/bred_buffer.h>
#include <stdbool.h>
#include <stddef.h>

struct BredEditor;

typedef enum {
    BRED_REG_EMPTY = 0,
    BRED_REG_POINT,
    BRED_REG_TEXT,
} BredRegisterKind;

typedef struct {
    char             key;
    BredRegisterKind kind;
    char             path[BRED_PATH_CAP];
    char             buf_name[BRED_NAME_CAP];
    size_t           line; /* 0-based */
    size_t           col;  /* 0-based */
    char*            text;
} BredRegisterSlot;

bool bred_dabbrev_expand(struct BredEditor* ed);
void bred_dabbrev_reset(struct BredEditor* ed);

bool bred_occur_run(struct BredEditor* ed, const char* query);
bool bred_occur_show_buffer(
    struct BredEditor* ed, const char* header, const char* body, const char* src_buf_name, const char* src_path);
bool bred_occur_jump_at_point(struct BredEditor* ed);

bool bred_reg_point_to(struct BredEditor* ed, char key);
bool bred_reg_jump_to(struct BredEditor* ed, char key);
bool bred_reg_copy_to(struct BredEditor* ed, char key);
bool bred_reg_insert(struct BredEditor* ed, char key);

bool bred_indent_for_tab(struct BredEditor* ed);
bool bred_dedent_for_tab(struct BredEditor* ed);
void bred_ergo_free(struct BredEditor* ed);

#endif /* BRED_BRED_ERGO_H */
