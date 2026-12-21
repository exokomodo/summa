#ifndef BRED_BRED_PROPS_H
#define BRED_BRED_PROPS_H

/*
 * bred/bred_props.h — text properties and overlays: values attached to ranges of a buffer.
 */

#include <komodo/km_cartridge.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct BredBuffer;

typedef enum {
    BRED_PROP_USER = 0,
    BRED_PROP_FACE,
    BRED_PROP_READ_ONLY,
    BRED_PROP_INVISIBLE,
    BRED_PROP_KIND_COUNT,
} BredPropKind;

/* One property on the text from (l0,c0) up to (l1,c1), or an overlay, which has an id and no name. The newline of line
 * n belongs to a range that reaches (n+1,0). */
typedef struct {
    size_t       l0;
    size_t       c0;
    size_t       l1;
    size_t       c1;
    BredPropKind kind;
    unsigned     face; /* BRED_PROP_FACE only */
    size_t       id;
    char*        name;  /* owned */
    KmHostValue  value; /* owned */
} BredProp;

/* ponytail: unsorted, and every lookup scans it all. Index it by line if buffers with far more than 10,000 ranges
 * become common. */
typedef struct {
    BredProp* items;
    size_t    count;
    size_t    cap;
    size_t    kinds[BRED_PROP_KIND_COUNT]; /* how many there are of each kind */
} BredPropList;

BredPropKind bred_prop_kind(const char* name);
void         bred_props_free(BredPropList* list);
/* Adds a clone of `prop` without looking at what is there. */
bool bred_props_add(BredPropList* list, const BredProp* prop);
/* Adds a clone of `prop`, replacing properties of the same name in its range and joining equal neighbors. */
bool bred_props_put(BredPropList* list, const BredProp* prop);
/* Clears a range of the properties called `name`, or of all when it is null. */
bool bred_props_remove(BredPropList* list, size_t l0, size_t c0, size_t l1, size_t c1, const char* name);
/* Removes the overlay with that id. */
bool bred_props_drop_id(BredPropList* list, size_t id);
/* Follow an edit. Text inserted inside a range joins it, and text inserted at either end does not. A range whose text
 * is all deleted goes away; the deleted parts are added to `cut` unless that is null. */
void bred_props_inserted(BredPropList* list, size_t line, size_t col, size_t end_line, size_t end_col);
void bred_props_deleted(BredPropList* list, size_t l0, size_t c0, size_t l1, size_t c1, BredPropList* cut);

/* The property on the character after a position, or null. */
const BredProp* bred_buffer_property_at(const struct BredBuffer* buf, size_t line, size_t col, const char* name);
/* Whether read-only text keeps a range from being replaced, or, when it is empty, text from being inserted there. */
bool bred_buffer_locked(const struct BredBuffer* buf, size_t l0, size_t c0, size_t l1, size_t c1);

/* Where the visibility of the text at `col` changes next, at most the line's length. */
size_t bred_buffer_visible_run(const struct BredBuffer* buf, size_t line, size_t col, bool* out_hidden);
/* Whether a line takes no row on screen. */
bool bred_buffer_line_hidden(const struct BredBuffer* buf, size_t line);
/* The line shown `rows` rows below the first one at or after `from`; the last line, and false, when there are fewer.
 */
bool bred_buffer_line_at_row(const struct BredBuffer* buf, size_t from, size_t rows, size_t* out_line);
/* The column `cols` visible bytes after `from`, and after hidden text that starts there. Counts on past the end. */
size_t bred_buffer_visible_col(const struct BredBuffer* buf, size_t line, size_t from, size_t cols);
/* Goes `rows` visible lines down, or up when negative, stopping at the last there is. */
size_t bred_buffer_visible_line(const struct BredBuffer* buf, size_t line, long rows);

#endif /* BRED_BRED_PROPS_H */
