#define _POSIX_C_SOURCE 200809L

#include <bred/bred_editor.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static char* bred_mb_strdup(const char* s) {
    if (!s)
        return nullptr;
    size_t n = strlen(s);
    char*  p = malloc(n + 1u);
    if (!p)
        return nullptr;
    memcpy(p, s, n + 1u);
    return p;
}

static int bred_mb_cmp_str(const void* a, const void* b) {
    const char* sa = *(const char* const*)a;
    const char* sb = *(const char* const*)b;
    return strcmp(sa, sb);
}

void bred_minibuffer_clear_candidates(BredEditor* ed) {
    if (!ed)
        return;
    for (size_t i = 0; i < ed->mini_cand_count; ++i) {
        free(ed->mini_candidates[i]);
    }
    ed->mini_cand_count  = 0;
    ed->mini_cand_index  = 0;
    ed->mini_cand_cycled = false;
}

void bred_minibuffer_free(BredEditor* ed) {
    if (!ed)
        return;
    bred_minibuffer_clear_candidates(ed);
    free(ed->mini_candidates);
    ed->mini_candidates = nullptr;
    ed->mini_cand_cap   = 0;
    for (size_t m = 0; m < BRED_MINI_MODE_COUNT; ++m) {
        for (size_t i = 0; i < ed->mini_history[m].count; ++i) {
            free(ed->mini_history[m].items[i]);
            ed->mini_history[m].items[i] = nullptr;
        }
        ed->mini_history[m].count = 0;
    }
}

static bool bred_mb_push_candidate(BredEditor* ed, const char* s) {
    if (!s)
        return false;
    if (ed->mini_cand_count == ed->mini_cand_cap) {
        size_t next  = ed->mini_cand_cap ? ed->mini_cand_cap * 2u : 16u;
        char** grown = realloc(ed->mini_candidates, next * sizeof(char*));
        if (!grown)
            return false;
        ed->mini_candidates = grown;
        ed->mini_cand_cap   = next;
    }
    char* copy = bred_mb_strdup(s);
    if (!copy)
        return false;
    ed->mini_candidates[ed->mini_cand_count++] = copy;
    return true;
}

static void bred_mb_history_push(BredEditor* ed, BredMinibufferMode mode, const char* entry) {
    if (!ed || !entry || !*entry || (size_t)mode >= BRED_MINI_MODE_COUNT)
        return;
    BredMiniHistory* h = &ed->mini_history[mode];
    if (h->count > 0 && strcmp(h->items[h->count - 1u], entry) == 0)
        return;
    if (h->count == BRED_MINI_HISTORY_CAP) {
        free(h->items[0]);
        memmove(&h->items[0], &h->items[1], (BRED_MINI_HISTORY_CAP - 1u) * sizeof(char*));
        h->count--;
    }
    char* copy = bred_mb_strdup(entry);
    if (copy)
        h->items[h->count++] = copy;
}

static void bred_mb_history_move(BredEditor* ed, int dir) {
    BredMinibufferMode mode = ed->mini_mode;
    if ((size_t)mode >= BRED_MINI_MODE_COUNT)
        return;
    const BredMiniHistory* h = &ed->mini_history[mode];
    if (h->count == 0)
        return;

    if (dir < 0) {
        if (ed->mini_hist_pos == -1) {
            snprintf(ed->mini_hist_draft, sizeof(ed->mini_hist_draft), "%.511s", ed->mini_input);
            ed->mini_hist_pos = (int)h->count - 1;
        } else if (ed->mini_hist_pos > 0) {
            ed->mini_hist_pos--;
        }
        snprintf(ed->mini_input, sizeof(ed->mini_input), "%.511s", h->items[ed->mini_hist_pos]);
    } else if (dir > 0 && ed->mini_hist_pos >= 0) {
        if ((size_t)(ed->mini_hist_pos + 1) < h->count) {
            ed->mini_hist_pos++;
            snprintf(ed->mini_input, sizeof(ed->mini_input), "%.511s", h->items[ed->mini_hist_pos]);
        } else {
            ed->mini_hist_pos = -1;
            snprintf(ed->mini_input, sizeof(ed->mini_input), "%.511s", ed->mini_hist_draft);
        }
    }
    ed->mini_cursor = strlen(ed->mini_input);
    bred_minibuffer_clear_candidates(ed);
}

void bred_minibuffer_open(BredEditor* ed, BredMinibufferMode mode, const char* initial) {
    if (!ed)
        return;
    bred_minibuffer_clear_candidates(ed);
    ed->mini_mode          = mode;
    ed->mini_hist_pos      = -1;
    ed->mini_hist_draft[0] = '\0';
    snprintf(ed->mini_input, sizeof(ed->mini_input), "%.511s", initial ? initial : "");
    ed->mini_cursor = strlen(ed->mini_input);
}

