#include <bred/bred_buffer.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool bred_line_ensure(BredLine* line, size_t need_cap) {
    if (need_cap <= line->cap)
        return true;
    size_t next = line->cap ? line->cap * 2u : 32u;
    while (next < need_cap)
        next *= 2u;
    char* grown = realloc(line->text, next);
    if (!grown)
        return false;
    line->text = grown;
    line->cap  = next;
    return true;
}

static bool bred_line_init_n(BredLine* line, const char* s, size_t len) {
    line->text = nullptr;
    line->len  = 0;
    line->cap  = 0;
    if (!bred_line_ensure(line, len + 1u))
        return false;
    if (s && len > 0)
        memcpy(line->text, s, len);
    line->text[len] = '\0';
    line->len       = len;
    return true;
}

static void bred_line_free(BredLine* line) {
    free(line->text);
    line->text = nullptr;
    line->len  = 0;
    line->cap  = 0;
}

static bool bred_lines_ensure_cap(BredBuffer* buf, size_t need) {
    if (need <= buf->line_cap)
        return true;
    size_t next = buf->line_cap ? buf->line_cap * 2u : 16u;
    while (next < need)
        next *= 2u;
    BredLine* grown = realloc(buf->lines, next * sizeof(BredLine));
    if (!grown)
        return false;
    buf->lines    = grown;
    buf->line_cap = next;
    return true;
}

static void bred_free_undo_snap(BredUndoSnap* snap) {
    for (size_t i = 0; i < snap->line_count; ++i) {
        bred_line_free(&snap->lines[i]);
    }
    free(snap->lines);
    snap->lines      = nullptr;
    snap->line_count = 0;
}

static void bred_clamp_cursor(BredBuffer* buf) {
    if (buf->line_count == 0) {
        buf->cursor_line = 0;
        buf->cursor_col  = 0;
        return;
    }
    if (buf->cursor_line >= buf->line_count)
        buf->cursor_line = buf->line_count - 1u;
    size_t max_col = buf->lines[buf->cursor_line].len;
    if (buf->cursor_col > max_col)
        buf->cursor_col = max_col;
}

bool bred_buffer_init(BredBuffer* buf, const char* name) {
    if (!buf)
        return false;
    memset(buf, 0, sizeof(*buf));
    snprintf(buf->name, sizeof(buf->name), "%s", (name && *name) ? name : "*scratch*");
    if (!bred_lines_ensure_cap(buf, 4u))
        return false;
    if (!bred_line_init_n(&buf->lines[0], "", 0)) {
        free(buf->lines);
        buf->lines = nullptr;
        return false;
    }
    buf->line_count = 1;
    return true;
}

void bred_buffer_free(BredBuffer* buf) {
    if (!buf)
        return;
    for (size_t i = 0; i < buf->line_count; ++i) {
        bred_line_free(&buf->lines[i]);
    }
    free(buf->lines);
    for (size_t i = 0; i < buf->undo_count; ++i) {
        bred_free_undo_snap(&buf->undo[i]);
    }
    memset(buf, 0, sizeof(*buf));
}

bool bred_buffer_set_text(BredBuffer* buf, const char* text) {
    if (!buf)
        return false;
    for (size_t i = 0; i < buf->line_count; ++i) {
        bred_line_free(&buf->lines[i]);
    }
    buf->line_count = 0;
    for (size_t i = 0; i < buf->undo_count; ++i) {
        bred_free_undo_snap(&buf->undo[i]);
    }
    buf->undo_count = 0;

    const char* s = text ? text : "";
    const char* p = s;
    for (;;) {
        const char* nl  = strchr(p, '\n');
        size_t      len = nl ? (size_t)(nl - p) : strlen(p);
        if (len > 0 && p[len - 1u] == '\r')
            len--;
        if (!bred_lines_ensure_cap(buf, buf->line_count + 1u))
            return false;
        if (!bred_line_init_n(&buf->lines[buf->line_count], p, len))
            return false;
        buf->line_count++;
        if (!nl)
            break;
        p = nl + 1;
    }
    buf->cursor_line = 0;
    buf->cursor_col  = 0;
    buf->dirty       = false;
    return true;
}

char* bred_buffer_to_string(const BredBuffer* buf, size_t* out_len) {
    if (!buf || buf->line_count == 0)
        return nullptr;
    size_t total = 0;
    for (size_t i = 0; i < buf->line_count; ++i) {
        total += buf->lines[i].len + (i + 1u < buf->line_count ? 1u : 0u);
    }
    char* out = malloc(total + 1u);
    if (!out)
        return nullptr;
    size_t pos = 0;
    for (size_t i = 0; i < buf->line_count; ++i) {
        if (buf->lines[i].len > 0) {
            memcpy(out + pos, buf->lines[i].text, buf->lines[i].len);
            pos += buf->lines[i].len;
        }
        if (i + 1u < buf->line_count)
            out[pos++] = '\n';
    }
    out[pos] = '\0';
    if (out_len)
        *out_len = pos;
    return out;
}

