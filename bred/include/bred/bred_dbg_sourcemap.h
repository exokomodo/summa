#ifndef BRED_BRED_DBG_SOURCEMAP_H
#define BRED_BRED_DBG_SOURCEMAP_H

/*
 * bred/bred_dbg_sourcemap.h — bidirectional debugger path mapping, source jumping, and the marks drawn on source
 * lines. The debugger itself is lisp/bred/debug-session.sld, which reaches this as (bred debug-native). Zero external
 * dependencies. C23.
 */

#include <stdbool.h>
#include <stddef.h>

struct BredEditor;
struct BredBuffer;

/* Path rewrite rules and line marks, at BredEditor.dbg. */
typedef struct BredDbgSource BredDbgSource;

typedef enum {
    BRED_DBG_MARK_NONE = 0,
    BRED_DBG_MARK_BREAKPOINT,
    BRED_DBG_MARK_CONDITION,
    BRED_DBG_MARK_UNVERIFIED,
    BRED_DBG_MARK_DISABLED,
    BRED_DBG_MARK_PC,    /* where the target is stopped */
    BRED_DBG_MARK_FRAME, /* the call shown in the selected frame, further up the stack */
} BredDbgMarkKind;

/* What to draw on one line. */
typedef struct {
    BredDbgMarkKind breakpoint; /* NONE, or one of the breakpoint kinds */
    bool            is_pc;
    bool            is_frame;
    bool            has_span;   /* the expression at [col_start, col_end), 0-based, belongs to the selected frame */
    bool            is_pc_span; /* and that frame is where the target is stopped */
    size_t          col_start;
    size_t          col_end;
} BredDbgLineMarks;

/* Registers (bred debug-native). */
void bred_dbg_sourcemap_attach(struct BredEditor* ed);
void bred_dbg_sourcemap_free(struct BredEditor* ed);

bool bred_dbg_sourcemap_add(struct BredEditor* ed, const char* target_prefix, const char* local_prefix);
void bred_dbg_sourcemap_clear(struct BredEditor* ed);
void bred_dbg_sourcemap_set_comp_dir(struct BredEditor* ed, const char* comp_dir);

/* The path here for one in the debug info. Prefers the spelling of an open buffer. */
bool bred_dbg_sourcemap_to_local(const struct BredEditor* ed, const char* raw_path, char* out, size_t cap);
/* The path the debug info uses for one here. raw_files are paths seen in debug info, and cwd is that of the target. */
bool bred_dbg_sourcemap_to_remote(const struct BredEditor* ed,
                                  const char*              local_path,
                                  const char*              cwd,
                                  const char* const*       raw_files,
                                  size_t                   raw_file_count,
                                  char*                    out,
                                  size_t                   cap);

/* Shows a location in a pane with a source buffer; col_1based is 0 for the start of the line. */
bool bred_dbg_jump_to_location(struct BredEditor* ed, const char* raw_path, size_t line_1based, size_t col_1based);

/* False when the line has no marks. */
bool bred_dbg_line_marks(const struct BredEditor* ed,
                         const struct BredBuffer* buf,
                         size_t                   line_1based,
                         BredDbgLineMarks*        out);

#endif /* BRED_BRED_DBG_SOURCEMAP_H */