static void bred_mb_complete_paths(BredEditor* ed, const char* prefix) {
    char expanded[BRED_PATH_CAP];
    if (prefix[0] == '~' && (prefix[1] == '/' || prefix[1] == '\0')) {
        const char* home = getenv("HOME");
        if (home && *home) {
            snprintf(expanded, sizeof(expanded), "%.255s%.255s", home, prefix + 1);
        } else {
            snprintf(expanded, sizeof(expanded), "%.511s", prefix);
        }
    } else {
        snprintf(expanded, sizeof(expanded), "%.511s", prefix);
    }

    const char* slash                   = strrchr(prefix, '/');
    const char* exp_slash               = strrchr(expanded, '/');
    char        dir_disp[BRED_PATH_CAP] = {0};
    char        dir_open[BRED_PATH_CAP] = {0};
    const char* base_pfx                = prefix;

    if (slash) {
        size_t dlen = (size_t)(slash - prefix + 1);
        if (dlen >= sizeof(dir_disp))
            dlen = sizeof(dir_disp) - 1u;
        memcpy(dir_disp, prefix, dlen);
        dir_disp[dlen] = '\0';
        base_pfx       = slash + 1;

        if (exp_slash) {
            size_t elen = (size_t)(exp_slash - expanded + 1);
            if (elen >= sizeof(dir_open))
                elen = sizeof(dir_open) - 1u;
            memcpy(dir_open, expanded, elen);
            dir_open[elen] = '\0';
        } else {
            snprintf(dir_open, sizeof(dir_open), "%.511s", dir_disp);
        }
    } else {
        dir_disp[0] = '\0';
        snprintf(dir_open, sizeof(dir_open), ".");
    }

    DIR* d = opendir(dir_open[0] ? dir_open : ".");
    if (!d)
        return;

    size_t         blen = strlen(base_pfx);
    struct dirent* ent  = nullptr;
    while ((ent = readdir(d)) != nullptr) {
        const char* name = ent->d_name;
        if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) {
            if (base_pfx[0] != '.')
                continue;
        }
        if (name[0] == '.' && base_pfx[0] != '.')
            continue;
        if (blen > 0 && strncmp(name, base_pfx, blen) != 0)
            continue;

        char full_stat[BRED_PATH_CAP + 256];
        snprintf(full_stat, sizeof(full_stat), "%.255s%.255s", dir_open, name);
        struct stat st    = {0};
        bool        isdir = (stat(full_stat, &st) == 0 && S_ISDIR(st.st_mode));

        char cand[BRED_PATH_CAP];
        snprintf(cand, sizeof(cand), "%.250s%.250s%s", dir_disp, name, isdir ? "/" : "");
        bred_mb_push_candidate(ed, cand);
    }
    closedir(d);
}

bool bred_minibuffer_complete(BredEditor* ed) {
    if (!ed || ed->mini_mode == BRED_MINI_NONE)
        return false;

    if (ed->mini_cand_count > 1 && ed->mini_cand_cycled) {
        ed->mini_cand_index = (ed->mini_cand_index + 1u) % ed->mini_cand_count;
        snprintf(ed->mini_input, sizeof(ed->mini_input), "%.511s", ed->mini_candidates[ed->mini_cand_index]);
        ed->mini_cursor = strlen(ed->mini_input);
        return true;
    }

    bred_minibuffer_clear_candidates(ed);
    const char* pfx  = ed->mini_input;
    size_t      plen = strlen(pfx);

    if (ed->mini_mode == BRED_MINI_MX || ed->mini_mode == BRED_MINI_DESCRIBE_CMD) {
        for (size_t i = 0; i < ed->cmd_count; ++i) {
            if (strncmp(ed->cmds[i].name, pfx, plen) == 0) {
                bred_mb_push_candidate(ed, ed->cmds[i].name);
            }
        }
    } else if (ed->mini_mode == BRED_MINI_SWITCH_BUFFER || ed->mini_mode == BRED_MINI_KILL_BUFFER) {
        for (size_t i = 0; i < ed->buffer_count; ++i) {
            if (strncmp(ed->buffers[i].name, pfx, plen) == 0) {
                bred_mb_push_candidate(ed, ed->buffers[i].name);
            }
        }
    } else if (ed->mini_mode == BRED_MINI_FIND_FILE || ed->mini_mode == BRED_MINI_WRITE_FILE) {
        bred_mb_complete_paths(ed, pfx);
    }

    if (ed->mini_cand_count == 0)
        return false;

    qsort(ed->mini_candidates, ed->mini_cand_count, sizeof(char*), bred_mb_cmp_str);

    size_t lcp = strlen(ed->mini_candidates[0]);
    for (size_t i = 1; i < ed->mini_cand_count; ++i) {
        size_t j = 0;
        while (j < lcp && ed->mini_candidates[0][j] == ed->mini_candidates[i][j]) {
            j++;
        }
        lcp = j;
    }

    if (lcp > plen) {
        if (lcp >= sizeof(ed->mini_input))
            lcp = sizeof(ed->mini_input) - 1u;
        memcpy(ed->mini_input, ed->mini_candidates[0], lcp);
        ed->mini_input[lcp]  = '\0';
        ed->mini_cursor      = lcp;
        ed->mini_cand_index  = 0;
        ed->mini_cand_cycled = (ed->mini_cand_count > 1u && lcp == strlen(ed->mini_candidates[0]));
        return true;
    }

    if (ed->mini_cand_count == 1) {
        snprintf(ed->mini_input, sizeof(ed->mini_input), "%.511s", ed->mini_candidates[0]);
        ed->mini_cursor = strlen(ed->mini_input);
        return true;
    }

    ed->mini_cand_index  = 0;
    ed->mini_cand_cycled = true;
    snprintf(ed->mini_input, sizeof(ed->mini_input), "%.511s", ed->mini_candidates[0]);
    ed->mini_cursor = strlen(ed->mini_input);
    return true;
}