bool bred_buffer_load_file(BredBuffer* buf, const char* path) {
    if (!buf || !path)
        return false;
    FILE* f = fopen(path, "rb");
    if (!f)
        return false;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return false;
    }
    long sz = ftell(f);
    if (sz < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return false;
    }
    char* text = malloc((size_t)sz + 1u);
    if (!text) {
        fclose(f);
        return false;
    }
    size_t n = fread(text, 1, (size_t)sz, f);
    fclose(f);
    text[n] = '\0';
    bool ok = bred_buffer_set_text(buf, text);
    free(text);
    if (ok) {
        snprintf(buf->path, sizeof(buf->path), "%s", path);
        const char* base = strrchr(path, '/');
        snprintf(buf->name, sizeof(buf->name), "%s", base ? base + 1 : path);
    }
    return ok;
}

bool bred_buffer_save_file(BredBuffer* buf, const char* path_override) {
    if (!buf)
        return false;
    const char* target = (path_override && *path_override) ? path_override : buf->path;
    if (!target || !*target)
        return false;
    size_t len  = 0;
    char*  text = bred_buffer_to_string(buf, &len);
    if (!text)
        return false;
    FILE* f = fopen(target, "wb");
    if (!f) {
        free(text);
        return false;
    }
    size_t written = fwrite(text, 1, len, f);
    int    rc      = fclose(f);
    free(text);
    if (written == len && rc == 0) {
        if (path_override && *path_override) {
            snprintf(buf->path, sizeof(buf->path), "%s", path_override);
        }
        buf->dirty = false;
        return true;
    }
    return false;
}

void bred_buffer_push_undo(BredBuffer* buf) {
    if (!buf || buf->line_count == 0)
        return;
    if (buf->undo_count == BRED_MAX_UNDO) {
        bred_free_undo_snap(&buf->undo[0]);
        memmove(&buf->undo[0], &buf->undo[1], (BRED_MAX_UNDO - 1u) * sizeof(BredUndoSnap));
        buf->undo_count--;
    }
    BredUndoSnap snap = {
        .lines       = calloc(buf->line_count, sizeof(BredLine)),
        .line_count  = buf->line_count,
        .cursor_line = buf->cursor_line,
        .cursor_col  = buf->cursor_col,
    };
    if (!snap.lines)
        return;
    for (size_t i = 0; i < buf->line_count; ++i) {
        if (!bred_line_init_n(&snap.lines[i], buf->lines[i].text, buf->lines[i].len)) {
            snap.line_count = i;
            bred_free_undo_snap(&snap);
            return;
        }
    }
    buf->undo[buf->undo_count++] = snap;
}

bool bred_buffer_undo(BredBuffer* buf) {
    if (!buf || buf->undo_count == 0)
        return false;
    BredUndoSnap snap = buf->undo[--buf->undo_count];
    for (size_t i = 0; i < buf->line_count; ++i) {
        bred_line_free(&buf->lines[i]);
    }
    buf->line_count = 0;
    if (!bred_lines_ensure_cap(buf, snap.line_count)) {
        bred_free_undo_snap(&snap);
        return false;
    }
    memcpy(buf->lines, snap.lines, snap.line_count * sizeof(BredLine));
    buf->line_count  = snap.line_count;
    buf->cursor_line = snap.cursor_line;
    buf->cursor_col  = snap.cursor_col;
    free(snap.lines);
    bred_clamp_cursor(buf);
    buf->dirty = true;
    return true;
}

bool bred_buffer_insert_char(BredBuffer* buf, char ch, bool record_undo) {
    if (!buf || buf->line_count == 0)
        return false;
    if (record_undo)
        bred_buffer_push_undo(buf);
    bred_clamp_cursor(buf);

    if (ch == '\n' || ch == '\r') {
        if (!bred_lines_ensure_cap(buf, buf->line_count + 1u))
            return false;
        BredLine* cur      = &buf->lines[buf->cursor_line];
        size_t    tail_len = cur->len - buf->cursor_col;
        BredLine  new_line = {0};
        if (!bred_line_init_n(&new_line, cur->text + buf->cursor_col, tail_len))
            return false;
        cur->len            = buf->cursor_col;
        cur->text[cur->len] = '\0';
        size_t next_idx     = buf->cursor_line + 1u;
        if (next_idx < buf->line_count) {
            memmove(
                &buf->lines[next_idx + 1u], &buf->lines[next_idx], (buf->line_count - next_idx) * sizeof(BredLine));
        }
        buf->lines[next_idx] = new_line;
        buf->line_count++;
        buf->cursor_line = next_idx;
        buf->cursor_col  = 0;
        buf->dirty       = true;
        return true;
    }

    BredLine* cur = &buf->lines[buf->cursor_line];
    if (!bred_line_ensure(cur, cur->len + 2u))
        return false;
    memmove(cur->text + buf->cursor_col + 1u, cur->text + buf->cursor_col, cur->len - buf->cursor_col + 1u);
    cur->text[buf->cursor_col] = ch;
    cur->len++;
    buf->cursor_col++;
    buf->dirty = true;
    return true;
}

