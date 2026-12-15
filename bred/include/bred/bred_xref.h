#ifndef BRED_BRED_XREF_H
#define BRED_BRED_XREF_H

/*
 * bred/bred_xref.h — cross-project symbol indexer, xref M-./M-,, and imenu.
 */

#include <bred/bred_buffer.h>
#include <bred/bred_syntax.h>
#include <stdbool.h>
#include <stddef.h>

struct BredEditor;

typedef enum {
    BRED_SYM_FUNC = 0,
    BRED_SYM_STRUCT,
    BRED_SYM_ENUM,
    BRED_SYM_TYPEDEF,
    BRED_SYM_MACRO,
    BRED_SYM_SCHEME_DEF,
    BRED_SYM_SCHEME_SYNTAX,
    BRED_SYM_SCHEME_LIB,
    BRED_SYM_SCHEME_CMD,
    BRED_SYM_DAYBREAK_FUN,
    BRED_SYM_DAYBREAK_TYPE,
    BRED_SYM_HEADING,
} BredSymKind;

typedef struct {
    char        name[128];
    char        file[BRED_PATH_CAP];
    char        buf_name[BRED_NAME_CAP];
    size_t      line; /* 1-based */
    size_t      col;  /* 1-based */
    BredSymKind kind;
} BredSymbolDef;

typedef struct {
    char   path[BRED_PATH_CAP];
    char   buf_name[BRED_NAME_CAP];
    size_t line; /* 0-based */
    size_t col;  /* 0-based */
} BredXrefMarker;

const char* bred_sym_kind_label(BredSymKind kind);
bool        bred_xref_symbol_at_point(const BredBuffer* buf, size_t line, size_t col, char* out, size_t cap);
bool        bred_xref_index_text(BredMajorMode   mode,
                                 const char*     text,
                                 size_t          len,
                                 const char*     file,
                                 const char*     buf_name,
                                 BredSymbolDef** out_defs,
                                 size_t*         out_count,
                                 size_t*         out_cap);
bool bred_xref_index_buffer(const BredBuffer* buf, BredSymbolDef** out_defs, size_t* out_count, size_t* out_cap);

bool bred_xref_find_definitions(struct BredEditor* ed);
bool bred_xref_pop_marker(struct BredEditor* ed);
void bred_xref_update_candidates(struct BredEditor* ed);
bool bred_xref_select_current(struct BredEditor* ed);

bool bred_imenu_open(struct BredEditor* ed);
void bred_imenu_update_candidates(struct BredEditor* ed);
bool bred_imenu_select_current(struct BredEditor* ed);

void bred_xref_clear_selection(struct BredEditor* ed);
void bred_xref_free(struct BredEditor* ed);

#endif /* BRED_BRED_XREF_H */