static void bred_mb_submit(BredEditor* ed) {
    BredMinibufferMode mode = ed->mini_mode;
    char               arg[BRED_PATH_CAP];
    snprintf(arg, sizeof(arg), "%.511s", ed->mini_input);
    bred_mb_history_push(ed, mode, arg);

    ed->mini_mode     = BRED_MINI_NONE;
    ed->mini_input[0] = '\0';
    ed->mini_cursor   = 0;
    bred_minibuffer_clear_candidates(ed);

    if (mode == BRED_MINI_MX) {
        bred_editor_exec_command(ed, arg);
    } else if (mode == BRED_MINI_SWITCH_BUFFER && arg[0]) {
        size_t bi = bred_editor_find_or_create_buffer(ed, arg);
        if (bi != BRED_INVALID_IDX) {
            bred_editor_switch_to_buffer_idx(ed, bi);
            snprintf(ed->echo, sizeof(ed->echo), "Buffer: %.200s", ed->buffers[bi].name);
        }
    } else if (mode == BRED_MINI_FIND_FILE && arg[0]) {
        bred_editor_open_file(ed, arg);
    } else if (mode == BRED_MINI_WRITE_FILE && arg[0]) {
        BredBuffer* buf = bred_editor_active_buffer(ed);
        if (buf && bred_buffer_save_file(buf, arg)) {
            snprintf(ed->echo, sizeof(ed->echo), "Wrote %.200s", buf->path);
        } else {
            snprintf(ed->echo, sizeof(ed->echo), "Failed to write %.200s", arg);
        }
    } else if (mode == BRED_MINI_KILL_BUFFER) {
        size_t target = BRED_INVALID_IDX;
        if (!arg[0]) {
            BredPane* ap = bred_editor_active_pane(ed);
            target       = ap ? ap->buffer_idx : 0;
        } else {
            target = bred_editor_find_buffer(ed, arg);
        }
        if (target == BRED_INVALID_IDX || target >= ed->buffer_count) {
            snprintf(ed->echo, sizeof(ed->echo), "No buffer matching %.200s", arg);
            return;
        }
        if (ed->buffers[target].path[0] != '\0' && ed->buffers[target].dirty) {
            ed->confirm_buf_idx = target;
            bred_minibuffer_open(ed, BRED_MINI_CONFIRM_KILL, "");
            return;
        }
        char kname[BRED_NAME_CAP];
        snprintf(kname, sizeof(kname), "%.63s", ed->buffers[target].name);
        if (bred_editor_kill_buffer(ed, target)) {
            snprintf(ed->echo, sizeof(ed->echo), "Killed buffer %.200s", kname);
        }
    } else if (mode == BRED_MINI_DESCRIBE_CMD && arg[0]) {
        const BredCommand* cmd = bred_cmd_find(ed->cmds, ed->cmd_count, arg);
        char*              txt = bred_help_build_command(cmd, ed->binds, ed->bind_count);
        snprintf(ed->echo, sizeof(ed->echo), "Describe command: %.200s", arg);
        bred_show_help_text(ed, txt);
    } else if (mode == BRED_MINI_APROPOS) {
        char* txt = bred_help_build_apropos(arg, ed->cmds, ed->cmd_count, ed->binds, ed->bind_count);
        snprintf(ed->echo, sizeof(ed->echo), "Apropos: %.200s", arg);
        bred_show_help_text(ed, txt);
    }
}