bool bred_buffer_insert_text(BredBuffer* buf, const char* text, size_t len, bool record_undo) {
    if (!buf || !text)
        return false;
    if (len == 0)
        return true;
    if (record_undo)
        bred_buffer_push_undo(buf);
    for (size_t i = 0; i < len; ++i) {
        if (!bred_buffer_insert_char(buf, text[i], false))
            return false;
    }
    return true;
}

bool bred_buffer_backspace(BredBuffer* buf, bool record_undo) {
    if (!buf || buf->line_count == 0)
        return false;
    bred_clamp_cursor(buf);
    if (buf->cursor_line == 0 && buf->cursor_col == 0)
        return false;
    if (record_undo)
        bred_buffer_push_undo(buf);

    if (buf->cursor_col > 0) {
        BredLine* cur = &buf->lines[buf->cursor_line];
        memmove(cur->text + buf->cursor_col - 1u, cur->text + buf->cursor_col, cur->len - buf->cursor_col + 1u);
        cur->len--;
        buf->cursor_col--;
        buf->dirty = true;
        return true;
    }

    size_t    prev_idx     = buf->cursor_line - 1u;
    BredLine* prev         = &buf->lines[prev_idx];
    BredLine* cur          = &buf->lines[buf->cursor_line];
    size_t    old_prev_len = prev->len;
    if (!bred_line_ensure(prev, prev->len + cur->len + 1u))
        return false;
    memcpy(prev->text + prev->len, cur->text, cur->len + 1u);
    prev->len += cur->len;
    bred_line_free(cur);
    if (buf->cursor_line + 1u < buf->line_count) {
        memmove(cur, &buf->lines[buf->cursor_line + 1u], (buf->line_count - buf->cursor_line - 1u) * sizeof(BredLine));
    }
    buf->line_count--;
    buf->cursor_line = prev_idx;
    buf->cursor_col  = old_prev_len;
    buf->dirty       = true;
    return true;
}

bool bred_buffer_delete_char(BredBuffer* buf, bool record_undo) {
    if (!buf || buf->line_count == 0)
        return false;
    bred_clamp_cursor(buf);
    BredLine* cur = &buf->lines[buf->cursor_line];
    if (buf->cursor_col < cur->len) {
        if (record_undo)
            bred_buffer_push_undo(buf);
        memmove(cur->text + buf->cursor_col, cur->text + buf->cursor_col + 1u, cur->len - buf->cursor_col);
        cur->len--;
        buf->dirty = true;
        return true;
    }
    if (buf->cursor_line + 1u < buf->line_count) {
        if (record_undo)
            bred_buffer_push_undo(buf);
        BredLine* next = &buf->lines[buf->cursor_line + 1u];
        if (!bred_line_ensure(cur, cur->len + next->len + 1u))
            return false;
        memcpy(cur->text + cur->len, next->text, next->len + 1u);
        cur->len += next->len;
        bred_line_free(next);
        if (buf->cursor_line + 2u < buf->line_count) {
            memmove(next,
                    &buf->lines[buf->cursor_line + 2u],
                    (buf->line_count - buf->cursor_line - 2u) * sizeof(BredLine));
        }
        buf->line_count--;
        buf->dirty = true;
        return true;
    }
    return false;
}

char* bred_buffer_kill_line(BredBuffer* buf, bool record_undo) {
    if (!buf || buf->line_count == 0)
        return nullptr;
    bred_clamp_cursor(buf);
    BredLine* cur = &buf->lines[buf->cursor_line];
    if (buf->cursor_col < cur->len) {
        if (record_undo)
            bred_buffer_push_undo(buf);
        size_t klen   = cur->len - buf->cursor_col;
        char*  killed = malloc(klen + 1u);
        if (!killed)
            return nullptr;
        memcpy(killed, cur->text + buf->cursor_col, klen);
        killed[klen]        = '\0';
        cur->len            = buf->cursor_col;
        cur->text[cur->len] = '\0';
        buf->dirty          = true;
        return killed;
    }
    if (buf->cursor_line + 1u < buf->line_count) {
        if (bred_buffer_delete_char(buf, record_undo)) {
            char* nl = malloc(2u);
            if (nl) {
                nl[0] = '\n';
                nl[1] = '\0';
            }
            return nl;
        }
    }
    return nullptr;
}

