#include <bred/bred_keymap.h>
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char* bred_km_strdup(const char* s) {
    if (!s)
        return nullptr;
    size_t n = strlen(s);
    char*  p = malloc(n + 1u);
    if (!p)
        return nullptr;
    memcpy(p, s, n + 1u);
    return p;
}

static bool bred_streq_ci(const char* a, const char* b) {
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return false;
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

bool bred_strstr_ci(const char* hay, const char* needle) {
    if (!needle || !*needle)
        return true;
    if (!hay)
        return false;
    size_t nlen = strlen(needle);
    for (const char* p = hay; *p; ++p) {
        size_t i = 0;
        while (i < nlen && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) {
            i++;
        }
        if (i == nlen)
            return true;
    }
    return false;
}

static int bred_shifted_symbol(int ch) {
    switch (ch) {
    case '-':
        return '_';
    case '/':
        return '?';
    case '=':
        return '+';
    case ',':
        return '<';
    case '.':
        return '>';
    case '1':
        return '!';
    case '2':
        return '@';
    case '3':
        return '#';
    case '4':
        return '$';
    case '5':
        return '%';
    case '6':
        return '^';
    case '7':
        return '&';
    case '8':
        return '*';
    case '9':
        return '(';
    case '0':
        return ')';
    case '[':
        return '{';
    case ']':
        return '}';
    case ';':
        return ':';
    case '\'':
        return '"';
    case '\\':
        return '|';
    case '`':
        return '~';
    default:
        return 0;
    }
}

static bool bred_is_shifted_symbol(int ch) {
    switch (ch) {
    case '_':
    case '?':
    case '+':
    case '<':
    case '>':
    case '!':
    case '@':
    case '#':
    case '$':
    case '%':
    case '^':
    case '&':
    case '*':
    case '(':
    case ')':
    case '{':
    case '}':
    case ':':
    case '"':
    case '|':
    case '~':
        return true;
    default:
        return false;
    }
}

bool bred_key_parse_stroke(const char* spec, BredKeyStroke* out) {
    if (!spec || !*spec || !out)
        return false;
    uint32_t    mods = 0;
    const char* p    = spec;
    for (;;) {
        if (strncmp(p, "C-", 2) == 0) {
            mods |= KM_MOD_CTRL;
            p += 2;
        } else if (strncmp(p, "M-", 2) == 0) {
            mods |= KM_MOD_ALT;
            p += 2;
        } else if (strncmp(p, "S-", 2) == 0) {
            mods |= KM_MOD_SHIFT;
            p += 2;
        } else if (strncmp(p, "Cmd-", 4) == 0) {
            mods |= KM_MOD_GUI;
            p += 4;
        } else {
            break;
        }
    }
    if (!*p)
        return false;

    int key = -1;
    if (strlen(p) == 1) {
        key = (unsigned char)p[0];
        if (key >= 'A' && key <= 'Z') {
            key = tolower(key);
            mods |= KM_MOD_SHIFT;
        }
    } else if (bred_streq_ci(p, "SPC") || bred_streq_ci(p, "SPACE")) {
        key = ' ';
    } else if (bred_streq_ci(p, "TAB")) {
        key = KM_KEY_TAB;
    } else if (bred_streq_ci(p, "RET") || bred_streq_ci(p, "ENTER")) {
        key = KM_KEY_ENTER;
    } else if (bred_streq_ci(p, "ESC") || bred_streq_ci(p, "ESCAPE")) {
        key = KM_KEY_ESCAPE;
    } else if (bred_streq_ci(p, "BACKSPACE") || bred_streq_ci(p, "DEL")) {
        key = KM_KEY_BACKSPACE;
    } else if (bred_streq_ci(p, "DELETE")) {
        key = KM_KEY_DELETE;
    } else if (bred_streq_ci(p, "LEFT")) {
        key = KM_KEY_LEFT;
    } else if (bred_streq_ci(p, "RIGHT")) {
        key = KM_KEY_RIGHT;
    } else if (bred_streq_ci(p, "UP")) {
        key = KM_KEY_UP;
    } else if (bred_streq_ci(p, "DOWN")) {
        key = KM_KEY_DOWN;
    } else if (bred_streq_ci(p, "HOME")) {
        key = KM_KEY_HOME;
    } else if (bred_streq_ci(p, "END")) {
        key = KM_KEY_END;
    } else if (bred_streq_ci(p, "PGUP") || bred_streq_ci(p, "PRIOR")) {
        key = KM_KEY_PGUP;
    } else if (bred_streq_ci(p, "PGDN") || bred_streq_ci(p, "NEXT")) {
        key = KM_KEY_PGDN;
    } else if ((p[0] == 'F' || p[0] == 'f') && isdigit((unsigned char)p[1])) {
        long fn = strtol(p + 1, nullptr, 10);
        if (fn >= 1 && fn <= 12)
            key = KM_KEY_F1 + (int)(fn - 1);
    }

    if (key < 0)
        return false;
    out->key  = key;
    out->mods = mods;
    return true;
}

bool bred_key_parse_chord(const char* spec, BredKeyChord* out) {
    if (!spec || !*spec || !out)
        return false;
    memset(out, 0, sizeof(*out));
    char copy[128] = {};
    snprintf(copy, sizeof(copy), "%.127s", spec);

    char*   p   = copy;
    uint8_t len = 0;
    while (*p == ' ')
        p++;
    while (*p) {
        if (len >= BRED_KEY_CHORD_MAX)
            return false;
        char* tok = p;
        while (*p && *p != ' ')
            p++;
        if (*p == ' ') {
            *p++ = '\0';
            while (*p == ' ')
                p++;
        }
        if (!bred_key_parse_stroke(tok, &out->strokes[len]))
            return false;
        len++;
    }
    if (len == 0)
        return false;
    out->len = len;
    return true;
}

void bred_key_format_stroke(BredKeyStroke st, char* out, size_t cap) {
    if (!out || cap == 0)
        return;
    out[0]        = '\0';
    char mods[32] = {0};
    if (st.mods & KM_MOD_CTRL)
        strcat(mods, "C-");
    if (st.mods & KM_MOD_ALT)
        strcat(mods, "M-");
    if (st.mods & KM_MOD_GUI)
        strcat(mods, "Cmd-");
    if ((st.mods & KM_MOD_SHIFT) && !bred_is_shifted_symbol(st.key))
        strcat(mods, "S-");

    char keyname[32] = {0};
    if (st.key == ' ') {
        snprintf(keyname, sizeof(keyname), "SPC");
    } else if (st.key == KM_KEY_TAB) {
        snprintf(keyname, sizeof(keyname), "TAB");
    } else if (st.key == KM_KEY_ENTER) {
        snprintf(keyname, sizeof(keyname), "RET");
    } else if (st.key == KM_KEY_ESCAPE) {
        snprintf(keyname, sizeof(keyname), "ESC");
    } else if (st.key == KM_KEY_BACKSPACE) {
        snprintf(keyname, sizeof(keyname), "Backspace");
    } else if (st.key == KM_KEY_DELETE) {
        snprintf(keyname, sizeof(keyname), "Delete");
    } else if (st.key == KM_KEY_LEFT) {
        snprintf(keyname, sizeof(keyname), "Left");
    } else if (st.key == KM_KEY_RIGHT) {
        snprintf(keyname, sizeof(keyname), "Right");
    } else if (st.key == KM_KEY_UP) {
        snprintf(keyname, sizeof(keyname), "Up");
    } else if (st.key == KM_KEY_DOWN) {
        snprintf(keyname, sizeof(keyname), "Down");
    } else if (st.key == KM_KEY_HOME) {
        snprintf(keyname, sizeof(keyname), "Home");
    } else if (st.key == KM_KEY_END) {
        snprintf(keyname, sizeof(keyname), "End");
    } else if (st.key == KM_KEY_PGUP) {
        snprintf(keyname, sizeof(keyname), "PgUp");
    } else if (st.key == KM_KEY_PGDN) {
        snprintf(keyname, sizeof(keyname), "PgDn");
    } else if (st.key >= KM_KEY_F1 && st.key <= KM_KEY_F12) {
        snprintf(keyname, sizeof(keyname), "F%d", st.key - KM_KEY_F1 + 1);
    } else if (st.key >= 33 && st.key < 127) {
        keyname[0] = (char)st.key;
        keyname[1] = '\0';
    } else {
        snprintf(keyname, sizeof(keyname), "?");
    }
    snprintf(out, cap, "%s%s", mods, keyname);
}

void bred_key_format_chord(BredKeyChord chord, char* out, size_t cap) {
    if (!out || cap == 0)
        return;
    out[0] = '\0';
    if (chord.len == 0)
        return;
    size_t pos = 0;
    for (uint8_t i = 0; i < chord.len && i < BRED_KEY_CHORD_MAX; ++i) {
        char st_buf[48] = {};
        bred_key_format_stroke(chord.strokes[i], st_buf, sizeof(st_buf));
        int w = snprintf(out + pos, cap - pos, "%s%.47s", (i > 0) ? " " : "", st_buf);
        if (w <= 0)
            break;
        size_t adv = (size_t)w;
        if (pos + adv >= cap) {
            pos = cap - 1u;
            break;
        }
        pos += adv;
    }
}

static bool bred_stroke_matches_exact(BredKeyStroke bound, int key, uint32_t mods) {
    return bound.key == key && bound.mods == mods;
}

static bool bred_stroke_matches_shifted(BredKeyStroke bound, int key, uint32_t mods) {
    uint32_t base_bound = bound.mods & ~KM_MOD_SHIFT;
    uint32_t base_in    = mods & ~KM_MOD_SHIFT;
    if (base_bound != base_in)
        return false;
    if (bred_is_shifted_symbol(bound.key)) {
        if (key == bound.key && (bound.mods & KM_MOD_SHIFT) == 0)
            return true;
        if ((mods & KM_MOD_SHIFT) && bred_shifted_symbol(key) == bound.key && (bound.mods & KM_MOD_SHIFT) == 0)
            return true;
    }
    if ((bound.mods & KM_MOD_SHIFT) != 0 && bred_shifted_symbol(bound.key) == key) {
        return true;
    }
    return false;
}

bool bred_key_stroke_matches(BredKeyStroke bound, int key, uint32_t mods) {
    return bred_stroke_matches_exact(bound, key, mods) || bred_stroke_matches_shifted(bound, key, mods);
}

void bred_cmd_release(BredCommand* cmd) {
    km_host_value_free(&cmd->action);
    free(cmd->prompt_labels);
    cmd->prompt_labels = nullptr;
}

BredCommand bred_cmd_clone(const BredCommand* cmd) {
    BredCommand copy   = *cmd;
    copy.action        = km_host_value_clone(&cmd->action);
    copy.prompt_labels = cmd->prompt_labels ? bred_km_strdup(cmd->prompt_labels) : nullptr;
    return copy;
}

/* Returns the slot for `name`, reset in place when it already exists. */
static BredCommand* bred_cmd_slot(
    BredCommand** cmds, size_t* count, size_t* cap, const char* name, const char* category, const char* doc) {
    BredCommand* slot = nullptr;
    for (size_t i = 0; i < *count && !slot; ++i) {
        if (strcmp((*cmds)[i].name, name) == 0)
            slot = &(*cmds)[i];
    }
    if (slot) {
        bred_cmd_release(slot);
    } else {
        if (*count == *cap) {
            size_t       next  = *cap ? (*cap * 2u) : 32u;
            BredCommand* grown = realloc(*cmds, next * sizeof(BredCommand));
            if (!grown)
                return nullptr;
            *cmds = grown;
            *cap  = next;
        }
        slot = &(*cmds)[(*count)++];
    }
    memset(slot, 0, sizeof(*slot));
    snprintf(slot->name, sizeof(slot->name), "%.63s", name);
    snprintf(slot->category, sizeof(slot->category), "%.31s", category);
    snprintf(slot->doc, sizeof(slot->doc), "%.255s", doc ? doc : "");
    return slot;
}

bool bred_cmd_register(BredCommand** cmds,
                       size_t*       count,
                       size_t*       cap,
                       const char*   name,
                       const char*   category,
                       const char*   doc,
                       BredCommandFn fn) {
    if (!cmds || !count || !cap || !name || !*name)
        return false;
    BredCommand* slot = bred_cmd_slot(cmds, count, cap, name, (category && *category) ? category : "General", doc);
    if (!slot)
        return false;
    slot->fn = fn;
    return true;
}

void bred_cmd_set_prompts(BredCommand* cmd, bool prompts, const char* labels) {
    free(cmd->prompt_labels);
    cmd->prompts       = prompts;
    cmd->prompt_labels = (prompts && labels) ? bred_km_strdup(labels) : nullptr;
}

bool bred_cmd_register_scheme(BredCommand**      cmds,
                              size_t*            count,
                              size_t*            cap,
                              const char*        name,
                              const KmHostValue* action,
                              const char*        doc,
                              const char*        category,
                              bool               prompts,
                              const char*        prompt_labels) {
    if (!cmds || !count || !cap || !name || !*name || !action ||
        (action->kind != KM_HOST_STRING && action->kind != KM_HOST_PROC))
        return false;
    KmHostValue held = km_host_value_clone(action);
    if (held.kind == KM_HOST_NIL)
        return false;
    if ((!doc || !*doc) && held.kind == KM_HOST_STRING)
        doc = held.as.string;
    BredCommand* slot = bred_cmd_slot(cmds, count, cap, name, (category && *category) ? category : "Scheme", doc);
    if (!slot) {
        km_host_value_free(&held);
        return false;
    }
    slot->action    = held;
    slot->is_scheme = true;
    bred_cmd_set_prompts(slot, prompts, prompt_labels);
    return true;
}

const BredCommand* bred_cmd_find(const BredCommand* cmds, size_t count, const char* name) {
    if (!cmds || !name)
        return nullptr;
    for (size_t i = 0; i < count; ++i) {
        if (strcmp(cmds[i].name, name) == 0)
            return &cmds[i];
    }
    return nullptr;
}

static size_t bred_edit_distance(const char* a, const char* b) {
    enum {
        NAME_MAX_LEN = sizeof(((BredCommand*)nullptr)->name)
    };
    const size_t alen = strlen(a);
    const size_t blen = strlen(b);
    if (alen >= NAME_MAX_LEN || blen >= NAME_MAX_LEN)
        return SIZE_MAX;
    size_t row[NAME_MAX_LEN];
    for (size_t j = 0; j <= blen; ++j)
        row[j] = j;
    for (size_t i = 1; i <= alen; ++i) {
        size_t diag = row[0];
        row[0]      = i;
        for (size_t j = 1; j <= blen; ++j) {
            const size_t subst = diag + (a[i - 1u] != b[j - 1u] ? 1u : 0u);
            const size_t gap   = (row[j] < row[j - 1u] ? row[j] : row[j - 1u]) + 1u;
            diag               = row[j];
            row[j]             = subst < gap ? subst : gap;
        }
    }
    return row[blen];
}

void bred_cmd_suggest(const BredCommand* cmds, size_t count, const char* name, char* out, size_t cap) {
    enum {
        SUGGEST_MAX = 5
    };
    if (!out || cap == 0)
        return;
    out[0] = '\0';
    if (!cmds || !name || !*name)
        return;
    const size_t typo_max           = strlen(name) / 4u + 1u;
    const char*  best[SUGGEST_MAX]  = {};
    size_t       score[SUGGEST_MAX] = {};
    size_t       kept               = 0;
    for (size_t i = 0; i < count; ++i) {
        /* Typos rank by distance, ahead of commands that merely contain the name. */
        size_t s = bred_edit_distance(name, cmds[i].name);
        if (s > typo_max) {
            if (!bred_strstr_ci(cmds[i].name, name))
                continue;
            s = typo_max + 1u;
        }
        size_t at = kept;
        while (at > 0 && score[at - 1u] > s)
            at--;
        if (at == SUGGEST_MAX)
            continue;
        if (kept < SUGGEST_MAX)
            kept++;
        for (size_t j = kept - 1u; j > at; --j) {
            best[j]  = best[j - 1u];
            score[j] = score[j - 1u];
        }
        best[at]  = cmds[i].name;
        score[at] = s;
    }
    size_t pos = 0;
    for (size_t i = 0; i < kept; ++i) {
        const int n = snprintf(out + pos, cap - pos, "%s%s", i > 0 ? ", " : "", best[i]);
        if (n < 0 || pos + (size_t)n >= cap) {
            out[pos] = '\0';
            return;
        }
        pos += (size_t)n;
    }
}

void bred_cmds_free(BredCommand* cmds, size_t count) {
    if (!cmds)
        return;
    for (size_t i = 0; i < count; ++i) {
        bred_cmd_release(&cmds[i]);
    }
    free(cmds);
}

static bool bred_chords_equal(BredKeyChord a, BredKeyChord b) {
    if (a.len != b.len)
        return false;
    for (uint8_t i = 0; i < a.len; ++i) {
        if (a.strokes[i].key != b.strokes[i].key || a.strokes[i].mods != b.strokes[i].mods)
            return false;
    }
    return true;
}

bool bred_keymap_bind(BredKeyBinding** binds, size_t* count, size_t* cap, BredKeyChord chord, const char* cmd_name) {
    if (!binds || !count || !cap || chord.len == 0 || !cmd_name || !*cmd_name)
        return false;
    for (size_t i = 0; i < *count; ++i) {
        if (bred_chords_equal((*binds)[i].chord, chord)) {
            snprintf((*binds)[i].cmd_name, sizeof((*binds)[i].cmd_name), "%.63s", cmd_name);
            return true;
        }
    }
    if (*count == *cap) {
        size_t          next  = *cap ? (*cap * 2u) : 64u;
        BredKeyBinding* grown = realloc(*binds, next * sizeof(BredKeyBinding));
        if (!grown)
            return false;
        *binds = grown;
        *cap   = next;
    }
    BredKeyBinding* slot = &(*binds)[(*count)++];
    slot->chord          = chord;
    slot->owner          = 0u;
    snprintf(slot->cmd_name, sizeof(slot->cmd_name), "%.63s", cmd_name);
    return true;
}

bool bred_keymap_bind_owned(
    BredKeyBinding** binds, size_t* count, size_t* cap, const char* spec, const char* cmd_name, uint32_t owner) {
    BredKeyChord chord = {0};
    if (!bred_key_parse_chord(spec, &chord))
        return false;
    size_t top = 0;
    while (top < *count && !bred_chords_equal((*binds)[top].chord, chord))
        top++;
    if (top == *count || (*binds)[top].owner == owner) {
        if (!bred_keymap_bind(binds, count, cap, chord, cmd_name))
            return false;
        (*binds)[top].owner = owner;
        return true;
    }
    BredKeyBinding* grown = realloc(*binds, (*count + 1u) * sizeof(*grown));
    if (!grown)
        return false;
    *binds = grown;
    *cap   = *count + 1u;
    memmove(&grown[1], grown, *count * sizeof(*grown));
    (*count)++;
    grown[0] = (BredKeyBinding){.chord = chord, .owner = owner};
    snprintf(grown[0].cmd_name, sizeof(grown[0].cmd_name), "%.63s", cmd_name);
    for (size_t i = *count; i-- > 1u;) {
        if (grown[i].owner == owner && bred_chords_equal(grown[i].chord, chord)) {
            memmove(&grown[i], &grown[i + 1u], (*count - i - 1u) * sizeof(*grown));
            (*count)--;
        }
    }
    return true;
}

void bred_keymap_drop_owner(BredKeyBinding* binds, size_t* count, uint32_t owner) {
    size_t kept = 0;
    for (size_t i = 0; i < *count; ++i) {
        if (binds[i].owner != owner)
            binds[kept++] = binds[i];
    }
    *count = kept;
}

bool bred_keymap_bind_str(BredKeyBinding** binds, size_t* count, size_t* cap, const char* spec, const char* cmd_name) {
    BredKeyChord chord = {0};
    if (!bred_key_parse_chord(spec, &chord))
        return false;
    return bred_keymap_bind(binds, count, cap, chord, cmd_name);
}

const char*
bred_keymap_lookup_seq(const BredKeyBinding* binds, size_t count, const BredKeyStroke* strokes, uint8_t len) {
    if (!binds || !strokes || len == 0 || len > BRED_KEY_CHORD_MAX)
        return nullptr;
    for (size_t i = 0; i < count; ++i) {
        if (binds[i].chord.len != len)
            continue;
        bool prefix_ok = true;
        for (uint8_t j = 0; j + 1u < len; ++j) {
            if (!bred_key_stroke_matches(binds[i].chord.strokes[j], strokes[j].key, strokes[j].mods)) {
                prefix_ok = false;
                break;
            }
        }
        if (prefix_ok && bred_stroke_matches_exact(
                             binds[i].chord.strokes[len - 1u], strokes[len - 1u].key, strokes[len - 1u].mods)) {
            return binds[i].cmd_name;
        }
    }
    for (size_t i = 0; i < count; ++i) {
        if (binds[i].chord.len != len)
            continue;
        bool prefix_ok = true;
        for (uint8_t j = 0; j + 1u < len; ++j) {
            if (!bred_key_stroke_matches(binds[i].chord.strokes[j], strokes[j].key, strokes[j].mods)) {
                prefix_ok = false;
                break;
            }
        }
        if (prefix_ok && bred_stroke_matches_shifted(
                             binds[i].chord.strokes[len - 1u], strokes[len - 1u].key, strokes[len - 1u].mods)) {
            return binds[i].cmd_name;
        }
    }
    return nullptr;
}

bool bred_keymap_is_prefix_seq(const BredKeyBinding* binds, size_t count, const BredKeyStroke* strokes, uint8_t len) {
    if (!binds || !strokes || len == 0 || len >= BRED_KEY_CHORD_MAX)
        return false;
    for (size_t i = 0; i < count; ++i) {
        if (binds[i].chord.len <= len)
            continue;
        bool ok = true;
        for (uint8_t j = 0; j < len; ++j) {
            if (!bred_key_stroke_matches(binds[i].chord.strokes[j], strokes[j].key, strokes[j].mods)) {
                ok = false;
                break;
            }
        }
        if (ok)
            return true;
    }
    return false;
}

const char* bred_keymap_lookup_single(const BredKeyBinding* binds, size_t count, int key, uint32_t mods) {
    BredKeyStroke st = {.key = key, .mods = mods};
    return bred_keymap_lookup_seq(binds, count, &st, 1u);
}

const char*
bred_keymap_lookup_prefix(const BredKeyBinding* binds, size_t count, BredKeyStroke prefix, int key, uint32_t mods) {
    BredKeyStroke seq[2] = {prefix, {.key = key, .mods = mods}};
    return bred_keymap_lookup_seq(binds, count, seq, 2u);
}

bool bred_keymap_is_prefix(const BredKeyBinding* binds, size_t count, BredKeyStroke stroke) {
    return bred_keymap_is_prefix_seq(binds, count, &stroke, 1u);
}

void bred_keymap_format_bindings_for_cmd(
    const BredKeyBinding* binds, size_t count, const char* cmd_name, char* out, size_t cap) {
    if (!out || cap == 0)
        return;
    out[0]     = '\0';
    size_t pos = 0;
    bool   any = false;
    for (size_t i = 0; i < count; ++i) {
        if (strcmp(binds[i].cmd_name, cmd_name) != 0)
            continue;
        char cstr[64];
        bred_key_format_chord(binds[i].chord, cstr, sizeof(cstr));
        int w = snprintf(out + pos, cap - pos, "%s%s", any ? ", " : "", cstr);
        if (w > 0 && pos + (size_t)w < cap)
            pos += (size_t)w;
        any = true;
    }
    if (!any) {
        snprintf(out, cap, "(unbound)");
    }
}

typedef struct {
    char*  buf;
    size_t len;
    size_t cap;
} BredTextBuilder;

static void bred_tb_appendf(BredTextBuilder* tb, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    char tmp[1024];
    int  n = vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    if (n <= 0)
        return;
    size_t add = (size_t)n;
    if (add >= sizeof(tmp))
        add = sizeof(tmp) - 1u;
    if (tb->len + add + 1u > tb->cap) {
        size_t next = tb->cap ? tb->cap * 2u : 1024u;
        while (next < tb->len + add + 1u)
            next *= 2u;
        char* grown = realloc(tb->buf, next);
        if (!grown)
            return;
        tb->buf = grown;
        tb->cap = next;
    }
    memcpy(tb->buf + tb->len, tmp, add);
    tb->len += add;
    tb->buf[tb->len] = '\0';
}

char* bred_help_build_menu(const BredCommand* cmds, size_t cmd_count, const BredKeyBinding* binds, size_t bind_count) {
    BredTextBuilder tb = {0};
    bred_tb_appendf(&tb, "; *help* - Bred Quick Reference (press 'q' to close)\n\n");

    for (size_t c = 0; c < cmd_count; ++c) {
        bool seen = false;
        for (size_t j = 0; j < c && !seen; ++j)
            seen = strcmp(cmds[j].category, cmds[c].category) == 0;
        if (seen)
            continue;
        bred_tb_appendf(&tb, "## %s\n", cmds[c].category);
        for (size_t i = c; i < cmd_count; ++i) {
            if (strcmp(cmds[i].category, cmds[c].category) != 0)
                continue;
            char kbuf[128];
            bred_keymap_format_bindings_for_cmd(binds, bind_count, cmds[i].name, kbuf, sizeof(kbuf));
            bred_tb_appendf(&tb, "  %-26s %-18s %s\n", cmds[i].name, kbuf, cmds[i].doc);
        }
        bred_tb_appendf(&tb, "\n");
    }
    if (!tb.buf)
        return bred_km_strdup("");
    return tb.buf;
}

char* bred_help_build_bindings(const BredCommand*  cmds,
                               size_t              cmd_count,
                               const BredKeyLayer* layers,
                               size_t              layer_count) {
    BredTextBuilder tb = {0};
    bred_tb_appendf(&tb, "; *help* - Active Keybindings (press 'q' to close)\n\n");
    bred_tb_appendf(&tb, "%-20s %-28s %s\n", "Key Chord", "Command", "Description");
    bred_tb_appendf(&tb, "%-20s %-28s %s\n", "---------", "-------", "-----------");
    for (size_t l = 0; l < layer_count; ++l) {
        const BredKeyLayer* layer = &layers[l];
        if (layer->mode)
            bred_tb_appendf(&tb, "\n%s mode %s\n", layer->minor ? "Minor" : "Major", layer->mode);
        else if (layer_count > 1u)
            bred_tb_appendf(&tb, "\nGlobal\n");
        for (size_t i = 0; i < layer->count; ++i) {
            const BredKeyBinding* bind = &layer->binds[i];
            size_t                over = 0;
            while (over < i && !bred_chords_equal(layer->binds[over].chord, bind->chord))
                over++;
            if (over < i)
                continue; /* covered by the binding of another owner */
            char cstr[64];
            bred_key_format_chord(bind->chord, cstr, sizeof(cstr));
            const BredCommand* cmd = bred_cmd_find(cmds, cmd_count, bind->cmd_name);
            bred_tb_appendf(&tb, "%-20s %-28s %s\n", cstr, bind->cmd_name, cmd ? cmd->doc : "");
        }
    }
    if (!tb.buf)
        return bred_km_strdup("");
    return tb.buf;
}

char* bred_help_build_command(const BredCommand* cmd, const BredKeyBinding* binds, size_t bind_count) {
    BredTextBuilder tb = {0};
    if (!cmd) {
        bred_tb_appendf(&tb, "; *help* - Unknown command\n");
        return tb.buf ? tb.buf : bred_km_strdup("");
    }
    char kbuf[128];
    bred_keymap_format_bindings_for_cmd(binds, bind_count, cmd->name, kbuf, sizeof(kbuf));
    bred_tb_appendf(&tb, "; *help* - Command: %s (press 'q' to close)\n\n", cmd->name);
    bred_tb_appendf(&tb, "Category : %s\n", cmd->category);
    bred_tb_appendf(&tb, "Bindings : %s\n", kbuf);
    bred_tb_appendf(&tb, "Summary  : %s\n", cmd->doc[0] ? cmd->doc : "(no documentation)");
    if (cmd->prompts) {
        bred_tb_appendf(&tb, "Prompts  : ");
        for (const char* p = cmd->prompt_labels ? cmd->prompt_labels : "(unspecified)"; *p; ++p) {
            if (*p == '|')
                bred_tb_appendf(&tb, ", then ");
            else
                bred_tb_appendf(&tb, "%c", *p);
        }
        bred_tb_appendf(&tb, "\n");
    }
    if (cmd->is_scheme)
        bred_tb_appendf(
            &tb, "Scheme   : %s\n", cmd->action.kind == KM_HOST_STRING ? cmd->action.as.string : "#<procedure>");
    return tb.buf ? tb.buf : bred_km_strdup("");
}

char* bred_help_build_key(
    BredKeyChord chord, const char* cmd_name, const BredCommand* cmd, const BredKeyBinding* binds, size_t bind_count) {
    BredTextBuilder tb = {0};
    char            cstr[64];
    bred_key_format_chord(chord, cstr, sizeof(cstr));
    bred_tb_appendf(&tb, "; *help* - Key Lookup: %s (press 'q' to close)\n\n", cstr);
    if (!cmd_name) {
        bred_tb_appendf(&tb, "%s is undefined.\n", cstr);
        return tb.buf ? tb.buf : bred_km_strdup("");
    }
    bred_tb_appendf(&tb, "%s runs the command %s.\n\n", cstr, cmd_name);
    if (cmd) {
        char kbuf[128];
        bred_keymap_format_bindings_for_cmd(binds, bind_count, cmd->name, kbuf, sizeof(kbuf));
        bred_tb_appendf(&tb, "Category : %s\n", cmd->category);
        bred_tb_appendf(&tb, "Bindings : %s\n", kbuf);
        bred_tb_appendf(&tb, "Summary  : %s\n", cmd->doc[0] ? cmd->doc : "(no documentation)");
    }
    return tb.buf ? tb.buf : bred_km_strdup("");
}

char* bred_help_build_apropos(
    const char* query, const BredCommand* cmds, size_t cmd_count, const BredKeyBinding* binds, size_t bind_count) {
    BredTextBuilder tb = {0};
    bred_tb_appendf(&tb, "; *help* - Apropos \"%s\" (press 'q' to close)\n\n", query ? query : "");
    size_t matches = 0;
    for (size_t i = 0; i < cmd_count; ++i) {
        if (bred_strstr_ci(cmds[i].name, query) || bred_strstr_ci(cmds[i].doc, query)) {
            char kbuf[128];
            bred_keymap_format_bindings_for_cmd(binds, bind_count, cmds[i].name, kbuf, sizeof(kbuf));
            bred_tb_appendf(&tb, "  %-26s %-18s %s\n", cmds[i].name, kbuf, cmds[i].doc);
            matches++;
        }
    }
    if (matches == 0)
        bred_tb_appendf(&tb, "  (No commands matched \"%s\")\n", query ? query : "");
    return tb.buf ? tb.buf : bred_km_strdup("");
}
