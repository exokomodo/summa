#include <bred/bred_buffer.h>
#include <bred/bred_props.h>
#include <stdlib.h>
#include <string.h>

static bool bred_before(size_t l0, size_t c0, size_t l1, size_t c1) {
    return l0 < l1 || (l0 == l1 && c0 < c1);
}

BredPropKind bred_prop_kind(const char* name) {
    if (strcmp(name, "face") == 0)
        return BRED_PROP_FACE;
    if (strcmp(name, "read-only") == 0)
        return BRED_PROP_READ_ONLY;
    return strcmp(name, "invisible") == 0 ? BRED_PROP_INVISIBLE : BRED_PROP_USER;
}

static void bred_prop_release(BredPropList* list, BredProp* p) {
    list->kinds[p->kind]--;
    free(p->name);
    km_host_value_free(&p->value);
}

void bred_props_free(BredPropList* list) {
    for (size_t i = 0; i < list->count; ++i)
        bred_prop_release(list, &list->items[i]);
    free(list->items);
    *list = (BredPropList){0};
}

bool bred_props_add(BredPropList* list, const BredProp* prop) {
    BredProp copy = *prop; /* `prop` may point into the list */
    if (list->count == list->cap) {
        const size_t next  = list->cap ? list->cap * 2u : 8u;
        BredProp*    grown = realloc(list->items, next * sizeof(*grown));
        if (!grown)
            return false;
        list->items = grown;
        list->cap   = next;
    }
    if (copy.name) {
        const size_t size = strlen(copy.name) + 1u;
        char*        name = malloc(size);
        if (!name)
            return false;
        memcpy(name, copy.name, size);
        copy.name = name;
    }
    copy.value                 = km_host_value_clone(&copy.value);
    list->items[list->count++] = copy;
    list->kinds[copy.kind]++;
    return true;
}

static bool bred_prop_named(const BredProp* p, const char* name) {
    return !name || (p->name && strcmp(p->name, name) == 0);
}

bool bred_props_remove(BredPropList* list, size_t l0, size_t c0, size_t l1, size_t c1, const char* name) {
    /* The parts behind the range come first: when one cannot be added, nothing has changed that matters. */
    for (size_t i = 0, count = list->count; i < count; ++i) {
        BredProp tail = list->items[i];
        if (!bred_prop_named(&tail, name) || !bred_before(tail.l0, tail.c0, l0, c0) ||
            !bred_before(l1, c1, tail.l1, tail.c1))
            continue;
        tail.l0 = l1;
        tail.c0 = c1;
        if (!bred_props_add(list, &tail))
            return false;
        list->items[i].l1 = l0;
        list->items[i].c1 = c0;
    }
    size_t kept = 0;
    for (size_t i = 0; i < list->count; ++i) {
        BredProp p = list->items[i];
        if (bred_prop_named(&p, name) && bred_before(p.l0, p.c0, l1, c1) && bred_before(l0, c0, p.l1, p.c1)) {
            if (bred_before(p.l0, p.c0, l0, c0)) {
                p.l1 = l0;
                p.c1 = c0;
            } else if (bred_before(l1, c1, p.l1, p.c1)) {
                p.l0 = l1;
                p.c0 = c1;
            } else {
                bred_prop_release(list, &p);
                continue;
            }
        }
        list->items[kept++] = p;
    }
    list->count = kept;
    return true;
}

bool bred_props_put(BredPropList* list, const BredProp* prop) {
    if (!bred_props_remove(list, prop->l0, prop->c0, prop->l1, prop->c1, prop->name) || !bred_props_add(list, prop))
        return false;
    BredProp added = list->items[list->count - 1u];
    size_t   kept  = 0;
    for (size_t i = 0; i + 1u < list->count; ++i) {
        BredProp   p      = list->items[i];
        const bool before = p.l1 == added.l0 && p.c1 == added.c0;
        if ((before || (p.l0 == added.l1 && p.c0 == added.c1)) && bred_prop_named(&p, added.name) &&
            km_host_value_same(&p.value, &added.value)) {
            if (before) {
                added.l0 = p.l0;
                added.c0 = p.c0;
            } else {
                added.l1 = p.l1;
                added.c1 = p.c1;
            }
            bred_prop_release(list, &p);
            continue;
        }
        list->items[kept++] = p;
    }
    list->items[kept++] = added;
    list->count         = kept;
    return true;
}

