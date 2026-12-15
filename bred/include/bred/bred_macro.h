#ifndef BRED_BRED_MACRO_H
#define BRED_BRED_MACRO_H

/*
 * bred/bred_macro.h — keyboard macros, universal prefix argument, and rectangle editing.
 */

#include <komodo/km_types.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct BredEditor;

typedef struct {
    int      key;
    uint32_t mods;
    char     text[KM_INPUT_TEXT_CAP];
    size_t   text_len;
} BredMacroEvent;

void bred_kmacro_record_input(struct BredEditor* ed, const KmInputState* input);
bool bred_kmacro_start(struct BredEditor* ed);
bool bred_kmacro_end(struct BredEditor* ed);
bool bred_kmacro_end_and_call(struct BredEditor* ed);
void bred_kmacro_abort_recording(struct BredEditor* ed);

bool   bred_uarg_command(struct BredEditor* ed);
size_t bred_uarg_take(struct BredEditor* ed, bool* out_had_arg);
void   bred_uarg_reset(struct BredEditor* ed);

bool bred_rect_kill(struct BredEditor* ed);
bool bred_rect_yank(struct BredEditor* ed);
bool bred_rect_string_prompt(struct BredEditor* ed);
bool bred_rect_string_apply(struct BredEditor* ed, const char* replacement);

void bred_macro_free(struct BredEditor* ed);

#endif /* BRED_BRED_MACRO_H */
