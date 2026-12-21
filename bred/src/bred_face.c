#include <bred/bred_editor.h>
#include <bred/bred_extension.h>
#include <bred/bred_face.h>
#include <bred/bred_scheme.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <summa/color/color.h>

/* ── Registry ───────────────────────────────────────────────────────────────── */

typedef struct {
    const char* name;
    size_t      slot;
} BredBuiltinFace;

static const BredBuiltinFace BRED_BUILTIN_FACES[] = {
    [BRED_TOK_DEFAULT]  = {"default", offsetof(BredTheme, fg)},
    [BRED_TOK_COMMENT]  = {"comment", offsetof(BredTheme, comment_fg)},
    [BRED_TOK_KEYWORD]  = {"keyword", offsetof(BredTheme, keyword_fg)},
    [BRED_TOK_BUILTIN]  = {"builtin", offsetof(BredTheme, builtin_fg)},
    [BRED_TOK_TYPE]     = {"type", offsetof(BredTheme, type_fg)},
    [BRED_TOK_STRING]   = {"string", offsetof(BredTheme, string_fg)},
    [BRED_TOK_NUMBER]   = {"number", offsetof(BredTheme, number_fg)},
    [BRED_TOK_CONSTANT] = {"constant", offsetof(BredTheme, constant_fg)},
    [BRED_TOK_PREPROC]  = {"preproc", offsetof(BredTheme, preproc_fg)},
    [BRED_TOK_OPERATOR] = {"operator", offsetof(BredTheme, operator_fg)},
};

enum {
    BRED_BUILTIN_FACE_COUNT = sizeof(BRED_BUILTIN_FACES) / sizeof(BRED_BUILTIN_FACES[0]),
    BRED_FACE_MAX_DEPTH     = 16, /* definitions uncovered later can form an inheritance cycle */
};

void bred_faces_free(BredFaces* faces) {
    for (size_t i = 0; i < faces->name_count; ++i)
        free(faces->names[i]);
    free(faces->names);
    free(faces->defs);
    *faces = (BredFaces){0};
}

void bred_faces_drop_owner(BredFaces* faces, uint32_t owner) {
    size_t kept = 0;
    for (size_t i = 0; i < faces->def_count; ++i) {
        if (faces->defs[i].owner != owner)
            faces->defs[kept++] = faces->defs[i];
    }
    faces->def_count = kept;
}

void bred_faces_drop_theme(BredFaces* faces) {
    size_t kept = 0;
    for (size_t i = 0; i < faces->def_count; ++i) {
        if (faces->defs[i].layer == BRED_FACE_LAYER_BASE)
            faces->defs[kept++] = faces->defs[i];
    }
    faces->def_count = kept;
}

const char* bred_face_name(const BredFaces* faces, unsigned face) {
    if (face < BRED_BUILTIN_FACE_COUNT)
        return BRED_BUILTIN_FACES[face].name;
    const size_t i = face - BRED_BUILTIN_FACE_COUNT;
    return i < faces->name_count ? faces->names[i] : "";
}

/* Finds a name whether or not it has a definition. */
static bool bred_face_find_name(const BredFaces* faces, const char* name, unsigned* out) {
    const unsigned count = BRED_BUILTIN_FACE_COUNT + (unsigned)faces->name_count;
    for (unsigned i = 0; i < count; ++i) {
        if (strcmp(bred_face_name(faces, i), name) == 0) {
            *out = i;
            return true;
        }
    }
    return false;
}

static const BredFaceDef* bred_face_def(const BredFaces* faces, unsigned face, BredFaceLayer layer) {
    for (size_t i = faces->def_count; i > 0; --i) {
        if (faces->defs[i - 1u].face == face && faces->defs[i - 1u].layer == layer)
            return &faces->defs[i - 1u];
    }
    return nullptr;
}

bool bred_face_find(const BredFaces* faces, const char* name, unsigned* out) {
    return bred_face_find_name(faces, name, out) &&
           (*out < BRED_BUILTIN_FACE_COUNT || bred_face_def(faces, *out, BRED_FACE_LAYER_BASE));
}

