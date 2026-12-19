#ifndef BRED_BRED_DBG_SOURCEMAP_H
#define BRED_BRED_DBG_SOURCEMAP_H

/*
 * bred/bred_dbg_sourcemap.h — bidirectional debugger path mapping & visual source jumping.
 * Zero external dependencies. C23.
 */

#include <bred/bred_dbg.h>
#include <stdbool.h>
#include <stddef.h>

struct BredEditor;
struct BredBuffer;

bool bred_dbg_sourcemap_add(struct BredEditor* ed, const char* target_prefix, const char* local_prefix);
void bred_dbg_sourcemap_clear(struct BredEditor* ed);
void bred_dbg_sourcemap_set_comp_dir(struct BredEditor* ed, const char* comp_dir);

bool bred_dbg_paths_same_file(const char* a, const char* b);
bool bred_dbg_sourcemap_to_local(
    const BredDbgState* dbg, const struct BredEditor* ed, const char* raw_path, char* out, size_t cap);
bool bred_dbg_sourcemap_to_remote(const BredDbgState* dbg, const char* local_path, char* out, size_t cap);

bool bred_dbg_jump_to_location(struct BredEditor* ed, const char* raw_path, size_t line_1based);
bool bred_dbg_jump_to_frame(struct BredEditor* ed, size_t frame_idx);

/* Return true if buffer holds the selected frame or top PC line (setting *out_is_top). */
bool bred_dbg_buffer_line_role(
    const BredDbgState* dbg, const struct BredBuffer* buf, size_t line_1based, bool* out_is_top, bool* out_is_caller);

/* Return true if line_1based intersects the active frame's S-form span, writing 0-based [start, end) columns. */
bool bred_dbg_buffer_active_span(const BredDbgState*      dbg,
                                 const struct BredBuffer* buf,
                                 size_t                   line_1based,
                                 size_t*                  out_col_start_0,
                                 size_t*                  out_col_end_0,
                                 bool*                    out_is_top);

/* Extract identifier at (line, col) and echo value preview when stopped. */
bool bred_dbg_preview_at_point(struct BredEditor* ed);

#endif /* BRED_BRED_DBG_SOURCEMAP_H */