void bred_minibuffer_handle(BredEditor* ed, const KmInputState* input) {
    bool ctrl = (input->mods & KM_MOD_CTRL) != 0;
    bool alt  = (input->mods & KM_MOD_ALT) != 0;

    if (input->keys_pressed[KM_KEY_ESCAPE] || (ctrl && input->keys_pressed['g'])) {
        ed->mini_mode     = BRED_MINI_NONE;
        ed->mini_input[0] = '\0';
        ed->mini_cursor   = 0;
        bred_minibuffer_clear_candidates(ed);
        snprintf(ed->echo, sizeof(ed->echo), "Quit");
        return;
    }

    if (ed->mini_mode == BRED_MINI_CONFIRM_QUIT || ed->mini_mode == BRED_MINI_CONFIRM_KILL) {
        char ans = 0;
        if (input->text_len > 0)
            ans = input->text_input[0];
        else if (input->keys_pressed['y'])
            ans = 'y';
        else if (input->keys_pressed['n'])
            ans = 'n';
        if (ans == 'y' || ans == 'Y') {
            BredMinibufferMode mode = ed->mini_mode;
            ed->mini_mode           = BRED_MINI_NONE;
            if (mode == BRED_MINI_CONFIRM_QUIT) {
                ed->quit_requested = true;
            } else if (ed->confirm_buf_idx < ed->buffer_count) {
                char kname[BRED_NAME_CAP];
                snprintf(kname, sizeof(kname), "%.63s", ed->buffers[ed->confirm_buf_idx].name);
                bred_editor_kill_buffer(ed, ed->confirm_buf_idx);
                snprintf(ed->echo, sizeof(ed->echo), "Killed buffer %.200s", kname);
            }
        } else if (ans == 'n' || ans == 'N') {
            ed->mini_mode = BRED_MINI_NONE;
            snprintf(ed->echo, sizeof(ed->echo), "Cancelled");
        }
        return;
    }

    size_t len = strlen(ed->mini_input);
    if (ed->mini_cursor > len)
        ed->mini_cursor = len;

    if (input->keys_pressed[KM_KEY_TAB]) {
        bred_minibuffer_complete(ed);
        return;
    }
    if (input->keys_pressed[KM_KEY_UP] || (alt && input->keys_pressed['p'])) {
        bred_mb_history_move(ed, -1);
        return;
    }
    if (input->keys_pressed[KM_KEY_DOWN] || (alt && input->keys_pressed['n'])) {
        bred_mb_history_move(ed, 1);
        return;
    }
    if (input->keys_pressed[KM_KEY_HOME] || (ctrl && input->keys_pressed['a'])) {
        ed->mini_cursor = 0;
        return;
    }
    if (input->keys_pressed[KM_KEY_END] || (ctrl && input->keys_pressed['e'])) {
        ed->mini_cursor = len;
        return;
    }
    if (input->keys_pressed[KM_KEY_LEFT] || (ctrl && input->keys_pressed['b'])) {
        if (ed->mini_cursor > 0)
            ed->mini_cursor--;
        return;
    }
    if (input->keys_pressed[KM_KEY_RIGHT] || (ctrl && input->keys_pressed['f'])) {
        if (ed->mini_cursor < len)
            ed->mini_cursor++;
        return;
    }
    if (ctrl && input->keys_pressed['k']) {
        ed->mini_input[ed->mini_cursor] = '\0';
        bred_minibuffer_clear_candidates(ed);
        return;
    }
    if (input->keys_pressed[KM_KEY_BACKSPACE] && ed->mini_cursor > 0) {
        memmove(ed->mini_input + ed->mini_cursor - 1u, ed->mini_input + ed->mini_cursor, len - ed->mini_cursor + 1u);
        ed->mini_cursor--;
        len--;
        bred_minibuffer_clear_candidates(ed);
    }
    if ((input->keys_pressed[KM_KEY_DELETE] || (ctrl && input->keys_pressed['d'])) && ed->mini_cursor < len) {
        memmove(ed->mini_input + ed->mini_cursor, ed->mini_input + ed->mini_cursor + 1u, len - ed->mini_cursor);
        len--;
        bred_minibuffer_clear_candidates(ed);
    }

    if (!ctrl && !alt) {
        for (size_t i = 0; i < input->text_len; ++i) {
            unsigned char ch = (unsigned char)input->text_input[i];
            if (ch >= 32 && ch < 127 && len + 1u < sizeof(ed->mini_input)) {
                memmove(ed->mini_input + ed->mini_cursor + 1u,
                        ed->mini_input + ed->mini_cursor,
                        len - ed->mini_cursor + 1u);
                ed->mini_input[ed->mini_cursor++] = (char)ch;
                len++;
                bred_minibuffer_clear_candidates(ed);
            }
        }
    }

    if (input->keys_pressed[KM_KEY_ENTER]) {
        bred_mb_submit(ed);
    }
}