static bool bred_face_intern(BredFaces* faces, const char* name, unsigned* out) {
    if (bred_face_find_name(faces, name, out))
        return true;
    if (faces->name_count == faces->name_cap) {
        const size_t next  = faces->name_cap ? faces->name_cap * 2u : 16u;
        char**       grown = realloc(faces->names, next * sizeof(*grown));
        if (!grown)
            return false;
        faces->names    = grown;
        faces->name_cap = next;
    }
    const size_t size = strlen(name) + 1u;
    char*        copy = malloc(size);
    if (!copy)
        return false;
    memcpy(copy, name, size);
    *out                              = BRED_BUILTIN_FACE_COUNT + (unsigned)faces->name_count;
    faces->names[faces->name_count++] = copy;
    return true;
}

static bool bred_face_define(BredFaces* faces, const BredFaceDef* def) {
    if (faces->def_count == faces->def_cap) {
        const size_t next  = faces->def_cap ? faces->def_cap * 2u : 16u;
        BredFaceDef* grown = realloc(faces->defs, next * sizeof(*grown));
        if (!grown)
            return false;
        faces->defs    = grown;
        faces->def_cap = next;
    }
    size_t kept = 0;
    for (size_t i = 0; i < faces->def_count; ++i) {
        const BredFaceDef old = faces->defs[i];
        if (old.face != def->face || old.layer != def->layer || old.owner != def->owner)
            faces->defs[kept++] = old;
    }
    faces->defs[kept] = *def;
    faces->def_count  = kept + 1u;
    return true;
}

static void bred_face_fill(BredFaceAttrs* attrs, const BredFaceAttrs* from) {
    if (attrs->fg.kind == BRED_COLOR_UNSET)
        attrs->fg = from->fg;
    if (attrs->bg.kind == BRED_COLOR_UNSET)
        attrs->bg = from->bg;
    attrs->bold      = attrs->bold ? attrs->bold : from->bold;
    attrs->italic    = attrs->italic ? attrs->italic : from->italic;
    attrs->underline = attrs->underline ? attrs->underline : from->underline;
}

void bred_face_apply(const BredFaces* faces, unsigned face, bool dark, BredFaceAttrs* attrs) {
    for (int depth = 0; face != BRED_FACE_NONE && depth < BRED_FACE_MAX_DEPTH; ++depth) {
        const BredFaceDef* themed = bred_face_def(faces, face, dark ? BRED_FACE_LAYER_DARK : BRED_FACE_LAYER_LIGHT);
        const BredFaceDef* base   = bred_face_def(faces, face, BRED_FACE_LAYER_BASE);
        if (themed)
            bred_face_fill(attrs, &themed->attrs);
        if (base)
            bred_face_fill(attrs, &base->attrs);
        const unsigned next = themed && themed->inherit != BRED_FACE_NONE ? themed->inherit
                              : base                                      ? base->inherit
                                                                          : BRED_FACE_NONE;
        if (next == BRED_FACE_NONE && face < BRED_BUILTIN_FACE_COUNT) {
            const BredFaceAttrs slot = {.fg = {.kind = BRED_COLOR_THEME, .slot = BRED_BUILTIN_FACES[face].slot}};
            bred_face_fill(attrs, &slot);
        }
        face = next;
    }
}

KmColor bred_face_color(const BredFaceColor* color, const BredTheme* th, KmColor fallback) {
    switch (color->kind) {
    case BRED_COLOR_FIXED:
        return color->color;
    case BRED_COLOR_THEME:
        return *(const KmColor*)((const char*)th + color->slot);
    default:
        return fallback;
    }
}

/* ── Faces in Scheme ────────────────────────────────────────────────────────── */

static const char* bred_name_arg(const KmHostValue* v) {
    return v->kind == KM_HOST_STRING || v->kind == KM_HOST_SYMBOL ? v->as.string : nullptr;
}

static bool bred_is_false(const KmHostValue* v) {
    return v->kind == KM_HOST_BOOL && !v->as.boolean;
}