bool bred_props_drop_id(BredPropList* list, size_t id) {
    size_t i = 0;
    while (i < list->count && list->items[i].id != id)
        i++;
    if (i == list->count)
        return false;
    bred_prop_release(list, &list->items[i]);
    list->count--;
    memmove(&list->items[i], &list->items[i + 1u], (list->count - i) * sizeof(*list->items));
    return true;
}

void bred_props_inserted(BredPropList* list, size_t line, size_t col, size_t end_line, size_t end_col) {
    for (size_t i = 0; i < list->count; ++i) {
        BredProp* p = &list->items[i];
        if (!bred_before(p->l0, p->c0, line, col)) {
            p->c0 = p->l0 == line ? p->c0 - col + end_col : p->c0;
            p->l0 += end_line - line;
        }
        if (bred_before(line, col, p->l1, p->c1)) {
            p->c1 = p->l1 == line ? p->c1 - col + end_col : p->c1;
            p->l1 += end_line - line;
        }
    }
}

/* Where (l,c) is once the text (l0,c0)..(l1,c1) is gone. */
static void bred_pos_deleted(size_t* l, size_t* c, size_t l0, size_t c0, size_t l1, size_t c1) {
    if (!bred_before(l0, c0, *l, *c))
        return;
    if (bred_before(*l, *c, l1, c1)) {
        *l = l0;
        *c = c0;
        return;
    }
    if (*l == l1)
        *c = *c - c1 + c0;
    *l -= l1 - l0;
}

void bred_props_deleted(BredPropList* list, size_t l0, size_t c0, size_t l1, size_t c1, BredPropList* cut) {
    size_t kept = 0;
    for (size_t i = 0; i < list->count; ++i) {
        BredProp p = list->items[i];
        if (cut && bred_before(p.l0, p.c0, l1, c1) && bred_before(l0, c0, p.l1, p.c1)) {
            BredProp part = p;
            if (bred_before(p.l0, p.c0, l0, c0)) {
                part.l0 = l0;
                part.c0 = c0;
            }
            if (bred_before(l1, c1, p.l1, p.c1)) {
                part.l1 = l1;
                part.c1 = c1;
            }
            (void)bred_props_add(cut, &part);
        }
        bred_pos_deleted(&p.l0, &p.c0, l0, c0, l1, c1);
        bred_pos_deleted(&p.l1, &p.c1, l0, c0, l1, c1);
        if (!bred_before(p.l0, p.c0, p.l1, p.c1)) {
            bred_prop_release(list, &p);
            continue;
        }
        list->items[kept++] = p;
    }
    list->count = kept;
}

const BredProp* bred_buffer_property_at(const BredBuffer* buf, size_t line, size_t col, const char* name) {
    for (size_t i = 0; i < buf->props.count; ++i) {
        const BredProp* p = &buf->props.items[i];
        if (!bred_before(line, col, p->l0, p->c0) && bred_before(line, col, p->l1, p->c1) &&
            strcmp(p->name, name) == 0)
            return p;
    }
    return nullptr;
}

bool bred_buffer_locked(const BredBuffer* buf, size_t l0, size_t c0, size_t l1, size_t c1) {
    if (buf->props.kinds[BRED_PROP_READ_ONLY] == 0u)
        return false;
    for (size_t i = 0; i < buf->props.count; ++i) {
        const BredProp* p = &buf->props.items[i];
        /* For an empty range this asks whether it is strictly inside. */
        if (p->kind == BRED_PROP_READ_ONLY && bred_before(p->l0, p->c0, l1, c1) && bred_before(l0, c0, p->l1, p->c1))
            return true;
    }
    return false;
}

