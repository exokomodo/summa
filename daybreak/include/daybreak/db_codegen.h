#ifndef DAYBREAK_DB_CODEGEN_H
#define DAYBREAK_DB_CODEGEN_H

/*
 * daybreak/db_codegen.h — module resolver & portable C23 code generator for Daybreak.
 */

#include <daybreak/db_ast.h>
#include <stdbool.h>
#include <stddef.h>

typedef struct {
    bool        emit_line_directives;
    const char* source_name; /* optional logical/file path for in-memory compilation */
} DbCompileOptions;

bool db_compile_file_to_cstr_ex(const char*             entry_path,
                                const char* const*      search_dirs,
                                size_t                  search_dir_count,
                                const DbCompileOptions* opts,
                                char**                  out_c_source,
                                size_t*                 out_len,
                                char**                  out_debug_map_json,
                                size_t*                 out_debug_map_len,
                                char*                   err_buf,
                                size_t                  err_cap);

bool db_compile_cstr_to_cstr_ex(const char*             source,
                                const char*             base_dir,
                                const char* const*      search_dirs,
                                size_t                  search_dir_count,
                                const DbCompileOptions* opts,
                                char**                  out_c_source,
                                size_t*                 out_len,
                                char**                  out_debug_map_json,
                                size_t*                 out_debug_map_len,
                                char*                   err_buf,
                                size_t                  err_cap);

bool db_compile_file_to_cstr(const char*        entry_path,
                             const char* const* search_dirs,
                             size_t             search_dir_count,
                             char**             out_c_source,
                             size_t*            out_len,
                             char*              err_buf,
                             size_t             err_cap);

bool db_compile_cstr_to_cstr(const char*        source,
                             const char*        base_dir,
                             const char* const* search_dirs,
                             size_t             search_dir_count,
                             char**             out_c_source,
                             size_t*            out_len,
                             char*              err_buf,
                             size_t             err_cap);

#endif /* DAYBREAK_DB_CODEGEN_H */
