#ifndef BRED_BRED_HIGHLIGHT_H
#define BRED_BRED_HIGHLIGHT_H

/*
 * bred/bred_highlight.h — syntax highlighters defined in Scheme: tables of regex rules, or a procedure.
 */

#include <bred/bred_mode.h>
#include <bred/bred_syntax.h>
#include <komodo/km_cartridge.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct BredBuffer;

typedef struct BredHighlighter BredHighlighter;

/* The highlighter of the buffer's mode, or of the nearest parent mode with one; null when there is none, and the
 * buffer is plain text. */
BredHighlighter* bred_buffer_highlighter(const struct BredBuffer* buf);
/* The highlighter of `mode`, or of its nearest parent with one; null when there is none. */
BredHighlighter* bred_mode_highlighter(const BredModeRegistry* reg, BredMajorMode mode);
/* Unique among all highlighters ever defined; 0 for null. */
uint64_t bred_highlighter_id(const BredHighlighter* hl);
/* Covers a line with spans. `state` carries what is open across lines: for rules, the rule of the construct as
 * highlighter_state - 1 and its nesting as block_comment_depth, plus the state of the highlighter inside an #:inner
 * region as inner_state and inner_depth; for a procedure, the integer it returned. Sets past_first_line. */
void bred_highlighter_line(BredHighlighter* hl, const char* text, size_t len, BredLexState* state, BredSpanList* out);

void bred_highlighters_free(BredModeRegistry* reg);
bool bred_highlighters_copy(const BredModeRegistry* reg, BredModeRegistry* out);
void bred_highlighters_drop_owner(BredModeRegistry* reg, uint32_t owner);

bool bred_scm_define_highlighter(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);

#endif /* BRED_BRED_HIGHLIGHT_H */