size_t bred_buffer_visible_run(const BredBuffer* buf, size_t line, size_t col, bool* out_hidden) {
    size_t end    = buf->lines[line].len;
    bool   hidden = false;
    if (buf->props.kinds[BRED_PROP_INVISIBLE] > 0u) {
        for (size_t i = 0; i < buf->props.count; ++i) {
            const BredProp* p = &buf->props.items[i];
            if (p->kind != BRED_PROP_INVISIBLE || !bred_before(line, col, p->l1, p->c1))
                continue;
            if (bred_before(line, col, p->l0, p->c0)) {
                end = !hidden && p->l0 == line && p->c0 < end ? p->c0 : end;
                continue;
            }
            hidden = true;
            end    = p->l1 == line ? p->c1 : buf->lines[line].len;
            break; /* properties of one name do not overlap */
        }
    }
    *out_hidden = hidden;
    return end;
}

static bool bred_newline_hidden(const BredBuffer* buf, size_t line) {
    return line + 1u < buf->line_count && bred_buffer_property_at(buf, line, buf->lines[line].len, "invisible");
}

static bool bred_line_has_visible_text(const BredBuffer* buf, size_t line) {
    size_t col = 0;
    while (col < buf->lines[line].len) {
        bool         hidden = false;
        const size_t end    = bred_buffer_visible_run(buf, line, col, &hidden);
        if (!hidden)
            return true;
        col = end;
    }
    return false;
}

/* Hidden newlines join lines into one row. Lines with visible text keep a row of their own, and a joined group without
 * any is shown as its last line. */
bool bred_buffer_line_hidden(const BredBuffer* buf, size_t line) {
    if (buf->props.kinds[BRED_PROP_INVISIBLE] == 0u || line >= buf->line_count ||
        bred_line_has_visible_text(buf, line))
        return false;
    if (bred_newline_hidden(buf, line))
        return true;
    for (size_t l = line; l > 0u && bred_newline_hidden(buf, l - 1u); --l) {
        if (bred_line_has_visible_text(buf, l - 1u))
            return true;
    }
    return false;
}

bool bred_buffer_line_at_row(const BredBuffer* buf, size_t from, size_t rows, size_t* out_line) {
    *out_line = buf->line_count - 1u;
    if (buf->props.kinds[BRED_PROP_INVISIBLE] == 0u) {
        if (from >= buf->line_count || rows >= buf->line_count - from)
            return false;
        *out_line = from + rows;
        return true;
    }
    for (size_t l = from; l < buf->line_count; ++l) {
        if (bred_buffer_line_hidden(buf, l))
            continue;
        if (rows-- == 0u) {
            *out_line = l;
            return true;
        }
    }
    return false;
}

size_t bred_buffer_visible_col(const BredBuffer* buf, size_t line, size_t from, size_t cols) {
    if (buf->props.kinds[BRED_PROP_INVISIBLE] == 0u)
        return from + cols;
    while (from < buf->lines[line].len) {
        bool         hidden = false;
        const size_t end    = bred_buffer_visible_run(buf, line, from, &hidden);
        if (!hidden) {
            if (cols < end - from)
                return from + cols;
            cols -= end - from;
        }
        from = end;
    }
    return from + cols;
}

size_t bred_buffer_visible_line(const BredBuffer* buf, size_t line, long rows) {
    const bool down = rows > 0;
    size_t     left = (size_t)(down ? rows : -rows);
    if (buf->props.kinds[BRED_PROP_INVISIBLE] == 0u) {
        const size_t room = down ? buf->line_count - 1u - line : line;
        left              = left < room ? left : room;
        return down ? line + left : line - left;
    }
    for (size_t l = line; left > 0u && (down ? l + 1u < buf->line_count : l > 0u);) {
        l = down ? l + 1u : l - 1u;
        if (bred_buffer_line_hidden(buf, l))
            continue;
        line = l;
        left--;
    }
    return line;
}
