#ifndef BRED_BRED_KEYMAP_H
#define BRED_BRED_KEYMAP_H

/*
 * bred/bred_keymap.h — command registry, key chord parser/dispatcher, and help generator.
 */

#include <komodo/km_cartridge.h>
#include <komodo/km_types.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct BredEditor;

typedef bool (*BredCommandFn)(struct BredEditor* ed);

typedef struct {
    char          name[64];
    char          doc[256];
    char          category[32];
    BredCommandFn fn;
    KmHostValue   action; /* Scheme commands: procedure, or legacy expression string */
    bool          is_scheme;
    bool          prompts;       /* may wait for user input before finishing */
    char*         prompt_labels; /* owned: what each prompt asks, in order, separated by '|'; else null */
    uint32_t      owner;         /* extension that registered it (bred_extension.h), or 0 */
} BredCommand;

enum {
    BRED_KEY_CHORD_MAX = 4,
};

typedef struct {
    int      key;
    uint32_t mods;
} BredKeyStroke;

typedef struct {
    BredKeyStroke strokes[BRED_KEY_CHORD_MAX];
    uint8_t       len;
} BredKeyChord;

typedef struct {
    BredKeyChord chord;
    char         cmd_name[64];
    uint32_t     owner; /* extension that bound it (bred_extension.h), or 0 */
} BredKeyBinding;

/* One keymap among those that apply to a buffer. */
typedef struct {
    const char*           mode; /* name of the mode it belongs to; null for the global keymap */
    bool                  minor;
    const BredKeyBinding* binds;
    size_t                count;
} BredKeyLayer;

/* Case-insensitive substring test; an empty needle matches everything. */
bool bred_strstr_ci(const char* hay, const char* needle);

bool bred_key_parse_stroke(const char* spec, BredKeyStroke* out);
bool bred_key_parse_chord(const char* spec, BredKeyChord* out);
void bred_key_format_stroke(BredKeyStroke st, char* out, size_t cap);
void bred_key_format_chord(BredKeyChord chord, char* out, size_t cap);
bool bred_key_stroke_matches(BredKeyStroke bound, int key, uint32_t mods);

bool bred_cmd_register(BredCommand** cmds,
                       size_t*       count,
                       size_t*       cap,
                       const char*   name,
                       const char*   category,
                       const char*   doc,
                       BredCommandFn fn);
bool bred_cmd_register_scheme(BredCommand**      cmds,
                              size_t*            count,
                              size_t*            cap,
                              const char*        name,
                              const KmHostValue* action,
                              const char*        doc,
                              const char*        category,
                              bool               prompts,
                              const char*        prompt_labels);
/* A command owns its action and prompt labels: clone copies both, release frees both. */
BredCommand bred_cmd_clone(const BredCommand* cmd);
void        bred_cmd_release(BredCommand* cmd);
/* Declares what a registered command asks for; `labels` is copied, and may be null when that is not known. */
void               bred_cmd_set_prompts(BredCommand* cmd, bool prompts, const char* labels);
const BredCommand* bred_cmd_find(const BredCommand* cmds, size_t count, const char* name);
/* Comma-separated names of the registered commands closest to `name`; empty when nothing is close. */
void bred_cmd_suggest(const BredCommand* cmds, size_t count, const char* name, char* out, size_t cap);
void bred_cmds_free(BredCommand* cmds, size_t count);

bool bred_keymap_bind(BredKeyBinding** binds, size_t* count, size_t* cap, BredKeyChord chord, const char* cmd_name);
bool bred_keymap_bind_str(BredKeyBinding** binds, size_t* count, size_t* cap, const char* spec, const char* cmd_name);
const char* bred_keymap_lookup_single(const BredKeyBinding* binds, size_t count, int key, uint32_t mods);
const char*
bred_keymap_lookup_prefix(const BredKeyBinding* binds, size_t count, BredKeyStroke prefix, int key, uint32_t mods);
const char*
bred_keymap_lookup_seq(const BredKeyBinding* binds, size_t count, const BredKeyStroke* strokes, uint8_t len);
bool bred_keymap_is_prefix(const BredKeyBinding* binds, size_t count, BredKeyStroke stroke);
/* Binds in a keymap several owners share: over a binding of a different owner, the new one goes in front, and dropping
 * its owner uncovers the old one. */
bool bred_keymap_bind_owned(
    BredKeyBinding** binds, size_t* count, size_t* cap, const char* spec, const char* cmd_name, uint32_t owner);
void bred_keymap_drop_owner(BredKeyBinding* binds, size_t* count, uint32_t owner);
bool bred_keymap_is_prefix_seq(const BredKeyBinding* binds, size_t count, const BredKeyStroke* strokes, uint8_t len);
void bred_keymap_format_bindings_for_cmd(
    const BredKeyBinding* binds, size_t count, const char* cmd_name, char* out, size_t cap);

char* bred_help_build_menu(const BredCommand* cmds, size_t cmd_count, const BredKeyBinding* binds, size_t bind_count);
char* bred_help_build_bindings(const BredCommand*  cmds,
                               size_t              cmd_count,
                               const BredKeyLayer* layers,
                               size_t              layer_count);
char* bred_help_build_command(const BredCommand* cmd, const BredKeyBinding* binds, size_t bind_count);
char* bred_help_build_key(
    BredKeyChord chord, const char* cmd_name, const BredCommand* cmd, const BredKeyBinding* binds, size_t bind_count);
char* bred_help_build_apropos(
    const char* query, const BredCommand* cmds, size_t cmd_count, const BredKeyBinding* binds, size_t bind_count);

#endif /* BRED_BRED_KEYMAP_H */
