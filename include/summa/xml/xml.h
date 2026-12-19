#ifndef SUMMA_XML_H
#define SUMMA_XML_H

/*
 * summa/xml/xml.h — Zero-dependency ISO C23 XML 1.0 parser, typed DOM/builder,
 *                   streaming SAX callback parser, entity codec, and compact /
 *                   pretty / W3C canonical serializer.
 *
 * Single-file STB-style header. Pure ISO C23 standard library only.
 * Define SUMMA_XML_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef enum SummaXmlStatus {
    SUMMA_XML_OK = 0,
    SUMMA_XML_ERR_INVALID_ARG,
    SUMMA_XML_ERR_SYNTAX,
    SUMMA_XML_ERR_UNCLOSED_TAG,
    SUMMA_XML_ERR_TAG_MISMATCH,
    SUMMA_XML_ERR_DUPLICATE_ATTR,
    SUMMA_XML_ERR_INVALID_ENTITY,
    SUMMA_XML_ERR_INVALID_CHAR,
    SUMMA_XML_ERR_DEPTH_EXCEEDED,
    SUMMA_XML_ERR_MULTIPLE_ROOTS,
    SUMMA_XML_ERR_NO_ROOT,
    SUMMA_XML_ERR_ABORTED,
    SUMMA_XML_ERR_OOM,
} SummaXmlStatus;

typedef enum SummaXmlNodeKind {
    SUMMA_XML_ELEMENT = 0,
    SUMMA_XML_TEXT,
    SUMMA_XML_CDATA,
    SUMMA_XML_COMMENT,
    SUMMA_XML_PI,
} SummaXmlNodeKind;

typedef struct SummaXmlAttr {
    char* name;
    char* value;
} SummaXmlAttr;

typedef struct SummaXmlNode SummaXmlNode;

struct SummaXmlNode {
    SummaXmlNodeKind kind;
    char*            name; /* element tag or PI target */
    char*            text; /* text / cdata / comment / PI data */
    size_t           text_len;
    SummaXmlAttr*    attrs;
    size_t           attr_count;
    size_t           attr_cap;
    SummaXmlNode**   children;
    size_t           child_count;
    size_t           child_cap;
    SummaXmlNode*    parent;
};

typedef struct SummaXmlDoc {
    char*         version;
    char*         encoding;
    SummaXmlNode* root;
} SummaXmlDoc;

typedef struct SummaXmlParseOptions {
    size_t max_depth; /* 0 => default (256) */
    bool   preserve_comments;
    bool   preserve_pi;
    bool   preserve_whitespace_text;
} SummaXmlParseOptions;

typedef struct SummaXmlParseResult {
    SummaXmlStatus status;
    SummaXmlDoc    doc;
    size_t         error_offset;
    size_t         error_line;
    size_t         error_col;
    char           error_msg[160];
} SummaXmlParseResult;

typedef struct SummaXmlStreamCallbacks {
    bool (*on_start_element)(const char* name, const SummaXmlAttr* attrs, size_t attr_count, void* userdata);
    bool (*on_end_element)(const char* name, void* userdata);
    bool (*on_text)(const char* text, size_t len, bool is_cdata, void* userdata);
    bool (*on_comment)(const char* text, size_t len, void* userdata);
    bool (*on_pi)(const char* target, const char* data, void* userdata);
} SummaXmlStreamCallbacks;

typedef struct SummaXmlWriteOptions {
    bool include_declaration;
    bool pretty;
    int  indent_spaces; /* <= 0 => 2 when pretty */
    bool canonical;
} SummaXmlWriteOptions;

/* ── API ──────────────────────────────────────────────────────────────────── */

const char*          summa_xml_status_str(SummaXmlStatus st);
SummaXmlParseOptions summa_xml_parse_options_default(void);
SummaXmlWriteOptions summa_xml_write_options_default(void);

SummaXmlParseResult summa_xml_parse(const char* src, size_t len, const SummaXmlParseOptions* opts);
SummaXmlStatus      summa_xml_parse_stream(
    const char* src, size_t len, const SummaXmlParseOptions* opts, const SummaXmlStreamCallbacks* cbs, void* userdata);

void summa_xml_doc_free(SummaXmlDoc* doc);
void summa_xml_node_free(SummaXmlNode* node);

SummaXmlNode* summa_xml_node_new_element(const char* name);
SummaXmlNode* summa_xml_node_new_text(const char* text, size_t len);
SummaXmlNode* summa_xml_node_new_cdata(const char* text, size_t len);
SummaXmlNode* summa_xml_node_new_comment(const char* text, size_t len);
SummaXmlNode* summa_xml_node_new_pi(const char* target, const char* data);

bool summa_xml_node_set_attr(SummaXmlNode* node, const char* name, const char* value);
bool summa_xml_node_remove_attr(SummaXmlNode* node, const char* name);
bool summa_xml_node_append_child(SummaXmlNode* parent, SummaXmlNode* child);

const char*         summa_xml_node_attr(const SummaXmlNode* node, const char* name);
const SummaXmlNode* summa_xml_node_child(const SummaXmlNode* node, const char* tag_name);
const SummaXmlNode* summa_xml_find_path(const SummaXmlNode* root, const char* path);
char*               summa_xml_node_text_content(const SummaXmlNode* node, size_t* out_len);

bool summa_xml_write_doc(const SummaXmlDoc* doc, const SummaXmlWriteOptions* opts, char** out_str, size_t* out_len);
bool summa_xml_write_node(const SummaXmlNode* node, const SummaXmlWriteOptions* opts, char** out_str, size_t* out_len);

#endif /* SUMMA_XML_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_XML_IMPLEMENTATION
#ifndef SUMMA_XML_IMPLEMENTATION_ONCE
#define SUMMA_XML_IMPLEMENTATION_ONCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ── Growable String Buffer ───────────────────────────────────────────────── */

typedef struct SummaXmlBuf {
    char*  data;
    size_t len;
    size_t cap;
} SummaXmlBuf;

static void summa_xml__buf_free(SummaXmlBuf* b) {
    if (!b)
        return;
    free(b->data);
    b->data = nullptr;
    b->len  = 0u;
    b->cap  = 0u;
}

static bool summa_xml__buf_reserve(SummaXmlBuf* b, size_t extra) {
    if (extra >= SIZE_MAX - b->len)
        return false;
    size_t need = b->len + extra + 1u;
    if (need <= b->cap)
        return true;
    size_t ncap = b->cap ? b->cap * 2u : 128u;
    while (ncap < need) {
        if (ncap > SIZE_MAX / 2u) {
            ncap = need;
            break;
        }
        ncap *= 2u;
    }
    char* np = (char*)realloc(b->data, ncap);
    if (!np)
        return false;
    b->data = np;
    b->cap  = ncap;
    return true;
}