void bred_buffer_move(BredBuffer* buf, int dline, int dcol) {
    if (!buf || buf->line_count == 0)
        return;
    if (dline != 0) {
        long target = (long)buf->cursor_line + (long)dline;
        if (target < 0)
            target = 0;
        if ((size_t)target >= buf->line_count)
            target = (long)(buf->line_count - 1u);
        buf->cursor_line = (size_t)target;
    }
    if (dcol > 0) {
        for (int i = 0; i < dcol; ++i) {
            if (buf->cursor_col < buf->lines[buf->cursor_line].len) {
                buf->cursor_col++;
            } else if (buf->cursor_line + 1u < buf->line_count) {
                buf->cursor_line++;
                buf->cursor_col = 0;
            }
        }
    } else if (dcol < 0) {
        for (int i = 0; i < -dcol; ++i) {
            if (buf->cursor_col > 0) {
                buf->cursor_col--;
            } else if (buf->cursor_line > 0) {
                buf->cursor_line--;
                buf->cursor_col = buf->lines[buf->cursor_line].len;
            }
        }
    }
    bred_clamp_cursor(buf);
}

void bred_buffer_move_bol(BredBuffer* buf) {
    if (buf)
        buf->cursor_col = 0;
}

void bred_buffer_move_eol(BredBuffer* buf) {
    if (!buf || buf->line_count == 0)
        return;
    bred_clamp_cursor(buf);
    buf->cursor_col = buf->lines[buf->cursor_line].len;
}

void bred_buffer_move_bob(BredBuffer* buf) {
    if (!buf)
        return;
    buf->cursor_line = 0;
    buf->cursor_col  = 0;
}

void bred_buffer_move_eob(BredBuffer* buf) {
    if (!buf || buf->line_count == 0)
        return;
    buf->cursor_line = buf->line_count - 1u;
    buf->cursor_col  = buf->lines[buf->cursor_line].len;
}

static size_t bred_cursor_byte_offset(const BredBuffer* buf, const char* full) {
    (void)full;
    size_t off = 0;
    for (size_t i = 0; i < buf->cursor_line && i < buf->line_count; ++i) {
        off += buf->lines[i].len + 1u;
    }
    if (buf->cursor_line < buf->line_count) {
        size_t c = buf->cursor_col;
        if (c > buf->lines[buf->cursor_line].len)
            c = buf->lines[buf->cursor_line].len;
        off += c;
    }
    return off;
}

char* bred_buffer_extract_sexpr_before_point(const BredBuffer* buf) {
    if (!buf || buf->line_count == 0)
        return nullptr;
    size_t total_len = 0;
    char*  text      = bred_buffer_to_string(buf, &total_len);
    if (!text)
        return nullptr;

    size_t end = bred_cursor_byte_offset(buf, text);
    if (end > total_len)
        end = total_len;

    while (end > 0 && (text[end - 1u] == ' ' || text[end - 1u] == '\t' || text[end - 1u] == '\n')) {
        end--;
    }
    if (end == 0) {
        free(text);
        return nullptr;
    }

    size_t start = end;
    char   last  = text[end - 1u];
    if (last == ')') {
        int    depth  = 0;
        bool   in_str = false;
        size_t i      = end;
        while (i > 0) {
            i--;
            char ch = text[i];
            if (ch == '"' && (i == 0 || text[i - 1u] != '\\')) {
                in_str = !in_str;
                continue;
            }
            if (in_str)
                continue;
            if (ch == ')')
                depth++;
            if (ch == '(') {
                depth--;
                if (depth == 0) {
                    start = i;
                    break;
                }
            }
        }
        if (depth != 0) {
            free(text);
            return nullptr;
        }
    } else if (last == '"') {
        size_t i     = end - 1u;
        bool   found = false;
        while (i > 0) {
            i--;
            if (text[i] == '"' && (i == 0 || text[i - 1u] != '\\')) {
                start = i;
                found = true;
                break;
            }
        }
        if (!found) {
            free(text);
            return nullptr;
        }
    } else {
        while (start > 0) {
            char ch = text[start - 1u];
            if (ch == ' ' || ch == '\t' || ch == '\n' || ch == '(' || ch == ')' || ch == ';')
                break;
            start--;
        }
    }

    size_t slen = end - start;
    char*  res  = malloc(slen + 1u);
    if (res) {
        memcpy(res, text + start, slen);
        res[slen] = '\0';
    }
    free(text);
    return res;
}