bool bred_face_arg(
    const BredFaces* faces, const char* who, const KmHostValue* arg, unsigned* out, char* err, size_t err_cap) {
    const char* name = bred_name_arg(arg);
    if (name && bred_face_find(faces, name, out))
        return true;
    snprintf(err, err_cap, "%s: no face named %.64s", who, name ? name : "(not a name)");
    return false;
}

/* An (r g b [a]) list, the name of a theme color, or any color summa/color reads. */
static bool bred_color_arg(const KmHostValue* v, BredFaceColor* out) {
    if (v->kind == KM_HOST_LIST) {
        const size_t n     = v->as.list.count;
        uint8_t      ch[4] = {0, 0, 0, 255};
        for (size_t i = 0; i < n && i < 4u; ++i) {
            const KmHostValue* c = &v->as.list.items[i];
            if (c->kind != KM_HOST_INT || c->as.integer < 0 || c->as.integer > 255)
                return false;
            ch[i] = (uint8_t)c->as.integer;
        }
        *out = (BredFaceColor){.kind = BRED_COLOR_FIXED, .color = km_color_rgba(ch[0], ch[1], ch[2], ch[3])};
        return n == 3u || n == 4u;
    }
    const char* text = bred_name_arg(v);
    if (!text)
        return false;
    if (bred_theme_slot(text, &out->slot)) {
        out->kind = BRED_COLOR_THEME;
        return true;
    }
    SummaColorRgba parsed = {0};
    if (summa_color_parse(text, strlen(text), &parsed) != SUMMA_COLOR_OK)
        return false;
    const SummaColorRgba8 c = summa_color_to_rgba8(parsed);
    *out                    = (BredFaceColor){.kind = BRED_COLOR_FIXED, .color = km_color_rgba(c.r, c.g, c.b, c.a)};
    return true;
}

/* Whether `face` is `target` or gets there by inheritance. */
static bool bred_face_reaches(const BredFaces* faces, unsigned face, unsigned target, int depth) {
    if (face == target)
        return true;
    for (int layer = BRED_FACE_LAYER_BASE; depth < BRED_FACE_MAX_DEPTH && layer <= BRED_FACE_LAYER_LIGHT; ++layer) {
        const BredFaceDef* def = bred_face_def(faces, face, (BredFaceLayer)layer);
        if (def && def->inherit != BRED_FACE_NONE && bred_face_reaches(faces, def->inherit, target, depth + 1))
            return true;
    }
    return false;
}

static bool bred_face_register(const char*        who,
                               bool               themed,
                               size_t             argc,
                               const KmHostValue* argv,
                               KmHostValue*       out,
                               char*              err,
                               size_t             err_cap,
                               BredEditor*        ed) {
    BredFaces*    faces  = &ed->faces;
    const char*   name   = argc > 0u ? bred_name_arg(&argv[0]) : nullptr;
    BredScmOption opts[] = {{.name = "#:fg"},
                            {.name = "#:bg"},
                            {.name = "#:bold"},
                            {.name = "#:italic"},
                            {.name = "#:underline"},
                            {.name = "#:inherit"},
                            {.name = "#:theme"}};
    if (!name || !*name) {
        snprintf(err, err_cap, "%s expects the name of a face", who);
        return false;
    }
    if (!bred_scm_options(who, 1u, argc, argv, opts, themed ? 7u : 6u, err, err_cap))
        return false;
    BredFaceDef def = {.owner = bred_ext_current(ed), .inherit = BRED_FACE_NONE};
    if (themed) {
        const char* theme = opts[6].value ? bred_name_arg(opts[6].value) : (ed->dark_theme ? "dark" : "light");
        if (!theme || (strcmp(theme, "dark") != 0 && strcmp(theme, "light") != 0)) {
            snprintf(err, err_cap, "%s: #:theme must be 'dark or 'light", who);
            return false;
        }
        def.layer = strcmp(theme, "dark") == 0 ? BRED_FACE_LAYER_DARK : BRED_FACE_LAYER_LIGHT;
        if (!bred_face_arg(faces, who, &argv[0], &def.face, err, err_cap))
            return false;
    }
    BredFaceColor* const colors[] = {&def.attrs.fg, &def.attrs.bg};
    for (size_t i = 0; i < 2u; ++i) {
        const KmHostValue* v = opts[i].value;
        if (v && !bred_is_false(v) && !bred_color_arg(v, colors[i])) {
            snprintf(err, err_cap, "%s: %s must be a color, (r g b), a theme color name, or #f", who, opts[i].name);
            return false;
        }
    }
    int8_t* const flags[] = {&def.attrs.bold, &def.attrs.italic, &def.attrs.underline};
    for (size_t i = 0; i < 3u; ++i) {
        const KmHostValue* v = opts[i + 2u].value;
        if (v && v->kind != KM_HOST_BOOL) {
            snprintf(err, err_cap, "%s: %s must be #t or #f", who, opts[i + 2u].name);
            return false;
        }
        *flags[i] = v ? (v->as.boolean ? 1 : -1) : 0;
    }
    const KmHostValue* inherit = opts[5].value;
    if (inherit && !bred_is_false(inherit) && !bred_face_arg(faces, who, inherit, &def.inherit, err, err_cap))
        return false;
    if (!themed && !bred_face_intern(faces, name, &def.face)) {
        snprintf(err, err_cap, "out of memory");
        return false;
    }
    if (def.inherit != BRED_FACE_NONE && bred_face_reaches(faces, def.inherit, def.face, 0)) {
        snprintf(err, err_cap, "%s: %.64s would inherit from itself", who, name);
        return false;
    }
    if (!bred_face_define(faces, &def)) {
        snprintf(err, err_cap, "out of memory");
        return false;
    }
    *out = km_host_bool(true);
    return true;
}

