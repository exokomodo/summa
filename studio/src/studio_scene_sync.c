#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <studio/studio_scene.h>
#include "studio_scene_internal.h"

/* ── Shared String & Formatting Helpers ───────────────────────────────────── */

void studio_scene_fmt_num(float v, char* out, size_t cap) {
    if (!out || cap == 0u)
        return;
    double d = (double)v;
    if (fabs(d) < 0.0005) {
        snprintf(out, cap, "0.0");
        return;
    }
    double r = floor(d * 100.0 + ((d >= 0.0) ? 0.5 : -0.5)) / 100.0;
    if (fabs(r) < 0.0005)
        r = 0.0;

    char tmp[64];
    snprintf(tmp, sizeof(tmp), "%.2f", r);
    char* dot = strchr(tmp, '.');
    if (dot) {
        size_t len = strlen(tmp);
        while (len > (size_t)(dot - tmp) + 2u && tmp[len - 1u] == '0')
            tmp[--len] = '\0';
    }
    snprintf(out, cap, "%s", tmp);
}

void studio_scene_kebab_slug(const char* name, char* out, size_t cap) {
    if (!out || cap == 0u)
        return;
    if (!name || !*name) {
        snprintf(out, cap, "entity");
        return;
    }

    size_t w          = 0u;
    bool   prev_sep   = true;
    bool   prev_lower = false;
    bool   prev_digit = false;
    for (size_t i = 0u; name[i] != '\0' && w + 1u < cap; ++i) {
        unsigned char c = (unsigned char)name[i];
        if (isalnum(c)) {
            if (isupper(c) && (prev_lower || prev_digit) && !prev_sep && w + 2u < cap)
                out[w++] = '-';
            out[w++]   = (char)tolower(c);
            prev_sep   = false;
            prev_lower = (bool)islower(c);
            prev_digit = (bool)isdigit(c);
        } else {
            if (!prev_sep && w + 1u < cap)
                out[w++] = '-';
            prev_sep   = true;
            prev_lower = false;
            prev_digit = false;
        }
    }
    while (w > 0u && out[w - 1u] == '-')
        --w;
    out[w] = '\0';
    if (w == 0u)
        snprintf(out, cap, "entity");
}

void studio_scene_entity_slug(const StudioSceneState* st, size_t idx, char* out, size_t cap) {
    if (!out || cap == 0u)
        return;
    if (!st || idx >= st->entity_count) {
        snprintf(out, cap, "entity");
        return;
    }
    char base[40];
    studio_scene_kebab_slug(st->entities[idx].name, base, sizeof(base));
    bool dup = false;
    for (size_t j = 0u; j < idx; ++j) {
        if (!st->entities[j].active)
            continue;
        char other[40];
        studio_scene_kebab_slug(st->entities[j].name, other, sizeof(other));
        if (strcmp(base, other) == 0) {
            dup = true;
            break;
        }
    }
    if (dup)
        snprintf(out, cap, "%.30s-%u", base, (unsigned)st->entities[idx].id);
    else
        snprintf(out, cap, "%s", base);
}

static void make_snake_slug(const char* kebab, char* out, size_t cap) {
    size_t i = 0u;
    for (; kebab[i] != '\0' && i + 1u < cap; ++i)
        out[i] = (kebab[i] == '-') ? '_' : kebab[i];
    out[i] = '\0';
}

static void make_flat_slug(const char* kebab, char* out, size_t cap) {
    size_t w = 0u;
    for (size_t i = 0u; kebab[i] != '\0' && w + 1u < cap; ++i) {
        if (kebab[i] != '-' && kebab[i] != '_')
            out[w++] = kebab[i];
    }
    out[w] = '\0';
}