static bool summa_xml__buf_append_n(SummaXmlBuf* b, const char* s, size_t n) {
    if (!summa_xml__buf_reserve(b, n))
        return false;
    if (n > 0u && s)
        memcpy(b->data + b->len, s, n);
    b->len += n;
    b->data[b->len] = '\0';
    return true;
}

static bool summa_xml__buf_append(SummaXmlBuf* b, const char* s) {
    return summa_xml__buf_append_n(b, s ? s : "", s ? strlen(s) : 0u);
}

static bool summa_xml__buf_putc(SummaXmlBuf* b, char c) {
    return summa_xml__buf_append_n(b, &c, 1u);
}

static char* summa_xml__strdup_n(const char* s, size_t n) {
    char* p = (char*)malloc(n + 1u);
    if (!p)
        return nullptr;
    if (n > 0u && s)
        memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

static char* summa_xml__strdup(const char* s) {
    return s ? summa_xml__strdup_n(s, strlen(s)) : nullptr;
}

static bool summa_xml__is_ws(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

static bool summa_xml__is_name_start(unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' || c == ':' || c >= 0x80u;
}

static bool summa_xml__is_name_char(unsigned char c) {
    return summa_xml__is_name_start(c) || (c >= '0' && c <= '9') || c == '-' || c == '.';
}

static bool summa_xml__is_valid_xml_cp(uint32_t cp) {
    return cp == 0x09u || cp == 0x0Au || cp == 0x0Du || (cp >= 0x20u && cp <= 0xD7FFu) ||
           (cp >= 0xE000u && cp <= 0xFFFDu) || (cp >= 0x10000u && cp <= 0x10FFFFu);
}

static bool summa_xml__append_utf8(SummaXmlBuf* b, uint32_t cp) {
    char tmp[4];
    if (cp <= 0x7Fu) {
        tmp[0] = (char)cp;
        return summa_xml__buf_append_n(b, tmp, 1u);
    }
    if (cp <= 0x7FFu) {
        tmp[0] = (char)(0xC0u | (cp >> 6u));
        tmp[1] = (char)(0x80u | (cp & 0x3Fu));
        return summa_xml__buf_append_n(b, tmp, 2u);
    }
    if (cp <= 0xFFFFu) {
        tmp[0] = (char)(0xE0u | (cp >> 12u));
        tmp[1] = (char)(0x80u | ((cp >> 6u) & 0x3Fu));
        tmp[2] = (char)(0x80u | (cp & 0x3Fu));
        return summa_xml__buf_append_n(b, tmp, 3u);
    }
    tmp[0] = (char)(0xF0u | (cp >> 18u));
    tmp[1] = (char)(0x80u | ((cp >> 12u) & 0x3Fu));
    tmp[2] = (char)(0x80u | ((cp >> 6u) & 0x3Fu));
    tmp[3] = (char)(0x80u | (cp & 0x3Fu));
    return summa_xml__buf_append_n(b, tmp, 4u);
}

/* ── Status & Defaults ────────────────────────────────────────────────────── */

const char* summa_xml_status_str(SummaXmlStatus st) {
    switch (st) {
    case SUMMA_XML_OK:
        return "ok";
    case SUMMA_XML_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_XML_ERR_SYNTAX:
        return "XML syntax error";
    case SUMMA_XML_ERR_UNCLOSED_TAG:
        return "unclosed element tag";
    case SUMMA_XML_ERR_TAG_MISMATCH:
        return "mismatched closing tag";
    case SUMMA_XML_ERR_DUPLICATE_ATTR:
        return "duplicate attribute";
    case SUMMA_XML_ERR_INVALID_ENTITY:
        return "invalid entity reference";
    case SUMMA_XML_ERR_INVALID_CHAR:
        return "invalid XML character";
    case SUMMA_XML_ERR_DEPTH_EXCEEDED:
        return "maximum nesting depth exceeded";
    case SUMMA_XML_ERR_MULTIPLE_ROOTS:
        return "multiple root elements";
    case SUMMA_XML_ERR_NO_ROOT:
        return "missing root element";
    case SUMMA_XML_ERR_ABORTED:
        return "parsing aborted by callback";
    case SUMMA_XML_ERR_OOM:
        return "out of memory";
    default:
        return "unknown error";
    }
}

SummaXmlParseOptions summa_xml_parse_options_default(void) {
    return (SummaXmlParseOptions){
        .max_depth                = 256u,
        .preserve_comments        = false,
        .preserve_pi              = false,
        .preserve_whitespace_text = false,
    };
}

SummaXmlWriteOptions summa_xml_write_options_default(void) {
    return (SummaXmlWriteOptions){
        .include_declaration = false,
        .pretty              = false,
        .indent_spaces       = 2,
        .canonical           = false,
    };
}

/* ── DOM Node Lifecycle & Manipulation ────────────────────────────────────── */

static void summa_xml__attrs_free(SummaXmlAttr* attrs, size_t count) {
    for (size_t i = 0u; i < count; ++i) {
        free(attrs[i].name);
        free(attrs[i].value);
    }
    free(attrs);
}

void summa_xml_node_free(SummaXmlNode* node) {
    if (!node)
        return;
    free(node->name);
    free(node->text);
    summa_xml__attrs_free(node->attrs, node->attr_count);
    for (size_t i = 0u; i < node->child_count; ++i)
        summa_xml_node_free(node->children[i]);
    free(node->children);
    free(node);
}

void summa_xml_doc_free(SummaXmlDoc* doc) {
    if (!doc)
        return;
    free(doc->version);
    free(doc->encoding);
    summa_xml_node_free(doc->root);
    memset(doc, 0, sizeof(*doc));
}

SummaXmlNode* summa_xml_node_new_element(const char* name) {
    if (!name || !*name)
        return nullptr;
    SummaXmlNode* n = (SummaXmlNode*)calloc(1u, sizeof(*n));
    if (!n)
        return nullptr;
    n->kind = SUMMA_XML_ELEMENT;
    n->name = summa_xml__strdup(name);
    if (!n->name) {
        free(n);
        return nullptr;
    }
    return n;
}

static SummaXmlNode* summa_xml__new_text_kind(SummaXmlNodeKind kind, const char* text, size_t len) {
    SummaXmlNode* n = (SummaXmlNode*)calloc(1u, sizeof(*n));
    if (!n)
        return nullptr;
    n->kind     = kind;
    n->text     = summa_xml__strdup_n(text ? text : "", len);
    n->text_len = len;
    if (!n->text) {
        free(n);
        return nullptr;
    }
    return n;
}

SummaXmlNode* summa_xml_node_new_text(const char* text, size_t len) {
    return summa_xml__new_text_kind(SUMMA_XML_TEXT, text, len);
}

SummaXmlNode* summa_xml_node_new_cdata(const char* text, size_t len) {
    return summa_xml__new_text_kind(SUMMA_XML_CDATA, text, len);
}

SummaXmlNode* summa_xml_node_new_comment(const char* text, size_t len) {
    return summa_xml__new_text_kind(SUMMA_XML_COMMENT, text, len);
}

SummaXmlNode* summa_xml_node_new_pi(const char* target, const char* data) {
    if (!target || !*target)
        return nullptr;
    SummaXmlNode* n = (SummaXmlNode*)calloc(1u, sizeof(*n));
    if (!n)
        return nullptr;
    n->kind     = SUMMA_XML_PI;
    n->name     = summa_xml__strdup(target);
    n->text_len = data ? strlen(data) : 0u;
    n->text     = summa_xml__strdup_n(data ? data : "", n->text_len);
    if (!n->name || !n->text) {
        summa_xml_node_free(n);
        return nullptr;
    }
    return n;
}

bool summa_xml_node_set_attr(SummaXmlNode* node, const char* name, const char* value) {
    if (!node || node->kind != SUMMA_XML_ELEMENT || !name || !*name || !value)
        return false;
    for (size_t i = 0u; i < node->attr_count; ++i) {
        if (strcmp(node->attrs[i].name, name) == 0) {
            char* nv = summa_xml__strdup(value);
            if (!nv)
                return false;
            free(node->attrs[i].value);
            node->attrs[i].value = nv;
            return true;
        }
    }
    if (node->attr_count == node->attr_cap) {
        size_t        ncap = node->attr_cap ? node->attr_cap * 2u : 4u;
        SummaXmlAttr* na   = (SummaXmlAttr*)realloc(node->attrs, ncap * sizeof(*na));
        if (!na)
            return false;
        node->attrs    = na;
        node->attr_cap = ncap;
    }
    char* nk = summa_xml__strdup(name);
    char* nv = summa_xml__strdup(value);
    if (!nk || !nv) {
        free(nk);
        free(nv);
        return false;
    }
    node->attrs[node->attr_count].name  = nk;
    node->attrs[node->attr_count].value = nv;
    node->attr_count++;
    return true;
}

bool summa_xml_node_remove_attr(SummaXmlNode* node, const char* name) {
    if (!node || node->kind != SUMMA_XML_ELEMENT || !name)
        return false;
    for (size_t i = 0u; i < node->attr_count; ++i) {
        if (strcmp(node->attrs[i].name, name) == 0) {
            free(node->attrs[i].name);
            free(node->attrs[i].value);
            if (i + 1u < node->attr_count) {
                memmove(&node->attrs[i], &node->attrs[i + 1u], (node->attr_count - i - 1u) * sizeof(*node->attrs));
            }
            node->attr_count--;
            return true;
        }
    }
    return false;
}

bool summa_xml_node_append_child(SummaXmlNode* parent, SummaXmlNode* child) {
    if (!parent || parent->kind != SUMMA_XML_ELEMENT || !child)
        return false;
    if (parent->child_count == parent->child_cap) {
        size_t         ncap = parent->child_cap ? parent->child_cap * 2u : 4u;
        SummaXmlNode** nc   = (SummaXmlNode**)realloc(parent->children, ncap * sizeof(*nc));
        if (!nc)
            return false;
        parent->children  = nc;
        parent->child_cap = ncap;
    }
    child->parent                           = parent;
    parent->children[parent->child_count++] = child;
    return true;
}

const char* summa_xml_node_attr(const SummaXmlNode* node, const char* name) {
    if (!node || node->kind != SUMMA_XML_ELEMENT || !name)
        return nullptr;
    for (size_t i = 0u; i < node->attr_count; ++i) {
        if (strcmp(node->attrs[i].name, name) == 0)
            return node->attrs[i].value;
    }
    return nullptr;
}

const SummaXmlNode* summa_xml_node_child(const SummaXmlNode* node, const char* tag_name) {
    if (!node || node->kind != SUMMA_XML_ELEMENT || !tag_name)
        return nullptr;
    for (size_t i = 0u; i < node->child_count; ++i) {
        const SummaXmlNode* ch = node->children[i];
        if (ch->kind == SUMMA_XML_ELEMENT && strcmp(ch->name, tag_name) == 0)
            return ch;
    }
    return nullptr;
}

const SummaXmlNode* summa_xml_find_path(const SummaXmlNode* root, const char* path) {
    if (!root || !path || !*path)
        return nullptr;
    const SummaXmlNode* cur = root;
    const char*         p   = path;
    while (*p == '/')
        ++p;
    if (*p == '\0')
        return cur;
    while (*p != '\0' && cur) {
        const char* slash = strchr(p, '/');
        size_t      slen  = slash ? (size_t)(slash - p) : strlen(p);
        if (slen == 0u) {
            p = slash ? slash + 1 : p;
            continue;
        }
        const SummaXmlNode* next = nullptr;
        for (size_t i = 0u; i < cur->child_count; ++i) {
            const SummaXmlNode* ch = cur->children[i];
            if (ch->kind == SUMMA_XML_ELEMENT && strlen(ch->name) == slen && memcmp(ch->name, p, slen) == 0) {
                next = ch;
                break;
            }
        }
        cur = next;
        p   = slash ? slash + 1 : p + slen;
    }
    return cur;
}

static bool summa_xml__collect_text(const SummaXmlNode* node, SummaXmlBuf* out) {
    if (!node)
        return true;
    if (node->kind == SUMMA_XML_TEXT || node->kind == SUMMA_XML_CDATA)
        return summa_xml__buf_append_n(out, node->text ? node->text : "", node->text_len);
    for (size_t i = 0u; i < node->child_count; ++i) {
        if (!summa_xml__collect_text(node->children[i], out))
            return false;
    }
    return true;
}

char* summa_xml_node_text_content(const SummaXmlNode* node, size_t* out_len) {
    if (out_len)
        *out_len = 0u;
    if (!node)
        return nullptr;
    SummaXmlBuf b = {0};
    if (!summa_xml__buf_reserve(&b, 0u) || !summa_xml__collect_text(node, &b)) {
        summa_xml__buf_free(&b);
        return nullptr;
    }
    if (out_len)
        *out_len = b.len;
    return b.data;
}

/* ── Shared Recursive-Descent DOM / SAX Parser ────────────────────────────── */

typedef struct SummaXmlParser {
    const char*                    src;
    size_t                         len;
    size_t                         pos;
    SummaXmlParseOptions           opts;
    const SummaXmlStreamCallbacks* cbs;
    void*                          cb_ud;
    bool                           build_dom;
    SummaXmlDoc                    doc;
    SummaXmlStatus                 err;
    size_t                         err_off;
    char                           err_msg[160];
} SummaXmlParser;

static void summa_xml__fail(SummaXmlParser* p, SummaXmlStatus st, const char* msg) {
    if (p->err != SUMMA_XML_OK)
        return;
    p->err     = st;
    p->err_off = p->pos;
    snprintf(p->err_msg, sizeof(p->err_msg), "%.159s", msg ? msg : summa_xml_status_str(st));
}

static bool summa_xml__starts_with(const SummaXmlParser* p, const char* lit) {
    size_t n = strlen(lit);
    return p->pos + n <= p->len && memcmp(p->src + p->pos, lit, n) == 0;
}

static void summa_xml__skip_ws(SummaXmlParser* p) {
    while (p->pos < p->len && summa_xml__is_ws(p->src[p->pos]))
        p->pos++;
}

static bool summa_xml__read_name(SummaXmlParser* p, char** out_name) {
    size_t start = p->pos;
    if (p->pos >= p->len || !summa_xml__is_name_start((unsigned char)p->src[p->pos])) {
        summa_xml__fail(p, SUMMA_XML_ERR_SYNTAX, "expected XML name");
        return false;
    }
    p->pos++;
    while (p->pos < p->len && summa_xml__is_name_char((unsigned char)p->src[p->pos]))
        p->pos++;
    *out_name = summa_xml__strdup_n(p->src + start, p->pos - start);
    if (!*out_name) {
        summa_xml__fail(p, SUMMA_XML_ERR_OOM, "out of memory");
        return false;
    }
    return true;
}

static bool summa_xml__decode_entity(SummaXmlParser* p, SummaXmlBuf* out) {
    /* p->src[p->pos] == '&' */
    p->pos++;
    size_t start = p->pos;
    while (p->pos < p->len && p->src[p->pos] != ';') {
        if (summa_xml__is_ws(p->src[p->pos]) || p->src[p->pos] == '<' || p->pos - start > 32u) {
            summa_xml__fail(p, SUMMA_XML_ERR_INVALID_ENTITY, "unterminated or invalid entity reference");
            return false;
        }
        p->pos++;
    }
    if (p->pos >= p->len || p->pos == start) {
        summa_xml__fail(p, SUMMA_XML_ERR_INVALID_ENTITY, "unterminated or empty entity reference");
        return false;
    }
    const char* ent  = p->src + start;
    size_t      elen = p->pos - start;
    p->pos++; /* skip ';' */

    if (elen == 2u && memcmp(ent, "lt", 2u) == 0)
        return summa_xml__buf_putc(out, '<');
    if (elen == 2u && memcmp(ent, "gt", 2u) == 0)
        return summa_xml__buf_putc(out, '>');
    if (elen == 3u && memcmp(ent, "amp", 3u) == 0)
        return summa_xml__buf_putc(out, '&');
    if (elen == 4u && memcmp(ent, "apos", 4u) == 0)
        return summa_xml__buf_putc(out, '\'');
    if (elen == 4u && memcmp(ent, "quot", 4u) == 0)
        return summa_xml__buf_putc(out, '"');

    if (ent[0] == '#') {
        uint32_t cp  = 0u;
        size_t   idx = 1u;
        bool     hex = false;
        if (idx < elen && ent[idx] == 'x') {
            hex = true;
            idx++;
        }
        if (idx >= elen) {
            summa_xml__fail(p, SUMMA_XML_ERR_INVALID_ENTITY, "empty numeric character reference");
            return false;
        }
        for (; idx < elen; ++idx) {
            char     c = ent[idx];
            uint32_t d = 0u;
            if (c >= '0' && c <= '9') {
                d = (uint32_t)(c - '0');
            } else if (hex && c >= 'a' && c <= 'f') {
                d = (uint32_t)(c - 'a' + 10);
            } else if (hex && c >= 'A' && c <= 'F') {
                d = (uint32_t)(c - 'A' + 10);
            } else {
                summa_xml__fail(p, SUMMA_XML_ERR_INVALID_ENTITY, "invalid digit in character reference");
                return false;
            }
            cp = cp * (hex ? 16u : 10u) + d;
            if (cp > 0x10FFFFu) {
                summa_xml__fail(p, SUMMA_XML_ERR_INVALID_CHAR, "numeric character reference out of range");
                return false;
            }
        }
        if (!summa_xml__is_valid_xml_cp(cp)) {
            summa_xml__fail(p, SUMMA_XML_ERR_INVALID_CHAR, "illegal XML 1.0 character reference");
            return false;
        }
        if (!summa_xml__append_utf8(out, cp)) {
            summa_xml__fail(p, SUMMA_XML_ERR_OOM, "out of memory");
            return false;
        }
        return true;
    }

    summa_xml__fail(p, SUMMA_XML_ERR_INVALID_ENTITY, "unknown entity reference");
    return false;
}

static bool summa_xml__read_attr_value(SummaXmlParser* p, char** out_val) {
    if (p->pos >= p->len || (p->src[p->pos] != '"' && p->src[p->pos] != '\'')) {
        summa_xml__fail(p, SUMMA_XML_ERR_SYNTAX, "expected quoted attribute value");
        return false;
    }
    char        quote = p->src[p->pos++];
    SummaXmlBuf b     = {0};
    if (!summa_xml__buf_reserve(&b, 0u)) {
        summa_xml__fail(p, SUMMA_XML_ERR_OOM, "out of memory");
        return false;
    }
    while (p->pos < p->len && p->src[p->pos] != quote) {
        char c = p->src[p->pos];
        if (c == '<') {
            summa_xml__buf_free(&b);
            summa_xml__fail(p, SUMMA_XML_ERR_SYNTAX, "'<' is not allowed in attribute value");
            return false;
        }
        if (c == '&') {
            if (!summa_xml__decode_entity(p, &b)) {
                summa_xml__buf_free(&b);
                return false;
            }
        } else {
            if (!summa_xml__buf_putc(&b, c)) {
                summa_xml__buf_free(&b);
                summa_xml__fail(p, SUMMA_XML_ERR_OOM, "out of memory");
                return false;
            }
            p->pos++;
        }
    }
    if (p->pos >= p->len) {
        summa_xml__buf_free(&b);
        summa_xml__fail(p, SUMMA_XML_ERR_SYNTAX, "unterminated attribute value");
        return false;
    }
    p->pos++; /* closing quote */
    *out_val = b.data;
    return true;
}

static bool summa_xml__parse_attrs(SummaXmlParser* p, SummaXmlAttr** out_attrs, size_t* out_count) {
    SummaXmlAttr* attrs = nullptr;
    size_t        count = 0u;
    size_t        cap   = 0u;

    for (;;) {
        size_t before_ws = p->pos;
        summa_xml__skip_ws(p);
        if (p->pos >= p->len) {
            summa_xml__attrs_free(attrs, count);
            summa_xml__fail(p, SUMMA_XML_ERR_SYNTAX, "unterminated element start tag");
            return false;
        }
        if (p->src[p->pos] == '>' || summa_xml__starts_with(p, "/>") || summa_xml__starts_with(p, "?>"))
            break;
        if (count > 0u && p->pos == before_ws) {
            summa_xml__attrs_free(attrs, count);
            summa_xml__fail(p, SUMMA_XML_ERR_SYNTAX, "expected whitespace between attributes");
            return false;
        }

        char* name = nullptr;
        if (!summa_xml__read_name(p, &name)) {
            summa_xml__attrs_free(attrs, count);
            return false;
        }
        for (size_t i = 0u; i < count; ++i) {
            if (strcmp(attrs[i].name, name) == 0) {
                free(name);
                summa_xml__attrs_free(attrs, count);
                summa_xml__fail(p, SUMMA_XML_ERR_DUPLICATE_ATTR, "duplicate attribute name");
                return false;
            }
        }
        summa_xml__skip_ws(p);
        if (p->pos >= p->len || p->src[p->pos] != '=') {
            free(name);
            summa_xml__attrs_free(attrs, count);
            summa_xml__fail(p, SUMMA_XML_ERR_SYNTAX, "expected '=' after attribute name");
            return false;
        }
        p->pos++;
        summa_xml__skip_ws(p);
        char* val = nullptr;
        if (!summa_xml__read_attr_value(p, &val)) {
            free(name);
            summa_xml__attrs_free(attrs, count);
            return false;
        }
        if (count == cap) {
            size_t        ncap = cap ? cap * 2u : 4u;
            SummaXmlAttr* na   = (SummaXmlAttr*)realloc(attrs, ncap * sizeof(*na));
            if (!na) {
                free(name);
                free(val);
                summa_xml__attrs_free(attrs, count);
                summa_xml__fail(p, SUMMA_XML_ERR_OOM, "out of memory");
                return false;
            }
            attrs = na;
            cap   = ncap;
        }
        attrs[count].name  = name;
        attrs[count].value = val;
        count++;
    }

    *out_attrs = attrs;
    *out_count = count;
    return true;
}

static bool summa_xml__parse_comment(SummaXmlParser* p, SummaXmlNode* parent_or_null) {
    p->pos += 4u; /* <!-- */
    size_t start = p->pos;
    while (p->pos + 2u < p->len) {
        if (p->src[p->pos] == '-' && p->src[p->pos + 1u] == '-') {
            if (p->src[p->pos + 2u] != '>') {
                summa_xml__fail(p, SUMMA_XML_ERR_SYNTAX, "'--' is forbidden inside XML comments");
                return false;
            }
            size_t clen = p->pos - start;
            p->pos += 3u;
            if (p->cbs && p->cbs->on_comment) {
                char* tmp = summa_xml__strdup_n(p->src + start, clen);
                if (!tmp) {
                    summa_xml__fail(p, SUMMA_XML_ERR_OOM, "out of memory");
                    return false;
                }
                bool keep = p->cbs->on_comment(tmp, clen, p->cb_ud);
                free(tmp);
                if (!keep) {
                    summa_xml__fail(p, SUMMA_XML_ERR_ABORTED, "aborted in on_comment");
                    return false;
                }
            }
            if (p->build_dom && p->opts.preserve_comments && parent_or_null) {
                SummaXmlNode* cn = summa_xml_node_new_comment(p->src + start, clen);
                if (!cn || !summa_xml_node_append_child(parent_or_null, cn)) {
                    summa_xml_node_free(cn);
                    summa_xml__fail(p, SUMMA_XML_ERR_OOM, "out of memory");
                    return false;
                }
            }
            return true;
        }
        p->pos++;
    }
    summa_xml__fail(p, SUMMA_XML_ERR_SYNTAX, "unterminated XML comment");
    return false;
}

static bool summa_xml__parse_pi(SummaXmlParser* p, bool is_prolog, SummaXmlNode* parent_or_null) {
    p->pos += 2u; /* <? */
    char* target = nullptr;
    if (!summa_xml__read_name(p, &target))
        return false;

    if (is_prolog && strcmp(target, "xml") == 0) {
        SummaXmlAttr* attrs = nullptr;
        size_t        ac    = 0u;
        if (!summa_xml__parse_attrs(p, &attrs, &ac) || !summa_xml__starts_with(p, "?>")) {
            free(target);
            summa_xml__attrs_free(attrs, ac);
            if (p->err == SUMMA_XML_OK)
                summa_xml__fail(p, SUMMA_XML_ERR_SYNTAX, "unterminated XML declaration");
            return false;
        }
        p->pos += 2u;
        if (p->build_dom) {
            for (size_t i = 0u; i < ac; ++i) {
                if (strcmp(attrs[i].name, "version") == 0 && !p->doc.version)
                    p->doc.version = summa_xml__strdup(attrs[i].value);
                else if (strcmp(attrs[i].name, "encoding") == 0 && !p->doc.encoding)
                    p->doc.encoding = summa_xml__strdup(attrs[i].value);
            }
        }
        summa_xml__attrs_free(attrs, ac);
        free(target);
        return true;
    }

    summa_xml__skip_ws(p);
    size_t start = p->pos;
    while (p->pos + 1u < p->len && !summa_xml__starts_with(p, "?>"))
        p->pos++;
    if (!summa_xml__starts_with(p, "?>")) {
        free(target);
        summa_xml__fail(p, SUMMA_XML_ERR_SYNTAX, "unterminated processing instruction");
        return false;
    }
    char* data = summa_xml__strdup_n(p->src + start, p->pos - start);
    p->pos += 2u;
    if (!data) {
        free(target);
        summa_xml__fail(p, SUMMA_XML_ERR_OOM, "out of memory");
        return false;
    }
    if (p->cbs && p->cbs->on_pi) {
        bool keep = p->cbs->on_pi(target, data, p->cb_ud);
        if (!keep) {
            free(target);
            free(data);
            summa_xml__fail(p, SUMMA_XML_ERR_ABORTED, "aborted in on_pi");
            return false;
        }
    }
    if (p->build_dom && p->opts.preserve_pi && parent_or_null) {
        SummaXmlNode* pn = summa_xml_node_new_pi(target, data);
        if (!pn || !summa_xml_node_append_child(parent_or_null, pn)) {
            summa_xml_node_free(pn);
            free(target);
            free(data);
            summa_xml__fail(p, SUMMA_XML_ERR_OOM, "out of memory");
            return false;
        }
    }
    free(target);
    free(data);
    return true;
}

static bool summa_xml__skip_doctype(SummaXmlParser* p) {
    /* Safely skip <!DOCTYPE ...> without expanding entities (no XXE / Billion Laughs). */
    p->pos += 9u;
    int  brackets = 0;
    char quote    = '\0';
    while (p->pos < p->len) {
        char c = p->src[p->pos++];
        if (quote != '\0') {
            if (c == quote)
                quote = '\0';
        } else if (c == '"' || c == '\'') {
            quote = c;
        } else if (c == '[') {
            brackets++;
        } else if (c == ']' && brackets > 0) {
            brackets--;
        } else if (c == '>' && brackets == 0) {
            return true;
        }
    }
    summa_xml__fail(p, SUMMA_XML_ERR_SYNTAX, "unterminated DOCTYPE declaration");
    return false;
}

static bool summa_xml__emit_text(SummaXmlParser* p, SummaXmlNode* parent, const char* txt, size_t len, bool is_cdata) {
    if (len == 0u)
        return true;
    if (!is_cdata && !p->opts.preserve_whitespace_text) {
        bool all_ws = true;
        for (size_t i = 0u; i < len; ++i) {
            if (!summa_xml__is_ws(txt[i])) {
                all_ws = false;
                break;
            }
        }
        if (all_ws)
            return true;
    }
    if (p->cbs && p->cbs->on_text) {
        if (!p->cbs->on_text(txt, len, is_cdata, p->cb_ud)) {
            summa_xml__fail(p, SUMMA_XML_ERR_ABORTED, "aborted in on_text");
            return false;
        }
    }
    if (p->build_dom && parent) {
        SummaXmlNode* tn = is_cdata ? summa_xml_node_new_cdata(txt, len) : summa_xml_node_new_text(txt, len);
        if (!tn || !summa_xml_node_append_child(parent, tn)) {
            summa_xml_node_free(tn);
            summa_xml__fail(p, SUMMA_XML_ERR_OOM, "out of memory");
            return false;
        }
    }
    return true;
}

static bool summa_xml__parse_element(SummaXmlParser* p, size_t depth, SummaXmlNode** out_elem) {
    if (out_elem)
        *out_elem = nullptr;
    size_t max_d = p->opts.max_depth > 0u ? p->opts.max_depth : 256u;
    if (depth > max_d) {
        summa_xml__fail(p, SUMMA_XML_ERR_DEPTH_EXCEEDED, "maximum XML nesting depth exceeded");
        return false;
    }

    p->pos++; /* '<' */
    char* tag = nullptr;
    if (!summa_xml__read_name(p, &tag))
        return false;

    SummaXmlAttr* attrs = nullptr;
    size_t        ac    = 0u;
    if (!summa_xml__parse_attrs(p, &attrs, &ac)) {
        free(tag);
        return false;
    }

    bool self_close = false;
    if (summa_xml__starts_with(p, "/>")) {
        self_close = true;
        p->pos += 2u;
    } else if (p->pos < p->len && p->src[p->pos] == '>') {
        p->pos++;
    } else {
        free(tag);
        summa_xml__attrs_free(attrs, ac);
        summa_xml__fail(p, SUMMA_XML_ERR_SYNTAX, "expected '>' or '/>'");
        return false;
    }

    if (p->cbs && p->cbs->on_start_element) {
        if (!p->cbs->on_start_element(tag, attrs, ac, p->cb_ud)) {
            free(tag);
            summa_xml__attrs_free(attrs, ac);
            summa_xml__fail(p, SUMMA_XML_ERR_ABORTED, "aborted in on_start_element");
            return false;
        }
    }

    SummaXmlNode* elem = nullptr;
    if (p->build_dom) {
        elem = summa_xml_node_new_element(tag);
        if (!elem) {
            free(tag);
            summa_xml__attrs_free(attrs, ac);
            summa_xml__fail(p, SUMMA_XML_ERR_OOM, "out of memory");
            return false;
        }
        elem->attrs      = attrs;
        elem->attr_count = ac;
        elem->attr_cap   = ac;
        attrs            = nullptr;
        ac               = 0u;
    } else {
        summa_xml__attrs_free(attrs, ac);
    }

    if (!self_close) {
        for (;;) {
            if (p->pos >= p->len) {
                free(tag);
                summa_xml_node_free(elem);
                summa_xml__fail(p, SUMMA_XML_ERR_UNCLOSED_TAG, "unexpected EOF inside element");
                return false;
            }
            if (summa_xml__starts_with(p, "</")) {
                p->pos += 2u;
                char* end_tag = nullptr;
                if (!summa_xml__read_name(p, &end_tag)) {
                    free(tag);
                    summa_xml_node_free(elem);
                    return false;
                }
                summa_xml__skip_ws(p);
                if (p->pos >= p->len || p->src[p->pos] != '>') {
                    free(end_tag);
                    free(tag);
                    summa_xml_node_free(elem);
                    summa_xml__fail(p, SUMMA_XML_ERR_SYNTAX, "expected '>' in closing tag");
                    return false;
                }
                p->pos++;
                bool match = (strcmp(tag, end_tag) == 0);
                free(end_tag);
                if (!match) {
                    free(tag);
                    summa_xml_node_free(elem);
                    summa_xml__fail(p, SUMMA_XML_ERR_TAG_MISMATCH, "closing tag does not match opening tag");
                    return false;
                }
                break;
            }
            if (summa_xml__starts_with(p, "<!--")) {
                if (!summa_xml__parse_comment(p, elem)) {
                    free(tag);
                    summa_xml_node_free(elem);
                    return false;
                }
            } else if (summa_xml__starts_with(p, "<![CDATA[")) {
                p->pos += 9u;
                size_t start = p->pos;
                while (p->pos + 2u < p->len && !summa_xml__starts_with(p, "]]>"))
                    p->pos++;
                if (!summa_xml__starts_with(p, "]]>")) {
                    free(tag);
                    summa_xml_node_free(elem);
                    summa_xml__fail(p, SUMMA_XML_ERR_SYNTAX, "unterminated CDATA section");
                    return false;
                }
                size_t clen = p->pos - start;
                p->pos += 3u;
                if (!summa_xml__emit_text(p, elem, p->src + start, clen, true)) {
                    free(tag);
                    summa_xml_node_free(elem);
                    return false;
                }
            } else if (summa_xml__starts_with(p, "<?")) {
                if (!summa_xml__parse_pi(p, false, elem)) {
                    free(tag);
                    summa_xml_node_free(elem);
                    return false;
                }
            } else if (p->src[p->pos] == '<') {
                SummaXmlNode* child = nullptr;
                if (!summa_xml__parse_element(p, depth + 1u, p->build_dom ? &child : nullptr)) {
                    free(tag);
                    summa_xml_node_free(elem);
                    return false;
                }
                if (p->build_dom && !summa_xml_node_append_child(elem, child)) {
                    summa_xml_node_free(child);
                    free(tag);
                    summa_xml_node_free(elem);
                    summa_xml__fail(p, SUMMA_XML_ERR_OOM, "out of memory");
                    return false;
                }
            } else {
                SummaXmlBuf tb = {0};
                if (!summa_xml__buf_reserve(&tb, 0u)) {
                    free(tag);
                    summa_xml_node_free(elem);
                    summa_xml__fail(p, SUMMA_XML_ERR_OOM, "out of memory");
                    return false;
                }
                while (p->pos < p->len && p->src[p->pos] != '<') {
                    if (p->src[p->pos] == '&') {
                        if (!summa_xml__decode_entity(p, &tb)) {
                            summa_xml__buf_free(&tb);
                            free(tag);
                            summa_xml_node_free(elem);
                            return false;
                        }
                    } else if (!summa_xml__buf_putc(&tb, p->src[p->pos++])) {
                        summa_xml__buf_free(&tb);
                        free(tag);
                        summa_xml_node_free(elem);
                        summa_xml__fail(p, SUMMA_XML_ERR_OOM, "out of memory");
                        return false;
                    }
                }
                bool ok = summa_xml__emit_text(p, elem, tb.data, tb.len, false);
                summa_xml__buf_free(&tb);
                if (!ok) {
                    free(tag);
                    summa_xml_node_free(elem);
                    return false;
                }
            }
        }
    }

    if (p->cbs && p->cbs->on_end_element) {
        if (!p->cbs->on_end_element(tag, p->cb_ud)) {
            free(tag);
            summa_xml_node_free(elem);
            summa_xml__fail(p, SUMMA_XML_ERR_ABORTED, "aborted in on_end_element");
            return false;
        }
    }
    free(tag);
    if (out_elem)
        *out_elem = elem;
    else
        summa_xml_node_free(elem);
    return true;
}

static char* summa_xml__normalize_input(const char* src, size_t len, size_t* out_len) {
    size_t start = 0u;
    if (len >= 3u && (unsigned char)src[0] == 0xEFu && (unsigned char)src[1] == 0xBBu &&
        (unsigned char)src[2] == 0xBFu) {
        start = 3u;
    }
    char* norm = (char*)malloc(len - start + 1u);
    if (!norm)
        return nullptr;
    size_t w = 0u;
    for (size_t i = start; i < len; ++i) {
        if (src[i] == '\r') {
            norm[w++] = '\n';
            if (i + 1u < len && src[i + 1u] == '\n')
                i++;
        } else {
            norm[w++] = src[i];
        }
    }
    norm[w]  = '\0';
    *out_len = w;
    return norm;
}

static void summa_xml__compute_line_col(const char* src, size_t off, size_t* out_line, size_t* out_col) {
    size_t line = 1u;
    size_t col  = 1u;
    for (size_t i = 0u; i < off; ++i) {
        if (src[i] == '\n') {
            line++;
            col = 1u;
        } else {
            col++;
        }
    }
    *out_line = line;
    *out_col  = col;
}

static SummaXmlParseResult summa_xml__run_parser(const char*                    src,
                                                 size_t                         len,
                                                 const SummaXmlParseOptions*    opts,
                                                 bool                           build_dom,
                                                 const SummaXmlStreamCallbacks* cbs,
                                                 void*                          userdata) {
    SummaXmlParseResult res = {0};
    if (!src) {
        res.status = SUMMA_XML_ERR_INVALID_ARG;
        snprintf(res.error_msg, sizeof(res.error_msg), "null input");
        return res;
    }

    size_t nlen = 0u;
    char*  norm = summa_xml__normalize_input(src, len, &nlen);
    if (!norm) {
        res.status = SUMMA_XML_ERR_OOM;
        return res;
    }

    SummaXmlParser p = {
        .src       = norm,
        .len       = nlen,
        .pos       = 0u,
        .opts      = opts ? *opts : summa_xml_parse_options_default(),
        .cbs       = cbs,
        .cb_ud     = userdata,
        .build_dom = build_dom,
    };

    bool saw_root = false;
    while (p.pos < p.len && p.err == SUMMA_XML_OK) {
        summa_xml__skip_ws(&p);
        if (p.pos >= p.len)
            break;
        if (summa_xml__starts_with(&p, "<!--")) {
            (void)summa_xml__parse_comment(&p, nullptr);
        } else if (summa_xml__starts_with(&p, "<?")) {
            (void)summa_xml__parse_pi(&p, !saw_root, nullptr);
        } else if (summa_xml__starts_with(&p, "<!DOCTYPE")) {
            if (saw_root)
                summa_xml__fail(&p, SUMMA_XML_ERR_SYNTAX, "DOCTYPE not allowed after root element");
            else
                (void)summa_xml__skip_doctype(&p);
        } else if (p.src[p.pos] == '<') {
            if (saw_root) {
                summa_xml__fail(&p, SUMMA_XML_ERR_MULTIPLE_ROOTS, "multiple root elements");
                break;
            }
            SummaXmlNode* root = nullptr;
            if (summa_xml__parse_element(&p, 0u, build_dom ? &root : nullptr)) {
                saw_root = true;
                if (build_dom)
                    p.doc.root = root;
            }
        } else {
            summa_xml__fail(&p, SUMMA_XML_ERR_SYNTAX, "unexpected content outside root element");
        }
    }

    if (p.err == SUMMA_XML_OK && !saw_root)
        summa_xml__fail(&p, SUMMA_XML_ERR_NO_ROOT, "document has no root element");

    res.status = p.err;
    if (p.err == SUMMA_XML_OK) {
        res.doc = p.doc;
    } else {
        summa_xml_doc_free(&p.doc);
        res.error_offset = p.err_off;
        summa_xml__compute_line_col(norm, p.err_off, &res.error_line, &res.error_col);
        snprintf(res.error_msg, sizeof(res.error_msg), "%s", p.err_msg);
    }
    free(norm);
    return res;
}

SummaXmlParseResult summa_xml_parse(const char* src, size_t len, const SummaXmlParseOptions* opts) {
    return summa_xml__run_parser(src, len, opts, true, nullptr, nullptr);
}

SummaXmlStatus summa_xml_parse_stream(const char*                    src,
                                      size_t                         len,
                                      const SummaXmlParseOptions*    opts,
                                      const SummaXmlStreamCallbacks* cbs,
                                      void*                          userdata) {
    SummaXmlParseResult res = summa_xml__run_parser(src, len, opts, false, cbs, userdata);
    summa_xml_doc_free(&res.doc);
    return res.status;
}

/* ── Serializer (Compact, Pretty, & W3C Canonical XML) ────────────────────── */

static bool summa_xml__write_escaped(SummaXmlBuf* b, const char* s, size_t len, bool is_attr, bool canonical) {
    for (size_t i = 0u; i < len; ++i) {
        char c = s[i];
        if (c == '<') {
            if (!summa_xml__buf_append(b, "&lt;"))
                return false;
        } else if (c == '>') {
            if (!summa_xml__buf_append(b, "&gt;"))
                return false;
        } else if (c == '&') {
            if (!summa_xml__buf_append(b, "&amp;"))
                return false;
        } else if (is_attr && c == '"') {
            if (!summa_xml__buf_append(b, "&quot;"))
                return false;
        } else if (canonical && c == '\r') {
            if (!summa_xml__buf_append(b, "&#xD;"))
                return false;
        } else if (canonical && is_attr && c == '\n') {
            if (!summa_xml__buf_append(b, "&#xA;"))
                return false;
        } else if (canonical && is_attr && c == '\t') {
            if (!summa_xml__buf_append(b, "&#x9;"))
                return false;
        } else {
            if (!summa_xml__buf_putc(b, c))
                return false;
        }
    }
    return true;
}

static int summa_xml__cmp_attr_ptr(const void* a, const void* b) {
    const SummaXmlAttr* aa = *(const SummaXmlAttr* const*)a;
    const SummaXmlAttr* bb = *(const SummaXmlAttr* const*)b;
    return strcmp(aa->name, bb->name);
}

static bool summa_xml__write_indent(SummaXmlBuf* b, size_t depth, int spaces) {
    size_t total = depth * (size_t)(spaces > 0 ? spaces : 2);
    for (size_t i = 0u; i < total; ++i) {
        if (!summa_xml__buf_putc(b, ' '))
            return false;
    }
    return true;
}

static bool
summa_xml__write_node_impl(const SummaXmlNode* node, const SummaXmlWriteOptions* opts, size_t depth, SummaXmlBuf* b) {
    if (!node)
        return true;

    bool pretty = opts->pretty && !opts->canonical;
    int  spaces = opts->indent_spaces > 0 ? opts->indent_spaces : 2;

    switch (node->kind) {
    case SUMMA_XML_TEXT:
        return summa_xml__write_escaped(b, node->text ? node->text : "", node->text_len, false, opts->canonical);
    case SUMMA_XML_CDATA:
        if (opts->canonical)
            return summa_xml__write_escaped(b, node->text ? node->text : "", node->text_len, false, true);
        return summa_xml__buf_append(b, "<![CDATA[") &&
               summa_xml__buf_append_n(b, node->text ? node->text : "", node->text_len) &&
               summa_xml__buf_append(b, "]]>");
    case SUMMA_XML_COMMENT:
        if (opts->canonical)
            return true;
        return summa_xml__buf_append(b, "<!--") &&
               summa_xml__buf_append_n(b, node->text ? node->text : "", node->text_len) &&
               summa_xml__buf_append(b, "-->");
    case SUMMA_XML_PI:
        if (!summa_xml__buf_append(b, "<?") || !summa_xml__buf_append(b, node->name))
            return false;
        if (node->text_len > 0u) {
            if (!summa_xml__buf_putc(b, ' ') || !summa_xml__buf_append_n(b, node->text, node->text_len))
                return false;
        }
        return summa_xml__buf_append(b, "?>");
    case SUMMA_XML_ELEMENT:
        break;
    }

    if (!summa_xml__buf_putc(b, '<') || !summa_xml__buf_append(b, node->name))
        return false;

    if (node->attr_count > 0u) {
        const SummaXmlAttr** ptrs = (const SummaXmlAttr**)malloc(node->attr_count * sizeof(*ptrs));
        if (!ptrs)
            return false;
        for (size_t i = 0u; i < node->attr_count; ++i)
            ptrs[i] = &node->attrs[i];
        if (opts->canonical && node->attr_count > 1u)
            qsort(ptrs, node->attr_count, sizeof(*ptrs), summa_xml__cmp_attr_ptr);
        for (size_t i = 0u; i < node->attr_count; ++i) {
            bool ok = summa_xml__buf_putc(b, ' ') && summa_xml__buf_append(b, ptrs[i]->name) &&
                      summa_xml__buf_append(b, "=\"") &&
                      summa_xml__write_escaped(b, ptrs[i]->value, strlen(ptrs[i]->value), true, opts->canonical) &&
                      summa_xml__buf_putc(b, '"');
            if (!ok) {
                free(ptrs);
                return false;
            }
        }
        free(ptrs);
    }

    if (node->child_count == 0u) {
        if (opts->canonical)
            return summa_xml__buf_append(b, "></") && summa_xml__buf_append(b, node->name) &&
                   summa_xml__buf_putc(b, '>');
        return summa_xml__buf_append(b, "/>");
    }

    if (!summa_xml__buf_putc(b, '>'))
        return false;

    bool has_text = false;
    bool has_elem = false;
    for (size_t i = 0u; i < node->child_count; ++i) {
        if (node->children[i]->kind == SUMMA_XML_TEXT || node->children[i]->kind == SUMMA_XML_CDATA)
            has_text = true;
        else if (node->children[i]->kind == SUMMA_XML_ELEMENT)
            has_elem = true;
    }
    bool indent_children = pretty && has_elem && !has_text;

    for (size_t i = 0u; i < node->child_count; ++i) {
        if (indent_children && (!summa_xml__buf_putc(b, '\n') || !summa_xml__write_indent(b, depth + 1u, spaces)))
            return false;
        if (!summa_xml__write_node_impl(node->children[i], opts, depth + 1u, b))
            return false;
    }
    if (indent_children && (!summa_xml__buf_putc(b, '\n') || !summa_xml__write_indent(b, depth, spaces)))
        return false;
    return summa_xml__buf_append(b, "</") && summa_xml__buf_append(b, node->name) && summa_xml__buf_putc(b, '>');
}

bool summa_xml_write_node(const SummaXmlNode*         node,
                          const SummaXmlWriteOptions* opts,
                          char**                      out_str,
                          size_t*                     out_len) {
    if (!node || !out_str)
        return false;
    SummaXmlWriteOptions eff = opts ? *opts : summa_xml_write_options_default();
    SummaXmlBuf          b   = {0};
    if (!summa_xml__write_node_impl(node, &eff, 0u, &b)) {
        summa_xml__buf_free(&b);
        return false;
    }
    *out_str = b.data;
    if (out_len)
        *out_len = b.len;
    return true;
}

bool summa_xml_write_doc(const SummaXmlDoc* doc, const SummaXmlWriteOptions* opts, char** out_str, size_t* out_len) {
    if (!doc || !doc->root || !out_str)
        return false;
    SummaXmlWriteOptions eff = opts ? *opts : summa_xml_write_options_default();
    SummaXmlBuf          b   = {0};
    if (eff.include_declaration && !eff.canonical) {
        const char* ver = doc->version ? doc->version : "1.0";
        const char* enc = doc->encoding ? doc->encoding : "UTF-8";
        if (!summa_xml__buf_append(&b, "<?xml version=\"") || !summa_xml__buf_append(&b, ver) ||
            !summa_xml__buf_append(&b, "\" encoding=\"") || !summa_xml__buf_append(&b, enc) ||
            !summa_xml__buf_append(&b, "\"?>") || (eff.pretty && !summa_xml__buf_putc(&b, '\n'))) {
            summa_xml__buf_free(&b);
            return false;
        }
    }
    if (!summa_xml__write_node_impl(doc->root, &eff, 0u, &b)) {
        summa_xml__buf_free(&b);
        return false;
    }
    *out_str = b.data;
    if (out_len)
        *out_len = b.len;
    return true;
}

#endif /* SUMMA_XML_IMPLEMENTATION_ONCE */
#endif /* SUMMA_XML_IMPLEMENTATION */