bool bred_scm_define_face(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    return bred_face_register("bred/define-face!", false, argc, argv, out, err, err_cap, ud);
}

bool bred_scm_set_theme_face(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    return bred_face_register("bred/set-theme-face!", true, argc, argv, out, err, err_cap, ud);
}

/* ── Text properties and overlays in Scheme ─────────────────────────────────── */

/* Reads `count` (line, column) pairs, putting two of them in order. Lines count from 1; a column past the end means
 * the end. */
static bool bred_positions(const BredBuffer*  buf,
                           const char*        who,
                           const char*        usage,
                           size_t             count,
                           size_t             argc,
                           const KmHostValue* argv,
                           size_t*            pos,
                           char*              err,
                           size_t             err_cap) {
    bool ok = argc >= count * 2u;
    for (size_t i = 0; ok && i < count * 2u; ++i)
        ok = argv[i].kind == KM_HOST_INT;
    if (!ok) {
        snprintf(err, err_cap, "%s expects %s", who, usage);
        return false;
    }
    for (size_t i = 0; i < count; ++i) {
        const int64_t line = argv[i * 2u].as.integer;
        const int64_t col  = argv[i * 2u + 1u].as.integer;
        if (!buf || line < 1 || (size_t)line > buf->line_count || col < 0) {
            snprintf(err, err_cap, "%s: no such position in the buffer", who);
            return false;
        }
        const size_t len = buf->lines[line - 1].len;
        pos[i * 2u]      = (size_t)line - 1u;
        pos[i * 2u + 1u] = (size_t)col < len ? (size_t)col : len;
    }
    if (count == 2u && (pos[0] > pos[2] || (pos[0] == pos[2] && pos[1] > pos[3]))) {
        const size_t line = pos[0], col = pos[1];
        pos[0] = pos[2];
        pos[1] = pos[3];
        pos[2] = line;
        pos[3] = col;
    }
    return true;
}

