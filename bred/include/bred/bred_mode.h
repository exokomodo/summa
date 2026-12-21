#ifndef BRED_BRED_MODE_H
#define BRED_BRED_MODE_H

/*
 * bred/bred_mode.h — registry of major and minor modes, keymaps, per-buffer locals, and special buffers.
 */

#include <bred/bred_keymap.h>
#include <bred/bred_syntax.h>
#include <komodo/km_cartridge.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct BredEditor;
struct BredBuffer;
struct BredHighlighter;

enum {
    BRED_MODE_NAME_CAP = 64,
};

/* One registry entry. It carries the extension that defined it, and keeps the definition it replaced from a different
 * owner, as bred_extension.h describes. String lists end with a null pointer, and may be null themselves. */
typedef struct BredMode {
    char               name[BRED_MODE_NAME_CAP];
    const char* const* aliases;
    const char* const* patterns; /* "*.ext" ignores case; anything else is a glob on the file name */
    const char* const* shebangs; /* interpreter names */
    const char*        comment;  /* opener of a line comment, or null to use the parent's */
    BredMajorMode      parent;
    bool               minor;
    size_t             keymap; /* handle, or 0 for none */
    KmHostValue        on_enter;
    KmHostValue        on_exit;
    char**             owned_patterns;
    char**             owned_shebangs;
    char*              owned_comment;
    uint32_t           owner;    /* extension that defined it, or 0 */
    struct BredMode*   shadowed; /* owned; at most one definition per owner */
    bool               dead;     /* only the name is left, until a mode of that name is defined again */
} BredMode;

typedef struct {
    BredKeyBinding* binds;
    size_t          count;
    size_t          cap;
} BredKeymap;

/* Starts out holding the built-in modes at their BRED_MODE_* index. Removing a mode only marks its entry dead, so an
 * index stays valid, and a reload that defines the mode again finds its buffers still in it. Every `const
 * BredModeRegistry*` parameter also accepts null, meaning the built-in modes alone. */
typedef struct BredModeRegistry {
    BredMode*   items;
    size_t      count;
    size_t      cap;
    BredKeymap* keymaps; /* handle is index + 1 */
    size_t      keymap_count;
    size_t      keymap_cap;

    struct BredHighlighter** highlighters; /* see bred_highlight.h; the last one for a mode wins */
    size_t                   highlighter_count;
    size_t                   highlighter_cap;
} BredModeRegistry;

typedef struct {
    char*       name;
    KmHostValue value;
} BredLocal;

bool bred_modes_init(BredModeRegistry* reg);
void bred_modes_free(BredModeRegistry* reg);
bool bred_modes_copy(const BredModeRegistry* reg, BredModeRegistry* out);
/* Puts back a copy, consuming it. What was added since stays as dead modes and empty keymaps. */
void bred_modes_restore(BredModeRegistry* reg, BredModeRegistry* copy);
/* Removes the modes and the keymap entries of an extension, uncovering what they replaced. */
void bred_modes_drop_owner(BredModeRegistry* reg, uint32_t owner);
/* Takes every buffer out of modes that no longer exist, without running callbacks. */
void bred_editor_settle_modes(struct BredEditor* ed);

/* Never null: an index out of range gives Fundamental. */
const BredMode* bred_mode_get(const BredModeRegistry* reg, BredMajorMode mode);
/* Finds a major or minor mode by name, ignoring case, or by an alias of a built-in one. */
bool bred_mode_find(const BredModeRegistry* reg, const char* name, BredMajorMode* out);
/* The parent, or BRED_MODE_NONE while no major mode has that name. */
BredMajorMode bred_mode_parent(const BredModeRegistry* reg, BredMajorMode mode);
/* The nearest built-in mode among a mode and its parents. It decides indentation, comments, and highlighting
 * where no highlighter is defined. */
BredMajorMode bred_mode_language(const BredModeRegistry* reg, BredMajorMode mode);
BredMajorMode bred_buffer_language(const struct BredBuffer* buf);
/* File name patterns first, then the shebang line. Later definitions win, so Scheme modes precede built-in ones. */
BredMajorMode bred_modes_detect(
    const BredModeRegistry* reg, const char* name, const char* path, const char* first_line, size_t first_line_len);

/* The same, for the built-in modes. */
BredMajorMode bred_mode_detect(const char* name, const char* path);
BredMajorMode
bred_mode_detect_content(const char* name, const char* path, const char* first_line, size_t first_line_len);
const char* bred_mode_name(BredMajorMode mode);
bool        bred_mode_from_name(const char* name, BredMajorMode* out);
const char* bred_mode_line_comment(BredMajorMode mode);
/* The line comment opener of the mode or its nearest parent with one, else of its built-in language. Never null. */
const char* bred_modes_line_comment(const BredModeRegistry* reg, BredMajorMode mode);

/* Runs on-enter procedures, parents first, in the given buffer. Does nothing when no mode in the chain has one. */
void bred_editor_enter_mode(struct BredEditor* ed, uint64_t buffer_id);
/* Leaves the buffer's major mode, sets `mode` and enters it. The buffer may be gone, or in yet another mode, after. */
void bred_editor_change_mode(struct BredEditor* ed, uint64_t buffer_id, BredMajorMode mode);
/* Runs every on-exit procedure of a buffer that is about to be killed. */
void bred_editor_leave_modes(struct BredEditor* ed, uint64_t buffer_id);
/* Runs the buffer's revert procedure with the buffer writable, then makes it read-only and clean again. */
bool bred_editor_run_revert(struct BredEditor* ed, uint64_t buffer_id);

/* The keymaps that apply to a buffer, by precedence: minor modes, latest first; the major mode; its parents; global.
 */
bool bred_key_layer_at(const struct BredEditor* ed, const struct BredBuffer* buf, size_t index, BredKeyLayer* out);

typedef enum {
    BRED_KEY_UNBOUND = 0,
    BRED_KEY_PREFIX,
    BRED_KEY_COMMAND,
} BredKeyMatch;

/* Looks a key sequence up in the active buffer's layers. `out_cmd` and `out_layer` are set when it is bound. */
BredKeyMatch bred_key_resolve(
    struct BredEditor* ed, const BredKeyStroke* strokes, uint8_t len, const char** out_cmd, BredKeyLayer* out_layer);

bool bred_scm_make_keymap(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);
bool bred_scm_keymap_set(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);
bool bred_scm_define_mode(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);
bool bred_scm_define_minor_mode(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);
bool bred_scm_toggle_minor_mode(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);
bool bred_scm_buffer_minor_modes(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);
bool bred_scm_mode_comment_prefix(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);
bool bred_scm_create_special_buffer(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);
bool bred_scm_revert_buffer(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);
bool bred_scm_buffer_local_ref(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);
bool bred_scm_buffer_local_set(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);

#endif /* BRED_BRED_MODE_H */
