#ifndef BRED_BRED_EXTENSION_H
#define BRED_BRED_EXTENSION_H

/*
 * bred/bred_extension.h — extension files: load, hot reload, unload.
 *
 * Commands, key bindings, hooks, timers, and modes carry the id of the extension that registered them (0 for
 * everything else). A registration that replaces one from a different owner shadows it, and removing the owner brings
 * it back. A new kind of registration joins in by storing bred_ext_current() and being handled in bred_ext_drop_owner
 * and BredExtSnapshot.
 */

#include <bred/bred_editor.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void bred_ext_free(BredEditor* ed);

/* Loads every extension in ~/.config/bred/extensions/ that is not loaded yet; `reload` also reloads the others. */
void bred_ext_load_all(BredEditor* ed, bool reload);

/* `name_or_path` is a name in the extension directory, a .scm file, or a directory holding main.scm. */
bool bred_ext_load(BredEditor* ed, const char* name_or_path, char* err, size_t err_cap);
bool bred_ext_reload(BredEditor* ed, const char* name, char* err, size_t err_cap);
bool bred_ext_unload(BredEditor* ed, const char* name, char* err, size_t err_cap);

/* Checks loaded files for changes on every 60th call, about once a second. */
void bred_ext_poll(BredEditor* ed);
void bred_ext_file_saved(BredEditor* ed, const char* path);
void bred_ext_set_auto_reload(BredEditor* ed, bool on);

/* Alists: ((name . str) (path . str) (loaded . bool) (error . str) (commands str ...) (keys str ...) (hooks str ...)
 * (modes str ...)) */
KmHostValue bred_ext_list(const BredEditor* ed);
bool        bred_ext_show_list(BredEditor* ed);
void        bred_ext_complete(BredEditor* ed, const char* prefix);

/* Id of the extension being loaded, or 0. */
uint32_t bred_ext_current(const BredEditor* ed);
/* While an extension loads, finds `name` next to its file. */
bool bred_ext_sibling(const BredEditor* ed, const char* name, char* out, size_t cap);

bool bred_ext_register_command(BredEditor*        ed,
                               const char*        name,
                               const KmHostValue* action,
                               const char*        doc,
                               const char*        category,
                               bool               prompts,
                               const char*        prompt_labels);
bool bred_ext_bind_key(BredEditor* ed, const char* spec, const char* cmd_name);

#endif /* BRED_BRED_EXTENSION_H */