static bool eq_ci(const char* a, const char* b) {
    if (!a || !b)
        return false;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return false;
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

static char* dup_slice(const char* s, size_t len) {
    char* p = malloc(len + 1u);
    if (!p)
        return nullptr;
    if (len > 0u)
        memcpy(p, s, len);
    p[len] = '\0';
    return p;
}

static void offset_to_line_col(const char* src, size_t len, size_t off, size_t* out_line, size_t* out_col) {
    size_t line  = 0u;
    size_t col   = 0u;
    size_t limit = (off <= len) ? off : len;
    for (size_t i = 0u; i < limit; ++i) {
        if (src[i] == '\n') {
            ++line;
            col = 0u;
        } else if (src[i] != '\r') {
            ++col;
        }
    }
    *out_line = line;
    *out_col  = col;
}

void studio_scene_record_sync_baseline(StudioSceneState* st) {
    if (!st)
        return;
    memcpy(st->synced_snapshot, st->entities, sizeof(st->entities));
    st->synced_snapshot_count = st->entity_count;
    st->has_synced_snapshot   = true;
}

void studio_script_patch_free(StudioScriptPatch* patch) {
    if (!patch)
        return;
    for (size_t i = 0u; i < patch->edit_count; ++i)
        free(patch->edits[i].replacement);
    free(patch->edits);
    free(patch->fallback_script);
    memset(patch, 0, sizeof(*patch));
}

/* ── Minimal Scheme Reader (Trivia + Spans) ───────────────────────────────── */

typedef enum ScmKind {
    SCM_ATOM = 0,
    SCM_LIST = 1,
} ScmKind;

typedef struct ScmNode {
    ScmKind kind;
    size_t  start;
    size_t  end;
    size_t  first_child;
    size_t  next_sibling;
    bool    is_string;
} ScmNode;

typedef struct ScmDoc {
    const char* src;
    size_t      len;
    ScmNode*    nodes;
    size_t      count;
    size_t      cap;
    size_t      first_top;
} ScmDoc;

static size_t scm_alloc_node(ScmDoc* doc, ScmKind kind, size_t start, size_t end, bool is_str) {
    if (doc->count == doc->cap) {
        size_t   ncap = doc->cap ? doc->cap * 2u : 128u;
        ScmNode* np   = realloc(doc->nodes, ncap * sizeof(*np));
        if (!np)
            return SIZE_MAX;
        doc->nodes = np;
        doc->cap   = ncap;
    }
    size_t idx                   = doc->count++;
    doc->nodes[idx].kind         = kind;
    doc->nodes[idx].start        = start;
    doc->nodes[idx].end          = end;
    doc->nodes[idx].first_child  = SIZE_MAX;
    doc->nodes[idx].next_sibling = SIZE_MAX;
    doc->nodes[idx].is_string    = is_str;
    return idx;
}

static size_t scm_skip_trivia(const char* src, size_t len, size_t pos) {
    while (pos < len) {
        unsigned char c = (unsigned char)src[pos];
        if (isspace(c)) {
            ++pos;
        } else if (c == ';') {
            while (pos < len && src[pos] != '\n')
                ++pos;
        } else if (c == '#' && pos + 1u < len && src[pos + 1u] == '|') {
            pos += 2u;
            int depth = 1;
            while (pos < len && depth > 0) {
                if (src[pos] == '#' && pos + 1u < len && src[pos + 1u] == '|') {
                    ++depth;
                    pos += 2u;
                } else if (src[pos] == '|' && pos + 1u < len && src[pos + 1u] == '#') {
                    --depth;
                    pos += 2u;
                } else {
                    ++pos;
                }
            }
        } else {
            break;
        }
    }
    return pos;
}

static bool is_atom_delim(unsigned char c) {
    return isspace(c) || c == '(' || c == ')' || c == '[' || c == ']' || c == '"' || c == ';';
}

static size_t scm_parse_form(ScmDoc* doc, size_t* io_pos, int depth) {
    size_t p = scm_skip_trivia(doc->src, doc->len, *io_pos);
    while (p < doc->len && (doc->src[p] == '\'' || doc->src[p] == '`' || doc->src[p] == ',')) {
        ++p;
        if (p < doc->len && doc->src[p - 1u] == ',' && doc->src[p] == '@')
            ++p;
        p = scm_skip_trivia(doc->src, doc->len, p);
    }
    if (p >= doc->len || depth > 256) {
        *io_pos = p;
        return SIZE_MAX;
    }

    char c = doc->src[p];
    if (c == '(' || c == '[') {
        char   close_ch = (c == '(') ? ')' : ']';
        size_t start    = p++;
        size_t first_ch = SIZE_MAX;
        size_t last_ch  = SIZE_MAX;
        while (p < doc->len) {
            p = scm_skip_trivia(doc->src, doc->len, p);
            if (p >= doc->len)
                break;
            if (doc->src[p] == ')' || doc->src[p] == ']') {
                if (doc->src[p] == close_ch)
                    ++p;
                else
                    ++p;
                break;
            }
            size_t ch = scm_parse_form(doc, &p, depth + 1);
            if (ch == SIZE_MAX)
                break;
            if (first_ch == SIZE_MAX)
                first_ch = ch;
            else
                doc->nodes[last_ch].next_sibling = ch;
            last_ch = ch;
        }
        *io_pos    = p;
        size_t idx = scm_alloc_node(doc, SCM_LIST, start, p, false);
        if (idx != SIZE_MAX)
            doc->nodes[idx].first_child = first_ch;
        return idx;
    }

    if (c == '"') {
        size_t start = p++;
        while (p < doc->len) {
            if (doc->src[p] == '\\' && p + 1u < doc->len) {
                p += 2u;
            } else if (doc->src[p] == '"') {
                ++p;
                break;
            } else {
                ++p;
            }
        }
        *io_pos = p;
        return scm_alloc_node(doc, SCM_ATOM, start, p, true);
    }

    if (c == '#' && p + 1u < doc->len && doc->src[p + 1u] == '\\') {
        size_t start = p;
        p += 2u;
        if (p < doc->len) {
            ++p;
            while (p < doc->len && isalnum((unsigned char)doc->src[p]))
                ++p;
        }
        *io_pos = p;
        return scm_alloc_node(doc, SCM_ATOM, start, p, false);
    }

    size_t start = p;
    while (p < doc->len && !is_atom_delim((unsigned char)doc->src[p]))
        ++p;
    if (p == start)
        ++p;
    *io_pos = p;
    return scm_alloc_node(doc, SCM_ATOM, start, p, false);
}

static bool scm_doc_parse(ScmDoc* doc, const char* src, size_t len) {
    memset(doc, 0, sizeof(*doc));
    doc->src       = src;
    doc->len       = len;
    doc->first_top = SIZE_MAX;

    size_t pos      = 0u;
    size_t last_top = SIZE_MAX;
    while (pos < len) {
        pos = scm_skip_trivia(src, len, pos);
        if (pos >= len)
            break;
        if (src[pos] == ')' || src[pos] == ']') {
            ++pos;
            continue;
        }
        size_t node = scm_parse_form(doc, &pos, 0);
        if (node == SIZE_MAX)
            break;
        if (doc->first_top == SIZE_MAX)
            doc->first_top = node;
        else
            doc->nodes[last_top].next_sibling = node;
        last_top = node;
    }
    return true;
}

static void scm_doc_free(ScmDoc* doc) {
    free(doc->nodes);
    memset(doc, 0, sizeof(*doc));
}

static bool scm_atom_eq(const ScmDoc* doc, size_t idx, const char* sym) {
    if (idx >= doc->count || doc->nodes[idx].kind != SCM_ATOM || doc->nodes[idx].is_string)
        return false;
    size_t slen = strlen(sym);
    size_t nlen = doc->nodes[idx].end - doc->nodes[idx].start;
    return nlen == slen && memcmp(doc->src + doc->nodes[idx].start, sym, slen) == 0;
}

static void scm_atom_copy(const ScmDoc* doc, size_t idx, char* out, size_t cap) {
    if (!out || cap == 0u)
        return;
    out[0] = '\0';
    if (idx >= doc->count || doc->nodes[idx].kind != SCM_ATOM)
        return;
    size_t nlen = doc->nodes[idx].end - doc->nodes[idx].start;
    if (nlen >= cap)
        nlen = cap - 1u;
    memcpy(out, doc->src + doc->nodes[idx].start, nlen);
    out[nlen] = '\0';
}

static bool is_scheme_num(const char* s, size_t len, double* out_val) {
    if (!s || len == 0u || len >= 64u)
        return false;
    char buf[64];
    memcpy(buf, s, len);
    buf[len] = '\0';

    size_t i = 0u;
    if (buf[i] == '+' || buf[i] == '-')
        ++i;
    bool has_digit = false;
    while (buf[i] != '\0') {
        unsigned char c = (unsigned char)buf[i];
        if (isdigit(c)) {
            has_digit = true;
            ++i;
        } else if (c == '.' || c == 'e' || c == 'E' || c == '+' || c == '-') {
            ++i;
        } else {
            return false;
        }
    }
    if (!has_digit)
        return false;

    char*  endptr = nullptr;
    double v      = strtod(buf, &endptr);
    if (endptr != buf + len || !isfinite(v))
        return false;
    if (out_val)
        *out_val = v;
    return true;
}

static size_t line_start_of(const char* src, size_t pos) {
    while (pos > 0u && src[pos - 1u] != '\n')
        --pos;
    return pos;
}

static size_t line_end_after(const char* src, size_t len, size_t pos) {
    while (pos < len && src[pos] != '\n')
        ++pos;
    if (pos < len && src[pos] == '\n')
        ++pos;
    return pos;
}

/* ── Annotation Scanner ───────────────────────────────────────────────────── */

typedef enum SceneTagKind {
    TAG_NONE = 0,
    TAG_ENTITY,
    TAG_DRAW,
    TAG_COLLIDE,
    TAG_ANY,
} SceneTagKind;

static void trim_bounds(const char* s, size_t* io_start, size_t* io_end) {
    while (*io_start < *io_end && isspace((unsigned char)s[*io_start]))
        ++(*io_start);
    while (*io_end > *io_start && isspace((unsigned char)s[*io_end - 1u]))
        --(*io_end);
}

static bool is_known_kind_word(const char* w, size_t len) {
    static const char* const KINDS[] = {"box", "sphere", "sprite", "mesh", "camera", "light"};
    for (size_t i = 0u; i < sizeof(KINDS) / sizeof(KINDS[0]); ++i) {
        if (strlen(KINDS[i]) == len && memcmp(w, KINDS[i], len) == 0)
            return true;
    }
    return false;
}

static SceneTagKind
parse_scene_comment_line(const char* src, size_t lstart, size_t lend, char* out_name, size_t name_cap) {
    size_t p = lstart;
    while (p < lend && (src[p] == ' ' || src[p] == '\t'))
        ++p;
    if (p >= lend || src[p] != ';')
        return TAG_NONE;
    ++p;
    while (p < lend && (src[p] == ' ' || src[p] == '\t' || src[p] == ';'))
        ++p;

    static const char PREFIX[] = "@scene:";
    if (lend - p < sizeof(PREFIX) - 1u || memcmp(src + p, PREFIX, sizeof(PREFIX) - 1u) != 0)
        return TAG_NONE;
    p += sizeof(PREFIX) - 1u;

    SceneTagKind kind = TAG_ANY;
    if (lend - p >= 6u && memcmp(src + p, "entity", 6u) == 0 &&
        (p + 6u == lend || isspace((unsigned char)src[p + 6u]))) {
        kind = TAG_ENTITY;
        p += 6u;
    } else if (lend - p >= 4u && memcmp(src + p, "draw", 4u) == 0 &&
               (p + 4u == lend || isspace((unsigned char)src[p + 4u]))) {
        kind = TAG_DRAW;
        p += 4u;
    } else if (lend - p >= 7u && memcmp(src + p, "collide", 7u) == 0 &&
               (p + 7u == lend || isspace((unsigned char)src[p + 7u]))) {
        kind = TAG_COLLIDE;
        p += 7u;
    }

    size_t ns = p;
    size_t ne = lend;
    trim_bounds(src, &ns, &ne);
    if (kind == TAG_ENTITY && ne > ns) {
        size_t wstart = ne;
        while (wstart > ns && !isspace((unsigned char)src[wstart - 1u]))
            --wstart;
        if (wstart > ns && is_known_kind_word(src + wstart, ne - wstart)) {
            ne = wstart;
            trim_bounds(src, &ns, &ne);
        }
    }

    if (out_name && name_cap > 0u) {
        size_t cpy = ne - ns;
        if (cpy >= name_cap)
            cpy = name_cap - 1u;
        if (cpy > 0u)
            memcpy(out_name, src + ns, cpy);
        out_name[cpy] = '\0';
    }
    return (out_name && out_name[0] != '\0') ? kind : TAG_NONE;
}

/* Scan comment tags immediately above `node_start` (or trailing on `node_end`'s line). */
static SceneTagKind find_statement_tag(const ScmDoc* doc,
                                       size_t        prev_end,
                                       size_t        node_start,
                                       size_t        node_end,
                                       char*         out_name,
                                       size_t        name_cap,
                                       size_t*       out_span_start) {
    out_name[0]     = '\0';
    *out_span_start = line_start_of(doc->src, node_start);

    /* Trailing same-line comment: `(form ...) ; @scene:draw Name` */
    size_t le = node_end;
    while (le < doc->len && doc->src[le] != '\n')
        ++le;
    char         tmp_name[64] = "";
    SceneTagKind tk           = parse_scene_comment_line(doc->src, node_end, le, tmp_name, sizeof(tmp_name));
    if (tk != TAG_NONE) {
        snprintf(out_name, name_cap, "%s", tmp_name);
        return tk;
    }

    /* Immediately preceding comment line (no blank line between comment and form). */
    size_t cur_ls = line_start_of(doc->src, node_start);
    if (cur_ls > prev_end) {
        size_t prev_le = cur_ls;
        if (prev_le > 0u && doc->src[prev_le - 1u] == '\n')
            --prev_le;
        if (prev_le > 0u && doc->src[prev_le - 1u] == '\r')
            --prev_le;
        size_t prev_ls = line_start_of(doc->src, prev_le);
        if (prev_ls >= line_start_of(doc->src, prev_end)) {
            tk = parse_scene_comment_line(doc->src, prev_ls, prev_le, tmp_name, sizeof(tmp_name));
            if (tk != TAG_NONE) {
                snprintf(out_name, name_cap, "%s", tmp_name);
                *out_span_start = prev_ls;
                return tk;
            }
        }
    }
    return TAG_NONE;
}

/* Check gap [prev_end, cur_start) for a `; @scene:entity` header and whether a blank line broke it. */
static bool gap_has_entity_header(const char* src,
                                  size_t      prev_end,
                                  size_t      cur_start,
                                  char*       out_name,
                                  size_t      name_cap,
                                  size_t*     out_header_ls,
                                  bool*       out_had_blank) {
    out_name[0]    = '\0';
    *out_had_blank = false;
    bool found     = false;
    bool line_full = false;

    size_t p = prev_end;
    while (p < cur_start) {
        size_t le = p;
        while (le < cur_start && src[le] != '\n')
            ++le;
        bool has_nl = (le < cur_start && src[le] == '\n');
        bool all_ws = true;
        for (size_t k = p; k < le; ++k) {
            if (!isspace((unsigned char)src[k])) {
                all_ws = false;
                break;
            }
        }
        char         tmp[64] = "";
        SceneTagKind tk      = parse_scene_comment_line(src, p, le, tmp, sizeof(tmp));
        if (tk == TAG_ENTITY) {
            snprintf(out_name, name_cap, "%s", tmp);
            *out_header_ls = line_start_of(src, p);
            *out_had_blank = false;
            found          = true;
        } else if (line_full && has_nl && all_ws) {
            /* An entire blank line between statements terminates a previous @scene:entity block. */
            *out_had_blank = true;
        } else if (tk != TAG_NONE) {
            *out_had_blank = true;
        }
        if (!has_nl)
            break;
        line_full = true;
        p         = le + 1u;
    }
    return found;
}

/* ── Indexed Script Sites & Structural Anchors ────────────────────────────── */

typedef enum SiteKind {
    SITE_TOP_DEFINE = 0,
    SITE_INIT_SET,
    SITE_DRAW_CIRCLE,
    SITE_DRAW_RECT,
    SITE_UPDATE_LAND_ON,
} SiteKind;

typedef struct ScmArg {
    size_t start;
    size_t end;
    bool   is_num;
    double num_val;
} ScmArg;

typedef struct ScmSite {
    SiteKind     kind;
    size_t       form_start;
    size_t       form_end;
    size_t       span_start; /* includes leading comment line if any */
    char         sym[64];
    char         tag_name[64];
    SceneTagKind tag_kind;
    size_t       block_id;
    bool         is_draw_box; /* draw-box uses center coords; km/rect uses top-left */
    ScmArg       args[4];
    size_t       arg_count;
    bool         claimed_draw;
    bool         claimed_collide;
} ScmSite;

typedef struct EntityBlock {
    size_t id;
    char   name[64];
    size_t start_off;
    size_t last_form_end;
    size_t end_off;
    char   syms[8][64];
    size_t sym_count;
} EntityBlock;

typedef struct ScriptIndex {
    ScmDoc       doc;
    ScmSite*     sites;
    size_t       site_count;
    size_t       site_cap;
    EntityBlock* blocks;
    size_t       block_count;
    size_t       block_cap;

    bool   has_any_define;
    bool   has_land_on_fn;
    bool   has_draw_box_fn;
    bool   has_km_draw;
    bool   has_km_update;
    size_t top_insert_pos;
    size_t km_update_insert_pos;
    size_t km_draw_insert_pos;
    bool   km_draw_close_needs_nl;
    bool   km_update_close_needs_nl;
} ScriptIndex;

static void script_index_free(ScriptIndex* idx) {
    free(idx->sites);
    free(idx->blocks);
    scm_doc_free(&idx->doc);
    memset(idx, 0, sizeof(*idx));
}

static bool add_site(ScriptIndex* idx, const ScmSite* s) {
    if (idx->site_count == idx->site_cap) {
        size_t   ncap = idx->site_cap ? idx->site_cap * 2u : 64u;
        ScmSite* np   = realloc(idx->sites, ncap * sizeof(*np));
        if (!np)
            return false;
        idx->sites    = np;
        idx->site_cap = ncap;
    }
    idx->sites[idx->site_count++] = *s;
    return true;
}

static size_t begin_entity_block(ScriptIndex* idx, const char* name, size_t start_off, size_t end_off) {
    if (idx->block_count == idx->block_cap) {
        size_t       ncap = idx->block_cap ? idx->block_cap * 2u : 16u;
        EntityBlock* np   = realloc(idx->blocks, ncap * sizeof(*np));
        if (!np)
            return SIZE_MAX;
        idx->blocks    = np;
        idx->block_cap = ncap;
    }
    size_t       id = idx->block_count++;
    EntityBlock* b  = &idx->blocks[id];
    memset(b, 0, sizeof(*b));
    b->id            = id;
    b->start_off     = start_off;
    b->last_form_end = end_off;
    b->end_off       = end_off;
    snprintf(b->name, sizeof(b->name), "%s", name);
    return id;
}

static void record_arg(const ScmDoc* doc, size_t node_idx, ScmArg* out) {
    memset(out, 0, sizeof(*out));
    if (node_idx >= doc->count)
        return;
    out->start = doc->nodes[node_idx].start;
    out->end   = doc->nodes[node_idx].end;
    if (doc->nodes[node_idx].kind == SCM_ATOM && !doc->nodes[node_idx].is_string) {
        double v = 0.0;
        if (is_scheme_num(doc->src + out->start, out->end - out->start, &v)) {
            out->is_num  = true;
            out->num_val = v;
        }
    }
}

static void scan_km_init_sets(ScriptIndex* idx, size_t node_idx) {
    if (node_idx >= idx->doc.count || idx->doc.nodes[node_idx].kind != SCM_LIST)
        return;
    const ScmNode* n  = &idx->doc.nodes[node_idx];
    size_t         c0 = n->first_child;
    if (c0 != SIZE_MAX && scm_atom_eq(&idx->doc, c0, "set!")) {
        size_t c1 = idx->doc.nodes[c0].next_sibling;
        size_t c2 = (c1 != SIZE_MAX) ? idx->doc.nodes[c1].next_sibling : SIZE_MAX;
        if (c1 != SIZE_MAX && c2 != SIZE_MAX && idx->doc.nodes[c1].kind == SCM_ATOM && !idx->doc.nodes[c1].is_string) {
            ScmSite s;
            memset(&s, 0, sizeof(s));
            s.kind       = SITE_INIT_SET;
            s.form_start = n->start;
            s.form_end   = n->end;
            s.span_start = n->start;
            s.block_id   = SIZE_MAX;
            scm_atom_copy(&idx->doc, c1, s.sym, sizeof(s.sym));
            record_arg(&idx->doc, c2, &s.args[0]);
            s.arg_count = 1u;
            if (s.args[0].is_num)
                add_site(idx, &s);
        }
        return;
    }
    for (size_t ch = n->first_child; ch != SIZE_MAX; ch = idx->doc.nodes[ch].next_sibling)
        scan_km_init_sets(idx, ch);
}

static void
scan_km_update_calls(ScriptIndex* idx, size_t list_idx, size_t parent_prev_end, size_t* out_last_land_line_end) {
    size_t prev_end = parent_prev_end;
    for (size_t ch = idx->doc.nodes[list_idx].first_child; ch != SIZE_MAX; ch = idx->doc.nodes[ch].next_sibling) {
        if (idx->doc.nodes[ch].kind != SCM_LIST) {
            prev_end = idx->doc.nodes[ch].end;
            continue;
        }
        size_t head = idx->doc.nodes[ch].first_child;
        if (head != SIZE_MAX && scm_atom_eq(&idx->doc, head, "land-on")) {
            ScmSite s;
            memset(&s, 0, sizeof(s));
            s.kind       = SITE_UPDATE_LAND_ON;
            s.form_start = idx->doc.nodes[ch].start;
            s.form_end   = idx->doc.nodes[ch].end;
            s.block_id   = SIZE_MAX;
            s.tag_kind   = find_statement_tag(
                &idx->doc, prev_end, s.form_start, s.form_end, s.tag_name, sizeof(s.tag_name), &s.span_start);
            size_t arg = idx->doc.nodes[head].next_sibling;
            while (arg != SIZE_MAX && s.arg_count < 4u) {
                record_arg(&idx->doc, arg, &s.args[s.arg_count++]);
                arg = idx->doc.nodes[arg].next_sibling;
            }
            if (s.arg_count == 4u)
                add_site(idx, &s);
            *out_last_land_line_end = line_end_after(idx->doc.src, idx->doc.len, s.form_end);
        } else {
            scan_km_update_calls(idx, ch, idx->doc.nodes[ch].start + 1u, out_last_land_line_end);
        }
        prev_end = idx->doc.nodes[ch].end;
    }
}

static void scan_km_draw_calls(ScriptIndex* idx, size_t list_idx, size_t parent_prev_end) {
    size_t prev_end = parent_prev_end;
    for (size_t ch = idx->doc.nodes[list_idx].first_child; ch != SIZE_MAX; ch = idx->doc.nodes[ch].next_sibling) {
        if (idx->doc.nodes[ch].kind != SCM_LIST) {
            prev_end = idx->doc.nodes[ch].end;
            continue;
        }
        size_t head    = idx->doc.nodes[ch].first_child;
        bool   is_circ = (head != SIZE_MAX && scm_atom_eq(&idx->doc, head, "km/circle"));
        bool   is_rect = (head != SIZE_MAX && scm_atom_eq(&idx->doc, head, "km/rect"));
        bool   is_dbox = (head != SIZE_MAX && scm_atom_eq(&idx->doc, head, "draw-box"));
        if (is_circ || is_rect || is_dbox) {
            ScmSite s;
            memset(&s, 0, sizeof(s));
            s.kind        = is_circ ? SITE_DRAW_CIRCLE : SITE_DRAW_RECT;
            s.is_draw_box = is_dbox;
            s.form_start  = idx->doc.nodes[ch].start;
            s.form_end    = idx->doc.nodes[ch].end;
            s.block_id    = SIZE_MAX;
            s.tag_kind    = find_statement_tag(
                &idx->doc, prev_end, s.form_start, s.form_end, s.tag_name, sizeof(s.tag_name), &s.span_start);
            size_t need = is_circ ? 3u : 4u;
            size_t arg  = idx->doc.nodes[head].next_sibling;
            while (arg != SIZE_MAX && s.arg_count < need) {
                record_arg(&idx->doc, arg, &s.args[s.arg_count++]);
                arg = idx->doc.nodes[arg].next_sibling;
            }
            if (s.arg_count == need)
                add_site(idx, &s);
        } else {
            scan_km_draw_calls(idx, ch, idx->doc.nodes[ch].start + 1u);
        }
        prev_end = idx->doc.nodes[ch].end;
    }
}

static bool script_index_build(ScriptIndex* idx, const char* src, size_t len) {
    memset(idx, 0, sizeof(*idx));
    if (!scm_doc_parse(&idx->doc, src, len))
        return false;

    size_t prev_end            = 0u;
    size_t active_block_id     = SIZE_MAX;
    size_t last_var_define_end = 0u;
    size_t first_fn_define_ls  = SIZE_MAX;
    size_t last_entity_blk_end = 0u;

    for (size_t f = idx->doc.first_top; f != SIZE_MAX; f = idx->doc.nodes[f].next_sibling) {
        const ScmNode* fn = &idx->doc.nodes[f];
        char           hdr_name[64];
        size_t         hdr_ls    = 0u;
        bool           had_blank = false;
        bool           has_hdr =
            gap_has_entity_header(src, prev_end, fn->start, hdr_name, sizeof(hdr_name), &hdr_ls, &had_blank);
        if (had_blank)
            active_block_id = SIZE_MAX;

        if (fn->kind == SCM_LIST) {
            size_t head = fn->first_child;
            if (head != SIZE_MAX && scm_atom_eq(&idx->doc, head, "define")) {
                idx->has_any_define = true;
                size_t target       = idx->doc.nodes[head].next_sibling;
                if (target != SIZE_MAX && idx->doc.nodes[target].kind == SCM_ATOM &&
                    !idx->doc.nodes[target].is_string) {
                    /* Variable definition: (define sym expr) */
                    size_t val_n = idx->doc.nodes[target].next_sibling;
                    if (has_hdr) {
                        size_t line_e   = line_end_after(src, len, fn->end);
                        active_block_id = begin_entity_block(idx, hdr_name, hdr_ls, line_e);
                    }
                    ScmSite s;
                    memset(&s, 0, sizeof(s));
                    s.kind       = SITE_TOP_DEFINE;
                    s.form_start = fn->start;
                    s.form_end   = fn->end;
                    s.span_start = line_start_of(src, fn->start);
                    s.block_id   = active_block_id;
                    scm_atom_copy(&idx->doc, target, s.sym, sizeof(s.sym));
                    if (val_n != SIZE_MAX) {
                        record_arg(&idx->doc, val_n, &s.args[0]);
                        s.arg_count = 1u;
                    }
                    if (active_block_id != SIZE_MAX && active_block_id < idx->block_count) {
                        EntityBlock* blk = &idx->blocks[active_block_id];
                        snprintf(s.tag_name, sizeof(s.tag_name), "%s", blk->name);
                        s.tag_kind         = TAG_ENTITY;
                        blk->last_form_end = fn->end;
                        blk->end_off       = line_end_after(src, len, fn->end);
                        if (blk->sym_count < 8u)
                            snprintf(blk->syms[blk->sym_count++], 64u, "%s", s.sym);
                        last_entity_blk_end = blk->end_off;
                    }
                    add_site(idx, &s);
                    last_var_define_end = line_end_after(src, len, fn->end);
                } else if (target != SIZE_MAX && idx->doc.nodes[target].kind == SCM_LIST) {
                    active_block_id = SIZE_MAX;
                    if (first_fn_define_ls == SIZE_MAX)
                        first_fn_define_ls = line_start_of(src, fn->start);
                    size_t fn_name = idx->doc.nodes[target].first_child;
                    if (fn_name != SIZE_MAX) {
                        if (scm_atom_eq(&idx->doc, fn_name, "land-on")) {
                            idx->has_land_on_fn = true;
                        } else if (scm_atom_eq(&idx->doc, fn_name, "draw-box")) {
                            idx->has_draw_box_fn = true;
                        } else if (scm_atom_eq(&idx->doc, fn_name, "km-init")) {
                            scan_km_init_sets(idx, f);
                        } else if (scm_atom_eq(&idx->doc, fn_name, "km-update")) {
                            idx->has_km_update   = true;
                            size_t last_land_end = 0u;
                            scan_km_update_calls(idx, f, idx->doc.nodes[target].end, &last_land_end);
                            if (last_land_end > 0u) {
                                idx->km_update_insert_pos     = last_land_end;
                                idx->km_update_close_needs_nl = false;
                            } else if (fn->end > fn->start) {
                                idx->km_update_insert_pos = fn->end - 1u;
                                idx->km_update_close_needs_nl =
                                    (idx->km_update_insert_pos > 0u && src[idx->km_update_insert_pos - 1u] != '\n');
                            }
                        } else if (scm_atom_eq(&idx->doc, fn_name, "km-draw")) {
                            idx->has_km_draw = true;
                            scan_km_draw_calls(idx, f, idx->doc.nodes[target].end);
                            if (fn->end > fn->start) {
                                idx->km_draw_insert_pos = fn->end - 1u;
                                idx->km_draw_close_needs_nl =
                                    (idx->km_draw_insert_pos > 0u && src[idx->km_draw_insert_pos - 1u] != '\n');
                            }
                        }
                    }
                } else {
                    active_block_id = SIZE_MAX;
                }
            } else {
                active_block_id = SIZE_MAX;
            }
        } else {
            active_block_id = SIZE_MAX;
        }
        prev_end = fn->end;
    }

    if (last_entity_blk_end > 0u)
        idx->top_insert_pos = last_entity_blk_end;
    else if (last_var_define_end > 0u)
        idx->top_insert_pos = last_var_define_end;
    else if (first_fn_define_ls != SIZE_MAX)
        idx->top_insert_pos = first_fn_define_ls;
    else
        idx->top_insert_pos = len;

    return true;
}

/* ── Edit Plan Builder ────────────────────────────────────────────────────── */

typedef struct EditVec {
    StudioScriptEdit* items;
    size_t            count;
    size_t            cap;
} EditVec;

static void edit_vec_push(EditVec* v, size_t s, size_t e, const char* rep, const char* label) {
    if (v->count == v->cap) {
        size_t            ncap = v->cap ? v->cap * 2u : 16u;
        StudioScriptEdit* np   = realloc(v->items, ncap * sizeof(*np));
        if (!np)
            return;
        v->items = np;
        v->cap   = ncap;
    }
    StudioScriptEdit* ed = &v->items[v->count++];
    memset(ed, 0, sizeof(*ed));
    ed->start_byte  = s;
    ed->end_byte    = e;
    ed->replacement = rep ? dup_slice(rep, strlen(rep)) : dup_slice("", 0u);
    if (label)
        snprintf(ed->label, sizeof(ed->label), "%s", label);
}

static void maybe_emit_num_edit(
    EditVec* edits, const ScmArg* arg, float target_val, const char* entity_name, const char* prop_name) {
    if (!arg || !arg->is_num)
        return;
    if (fabs(arg->num_val - (double)target_val) < 0.005)
        return;
    char num_str[32];
    studio_scene_fmt_num(target_val, num_str, sizeof(num_str));
    char label[96];
    snprintf(label, sizeof(label), "%s.%s -> %s", entity_name, prop_name, num_str);
    edit_vec_push(edits, arg->start, arg->end, num_str, label);
}

typedef enum PropSlot {
    PROP_NONE = 0,
    PROP_X,
    PROP_Y,
    PROP_W,
    PROP_H,
    PROP_R,
} PropSlot;

static PropSlot match_prop_suffix(const char* sym, const char* prefix, bool is_sphere) {
    size_t plen = strlen(prefix);
    size_t slen = strlen(sym);
    if (slen <= plen || strncmp(sym, prefix, plen) != 0)
        return PROP_NONE;
    const char* suf = sym + plen;
    if (strcmp(suf, "-x") == 0 || strcmp(suf, "_x") == 0 || strcmp(suf, "-cx") == 0 || strcmp(suf, "_cx") == 0 ||
        strcmp(suf, "x") == 0)
        return PROP_X;
    if (strcmp(suf, "-y") == 0 || strcmp(suf, "_y") == 0 || strcmp(suf, "-cy") == 0 || strcmp(suf, "_cy") == 0 ||
        strcmp(suf, "y") == 0)
        return PROP_Y;
    if (strcmp(suf, "-r") == 0 || strcmp(suf, "_r") == 0 || strcmp(suf, "-radius") == 0 || strcmp(suf, "_radius") == 0)
        return is_sphere ? PROP_R : PROP_W;
    if (strcmp(suf, "-w") == 0 || strcmp(suf, "_w") == 0 || strcmp(suf, "-width") == 0 || strcmp(suf, "_width") == 0 ||
        strcmp(suf, "-sx") == 0 || strcmp(suf, "_sx") == 0)
        return PROP_W;
    if (strcmp(suf, "-h") == 0 || strcmp(suf, "_h") == 0 || strcmp(suf, "-height") == 0 ||
        strcmp(suf, "_height") == 0 || strcmp(suf, "-sy") == 0 || strcmp(suf, "_sy") == 0)
        return PROP_H;
    return PROP_NONE;
}

static PropSlot match_entity_symbol(
    const char* sym, const char* kebab, const char* snake, const char* flat, bool is_sphere, bool allow_player_short) {
    PropSlot p = match_prop_suffix(sym, kebab, is_sphere);
    if (p != PROP_NONE)
        return p;
    if (strcmp(snake, kebab) != 0) {
        p = match_prop_suffix(sym, snake, is_sphere);
        if (p != PROP_NONE)
            return p;
    }
    if (strcmp(flat, kebab) != 0 && strcmp(flat, snake) != 0) {
        p = match_prop_suffix(sym, flat, is_sphere);
        if (p != PROP_NONE)
            return p;
    }
    if (allow_player_short) {
        if (strcmp(sym, "px") == 0)
            return PROP_X;
        if (strcmp(sym, "py") == 0)
            return PROP_Y;
        if (strcmp(sym, "pw") == 0)
            return PROP_W;
        if (strcmp(sym, "ph") == 0)
            return PROP_H;
    }
    return PROP_NONE;
}

static float prop_target_val(const StudioSceneEntity* e, PropSlot p, const char** out_pname) {
    switch (p) {
    case PROP_X:
        *out_pname = "x";
        return e->x;
    case PROP_Y:
        *out_pname = "y";
        return e->y;
    case PROP_W:
        *out_pname = "w";
        return e->sx;
    case PROP_H:
        *out_pname = "h";
        return e->sy;
    case PROP_R:
        *out_pname = "r";
        return e->sx * 0.5f;
    default:
        *out_pname = "";
        return 0.0f;
    }
}

static const StudioSceneEntity* find_baseline_entity(const StudioSceneState* st, const StudioSceneEntity* e) {
    if (!st || !st->has_synced_snapshot || !e)
        return nullptr;
    if (e->id != 0u) {
        for (size_t i = 0u; i < st->synced_snapshot_count; ++i) {
            const StudioSceneEntity* b = &st->synced_snapshot[i];
            if (b->active && b->id == e->id)
                return b;
        }
    }
    for (size_t i = 0u; i < st->synced_snapshot_count; ++i) {
        const StudioSceneEntity* b = &st->synced_snapshot[i];
        if (b->active && strcmp(b->name, e->name) == 0)
            return b;
    }
    return nullptr;
}

static bool close_to(double a, double b) {
    return fabs(a - b) <= 0.5;
}

/* Append dynamic string helper */
typedef struct StrBuf {
    char*  data;
    size_t len;
    size_t cap;
} StrBuf;

static void strbuf_append(StrBuf* sb, const char* s) {
    if (!s || !*s)
        return;
    size_t slen = strlen(s);
    if (sb->len + slen + 1u > sb->cap) {
        size_t ncap = sb->cap ? sb->cap * 2u : 512u;
        while (ncap < sb->len + slen + 1u)
            ncap *= 2u;
        char* np = realloc(sb->data, ncap);
        if (!np)
            return;
        sb->data = np;
        sb->cap  = ncap;
    }
    memcpy(sb->data + sb->len, s, slen);
    sb->len += slen;
    sb->data[sb->len] = '\0';
}

/* Determine whether deleting byte ranges [del_s, del_e) leaves any external atom matching `sym`. */
static bool symbol_referenced_elsewhere(const ScriptIndex* idx,
                                        const char*        sym,
                                        const EditVec*     pending_dels,
                                        size_t             own_block_start,
                                        size_t             own_block_end) {
    for (size_t i = 0u; i < idx->doc.count; ++i) {
        const ScmNode* n = &idx->doc.nodes[i];
        if (n->kind != SCM_ATOM || n->is_string)
            continue;
        if (!scm_atom_eq(&idx->doc, i, sym))
            continue;
        if (n->start >= own_block_start && n->end <= own_block_end)
            continue;
        bool in_del = false;
        for (size_t d = 0u; d < pending_dels->count; ++d) {
            if (n->start >= pending_dels->items[d].start_byte && n->end <= pending_dels->items[d].end_byte) {
                in_del = true;
                break;
            }
        }
        if (!in_del)
            return true;
    }
    return false;
}

static int cmp_edit_asc(const void* pa, const void* pb) {
    const StudioScriptEdit* a = pa;
    const StudioScriptEdit* b = pb;
    if (a->start_byte < b->start_byte)
        return -1;
    if (a->start_byte > b->start_byte)
        return 1;
    if (a->end_byte < b->end_byte)
        return -1;
    if (a->end_byte > b->end_byte)
        return 1;
    return 0;
}

static bool entity_exists_active(const StudioSceneState* st, const char* name, char* out_kebab, size_t kebab_cap) {
    for (size_t i = 0u; i < st->entity_count; ++i) {
        const StudioSceneEntity* e = &st->entities[i];
        if (!e->active)
            continue;
        char ek[48];
        studio_scene_kebab_slug(e->name, ek, sizeof(ek));
        if (eq_ci(e->name, name) || (out_kebab && kebab_cap && strcmp(ek, out_kebab) == 0))
            return true;
    }
    return false;
}

static void append_deleted_line_span(EditVec*    dels,
                                     const char* src,
                                     size_t      len,
                                     size_t      span_start,
                                     size_t      form_end,
                                     bool        consume_blank_after,
                                     const char* label) {
    size_t ds = line_start_of(src, span_start);
    size_t de = (form_end > 0u && form_end <= len && src[form_end - 1u] == '\n') ? form_end
                                                                                 : line_end_after(src, len, form_end);
    /* Only eat leading/trailing lines safely when deletion spans whole line(s). */
    bool whole_line = true;
    for (size_t k = ds; k < span_start; ++k) {
        if (!isspace((unsigned char)src[k])) {
            whole_line = false;
            break;
        }
    }
    for (size_t k = form_end; whole_line && k < de; ++k) {
        if (src[k] == ';')
            break;
        if (!isspace((unsigned char)src[k])) {
            whole_line = false;
            break;
        }
    }
    if (!whole_line) {
        ds = span_start;
        de = form_end;
    }
    if (whole_line && consume_blank_after) {
        size_t next_le = line_end_after(src, len, de);
        bool   blank   = (next_le > de);
        for (size_t k = de; k < next_le; ++k) {
            if (!isspace((unsigned char)src[k])) {
                blank = false;
                break;
            }
        }
        if (blank && next_le > de)
            de = next_le;
    }
    edit_vec_push(dels, ds, de, "", label);
}

static bool form_uses_block_sym(const ScmDoc* doc, const ScmSite* site, const EntityBlock* blk) {
    for (size_t i = 0u; i < doc->count; ++i) {
        const ScmNode* n = &doc->nodes[i];
        if (n->kind != SCM_ATOM || n->is_string)
            continue;
        if (n->start < site->form_start || n->end > site->form_end)
            continue;
        for (size_t k = 0u; k < blk->sym_count; ++k) {
            if (scm_atom_eq(doc, i, blk->syms[k]))
                return true;
        }
    }
    return false;
}

bool studio_scene_plan_script_patches(const StudioSceneState* st,
                                      const char*             script_src,
                                      const char*             app_name,
                                      StudioScriptPatch*      out_patch) {
    if (!out_patch)
        return false;
    memset(out_patch, 0, sizeof(*out_patch));
    if (!st)
        return false;

    size_t src_len = script_src ? strlen(script_src) : 0u;
    if (!script_src || src_len == 0u) {
        out_patch->full_rewrite_fallback = true;
        out_patch->fallback_script       = studio_scene_generate_script(st, app_name);
        snprintf(out_patch->summary, sizeof(out_patch->summary), "Initialized main.scm from Scene");
        return out_patch->fallback_script != nullptr;
    }

    ScriptIndex idx;
    if (!script_index_build(&idx, script_src, src_len)) {
        out_patch->full_rewrite_fallback = true;
        out_patch->fallback_script       = studio_scene_generate_script(st, app_name);
        snprintf(out_patch->summary, sizeof(out_patch->summary), "Generated fresh main.scm from Scene");
        return out_patch->fallback_script != nullptr;
    }

    if (!idx.has_any_define && !idx.has_km_draw) {
        script_index_free(&idx);
        out_patch->full_rewrite_fallback = true;
        out_patch->fallback_script       = studio_scene_generate_script(st, app_name);
        snprintf(out_patch->summary, sizeof(out_patch->summary), "Generated fresh main.scm from Scene");
        return out_patch->fallback_script != nullptr;
    }

    EditVec edits     = {0};
    StrBuf  add_top   = {0};
    StrBuf  add_upd   = {0};
    StrBuf  add_draw  = {0};
    size_t  added_cnt = 0u;
    size_t  del_cnt   = 0u;
    size_t  upd_cnt   = 0u;

    /* Match active entities across Tiers 1 -> 2 -> 3 */
    for (size_t i = 0u; i < st->entity_count; ++i) {
        const StudioSceneEntity* e = &st->entities[i];
        if (!e->active)
            continue;

        bool is_sphere = (strcmp(e->kind, "sphere") == 0);
        char kebab[48], snake[48], flat[48], uniq_slug[48];
        studio_scene_kebab_slug(e->name, kebab, sizeof(kebab));
        make_snake_slug(kebab, snake, sizeof(snake));
        make_flat_slug(kebab, flat, sizeof(flat));
        studio_scene_entity_slug(st, i, uniq_slug, sizeof(uniq_slug));

        bool   matched_entity = false;
        size_t before_edits   = edits.count;

        /* Tier 1: Explicit @scene:entity block matching name or kebab slug */
        for (size_t s = 0u; s < idx.site_count; ++s) {
            const ScmSite* site = &idx.sites[s];
            if (site->kind != SITE_TOP_DEFINE || site->tag_kind != TAG_ENTITY)
                continue;
            char tag_kebab[48];
            studio_scene_kebab_slug(site->tag_name, tag_kebab, sizeof(tag_kebab));
            if (!eq_ci(site->tag_name, e->name) && strcmp(tag_kebab, kebab) != 0)
                continue;
            matched_entity = true;
            PropSlot p     = match_entity_symbol(site->sym, kebab, snake, flat, is_sphere, false);
            if (p == PROP_NONE && strcmp(uniq_slug, kebab) != 0) {
                char usnake[48], uflat[48];
                make_snake_slug(uniq_slug, usnake, sizeof(usnake));
                make_flat_slug(uniq_slug, uflat, sizeof(uflat));
                p = match_entity_symbol(site->sym, uniq_slug, usnake, uflat, is_sphere, false);
            }
            if (p != PROP_NONE && site->arg_count > 0u) {
                const char* pn = "";
                float       tv = prop_target_val(e, p, &pn);
                maybe_emit_num_edit(&edits, &site->args[0], tv, e->name, pn);
            }
        }

        /* Tier 2: Unannotated top-level numeric (define ...) + (km-init) (set! ...) */
        if (!matched_entity) {
            bool is_player               = (strcmp(e->name, "Player") == 0 || strcmp(e->kind, "sprite") == 0);
            bool has_explicit_player_sym = false;
            if (is_player) {
                for (size_t s = 0u; s < idx.site_count; ++s) {
                    const ScmSite* site = &idx.sites[s];
                    if ((site->kind == SITE_TOP_DEFINE || site->kind == SITE_INIT_SET) &&
                        match_entity_symbol(site->sym, kebab, snake, flat, is_sphere, false) != PROP_NONE) {
                        has_explicit_player_sym = true;
                        break;
                    }
                }
            }
            bool allow_p_short = is_player && !has_explicit_player_sym;

            for (size_t s = 0u; s < idx.site_count; ++s) {
                const ScmSite* site = &idx.sites[s];
                if (site->kind != SITE_TOP_DEFINE && site->kind != SITE_INIT_SET)
                    continue;
                if (site->tag_kind == TAG_ENTITY)
                    continue;
                PropSlot p = match_entity_symbol(site->sym, kebab, snake, flat, is_sphere, allow_p_short);
                if (p != PROP_NONE && site->arg_count > 0u) {
                    matched_entity = true;
                    const char* pn = "";
                    float       tv = prop_target_val(e, p, &pn);
                    maybe_emit_num_edit(&edits, &site->args[0], tv, e->name, pn);
                }
            }
        }

        /* Tier 3: Inline literal draw / land-on calls (by @scene tag or baseline coordinates) */
        const StudioSceneEntity* base_e = find_baseline_entity(st, e);
        for (size_t s = 0u; s < idx.site_count; ++s) {
            ScmSite* site = &idx.sites[s];
            if (site->kind != SITE_DRAW_CIRCLE && site->kind != SITE_DRAW_RECT && site->kind != SITE_UPDATE_LAND_ON)
                continue;
            bool explicitly_tagged = (site->tag_kind != TAG_NONE && eq_ci(site->tag_name, e->name));
            if (!explicitly_tagged && matched_entity)
                continue;
            if (!explicitly_tagged && !base_e)
                continue;

            bool is_draw = (site->kind == SITE_DRAW_CIRCLE || site->kind == SITE_DRAW_RECT);
            if ((is_draw && site->claimed_draw) || (!is_draw && site->claimed_collide))
                continue;

            if (site->kind == SITE_DRAW_CIRCLE && is_sphere && site->arg_count >= 3u) {
                bool match =
                    explicitly_tagged ||
                    (site->args[0].is_num && site->args[1].is_num && close_to(site->args[0].num_val, base_e->x) &&
                     close_to(site->args[1].num_val, base_e->y) &&
                     (!site->args[2].is_num || close_to(site->args[2].num_val, base_e->sx * 0.5f)));
                if (match) {
                    matched_entity     = true;
                    site->claimed_draw = true;
                    maybe_emit_num_edit(&edits, &site->args[0], e->x, e->name, "x");
                    maybe_emit_num_edit(&edits, &site->args[1], e->y, e->name, "y");
                    maybe_emit_num_edit(&edits, &site->args[2], e->sx * 0.5f, e->name, "r");
                }
            } else if (site->kind == SITE_DRAW_RECT && !is_sphere && site->arg_count >= 4u) {
                double exp_x = site->is_draw_box ? (double)base_e->x : (double)(base_e->x - base_e->sx * 0.5f);
                double exp_y = site->is_draw_box ? (double)base_e->y : (double)(base_e->y - base_e->sy * 0.5f);
                bool   match =
                    explicitly_tagged ||
                    (site->args[0].is_num && site->args[1].is_num && site->args[2].is_num && site->args[3].is_num &&
                     close_to(site->args[0].num_val, exp_x) && close_to(site->args[1].num_val, exp_y) &&
                     close_to(site->args[2].num_val, base_e->sx) && close_to(site->args[3].num_val, base_e->sy));
                if (match) {
                    matched_entity     = true;
                    site->claimed_draw = true;
                    float tx           = site->is_draw_box ? e->x : (e->x - e->sx * 0.5f);
                    float ty           = site->is_draw_box ? e->y : (e->y - e->sy * 0.5f);
                    maybe_emit_num_edit(&edits, &site->args[0], tx, e->name, "x");
                    maybe_emit_num_edit(&edits, &site->args[1], ty, e->name, "y");
                    maybe_emit_num_edit(&edits, &site->args[2], e->sx, e->name, "w");
                    maybe_emit_num_edit(&edits, &site->args[3], e->sy, e->name, "h");
                }
            } else if (site->kind == SITE_UPDATE_LAND_ON && !is_sphere && site->arg_count >= 4u) {
                bool match =
                    explicitly_tagged ||
                    (site->args[0].is_num && site->args[1].is_num && site->args[2].is_num && site->args[3].is_num &&
                     close_to(site->args[0].num_val, base_e->x) && close_to(site->args[1].num_val, base_e->y) &&
                     close_to(site->args[2].num_val, base_e->sx) && close_to(site->args[3].num_val, base_e->sy));
                if (match) {
                    matched_entity        = true;
                    site->claimed_collide = true;
                    maybe_emit_num_edit(&edits, &site->args[0], e->x, e->name, "x");
                    maybe_emit_num_edit(&edits, &site->args[1], e->y, e->name, "y");
                    maybe_emit_num_edit(&edits, &site->args[2], e->sx, e->name, "w");
                    maybe_emit_num_edit(&edits, &site->args[3], e->sy, e->name, "h");
                }
            }
        }

        if (edits.count > before_edits)
            ++upd_cnt;

        /* Entity absent from script -> prepare clean additive insertions */
        if (!matched_entity && (idx.has_km_draw || idx.has_any_define)) {
            ++added_cnt;
            char sx_s[32], sy_s[32], sw_s[32], sh_s[32], sr_s[32];
            studio_scene_fmt_num(e->x, sx_s, sizeof(sx_s));
            studio_scene_fmt_num(e->y, sy_s, sizeof(sy_s));
            studio_scene_fmt_num(e->sx, sw_s, sizeof(sw_s));
            studio_scene_fmt_num(e->sy, sh_s, sizeof(sh_s));
            studio_scene_fmt_num(e->sx * 0.5f, sr_s, sizeof(sr_s));

            char block[512];
            if (is_sphere) {
                snprintf(block,
                         sizeof(block),
                         "\n; @scene:entity %s %s\n"
                         "(define %s-x %s)\n"
                         "(define %s-y %s)\n"
                         "(define %s-r %s)\n",
                         e->name,
                         e->kind,
                         uniq_slug,
                         sx_s,
                         uniq_slug,
                         sy_s,
                         uniq_slug,
                         sr_s);
            } else {
                snprintf(block,
                         sizeof(block),
                         "\n; @scene:entity %s %s\n"
                         "(define %s-x %s)\n"
                         "(define %s-y %s)\n"
                         "(define %s-w %s)\n"
                         "(define %s-h %s)\n",
                         e->name,
                         e->kind,
                         uniq_slug,
                         sx_s,
                         uniq_slug,
                         sy_s,
                         uniq_slug,
                         sw_s,
                         uniq_slug,
                         sh_s);
            }
            strbuf_append(&add_top, block);

            if (idx.has_km_draw && idx.km_draw_insert_pos > 0u) {
                const char* pre  = (idx.km_draw_close_needs_nl && add_draw.len == 0u) ? "\n" : "";
                const char* post = "\n";
                if (is_sphere) {
                    snprintf(block,
                             sizeof(block),
                             "%s  ; @scene:draw %s\n"
                             "  (km/circle %s-x %s-y %s-r %u %u %u %u)%s",
                             pre,
                             e->name,
                             uniq_slug,
                             uniq_slug,
                             uniq_slug,
                             (unsigned)e->r,
                             (unsigned)e->g,
                             (unsigned)e->b,
                             (unsigned)e->a,
                             post);
                } else if (idx.has_draw_box_fn) {
                    snprintf(block,
                             sizeof(block),
                             "%s  ; @scene:draw %s\n"
                             "  (draw-box %s-x %s-y %s-w %s-h %u %u %u %u)%s",
                             pre,
                             e->name,
                             uniq_slug,
                             uniq_slug,
                             uniq_slug,
                             uniq_slug,
                             (unsigned)e->r,
                             (unsigned)e->g,
                             (unsigned)e->b,
                             (unsigned)e->a,
                             post);
                } else {
                    snprintf(block,
                             sizeof(block),
                             "%s  ; @scene:draw %s\n"
                             "  (km/rect (- %s-x (* 0.5 %s-w)) (- %s-y (* 0.5 %s-h)) %s-w %s-h %u %u %u %u)%s",
                             pre,
                             e->name,
                             uniq_slug,
                             uniq_slug,
                             uniq_slug,
                             uniq_slug,
                             uniq_slug,
                             uniq_slug,
                             (unsigned)e->r,
                             (unsigned)e->g,
                             (unsigned)e->b,
                             (unsigned)e->a,
                             post);
                }
                strbuf_append(&add_draw, block);
            }

            if (!is_sphere && idx.has_land_on_fn && idx.has_km_update && idx.km_update_insert_pos > 0u) {
                const char* pre = (idx.km_update_close_needs_nl && add_upd.len == 0u) ? "\n" : "";
                snprintf(block,
                         sizeof(block),
                         "%s    ; @scene:collide %s\n"
                         "    (land-on %s-x %s-y %s-w %s-h)\n",
                         pre,
                         e->name,
                         uniq_slug,
                         uniq_slug,
                         uniq_slug,
                         uniq_slug);
                strbuf_append(&add_upd, block);
            }
        }
    }

    size_t del_start_anchor = edits.count;
    /* Deletions: only remove @scene-tagged blocks and their unreferenced draw/collide lines. */
    EditVec stmt_dels = {0};
    for (size_t b = 0u; b < idx.block_count; ++b) {
        const EntityBlock* blk = &idx.blocks[b];
        char               bk[48];
        studio_scene_kebab_slug(blk->name, bk, sizeof(bk));
        if (entity_exists_active(st, blk->name, bk, sizeof(bk)))
            continue;

        bool was_in_baseline = false;
        if (st->has_synced_snapshot) {
            for (size_t j = 0u; j < st->synced_snapshot_count; ++j) {
                if (st->synced_snapshot[j].active && eq_ci(st->synced_snapshot[j].name, blk->name)) {
                    was_in_baseline = true;
                    break;
                }
            }
        } else {
            was_in_baseline = true;
        }
        if (!was_in_baseline)
            continue;

        for (size_t s = 0u; s < idx.site_count; ++s) {
            const ScmSite* site = &idx.sites[s];
            if (site->kind != SITE_DRAW_CIRCLE && site->kind != SITE_DRAW_RECT && site->kind != SITE_UPDATE_LAND_ON)
                continue;
            bool match_tag =
                (site->tag_kind == TAG_DRAW || site->tag_kind == TAG_COLLIDE || site->tag_kind == TAG_ANY) &&
                eq_ci(site->tag_name, blk->name);
            bool match_sym = form_uses_block_sym(&idx.doc, site, blk);
            if (match_tag || match_sym) {
                char dlbl[96];
                snprintf(dlbl, sizeof(dlbl), "remove %s", blk->name);
                append_deleted_line_span(
                    &stmt_dels, script_src, src_len, site->span_start, site->form_end, false, dlbl);
            }
        }

        bool still_ref = false;
        for (size_t k = 0u; k < blk->sym_count; ++k) {
            if (symbol_referenced_elsewhere(&idx, blk->syms[k], &stmt_dels, blk->start_off, blk->end_off)) {
                still_ref = true;
                break;
            }
        }
        for (size_t d = 0u; d < stmt_dels.count; ++d) {
            edit_vec_push(
                &edits, stmt_dels.items[d].start_byte, stmt_dels.items[d].end_byte, "", stmt_dels.items[d].label);
        }
        for (size_t d = 0u; d < stmt_dels.count; ++d)
            free(stmt_dels.items[d].replacement);
        stmt_dels.count = 0u;

        if (!still_ref) {
            char dlbl[96];
            snprintf(dlbl, sizeof(dlbl), "remove @scene:entity %s", blk->name);
            append_deleted_line_span(&edits, script_src, src_len, blk->start_off, blk->last_form_end, true, dlbl);
        }
        ++del_cnt;
    }

    if (add_top.len > 0u && add_top.data) {
        size_t      top_pos = idx.top_insert_pos;
        const char* ins     = add_top.data;
        for (size_t i = del_start_anchor; i < edits.count; ++i) {
            if (edits.items[i].start_byte < top_pos && top_pos < edits.items[i].end_byte)
                top_pos = edits.items[i].end_byte;
        }
        if (top_pos == 0u || src_len == 0u ||
            (top_pos >= 2u && script_src[top_pos - 1u] == '\n' && script_src[top_pos - 2u] == '\n')) {
            if (ins[0] == '\n')
                ++ins;
        }
        edit_vec_push(&edits, top_pos, top_pos, ins, "add @scene:entity");
    }
    if (add_upd.len > 0u && add_upd.data) {
        size_t upd_pos = idx.km_update_insert_pos;
        for (size_t i = del_start_anchor; i < edits.count; ++i) {
            if (edits.items[i].start_byte < upd_pos && upd_pos < edits.items[i].end_byte)
                upd_pos = edits.items[i].end_byte;
        }
        edit_vec_push(&edits, upd_pos, upd_pos, add_upd.data, "add collisions");
    }
    if (add_draw.len > 0u && add_draw.data) {
        size_t draw_pos = idx.km_draw_insert_pos;
        for (size_t i = del_start_anchor; i < edits.count; ++i) {
            if (edits.items[i].start_byte < draw_pos && draw_pos < edits.items[i].end_byte)
                draw_pos = edits.items[i].end_byte;
        }
        edit_vec_push(&edits, draw_pos, draw_pos, add_draw.data, "add draw calls");
    }

    /* Also delete orphaned ; @scene:draw / ; @scene:collide lines without a top block */
    for (size_t s = 0u; s < idx.site_count; ++s) {
        const ScmSite* site = &idx.sites[s];
        if (site->tag_kind != TAG_DRAW && site->tag_kind != TAG_COLLIDE)
            continue;
        if (entity_exists_active(st, site->tag_name, nullptr, 0u))
            continue;
        bool already = false;
        for (size_t e_i = 0u; e_i < edits.count; ++e_i) {
            if (site->form_start >= edits.items[e_i].start_byte && site->form_end <= edits.items[e_i].end_byte) {
                already = true;
                break;
            }
        }
        if (!already) {
            char dlbl[96];
            snprintf(dlbl, sizeof(dlbl), "remove %s", site->tag_name);
            append_deleted_line_span(&edits, script_src, src_len, site->span_start, site->form_end, false, dlbl);
            ++del_cnt;
        }
    }

    free(stmt_dels.items);
    free(add_top.data);
    free(add_upd.data);
    free(add_draw.data);
    script_index_free(&idx);

    if (edits.count == 0u) {
        free(edits.items);
        snprintf(out_patch->summary, sizeof(out_patch->summary), "main.scm already up to date with Scene");
        return true;
    }

    /* Sort ascending first to dedup/drop any overlaps and find earliest line */
    qsort(edits.items, edits.count, sizeof(edits.items[0]), cmp_edit_asc);
    size_t keep = 0u;
    for (size_t i = 0u; i < edits.count; ++i) {
        if (keep > 0u) {
            StudioScriptEdit* prev = &edits.items[keep - 1u];
            StudioScriptEdit* cur  = &edits.items[i];
            if (cur->start_byte < prev->end_byte ||
                (cur->start_byte == prev->start_byte && cur->end_byte == prev->end_byte &&
                 cur->start_byte == cur->end_byte)) {
                free(cur->replacement);
                continue;
            }
        }
        offset_to_line_col(
            script_src, src_len, edits.items[i].start_byte, &edits.items[i].start_line, &edits.items[i].start_col);
        offset_to_line_col(
            script_src, src_len, edits.items[i].end_byte, &edits.items[i].end_line, &edits.items[i].end_col);
        edits.items[keep++] = edits.items[i];
    }
    edits.count = keep;

    out_patch->first_changed_line = edits.items[0].start_line;

    /* Reverse to descending byte order for safe sequential application */
    for (size_t i = 0u; i < edits.count / 2u; ++i) {
        StudioScriptEdit tmp              = edits.items[i];
        edits.items[i]                    = edits.items[edits.count - 1u - i];
        edits.items[edits.count - 1u - i] = tmp;
    }

    out_patch->edits      = edits.items;
    out_patch->edit_count = edits.count;

    if (edits.count <= 2u && added_cnt == 0u && del_cnt == 0u) {
        if (edits.count == 1u) {
            snprintf(out_patch->summary,
                     sizeof(out_patch->summary),
                     "Patched %s (line %zu)",
                     edits.items[0].label,
                     edits.items[0].start_line + 1u);
        } else {
            snprintf(out_patch->summary,
                     sizeof(out_patch->summary),
                     "Patched %s, %s (line %zu)",
                     edits.items[1].label,
                     edits.items[0].label,
                     out_patch->first_changed_line + 1u);
        }
    } else {
        snprintf(out_patch->summary,
                 sizeof(out_patch->summary),
                 "Patched main.scm (%zu edit%s%s%s)",
                 edits.count,
                 edits.count == 1u ? "" : "s",
                 added_cnt ? ", added entities" : "",
                 del_cnt ? ", removed tagged" : "");
    }
    (void)upd_cnt;
    return true;
}

char* studio_scene_patch_script(const StudioSceneState* st,
                                const char*             script_src,
                                const char*             app_name,
                                StudioScriptPatch*      opt_out_patch) {
    StudioScriptPatch local;
    if (!studio_scene_plan_script_patches(st, script_src, app_name, &local))
        return nullptr;

    char* result = nullptr;
    if (local.full_rewrite_fallback && local.fallback_script) {
        result = dup_slice(local.fallback_script, strlen(local.fallback_script));
    } else {
        size_t len = script_src ? strlen(script_src) : 0u;
        result     = malloc(len + 1u);
        if (result) {
            if (len > 0u)
                memcpy(result, script_src, len);
            result[len] = '\0';
            /* Apply reverse-ordered edits from back to front */
            for (size_t i = 0u; i < local.edit_count; ++i) {
                const StudioScriptEdit* ed   = &local.edits[i];
                size_t                  slen = ed->end_byte - ed->start_byte;
                size_t                  rlen = ed->replacement ? strlen(ed->replacement) : 0u;
                size_t                  nlen = len - slen + rlen;
                if (rlen > slen) {
                    char* np = realloc(result, nlen + 1u);
                    if (!np) {
                        free(result);
                        result = nullptr;
                        break;
                    }
                    result = np;
                }
                memmove(result + ed->start_byte + rlen, result + ed->end_byte, len - ed->end_byte + 1u);
                if (rlen > 0u)
                    memcpy(result + ed->start_byte, ed->replacement, rlen);
                len = nlen;
            }
        }
    }

    if (opt_out_patch)
        *opt_out_patch = local;
    else
        studio_script_patch_free(&local);
    return result;
}
