#ifndef BRED_BRED_FACE_H
#define BRED_BRED_FACE_H

/*
 * bred/bred_face.h — named text styles, and the Scheme primitives for faces, text properties and overlays.
 */

#include <bred/bred_syntax.h>
#include <komodo/km_cartridge.h>
#include <komodo/km_types.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    BRED_FACE_NONE = 0x7fffffff,
};

typedef enum {
    BRED_COLOR_UNSET = 0,
    BRED_COLOR_FIXED,
    BRED_COLOR_THEME, /* whatever the theme slot at `slot` holds */
} BredFaceColorKind;

typedef struct {
    BredFaceColorKind kind;
    KmColor           color;
    size_t            slot;
} BredFaceColor;

/* What a face says about text. Everything can be left unset, which lets the face below or the inherited one decide. */
typedef struct {
    BredFaceColor fg;
    BredFaceColor bg;
    int8_t        bold; /* 0 unset, 1 on, -1 off */
    int8_t        italic;
    int8_t        underline;
} BredFaceAttrs;

typedef enum {
    BRED_FACE_LAYER_BASE = 0,
    BRED_FACE_LAYER_DARK, /* restyled for one theme */
    BRED_FACE_LAYER_LIGHT,
} BredFaceLayer;

typedef struct {
    unsigned      face;
    BredFaceLayer layer;
    uint32_t      owner; /* extension that defined it, or 0 */
    unsigned      inherit;
    BredFaceAttrs attrs;
} BredFaceDef;

/* A face id stays valid for the life of the editor, even while nothing defines the face. The first ones are the token
 * kinds of the tokenizers. The last definition of a face wins, and dropping it uncovers the one before. */
typedef struct {
    char**       names; /* of the faces after the built-in ones */
    size_t       name_count;
    size_t       name_cap;
    BredFaceDef* defs; /* at most one per face, layer and owner */
    size_t       def_count;
    size_t       def_cap;
} BredFaces;

void bred_faces_free(BredFaces* faces);
void bred_faces_drop_owner(BredFaces* faces, uint32_t owner);
/* Forgets how themes restyled faces. */
void        bred_faces_drop_theme(BredFaces* faces);
const char* bred_face_name(const BredFaces* faces, unsigned face);
/* Finds a face that is defined. */
bool bred_face_find(const BredFaces* faces, const char* name, unsigned* out);
/* Fills in what `attrs` leaves unset from a face, and what that leaves unset from the face it inherits. */
void    bred_face_apply(const BredFaces* faces, unsigned face, bool dark, BredFaceAttrs* attrs);
KmColor bred_face_color(const BredFaceColor* color, const BredTheme* th, KmColor fallback);

/* The face a string or symbol names, with an error message when there is none. */
bool bred_face_arg(
    const BredFaces* faces, const char* who, const KmHostValue* arg, unsigned* out, char* err, size_t err_cap);

bool bred_scm_define_face(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);
bool bred_scm_set_theme_face(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);
bool bred_scm_put_text_property(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);
bool bred_scm_get_text_property(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);
bool bred_scm_remove_text_properties(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);
bool bred_scm_make_overlay(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);
bool bred_scm_delete_overlay(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);
bool bred_scm_clear_overlays(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);

#endif /* BRED_BRED_FACE_H */
