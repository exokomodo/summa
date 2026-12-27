#ifndef BRED_BRED_PROJECT_H
#define BRED_BRED_PROJECT_H

/*
 * bred/bred_project.h — project roots, the project file walker, inline diagnostics, and the file and
 * diagnostic primitives that the Scheme dired, grep, compile, and occur commands are built on.
 */

#include <bred/bred_buffer.h>
#include <komodo/km_cartridge.h>
#include <komodo/km_types.h>
#include <stdbool.h>
#include <stddef.h>

struct BredEditor;

typedef enum {
    BRED_DIAG_INFO = 0,
    BRED_DIAG_WARNING,
    BRED_DIAG_ERROR,
} BredDiagSeverity;

typedef struct {
    char             file[BRED_PATH_CAP];
    char             abs_path[BRED_PATH_CAP];
    size_t           line;
    size_t           col;
    BredDiagSeverity severity;
    char             message[256];
} BredErrorLoc;

bool bred_project_normalize_path(const char* in, char* out, size_t cap);
bool bred_project_path_join(const char* base, const char* rel, char* out, size_t cap);
bool bred_project_detect_root(const struct BredEditor* ed, char* out, size_t cap);
bool bred_project_find_marker_root(const char* dir_path, char* out, size_t cap);
void bred_editor_set_project_root(struct BredEditor* ed, const char* root_path);
bool bred_project_set_transient_dir(struct BredEditor* ed, const char* dir_path);
void bred_project_clear_transient_dir(struct BredEditor* ed);
void bred_project_on_buffer_opened(struct BredEditor* ed, BredBuffer* buf);

bool bred_fuzzy_score(const char* query, const char* candidate, int* out_score);
bool bred_project_collect_files(const char* root, char*** out_files, size_t* out_count, size_t max_files);
void bred_project_files_free(char** files, size_t count);

bool bred_parse_diagnostic_line(const char* line, char* out_file, size_t file_cap, size_t* out_line, size_t* out_col);
/* Opens the `file:line[:col]:` that starts the text. Relative files are looked up in `dir`, or without it where the
 * last compile or search ran. */
bool bred_project_jump_loc_text(struct BredEditor* ed, const char* line_text, const char* dir);
bool bred_project_query_replace_regexp(
    struct BredEditor* ed, const char* pattern, const char* replacement, bool* out_bad_regex, size_t* out_replaced);
size_t              bred_project_expand_capture(const char*   line_text,
                                                size_t        mstart,
                                                size_t        mend,
                                                const size_t* gstarts,
                                                const size_t* gends,
                                                uint32_t      gcount,
                                                const char*   tpl,
                                                char*         out,
                                                size_t        cap);
size_t              bred_project_save_modified_buffers(struct BredEditor* ed);
const BredErrorLoc* bred_diagnostic_at_line(const struct BredEditor* ed, const BredBuffer* buf, size_t line_0based);
bool                bred_project_echo_diagnostic_at_point(struct BredEditor* ed);
bool                bred_project_next_error_in_file(struct BredEditor* ed);
bool                bred_project_previous_error_in_file(struct BredEditor* ed);

bool bred_mkdir_p(const char* path);
bool bred_project_handle_special_key(struct BredEditor* ed, const KmInputState* input);
void bred_project_free(struct BredEditor* ed);

/* Scheme primitives, registered in bred_scheme.c. */
bool bred_scm_file_attributes(size_t, const KmHostValue*, KmHostValue*, char*, size_t, void*);
bool bred_scm_file_truename(size_t, const KmHostValue*, KmHostValue*, char*, size_t, void*);
bool bred_scm_make_directory(size_t, const KmHostValue*, KmHostValue*, char*, size_t, void*);
bool bred_scm_delete_file(size_t, const KmHostValue*, KmHostValue*, char*, size_t, void*);
bool bred_scm_set_diagnostics(size_t, const KmHostValue*, KmHostValue*, char*, size_t, void*);
bool bred_scm_modified_buffers(size_t, const KmHostValue*, KmHostValue*, char*, size_t, void*);
bool bred_scm_save_some_buffers(size_t, const KmHostValue*, KmHostValue*, char*, size_t, void*);
bool bred_scm_prefix_arg(size_t, const KmHostValue*, KmHostValue*, char*, size_t, void*);

#endif /* BRED_BRED_PROJECT_H */