bool bred_scm_put_text_property(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    static const char* const WHO    = "bred/put-text-property!";
    static const char* const USAGE  = "(start-line start-col end-line end-col name value)";
    BredEditor*              ed     = ud;
    BredBuffer*              buf    = bred_editor_active_buffer(ed);
    const char*              name   = argc == 6u ? bred_name_arg(&argv[4]) : nullptr;
    size_t                   pos[4] = {0};
    if (!bred_positions(buf, WHO, USAGE, 2u, name && *name ? argc : 0u, argv, pos, err, err_cap))
        return false;
    KmHostValue plain = km_host_value_convert(&argv[5]);
    BredProp    prop  = {.l0    = pos[0],
                         .c0    = pos[1],
                         .l1    = pos[2],
                         .c1    = pos[3],
                         .kind  = bred_prop_kind(name),
                         .face  = BRED_FACE_NONE,
                         .name  = argv[4].as.string,
                         .value = argv[5]};
    bool        ok    = true;
    if (bred_is_false(&plain)) {
        ok = bred_props_remove(&buf->props, pos[0], pos[1], pos[2], pos[3], name);
    } else if (prop.kind == BRED_PROP_FACE && !bred_face_arg(&ed->faces, WHO, &plain, &prop.face, err, err_cap)) {
        km_host_value_free(&plain);
        return false;
    } else {
        ok = bred_buffer_put_property(buf, &prop);
    }
    km_host_value_free(&plain);
    if (!ok)
        snprintf(err, err_cap, "out of memory");
    *out = km_host_bool(true);
    return ok;
}

bool bred_scm_get_text_property(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    const BredBuffer* buf    = bred_editor_active_buffer(ud);
    const char*       name   = argc == 3u || argc == 4u ? bred_name_arg(&argv[2]) : nullptr;
    size_t            pos[2] = {0};
    if (!bred_positions(
            buf, "bred/get-text-property", "(line col name [default])", 1u, name ? argc : 0u, argv, pos, err, err_cap))
        return false;
    const BredProp* p = bred_buffer_property_at(buf, pos[0], pos[1], name);
    *out = p ? km_host_value_clone(&p->value) : argc == 4u ? km_host_value_clone(&argv[3]) : km_host_bool(false);
    return true;
}

bool bred_scm_remove_text_properties(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    static const char* const WHO    = "bred/remove-text-properties!";
    static const char* const USAGE  = "(start-line start-col end-line end-col name ...)";
    BredBuffer*              buf    = bred_editor_active_buffer(ud);
    size_t                   pos[4] = {0};
    bool                     ok     = true;
    for (size_t i = 4u; ok && i < argc; ++i)
        ok = bred_name_arg(&argv[i]) != nullptr;
    if (!bred_positions(buf, WHO, USAGE, 2u, ok ? argc : 0u, argv, pos, err, err_cap))
        return false;
    for (size_t i = 4u; ok && i < (argc > 4u ? argc : 5u); ++i) {
        const char* name = argc > 4u ? bred_name_arg(&argv[i]) : nullptr;
        ok               = bred_props_remove(&buf->props, pos[0], pos[1], pos[2], pos[3], name);
    }
    if (!ok)
        snprintf(err, err_cap, "out of memory");
    *out = km_host_bool(true);
    return ok;
}

bool bred_scm_make_overlay(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    static const char* const WHO    = "bred/make-overlay!";
    static const char* const USAGE  = "(start-line start-col end-line end-col face)";
    BredEditor*              ed     = ud;
    BredBuffer*              buf    = bred_editor_active_buffer(ed);
    unsigned                 face   = BRED_FACE_NONE;
    size_t                   pos[4] = {0};
    if (!bred_positions(buf, WHO, USAGE, 2u, argc == 5u ? argc : 0u, argv, pos, err, err_cap) ||
        !bred_face_arg(&ed->faces, WHO, &argv[4], &face, err, err_cap))
        return false;
    const size_t id = bred_buffer_add_overlay(buf, pos[0], pos[1], pos[2], pos[3], face);
    *out            = id ? km_host_int((int64_t)id) : km_host_bool(false);
    return true;
}

bool bred_scm_delete_overlay(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredBuffer* buf = bred_editor_active_buffer(ud);
    if (!buf || argc != 1u || argv[0].kind != KM_HOST_INT) {
        snprintf(err, err_cap, "bred/delete-overlay! expects the id bred/make-overlay! returned");
        return false;
    }
    *out = km_host_bool(argv[0].as.integer > 0 && bred_props_drop_id(&buf->overlays, (size_t)argv[0].as.integer));
    return true;
}

bool bred_scm_clear_overlays(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    BredBuffer* buf = bred_editor_active_buffer(ud);
    if (buf)
        bred_props_free(&buf->overlays);
    *out = km_host_bool(true);
    return true;
}
