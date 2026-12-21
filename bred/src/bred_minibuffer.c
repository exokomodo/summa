#define _POSIX_C_SOURCE 200809L

#include <bred/bred_bagit.h>
#include <bred/bred_bible.h>
#include <bred/bred_extension.h>
#include <bred/bred_dbg.h>
#include <bred/bred_dbg_scheme.h>
#include <bred/bred_editor.h>
#include <bred/bred_make.h>
#include <bred/bred_project.h>
#include <bred/bred_scheme.h>
#include <bred/bred_shell.h>
#include <ctype.h>
#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/regex/regex.h>
#include <sys/stat.h>

static bool bred_has_upper(const char* s) {
    if (!s)
        return false;
    for (; *s; ++s) {
        if (isupper((unsigned char)*s))
            return true;
    }
    return false;
}

bool bred_search_find_on_line(const char* text, size_t len, const char* query, size_t start_col, size_t* out_col) {
    if (!text || !query || !*query)
        return false;
    size_t qlen = strlen(query);
    if (qlen > len || start_col > len - qlen)
        return false;
    bool cs = bred_has_upper(query);
    for (size_t c = start_col; c <= len - qlen; ++c) {
        bool ok = true;
        for (size_t k = 0; k < qlen; ++k) {
            unsigned char a = (unsigned char)text[c + k];
            unsigned char b = (unsigned char)query[k];
            if (cs ? (a != b) : (tolower(a) != tolower(b))) {
                ok = false;
                break;
            }
        }
        if (ok) {
            if (out_col)
                *out_col = c;
            return true;
        }
    }
    return false;
}

static bool bred_search_run_impl(BredEditor* ed,
                                 const char* query,
                                 bool        use_regex,
                                 size_t      from_line,
                                 size_t      from_col,
                                 bool        forward,
                                 bool        allow_same,
                                 bool        allow_wrap,
                                 bool        cursor_at_end) {
    BredPane*   ap  = bred_editor_active_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!ap || !buf)
        return false;

    ed->isearch_found       = false;
    ed->isearch_wrapped     = false;
    ed->isearch_error       = false;
    ed->isearch_match_idx   = 0;
    ed->isearch_match_total = 0;
    ed->isearch_match_len   = 0;

    if (!query || !*query)
        return false;

    SummaRegex* re = nullptr;
    if (use_regex) {
        uint32_t rflags = bred_has_upper(query) ? 0u : SUMMA_REGEX_ICASE;
        re              = summa_regex_compile(query, rflags, nullptr);
        if (!re) {
            ed->isearch_error = true;
            return false;
        }
    }
    size_t lit_len = strlen(query);

    bool   has_first_any = false, has_last_any = false, has_after = false, has_before = false;
    size_t first_any_l = 0, first_any_c = 0, first_any_len = 0;
    size_t last_any_l = 0, last_any_c = 0, last_any_len = 0;
    size_t after_l = 0, after_c = 0, after_len = 0, after_idx = 0;
    size_t before_l = 0, before_c = 0, before_len = 0, before_idx = 0;

    for (size_t li = 0; li < buf->line_count; ++li) {
        const BredLine* ln  = &buf->lines[li];
        size_t          col = 0;
        for (;;) {
            size_t mc   = 0;
            size_t mlen = 0;
            if (use_regex) {
                if (col > ln->len)
                    break;
                SummaRegexMatch rm = {0};
                if (!summa_regex_find_at(re, ln->text, ln->len, col, nullptr, 0, &rm) || !rm.matched)
                    break;
                mc   = rm.start;
                mlen = rm.end - rm.start;
            } else {
                if (!bred_search_find_on_line(ln->text, ln->len, query, col, &mc))
                    break;
                mlen = lit_len;
            }
            ed->isearch_match_total++;
            if (!has_first_any) {
                has_first_any = true;
                first_any_l   = li;
                first_any_c   = mc;
                first_any_len = mlen;
            }
            has_last_any = true;
            last_any_l   = li;
            last_any_c   = mc;
            last_any_len = mlen;

            if (!has_after && (li > from_line || (li == from_line && (allow_same ? mc >= from_col : mc > from_col)))) {
                has_after = true;
                after_l   = li;
                after_c   = mc;
                after_len = mlen;
                after_idx = ed->isearch_match_total;
            }
            if (li < from_line || (li == from_line && (allow_same ? mc <= from_col : mc < from_col))) {
                has_before = true;
                before_l   = li;
                before_c   = mc;
                before_len = mlen;
                before_idx = ed->isearch_match_total;
            }
            col = mc + (mlen > 0 ? mlen : 1u);
            if (col > ln->len)
                break;
        }
    }
    if (re)
        summa_regex_free(re);

    if (ed->isearch_match_total == 0)
        return false;

    size_t ml = 0, mc = 0, mlen = 0, midx = 0;
    if (forward) {
        if (has_after) {
            ml                  = after_l;
            mc                  = after_c;
            mlen                = after_len;
            midx                = after_idx;
            ed->isearch_wrapped = false;
        } else if (allow_wrap && has_first_any) {
            ml                  = first_any_l;
            mc                  = first_any_c;
            mlen                = first_any_len;
            midx                = 1;
            ed->isearch_wrapped = true;
        } else {
            return false;
        }
    } else {
        if (has_before) {
            ml                  = before_l;
            mc                  = before_c;
            mlen                = before_len;
            midx                = before_idx;
            ed->isearch_wrapped = false;
        } else if (allow_wrap && has_last_any) {
            ml                  = last_any_l;
            mc                  = last_any_c;
            mlen                = last_any_len;
            midx                = ed->isearch_match_total;
            ed->isearch_wrapped = true;
        } else {
            return false;
        }
    }

    ed->isearch_found      = true;
    ed->isearch_match_line = ml;
    ed->isearch_match_col  = mc;
    ed->isearch_match_len  = mlen;
    ed->isearch_match_idx  = midx;

    ap->cursor_line           = ml;
    ap->cursor_col            = cursor_at_end ? (mc + mlen) : mc;
    ap->goal_col              = ap->cursor_col;
    ap->ensure_cursor_visible = true;
    bred_editor_load_pane_cursor(ed);
    return true;
}

static bool bred_search_run(BredEditor* ed,
                            const char* query,
                            size_t      from_line,
                            size_t      from_col,
                            bool        forward,
                            bool        allow_same,
                            bool        allow_wrap,
                            bool        cursor_at_end) {
    bool use_rx = (ed->mini_mode == BRED_MINI_QREPL_ACT) ? ed->qrepl_regex : ed->isearch_regex;
    return bred_search_run_impl(
        ed, query, use_rx, from_line, from_col, forward, allow_same, allow_wrap, cursor_at_end);
}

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

static void bred_prompt_release(BredPrompt* p) {
    km_host_value_free(&p->candidates);
    km_host_value_free(&p->on_accept);
    km_host_value_free(&p->on_cancel);
    *p = (BredPrompt){};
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
    bred_prompt_release(&ed->prompt);
    for (size_t p = 0; p < ed->prompt_history_count; ++p) {
        for (size_t i = 0; i < ed->prompt_histories[p].entries.count; ++i)
            free(ed->prompt_histories[p].entries.items[i]);
    }
    free(ed->prompt_histories);
    ed->prompt_histories     = nullptr;
    ed->prompt_history_count = 0;
}

bool bred_minibuffer_push_candidate(BredEditor* ed, const char* s) {
    if (!ed || !s)
        return false;
    if (ed->mini_cand_count == ed->mini_cand_cap) {
        size_t next = ed->mini_cand_cap ? ed->mini_cand_cap * 2u : 16u;
        if (next > (size_t)PTRDIFF_MAX / sizeof(char*))
            return false;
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

static bool bred_mini_is_fuzzy_popup(BredMinibufferMode mode) {
    return mode == BRED_MINI_PROJECT_FIND_FILE || mode == BRED_MINI_XREF_SELECT || mode == BRED_MINI_IMENU ||
           mode == BRED_MINI_MAKE_TARGET;
}

static void bred_mb_on_input_edited(BredEditor* ed) {
    if (ed->mini_mode == BRED_MINI_PROJECT_FIND_FILE) {
        bred_project_update_fuzzy_candidates(ed);
    } else if (ed->mini_mode == BRED_MINI_XREF_SELECT) {
        bred_xref_update_candidates(ed);
    } else if (ed->mini_mode == BRED_MINI_IMENU) {
        bred_imenu_update_candidates(ed);
    } else if (ed->mini_mode == BRED_MINI_MAKE_TARGET) {
        bred_make_picker_update_candidates(ed);
    } else {
        bred_minibuffer_clear_candidates(ed);
    }
}

static void bred_mini_history_add(BredMiniHistory* h, const char* entry) {
    if (!*entry)
        return;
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

void bred_minibuffer_history_push(BredEditor* ed, BredMinibufferMode mode, const char* entry) {
    if (!ed || !entry || (size_t)mode >= BRED_MINI_MODE_COUNT)
        return;
    bred_mini_history_add(&ed->mini_history[mode], entry);
}

/* History shared by every Scheme prompt that names it; created on first use. */
static BredMiniHistory* bred_prompt_history(BredEditor* ed, const char* name) {
    for (size_t i = 0; i < ed->prompt_history_count; ++i) {
        if (strcmp(ed->prompt_histories[i].name, name) == 0)
            return &ed->prompt_histories[i].entries;
    }
    BredNamedHistory* grown =
        realloc(ed->prompt_histories, (ed->prompt_history_count + 1u) * sizeof(*ed->prompt_histories));
    if (!grown)
        return nullptr;
    ed->prompt_histories = grown;
    BredNamedHistory* h  = &grown[ed->prompt_history_count++];
    *h                   = (BredNamedHistory){};
    snprintf(h->name, sizeof(h->name), "%.63s", name);
    return &h->entries;
}

static void bred_mb_history_move(BredEditor* ed, int dir) {
    BredMinibufferMode mode = ed->mini_mode;
    if ((size_t)mode >= BRED_MINI_MODE_COUNT)
        return;
    const BredMiniHistory* h =
        mode == BRED_MINI_SCHEME ? bred_prompt_history(ed, ed->prompt.history) : &ed->mini_history[mode];
    if (!h || h->count == 0)
        return;

    if (dir < 0) {
        if (ed->mini_hist_pos == -1) {
            snprintf(ed->mini_hist_draft, sizeof(ed->mini_hist_draft), "%.511s", ed->mini_input);
            ed->mini_hist_pos = (int)h->count - 1;
            if (ed->mini_hist_pos > 0 && strcmp(ed->mini_input, h->items[ed->mini_hist_pos]) == 0) {
                ed->mini_hist_pos--;
            }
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
    ed->mini_cursor     = strlen(ed->mini_input);
    ed->mini_select_all = false;
    bred_minibuffer_clear_candidates(ed);
}

static bool bred_prompt_call(
    BredEditor* ed, const BredPrompt* p, const KmHostValue* proc, const KmHostValue* arg, KmHostValue* out) {
    char err[256] = {0};
    if (bred_scheme_call(ed, proc, arg ? 1u : 0u, arg, out, err, sizeof(err)))
        return true;
    snprintf(ed->echo, sizeof(ed->echo), "Prompt error (%.60s): %.170s", p->text, err);
    bred_editor_log(ed, ed->echo);
    ed->bell_triggered = true;
    return false;
}

/* Closes the open prompt, if any, before calling back, so that a callback can open the next one. */
static bool bred_prompt_accept(BredEditor* ed, const KmHostValue* answer) {
    BredPrompt p    = ed->prompt;
    ed->prompt      = (BredPrompt){};
    ed->mini_mode   = BRED_MINI_NONE;
    const bool done = bred_prompt_call(ed, &p, &p.on_accept, answer, nullptr);
    bred_prompt_release(&p);
    return done;
}

static void bred_prompt_canceled(BredEditor* ed) {
    BredPrompt p = ed->prompt;
    ed->prompt   = (BredPrompt){};
    if (ed->mini_mode == BRED_MINI_SCHEME)
        ed->mini_mode = BRED_MINI_NONE;
    if (p.on_cancel.kind == KM_HOST_PROC)
        (void)bred_prompt_call(ed, &p, &p.on_cancel, nullptr, nullptr);
    bred_prompt_release(&p);
}

static bool bred_prompt_accept_text(BredEditor* ed, const char* text) {
    char path[BRED_PATH_CAP] = {};
    if (ed->prompt.style == BRED_PROMPT_FILE && *text && bred_project_normalize_path(text, path, sizeof(path)))
        text = path;
    KmHostValue answer = km_host_string_dup(text);
    const bool  ok     = bred_prompt_accept(ed, &answer);
    km_host_value_free(&answer);
    return ok;
}

void bred_prompt_open(BredEditor* ed, BredPrompt prompt, const char* initial) {
    bred_minibuffer_open(ed, BRED_MINI_SCHEME, initial);
    ed->prompt        = prompt;
    ed->prompt.serial = ++ed->prompt_serial;
}

void bred_minibuffer_open(BredEditor* ed, BredMinibufferMode mode, const char* initial) {
    if (!ed)
        return;
    bred_prompt_canceled(ed);
    bred_prompt_release(&ed->prompt); /* on-cancel may have opened another; this one wins */
    bred_minibuffer_clear_candidates(ed);
    ed->mini_mode          = mode;
    ed->mini_hist_pos      = -1;
    ed->mini_hist_draft[0] = '\0';
    snprintf(ed->mini_input, sizeof(ed->mini_input), "%.511s", initial ? initial : "");
    ed->mini_cursor     = strlen(ed->mini_input);
    ed->mini_select_all = false;
    if (bred_bagit_is_minibuffer_mode(mode))
        bred_bagit_minibuffer_populate_candidates(ed);
    else if (bred_bible_is_minibuffer_mode(mode))
        bred_bible_minibuffer_populate_candidates(ed);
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
        bred_minibuffer_push_candidate(ed, cand);
    }
    closedir(d);
}

static bool bred_prompt_push_candidates(BredEditor* ed, const KmHostValue* list, const char* prefix) {
    if (list->kind != KM_HOST_LIST)
        return false;
    for (size_t i = 0; i < list->as.list.count; ++i) {
        const KmHostValue* item = &list->as.list.items[i];
        if ((item->kind != KM_HOST_STRING && item->kind != KM_HOST_SYMBOL) || !item->as.string)
            return false;
        if (strncmp(item->as.string, prefix, strlen(prefix)) == 0)
            bred_minibuffer_push_candidate(ed, item->as.string);
    }
    return true;
}

/* A list is filtered by prefix. A procedure does its own matching, so its results are kept as they are. */
static void bred_prompt_complete(BredEditor* ed) {
    if (ed->prompt.style == BRED_PROMPT_FILE) {
        bred_mb_complete_paths(ed, ed->mini_input);
        return;
    }
    if (ed->prompt.candidates.kind != KM_HOST_PROC) {
        (void)bred_prompt_push_candidates(ed, &ed->prompt.candidates, ed->mini_input);
        return;
    }
    const uint64_t serial = ed->prompt.serial;
    KmHostValue    input  = km_host_string_dup(ed->mini_input);
    KmHostValue    found  = km_host_nil();
    const bool     ok     = bred_prompt_call(ed, &ed->prompt, &ed->prompt.candidates, &input, &found);
    /* The procedure runs arbitrary code, which may have closed or replaced this prompt. */
    if (ok && ed->prompt.serial == serial && !bred_prompt_push_candidates(ed, &found, "")) {
        bred_minibuffer_clear_candidates(ed);
        snprintf(ed->echo, sizeof(ed->echo), "Prompt error: candidate procedure must return a list of strings");
        bred_editor_log(ed, ed->echo);
        ed->bell_triggered = true;
    }
    km_host_value_free(&found);
    km_host_value_free(&input);
}

bool bred_minibuffer_complete(BredEditor* ed) {
    if (!ed || ed->mini_mode == BRED_MINI_NONE)
        return false;
    ed->mini_select_all = false;

    if (bred_mini_is_fuzzy_popup(ed->mini_mode)) {
        if (ed->mini_cand_count == 0)
            return false;
        if (ed->mini_cand_cycled) {
            ed->mini_cand_index = (ed->mini_cand_index + 1u) % ed->mini_cand_count;
        } else {
            ed->mini_cand_cycled = true;
        }
        return true;
    }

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
                bred_minibuffer_push_candidate(ed, ed->cmds[i].name);
            }
        }
    } else if (ed->mini_mode == BRED_MINI_SWITCH_BUFFER || ed->mini_mode == BRED_MINI_KILL_BUFFER) {
        for (size_t i = 0; i < ed->buffer_count; ++i) {
            if (strncmp(ed->buffers[i].name, pfx, plen) == 0) {
                bred_minibuffer_push_candidate(ed, ed->buffers[i].name);
            }
        }
    } else if (ed->mini_mode == BRED_MINI_FIND_FILE || ed->mini_mode == BRED_MINI_WRITE_FILE ||
               ed->mini_mode == BRED_MINI_LOAD_FILE || ed->mini_mode == BRED_MINI_DIRED ||
               ed->mini_mode == BRED_MINI_COMPILE_DIR || ed->mini_mode == BRED_MINI_PROJECT_TRANSIENT_DIR ||
               ed->mini_mode == BRED_MINI_DBG_LAUNCH || ed->mini_mode == BRED_MINI_BIBLE_LOAD_LOCAL) {
        bred_mb_complete_paths(ed, pfx);
    } else if (bred_bible_is_minibuffer_mode(ed->mini_mode)) {
        bred_bible_minibuffer_complete(ed);
    } else if (ed->mini_mode == BRED_MINI_SCHEME) {
        bred_prompt_complete(ed);
    } else if (ed->mini_mode == BRED_MINI_EXT_LOAD || ed->mini_mode == BRED_MINI_EXT_RELOAD ||
               ed->mini_mode == BRED_MINI_EXT_UNLOAD) {
        bred_ext_complete(ed, pfx);
    }

    if (ed->mini_cand_count == 0)
        return false;

    if (ed->mini_mode != BRED_MINI_SCHEME || ed->prompt.style == BRED_PROMPT_FILE)
        qsort(ed->mini_candidates, ed->mini_cand_count, sizeof(char*), bred_mb_cmp_str);

    size_t lcp = strlen(ed->mini_candidates[0]);
    for (size_t i = 1; i < ed->mini_cand_count; ++i) {
        size_t j = 0;
        while (j < lcp && ed->mini_candidates[0][j] == ed->mini_candidates[i][j]) {
            j++;
        }
        lcp = j;
    }
    while (lcp > 0 && ((unsigned char)ed->mini_candidates[0][lcp] & 0xC0u) == 0x80u)
        lcp--; /* never stop inside a character */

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
    size_t saved_cand_index      = ed->mini_cand_index;
    char   chosen[BRED_PATH_CAP] = {};
    if (mode == BRED_MINI_PROJECT_FIND_FILE && ed->mini_cand_count > 0) {
        size_t ci = saved_cand_index < ed->mini_cand_count ? saved_cand_index : 0u;
        snprintf(chosen, sizeof(chosen), "%.511s", ed->mini_candidates[ci]);
    }
    if (mode == BRED_MINI_SCHEME) {
        BredMiniHistory* h = bred_prompt_history(ed, ed->prompt.history);
        if (h)
            bred_mini_history_add(h, arg);
    } else {
        bred_minibuffer_history_push(ed, mode, arg);
    }

    ed->mini_mode       = BRED_MINI_NONE;
    ed->mini_input[0]   = '\0';
    ed->mini_cursor     = 0;
    ed->mini_select_all = false;

    if (mode == BRED_MINI_XREF_SELECT) {
        bred_minibuffer_clear_candidates(ed);
        bred_xref_select_current(ed);
        return;
    }
    if (mode == BRED_MINI_IMENU) {
        bred_minibuffer_clear_candidates(ed);
        bred_imenu_select_current(ed);
        return;
    }
    if (mode == BRED_MINI_MAKE_TARGET) {
        bool set_compile = ed->make_picker_set_compile;
        bred_minibuffer_clear_candidates(ed);
        bred_make_picker_select_index(ed, saved_cand_index, set_compile);
        return;
    }

    bred_minibuffer_clear_candidates(ed);

    if (mode == BRED_MINI_SCHEME) {
        (void)bred_prompt_accept_text(ed, arg);
    } else if (mode == BRED_MINI_MX) {
        ed->kmacro_from_mx = true;
        bred_editor_exec_command(ed, arg);
        ed->kmacro_from_mx = false;
    } else if (mode == BRED_MINI_DIRED) {
        bred_dired_open(ed, arg);
    } else if (mode == BRED_MINI_DIRED_MKDIR) {
        bred_dired_create_dir(ed, arg);
    } else if (mode == BRED_MINI_PROJECT_FIND_FILE) {
        const char* pick                = chosen[0] ? chosen : (arg[0] ? arg : nullptr);
        char        full[BRED_PATH_CAP] = {};
        if (pick) {
            if (pick[0] == '/' || !ed->project_active_root[0]) {
                snprintf(full, sizeof(full), "%.511s", pick);
            } else {
                bred_project_path_join(ed->project_active_root, pick, full, sizeof(full));
            }
        }
        bred_project_find_file_clear(ed);
        if (full[0]) {
            bred_editor_open_file(ed, full);
        } else {
            snprintf(ed->echo, sizeof(ed->echo), "No matching project file");
            ed->bell_triggered = true;
        }
    } else if (mode == BRED_MINI_GREP) {
        bred_project_grep(ed, arg, nullptr);
    } else if (mode == BRED_MINI_GREP_REGEXP) {
        bred_project_grep_regexp(ed, arg, nullptr);
    } else if (mode == BRED_MINI_COMPILE_DIR) {
        if (!arg[0]) {
            ed->compile_pending_dir[0] = '\0';
        } else {
            char        norm[BRED_PATH_CAP] = {};
            struct stat st                  = {};
            if (!bred_project_normalize_path(arg, norm, sizeof(norm)) || stat(norm, &st) != 0 ||
                !S_ISDIR(st.st_mode)) {
                snprintf(ed->echo, sizeof(ed->echo), "Not a directory: %.180s", arg);
                ed->bell_triggered = true;
                return;
            }
            snprintf(ed->compile_pending_dir, sizeof(ed->compile_pending_dir), "%.511s", norm);
        }
        bred_minibuffer_open(ed, BRED_MINI_COMPILE, ed->last_compile_cmd);
    } else if (mode == BRED_MINI_COMPILE) {
        char dir[BRED_PATH_CAP] = {};
        snprintf(dir, sizeof(dir), "%.511s", ed->compile_pending_dir);
        ed->compile_pending_dir[0] = '\0';
        if (!arg[0]) {
            snprintf(ed->echo, sizeof(ed->echo), "Compile command is empty");
            ed->bell_triggered = true;
            return;
        }
        if (!ed->compile_save_all && ed->compile_prompt_save && bred_project_has_modified_buffers(ed)) {
            snprintf(ed->compile_pending_cmd, sizeof(ed->compile_pending_cmd), "%.511s", arg);
            snprintf(ed->compile_pending_dir, sizeof(ed->compile_pending_dir), "%.511s", dir);
            bred_minibuffer_open(ed, BRED_MINI_CONFIRM_COMPILE_SAVE, "");
            return;
        }
        bred_project_compile_start(ed, arg, dir[0] ? dir : nullptr);
    } else if (mode == BRED_MINI_MAKE_VAR) {
        bred_make_set_var_expr(ed, arg);
    } else if (mode == BRED_MINI_PROJECT_TRANSIENT_DIR) {
        bred_project_set_transient_dir(ed, arg);
    } else if (bred_bagit_is_minibuffer_mode(mode)) {
        bred_bagit_minibuffer_submit(ed, mode, arg);
    } else if (bred_bible_is_minibuffer_mode(mode)) {
        bred_bible_minibuffer_submit(ed, mode, arg);
    } else if (mode == BRED_MINI_ASYNC_SHELL) {
        bred_shell_exec_async(ed, arg, "*async-shell*", nullptr);
    } else if (mode == BRED_MINI_STRING_RECTANGLE) {
        bred_rect_string_apply(ed, arg);
    } else if (mode == BRED_MINI_OCCUR) {
        snprintf(ed->last_occur_query, sizeof(ed->last_occur_query), "%.511s", arg);
        bred_occur_run(ed, arg);
    } else if (mode == BRED_MINI_REGEX_OCCUR) {
        if (!arg[0]) {
            snprintf(ed->echo, sizeof(ed->echo), "Regex occur pattern is empty");
            ed->bell_triggered = true;
            return;
        }
        snprintf(ed->last_regex_occur_query, sizeof(ed->last_regex_occur_query), "%.511s", arg);
        char   expr[BRED_PATH_CAP * 2u + 64u] = {};
        size_t pos                            = 0;
        int    hdr                            = snprintf(expr, sizeof(expr), "(bred/regex-occur! \"");
        if (hdr > 0)
            pos = (size_t)hdr;
        for (size_t i = 0; arg[i] && pos + 3u < sizeof(expr); ++i) {
            if (arg[i] == '\\' || arg[i] == '"') {
                expr[pos++] = '\\';
            }
            expr[pos++] = arg[i];
        }
        snprintf(expr + pos, sizeof(expr) - pos, "\")");
        char out[256] = {};
        bred_editor_eval_cstr(ed, expr, out, sizeof(out));
    } else if (mode == BRED_MINI_SWITCH_BUFFER && arg[0]) {
        size_t bi = bred_editor_find_or_create_buffer(ed, arg);
        if (bi != BRED_INVALID_IDX) {
            bred_editor_switch_to_buffer_idx(ed, bi);
            snprintf(ed->echo, sizeof(ed->echo), "Buffer: %.200s", ed->buffers[bi].name);
        }
    } else if (mode == BRED_MINI_FIND_FILE && arg[0]) {
        bred_editor_open_file(ed, arg);
    } else if (mode == BRED_MINI_LOAD_FILE && arg[0]) {
        char err[256] = {0};
        if (bred_scheme_load_file(ed, arg, err, sizeof(err))) {
            snprintf(ed->echo, sizeof(ed->echo), "Loaded %.200s", arg);
        } else {
            ed->bell_triggered = true;
        }
    } else if ((mode == BRED_MINI_EXT_LOAD || mode == BRED_MINI_EXT_RELOAD || mode == BRED_MINI_EXT_UNLOAD) &&
               arg[0]) {
        char        err[256] = {0};
        const bool  ok       = mode == BRED_MINI_EXT_LOAD     ? bred_ext_load(ed, arg, err, sizeof(err))
                               : mode == BRED_MINI_EXT_RELOAD ? bred_ext_reload(ed, arg, err, sizeof(err))
                                                              : bred_ext_unload(ed, arg, err, sizeof(err));
        const char* verb     = mode == BRED_MINI_EXT_LOAD     ? "Loaded"
                               : mode == BRED_MINI_EXT_RELOAD ? "Reloaded"
                                                              : "Unloaded";
        if (ok) {
            snprintf(ed->echo, sizeof(ed->echo), "%s extension %.200s", verb, arg);
        } else {
            snprintf(ed->echo, sizeof(ed->echo), "Extension error: %.200s", err);
            ed->bell_triggered = true;
        }
    } else if (mode == BRED_MINI_EVAL_EXPR && arg[0]) {
        if (!bred_editor_eval_cstr(ed, arg, nullptr, 0u))
            ed->bell_triggered = true;
    } else if (mode == BRED_MINI_WRITE_FILE && arg[0]) {
        if (!bred_editor_save_active_buffer(ed, arg)) {
            snprintf(ed->echo, sizeof(ed->echo), "Failed to write %.200s", arg);
            ed->bell_triggered = true;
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
            ed->bell_triggered = true;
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
    } else if (mode == BRED_MINI_GOTO_LINE && arg[0]) {
        BredPane*   ap  = bred_editor_active_pane(ed);
        BredBuffer* buf = bred_editor_active_buffer(ed);
        if (ap && buf && buf->line_count > 0) {
            size_t target = (size_t)strtoul(arg, nullptr, 10);
            if (target > 0)
                target--;
            if (target >= buf->line_count)
                target = buf->line_count - 1u;
            ap->cursor_line           = target;
            ap->cursor_col            = 0;
            ap->goal_col              = 0;
            ap->ensure_cursor_visible = true;
            bred_editor_load_pane_cursor(ed);
            if (!bred_project_echo_diagnostic_at_point(ed))
                snprintf(ed->echo, sizeof(ed->echo), "Line %zu", target + 1u);
        }
    } else if (mode == BRED_MINI_QREPL_FROM) {
        if (!arg[0]) {
            snprintf(ed->echo, sizeof(ed->echo), "Quit");
            return;
        }
        snprintf(ed->qrepl_from, sizeof(ed->qrepl_from), "%.511s", arg);
        bred_minibuffer_open(ed, BRED_MINI_QREPL_TO, "");
    } else if (mode == BRED_MINI_QREPL_TO) {
        snprintf(ed->qrepl_to, sizeof(ed->qrepl_to), "%.511s", arg);
        ed->qrepl_replaced_count = 0;
        BredPane* ap             = bred_editor_active_pane(ed);
        size_t    fl             = ap ? ap->cursor_line : 0;
        size_t    fc             = ap ? ap->cursor_col : 0;
        if (!bred_search_run_impl(ed, ed->qrepl_from, ed->qrepl_regex, fl, fc, true, true, false, false)) {
            if (ed->isearch_error)
                snprintf(ed->echo, sizeof(ed->echo), "Invalid regexp: %.120s", ed->qrepl_from);
            else
                snprintf(ed->echo, sizeof(ed->echo), "Replaced 0 occurrences");
            return;
        }
        bred_minibuffer_open(ed, BRED_MINI_QREPL_ACT, "");
    } else if (mode == BRED_MINI_DBG_LAUNCH && arg[0]) {
        BredDbgState*       dbg = bred_dbg_ensure(ed);
        BredDbgLaunchConfig cfg = {.backend = BRED_DBG_BACKEND_AUTO};
        bool                hit = false;
        if (dbg) {
            for (size_t i = 0; i < dbg->saved_target_count; ++i) {
                if (dbg->saved_target_names[i] && strcmp(dbg->saved_target_names[i], arg) == 0) {
                    cfg = dbg->saved_targets[i];
                    hit = true;
                    break;
                }
            }
        }
        if (!hit) {
            const char* sp = strchr(arg, ' ');
            if (sp) {
                size_t plen = (size_t)(sp - arg);
                if (plen >= sizeof(cfg.program))
                    plen = sizeof(cfg.program) - 1u;
                memcpy(cfg.program, arg, plen);
                cfg.program[plen] = '\0';
                while (*sp == ' ')
                    sp++;
                snprintf(cfg.args, sizeof(cfg.args), "%.511s", sp);
            } else {
                snprintf(cfg.program, sizeof(cfg.program), "%.511s", arg);
            }
        }
        if (!bred_dbg_launch(ed, &cfg))
            ed->bell_triggered = true;
    } else if (mode == BRED_MINI_DBG_ATTACH && arg[0]) {
        int64_t pid = strtoll(arg, nullptr, 10);
        if (pid > 0) {
            BredDbgLaunchConfig cfg = {.backend = BRED_DBG_BACKEND_AUTO, .attach_pid = pid};
            if (!bred_dbg_attach(ed, &cfg))
                ed->bell_triggered = true;
        } else {
            snprintf(ed->echo, sizeof(ed->echo), "Invalid PID: %.120s", arg);
            ed->bell_triggered = true;
        }
    } else if (mode == BRED_MINI_DBG_BP_COND) {
        const char* cond      = arg;
        bool        is_scheme = false;
        if (strncmp(cond, "scm:", 4) == 0) {
            is_scheme = true;
            cond += 4;
        } else if (strncmp(cond, "scheme:", 7) == 0) {
            is_scheme = true;
            cond += 7;
        }
        while (*cond == ' ')
            cond++;
        if (bred_dbg_set_breakpoint_condition(ed, ed->dbg_cond_bp_id, cond, is_scheme)) {
            snprintf(ed->echo,
                     sizeof(ed->echo),
                     cond[0] ? "BP #%u %scondition set" : "BP #%u condition cleared",
                     ed->dbg_cond_bp_id,
                     is_scheme ? "Scheme " : "");
        }
    } else if (mode == BRED_MINI_DBG_WATCH && arg[0]) {
        uint32_t wid = bred_dbg_add_watch(ed, BRED_DBG_WATCH_NATIVE, arg);
        snprintf(ed->echo, sizeof(ed->echo), "Added watch #%u: %.160s", wid, arg);
    } else if (mode == BRED_MINI_DBG_SCHEME_WATCH && arg[0]) {
        uint32_t wid = bred_dbg_add_watch(ed, BRED_DBG_WATCH_SCHEME, arg);
        snprintf(ed->echo, sizeof(ed->echo), "Added Scheme watch #%u: %.160s", wid, arg);
    } else if (mode == BRED_MINI_DBG_EVAL && arg[0]) {
        char val[BRED_DBG_VALUE_CAP]  = {0};
        char type[BRED_DBG_SHORT_CAP] = {0};
        char err[BRED_DBG_MSG_CAP]    = {0};
        if (strncmp(arg, "scm:", 4) == 0 || arg[0] == '(') {
            const char* expr = (strncmp(arg, "scm:", 4) == 0) ? (arg + 4) : arg;
            while (*expr == ' ')
                expr++;
            if (bred_dbg_eval_scheme_expr(ed, expr, val, sizeof(val), err, sizeof(err)))
                snprintf(ed->echo, sizeof(ed->echo), "[SCM] => %.220s", val);
            else
                snprintf(ed->echo, sizeof(ed->echo), "[SCM] error: %.200s", err[0] ? err : "failed");
        } else {
            if (bred_dbg_eval_native(ed, arg, val, sizeof(val), type, sizeof(type), err, sizeof(err)))
                snprintf(ed->echo, sizeof(ed->echo), "=> %.220s", val);
            else
                snprintf(ed->echo, sizeof(ed->echo), "Eval error: %.200s", err[0] ? err : "failed");
        }
    } else if (mode == BRED_MINI_DBG_MEM_ADDR && arg[0]) {
        BredDbgState* dbg = bred_dbg_ensure(ed);
        if (bred_dbg_read_memory(ed, arg, 128u)) {
            if (dbg) {
                dbg->sidebar_tab     = BRED_DBG_TAB_MEM;
                dbg->sidebar_visible = true;
                bred_editor_ensure_layout(ed);
            }
            snprintf(ed->echo, sizeof(ed->echo), "Memory @ %.120s", arg);
        } else {
            snprintf(ed->echo, sizeof(ed->echo), "Memory read failed for %.120s", arg);
        }
    } else if (mode == BRED_MINI_DBG_PAIR_ARRAY && arg[0]) {
        const char* p = arg;
        while (*p && isspace((unsigned char)*p))
            p++;
        const char* sp = p;
        while (*sp && !isspace((unsigned char)*sp))
            sp++;
        size_t plen = (size_t)(sp - p);
        while (*sp && isspace((unsigned char)*sp))
            sp++;
        if (plen == 0u || !*sp) {
            snprintf(ed->echo, sizeof(ed->echo), "Expected: <ptr_expr> <len_expr> (or <Type:ptr_field> <len_field>)");
            ed->bell_triggered = true;
        } else {
            char first[BRED_DBG_VALUE_CAP];
            if (plen >= sizeof(first))
                plen = sizeof(first) - 1u;
            memcpy(first, p, plen);
            first[plen]     = '\0';
            const char* col = strchr(first, ':');
            if (col && col != first && col[1]) {
                char   stype[BRED_DBG_SHORT_CAP];
                size_t tlen = (size_t)(col - first);
                if (tlen >= sizeof(stype))
                    tlen = sizeof(stype) - 1u;
                memcpy(stype, first, tlen);
                stype[tlen] = '\0';
                uint32_t id = bred_dbg_pair_array_fields(ed, stype, col + 1, sp);
                snprintf(
                    ed->echo, sizeof(ed->echo), "Paired %.64s.%.64s with %.64s (rule #%u)", stype, col + 1, sp, id);
            } else {
                uint32_t id = bred_dbg_pair_array_expr(ed, first, sp, "");
                snprintf(ed->echo, sizeof(ed->echo), "Paired %.100s with %.100s (rule #%u)", first, sp, id);
            }
        }
    } else if (mode == BRED_MINI_DBG_GOTO_INDEX && arg[0]) {
        BredDbgState* dbg = bred_dbg_ensure(ed);
        char*         end = nullptr;
        long long     idx = strtoll(arg, &end, 10);
        if (!dbg || !end || end == arg || idx < 0) {
            snprintf(ed->echo, sizeof(ed->echo), "Invalid array index: %.120s", arg);
            ed->bell_triggered = true;
        } else {
            BredDbgVar* v = bred_dbg_find_var_by_path(dbg, dbg->goto_index_var_path);
            if (v && bred_dbg_var_set_page(ed, v, (size_t)idx)) {
                snprintf(ed->echo, sizeof(ed->echo), "Showing %.100s from [%zu]", v->name, v->page_offset);
            } else {
                snprintf(ed->echo, sizeof(ed->echo), "Could not jump to index %lld", idx);
            }
        }
    } else if (mode == BRED_MINI_DBG_PAGE_SIZE && arg[0]) {
        char*     end = nullptr;
        long long sz  = strtoll(arg, &end, 10);
        if (!end || end == arg || sz <= 0) {
            snprintf(ed->echo, sizeof(ed->echo), "Invalid page size: %.120s", arg);
            ed->bell_triggered = true;
        } else {
            bred_dbg_set_page_size(ed, (size_t)sz);
        }
    }
}

static bool
bred_replace_current_match(BredEditor* ed, BredBuffer* buf, size_t ml, size_t mc, size_t mlen, SummaRegex* re) {
    if (!ed->qrepl_regex || !re) {
        size_t tlen = strlen(ed->qrepl_to);
        return bred_buffer_replace_range(buf, ml, mc, ml, mc + mlen, ed->qrepl_to, tlen, true);
    }
    if (ml >= buf->line_count)
        return false;
    const BredLine* ln = &buf->lines[ml];
    SummaRegexMatch rm = {0};
    if (!summa_regex_find_at(re, ln->text, ln->len, mc, nullptr, 0, &rm) || !rm.matched || rm.start != mc)
        return false;
    size_t gs[10] = {0}, ge[10] = {0};
    for (size_t g = 0; g < rm.group_count && g < 10u; ++g) {
        if (rm.groups[g].matched) {
            gs[g] = rm.groups[g].start;
            ge[g] = rm.groups[g].end;
        }
    }
    char   exp[BRED_PATH_CAP * 2u] = {};
    size_t elen                    = bred_project_expand_capture(
        ln->text, rm.start, rm.end, gs, ge, (uint32_t)rm.group_count, ed->qrepl_to, exp, sizeof(exp));
    return bred_buffer_replace_range(buf, ml, rm.start, ml, rm.end, exp, elen, true);
}

static bool bred_handle_qrepl_act(BredEditor* ed, const KmInputState* input, bool ctrl) {
    if (input->keys_pressed[KM_KEY_ESCAPE] || (ctrl && input->keys_pressed['g']) ||
        input->keys_pressed[KM_KEY_ENTER] || input->keys_pressed['q'] ||
        (input->text_len > 0 && input->text_input[0] == 'q')) {
        ed->mini_mode = BRED_MINI_NONE;
        snprintf(ed->echo, sizeof(ed->echo), "Replaced %zu occurrences", ed->qrepl_replaced_count);
        return true;
    }

    char act = 0;
    if (input->text_len > 0)
        act = input->text_input[0];
    else if (input->keys_pressed[' '])
        act = 'y';
    else if (input->keys_pressed['y'])
        act = 'y';
    else if (input->keys_pressed['n'] || input->keys_pressed[KM_KEY_BACKSPACE])
        act = 'n';
    else if (input->keys_pressed['!'])
        act = '!';

    if (!act)
        return true;

    BredBuffer* buf = bred_editor_active_buffer(ed);
    BredPane*   ap  = bred_editor_active_pane(ed);
    if (!buf || buf->read_only) {
        ed->mini_mode = BRED_MINI_NONE;
        snprintf(ed->echo, sizeof(ed->echo), "Buffer is read-only");
        return true;
    }

    SummaRegex* re = nullptr;
    if (ed->qrepl_regex) {
        uint32_t rflags = bred_has_upper(ed->qrepl_from) ? 0u : SUMMA_REGEX_ICASE;
        re              = summa_regex_compile(ed->qrepl_from, rflags, nullptr);
    }

    if (act == 'y' || act == ' ') {
        size_t ml   = ed->isearch_match_line;
        size_t mc   = ed->isearch_match_col;
        size_t mlen = ed->isearch_regex || ed->qrepl_regex ? ed->isearch_match_len : strlen(ed->qrepl_from);
        if (bred_replace_current_match(ed, buf, ml, mc, mlen, re)) {
            ed->qrepl_replaced_count++;
            if (ap) {
                ap->cursor_line           = buf->cursor_line;
                ap->cursor_col            = buf->cursor_col;
                ap->goal_col              = ap->cursor_col;
                ap->ensure_cursor_visible = true;
                bred_pane_clamp_cursor(buf, ap);
                bred_editor_load_pane_cursor(ed);
            }
        }
        size_t next_line = buf->cursor_line;
        size_t next_col  = (mlen == 0) ? (buf->cursor_col + 1u) : buf->cursor_col;
        if (!bred_search_run_impl(
                ed, ed->qrepl_from, ed->qrepl_regex, next_line, next_col, true, true, false, false)) {
            ed->mini_mode = BRED_MINI_NONE;
            snprintf(ed->echo, sizeof(ed->echo), "Replaced %zu occurrences", ed->qrepl_replaced_count);
        }
    } else if (act == 'n') {
        size_t ml   = ed->isearch_match_line;
        size_t mc   = ed->isearch_match_col;
        size_t mlen = ed->qrepl_regex ? ed->isearch_match_len : strlen(ed->qrepl_from);
        size_t step = mlen > 0 ? mlen : 1u;
        if (!bred_search_run_impl(ed, ed->qrepl_from, ed->qrepl_regex, ml, mc + step, true, true, false, false)) {
            ed->mini_mode = BRED_MINI_NONE;
            snprintf(ed->echo, sizeof(ed->echo), "Replaced %zu occurrences", ed->qrepl_replaced_count);
        }
    } else if (act == '!') {
        bred_buffer_undo_begin_group(buf);
        for (;;) {
            size_t ml   = ed->isearch_match_line;
            size_t mc   = ed->isearch_match_col;
            size_t mlen = ed->qrepl_regex ? ed->isearch_match_len : strlen(ed->qrepl_from);
            if (!bred_replace_current_match(ed, buf, ml, mc, mlen, re))
                break;
            ed->qrepl_replaced_count++;
            if (ap) {
                ap->cursor_line           = buf->cursor_line;
                ap->cursor_col            = buf->cursor_col;
                ap->goal_col              = ap->cursor_col;
                ap->ensure_cursor_visible = true;
                bred_pane_clamp_cursor(buf, ap);
                bred_editor_load_pane_cursor(ed);
            }
            size_t next_col = (mlen == 0) ? (buf->cursor_col + 1u) : buf->cursor_col;
            if (!bred_search_run_impl(
                    ed, ed->qrepl_from, ed->qrepl_regex, buf->cursor_line, next_col, true, true, false, false))
                break;
        }
        bred_buffer_undo_end_group(buf);
        ed->mini_mode = BRED_MINI_NONE;
        snprintf(ed->echo, sizeof(ed->echo), "Replaced %zu occurrences", ed->qrepl_replaced_count);
    }
    if (re)
        summa_regex_free(re);
    return true;
}

static bool bred_has_printable_input(const KmInputState* input) {
    if (!input)
        return false;
    for (size_t i = 0; i < input->text_len; ++i) {
        unsigned char ch = (unsigned char)input->text_input[i];
        if (ch >= 32 && ch < 127)
            return true;
    }
    return false;
}

static bool bred_mb_paste_clipboard(BredEditor* ed) {
    if (!ed)
        return false;
    char*       clip = ed->engine ? km_engine_clipboard_get(ed->engine) : nullptr;
    const char* src  = (clip && clip[0] != '\0') ? clip : bred_editor_kill_newest(ed);
    if (!src || !*src) {
        free(clip);
        return false;
    }

    bool changed = false;
    if (ed->mini_select_all) {
        if (ed->mini_input[0] != '\0')
            changed = true;
        ed->mini_input[0]   = '\0';
        ed->mini_cursor     = 0;
        ed->mini_select_all = false;
    }

    size_t len = strlen(ed->mini_input);
    if (ed->mini_cursor > len)
        ed->mini_cursor = len;

    bool pasted_any = false;
    for (const char* p = src; *p && len + 1u < sizeof(ed->mini_input); ++p) {
        unsigned char ch = (unsigned char)*p;
        if (ch == '\r' || ch == '\n') {
            if (!pasted_any)
                continue;
            break;
        }
        if (ch == '\t')
            ch = ' ';
        if (ch >= 32 && ch < 127) {
            memmove(
                ed->mini_input + ed->mini_cursor + 1u, ed->mini_input + ed->mini_cursor, len - ed->mini_cursor + 1u);
            ed->mini_input[ed->mini_cursor++] = (char)ch;
            len++;
            changed    = true;
            pasted_any = true;
        }
    }
    free(clip);
    return changed;
}

static bool bred_mb_is_copy_key(const KmInputState* input, bool ctrl, bool alt, bool shift, bool gui) {
    bool key_c = input->keys_pressed['c'] || input->keys_pressed['C'];
    return ((gui && !ctrl && !alt) || (ctrl && shift && !gui && !alt)) && key_c;
}

static bool bred_mb_is_paste_key(const KmInputState* input, bool ctrl, bool alt, bool shift, bool gui) {
    bool key_v = input->keys_pressed['v'] || input->keys_pressed['V'];
    return ((gui && !ctrl && !alt) || (ctrl && shift && !gui && !alt)) && key_v;
}

static bool bred_handle_isearch(BredEditor* ed, const KmInputState* input, bool ctrl, bool alt, bool gui) {
    bool      shift = (input->mods & KM_MOD_SHIFT) != 0;
    BredPane* ap    = bred_editor_active_pane(ed);
    if (input->keys_pressed[KM_KEY_ESCAPE] || (ctrl && input->keys_pressed['g'])) {
        if (ap) {
            ap->cursor_line           = ed->isearch_orig_line;
            ap->cursor_col            = ed->isearch_orig_col;
            ap->goal_col              = ap->cursor_col;
            ap->scroll_line           = ed->isearch_orig_scroll_line;
            ap->scroll_col            = ed->isearch_orig_scroll_col;
            ap->ensure_cursor_visible = false;
            bred_editor_load_pane_cursor(ed);
        }
        ed->mini_mode       = BRED_MINI_NONE;
        ed->mini_input[0]   = '\0';
        ed->mini_cursor     = 0;
        ed->mini_select_all = false;
        snprintf(ed->echo, sizeof(ed->echo), "Quit");
        return true;
    }

    if (input->keys_pressed[KM_KEY_ENTER]) {
        if (ed->mini_input[0])
            snprintf(ed->last_search, sizeof(ed->last_search), "%.511s", ed->mini_input);
        ed->mini_mode       = BRED_MINI_NONE;
        ed->mini_input[0]   = '\0';
        ed->mini_cursor     = 0;
        ed->mini_select_all = false;
        return true;
    }

    if ((ctrl && input->keys_pressed['s']) || (gui && input->keys_pressed['f'])) {
        ed->mini_mode       = BRED_MINI_ISEARCH_FWD;
        ed->mini_select_all = false;
        if (!ed->mini_input[0] && ed->last_search[0]) {
            snprintf(ed->mini_input, sizeof(ed->mini_input), "%.511s", ed->last_search);
            ed->mini_cursor = strlen(ed->mini_input);
            bred_search_run(ed, ed->mini_input, ed->isearch_orig_line, ed->isearch_orig_col, true, true, true, true);
        } else if (ed->mini_input[0]) {
            size_t fl = ed->isearch_found ? ed->isearch_match_line : (ap ? ap->cursor_line : 0);
            size_t fc = ed->isearch_found ? (ed->isearch_match_col + 1u) : (ap ? ap->cursor_col : 0);
            bred_search_run(ed, ed->mini_input, fl, fc, true, true, true, true);
        }
        return true;
    }
    if (ctrl && input->keys_pressed['r']) {
        ed->mini_mode       = BRED_MINI_ISEARCH_BWD;
        ed->mini_select_all = false;
        if (!ed->mini_input[0] && ed->last_search[0]) {
            snprintf(ed->mini_input, sizeof(ed->mini_input), "%.511s", ed->last_search);
            ed->mini_cursor = strlen(ed->mini_input);
            bred_search_run(ed, ed->mini_input, ed->isearch_orig_line, ed->isearch_orig_col, false, true, true, false);
        } else if (ed->mini_input[0]) {
            size_t fl = ed->isearch_found ? ed->isearch_match_line : (ap ? ap->cursor_line : 0);
            size_t fc = ed->isearch_found ? ed->isearch_match_col : (ap ? ap->cursor_col : 0);
            bred_search_run(ed, ed->mini_input, fl, fc, false, false, true, false);
        }
        return true;
    }

    if (gui && input->keys_pressed['a']) {
        if (ed->mini_input[0] != '\0') {
            ed->mini_select_all = true;
            ed->mini_cursor     = strlen(ed->mini_input);
        }
        return true;
    }
    if (bred_mb_is_copy_key(input, ctrl, alt, shift, gui)) {
        if (ed->mini_input[0] != '\0' && ed->engine)
            km_engine_clipboard_set(ed->engine, ed->mini_input);
        return true;
    }

    bool   fwd     = (ed->mini_mode == BRED_MINI_ISEARCH_FWD);
    bool   changed = false;
    size_t len     = strlen(ed->mini_input);
    if (gui && input->keys_pressed['x']) {
        if (len > 0) {
            if (ed->engine)
                km_engine_clipboard_set(ed->engine, ed->mini_input);
            ed->mini_input[0]   = '\0';
            ed->mini_cursor     = 0;
            ed->mini_select_all = false;
            len                 = 0;
            changed             = true;
        } else {
            return true;
        }
    } else if (bred_mb_is_paste_key(input, ctrl, alt, shift, gui)) {
        if (bred_mb_paste_clipboard(ed)) {
            len     = strlen(ed->mini_input);
            changed = true;
        } else {
            return true;
        }
    }
    if (input->keys_pressed[KM_KEY_BACKSPACE] && len > 0) {
        if (ed->mini_select_all) {
            ed->mini_input[0]   = '\0';
            ed->mini_cursor     = 0;
            ed->mini_select_all = false;
            len                 = 0;
            changed             = true;
        } else {
            len                 = bred_utf8_prev(ed->mini_input, len, len);
            ed->mini_input[len] = '\0';
            ed->mini_cursor     = len;
            changed             = true;
        }
    }
    if (!ctrl && !alt && !gui) {
        if (ed->mini_select_all && bred_has_printable_input(input)) {
            ed->mini_input[0]   = '\0';
            ed->mini_cursor     = 0;
            ed->mini_select_all = false;
            len                 = 0;
            changed             = true;
        }
        for (size_t i = 0; i < input->text_len; ++i) {
            unsigned char ch = (unsigned char)input->text_input[i];
            if (ch >= 32 && ch < 127 && len + 1u < sizeof(ed->mini_input)) {
                ed->mini_input[len++] = (char)ch;
                ed->mini_input[len]   = '\0';
                ed->mini_cursor       = len;
                changed               = true;
            }
        }
    }
    if (changed) {
        if (!ed->mini_input[0]) {
            if (ap) {
                ap->cursor_line           = ed->isearch_orig_line;
                ap->cursor_col            = ed->isearch_orig_col;
                ap->goal_col              = ap->cursor_col;
                ap->ensure_cursor_visible = true;
                bred_editor_load_pane_cursor(ed);
            }
            ed->isearch_found       = false;
            ed->isearch_match_total = 0;
            ed->isearch_match_idx   = 0;
        } else {
            bred_search_run(ed, ed->mini_input, ed->isearch_orig_line, ed->isearch_orig_col, fwd, true, true, fwd);
        }
    }
    return true;
}

static void bred_mb_quit(BredEditor* ed) {
    ed->mini_mode              = BRED_MINI_NONE;
    ed->mini_input[0]          = '\0';
    ed->mini_cursor            = 0;
    ed->mini_select_all        = false;
    ed->compile_pending_cmd[0] = '\0';
    ed->compile_pending_dir[0] = '\0';
    bred_uarg_reset(ed);
    bred_minibuffer_clear_candidates(ed);
    bred_project_find_file_clear(ed);
    bred_make_picker_clear(ed);
    bred_xref_clear_selection(ed);
    if (ed->kmacro_replaying)
        ed->bell_triggered = true;
    snprintf(ed->echo, sizeof(ed->echo), "Quit");
    bred_prompt_canceled(ed);
}

/* 'y' or 'n' when the user answered, else 0. */
static char bred_mb_yes_no(const KmInputState* input) {
    if (input->text_len > 0) {
        const char c = (char)tolower((unsigned char)input->text_input[0]);
        return c == 'y' || c == 'n' ? c : '\0';
    }
    return input->keys_pressed['y'] ? 'y' : input->keys_pressed['n'] ? 'n' : '\0';
}

void bred_minibuffer_handle(BredEditor* ed, const KmInputState* input) {
    bool ctrl  = (input->mods & KM_MOD_CTRL) != 0;
    bool alt   = (input->mods & KM_MOD_ALT) != 0;
    bool shift = (input->mods & KM_MOD_SHIFT) != 0;
    bool gui   = (input->mods & KM_MOD_GUI) != 0;

    if (ed->mini_mode == BRED_MINI_ISEARCH_FWD || ed->mini_mode == BRED_MINI_ISEARCH_BWD) {
        bred_handle_isearch(ed, input, ctrl, alt, gui);
        return;
    }
    if (ed->mini_mode == BRED_MINI_QREPL_ACT) {
        bred_handle_qrepl_act(ed, input, ctrl);
        return;
    }

    if (input->keys_pressed[KM_KEY_ESCAPE] || (ctrl && input->keys_pressed['g'])) {
        bred_mb_quit(ed);
        return;
    }
    if (ed->mini_mode == BRED_MINI_SCHEME && ed->prompt.style == BRED_PROMPT_YES_NO) {
        const char ans = bred_mb_yes_no(input);
        if (ans) {
            const KmHostValue yes = km_host_bool(ans == 'y');
            (void)bred_prompt_accept(ed, &yes);
        }
        return;
    }

    if (ed->mini_mode == BRED_MINI_REG_POINT || ed->mini_mode == BRED_MINI_REG_JUMP ||
        ed->mini_mode == BRED_MINI_REG_COPY || ed->mini_mode == BRED_MINI_REG_INSERT) {
        char reg_key = 0;
        if (!ctrl && !alt && !gui && input->text_len > 0) {
            unsigned char ch = (unsigned char)input->text_input[0];
            if (ch >= 32 && ch < 127)
                reg_key = (char)ch;
        } else if (!ctrl && !alt && !gui) {
            for (int k = 32; k < 127; ++k) {
                if (input->keys_pressed[k]) {
                    reg_key = (char)k;
                    if ((input->mods & KM_MOD_SHIFT) != 0 && reg_key >= 'a' && reg_key <= 'z')
                        reg_key = (char)(reg_key - 'a' + 'A');
                    break;
                }
            }
        }
        if (reg_key != 0) {
            BredMinibufferMode rmode = ed->mini_mode;
            ed->mini_mode            = BRED_MINI_NONE;
            ed->mini_input[0]        = '\0';
            ed->mini_cursor          = 0;
            if (rmode == BRED_MINI_REG_POINT)
                bred_reg_point_to(ed, reg_key);
            else if (rmode == BRED_MINI_REG_JUMP)
                bred_reg_jump_to(ed, reg_key);
            else if (rmode == BRED_MINI_REG_COPY)
                bred_reg_copy_to(ed, reg_key);
            else
                bred_reg_insert(ed, reg_key);
        }
        return;
    }

    if (ed->mini_mode == BRED_MINI_CONFIRM_QUIT || ed->mini_mode == BRED_MINI_CONFIRM_KILL ||
        ed->mini_mode == BRED_MINI_CONFIRM_DIRED_DELETE || ed->mini_mode == BRED_MINI_CONFIRM_COMPILE_SAVE ||
        ed->mini_mode == BRED_MINI_BAGIT_CONFIRM_DISCARD || ed->mini_mode == BRED_MINI_BIBLE_CONFIRM_DOWNLOAD) {
        const char ans = bred_mb_yes_no(input);
        if (ans == 'y') {
            BredMinibufferMode mode = ed->mini_mode;
            ed->mini_mode           = BRED_MINI_NONE;
            if (mode == BRED_MINI_CONFIRM_QUIT) {
                ed->quit_requested = true;
            } else if (mode == BRED_MINI_CONFIRM_DIRED_DELETE) {
                bred_dired_confirm_delete(ed);
            } else if (mode == BRED_MINI_BAGIT_CONFIRM_DISCARD) {
                (void)bred_bagit_confirm_discard(ed);
            } else if (mode == BRED_MINI_BIBLE_CONFIRM_DOWNLOAD) {
                (void)bred_bible_confirm_download(ed);
            } else if (mode == BRED_MINI_CONFIRM_COMPILE_SAVE) {
                char cmd[BRED_PATH_CAP] = {};
                char dir[BRED_PATH_CAP] = {};
                snprintf(cmd, sizeof(cmd), "%.511s", ed->compile_pending_cmd);
                snprintf(dir, sizeof(dir), "%.511s", ed->compile_pending_dir);
                ed->compile_pending_cmd[0] = '\0';
                ed->compile_pending_dir[0] = '\0';
                (void)bred_project_save_modified_buffers(ed);
                bred_project_compile_start(ed, cmd, dir[0] ? dir : nullptr);
            } else if (ed->confirm_buf_idx < ed->buffer_count) {
                char kname[BRED_NAME_CAP];
                snprintf(kname, sizeof(kname), "%.63s", ed->buffers[ed->confirm_buf_idx].name);
                bred_editor_kill_buffer(ed, ed->confirm_buf_idx);
                snprintf(ed->echo, sizeof(ed->echo), "Killed buffer %.200s", kname);
            }
        } else if (ans == 'n') {
            BredMinibufferMode mode  = ed->mini_mode;
            ed->mini_mode            = BRED_MINI_NONE;
            ed->dired_delete_path[0] = '\0';
            ed->dired_delete_is_dir  = false;
            if (mode == BRED_MINI_CONFIRM_COMPILE_SAVE) {
                char cmd[BRED_PATH_CAP] = {};
                char dir[BRED_PATH_CAP] = {};
                snprintf(cmd, sizeof(cmd), "%.511s", ed->compile_pending_cmd);
                snprintf(dir, sizeof(dir), "%.511s", ed->compile_pending_dir);
                ed->compile_pending_cmd[0] = '\0';
                ed->compile_pending_dir[0] = '\0';
                bred_project_compile_start(ed, cmd, dir[0] ? dir : nullptr);
            } else if (mode == BRED_MINI_BIBLE_CONFIRM_DOWNLOAD) {
                bred_bible_cancel_download(ed);
                snprintf(ed->echo, sizeof(ed->echo), "Bible download cancelled");
            } else {
                snprintf(ed->echo, sizeof(ed->echo), "Cancelled");
            }
        }
        return;
    }

    size_t len = strlen(ed->mini_input);
    if (ed->mini_cursor > len)
        ed->mini_cursor = len;

    if (gui && input->keys_pressed['a']) {
        if (len > 0) {
            ed->mini_select_all = true;
            ed->mini_cursor     = len;
        }
        return;
    }
    if (bred_mb_is_copy_key(input, ctrl, alt, shift, gui)) {
        if (len > 0 && ed->engine)
            km_engine_clipboard_set(ed->engine, ed->mini_input);
        return;
    }
    if (gui && input->keys_pressed['x']) {
        if (len > 0) {
            if (ed->engine)
                km_engine_clipboard_set(ed->engine, ed->mini_input);
            ed->mini_input[0]   = '\0';
            ed->mini_cursor     = 0;
            ed->mini_select_all = false;
            bred_mb_on_input_edited(ed);
        }
        return;
    }
    if (bred_mb_is_paste_key(input, ctrl, alt, shift, gui)) {
        if (bred_mb_paste_clipboard(ed))
            bred_mb_on_input_edited(ed);
        return;
    }
    if (gui && input->keys_pressed[KM_KEY_LEFT]) {
        ed->mini_select_all = false;
        ed->mini_cursor     = 0;
        return;
    }
    if (gui && input->keys_pressed[KM_KEY_RIGHT]) {
        ed->mini_select_all = false;
        ed->mini_cursor     = len;
        return;
    }

    if (bred_mini_is_fuzzy_popup(ed->mini_mode)) {
        if (input->keys_pressed[KM_KEY_UP] || (alt && input->keys_pressed['p']) ||
            (ctrl && input->keys_pressed['p'])) {
            if (ed->mini_cand_count > 0) {
                ed->mini_cand_index =
                    (ed->mini_cand_index == 0) ? (ed->mini_cand_count - 1u) : (ed->mini_cand_index - 1u);
            }
            return;
        }
        if (input->keys_pressed[KM_KEY_DOWN] || (alt && input->keys_pressed['n']) ||
            (ctrl && input->keys_pressed['n'])) {
            if (ed->mini_cand_count > 0) {
                ed->mini_cand_index = (ed->mini_cand_index + 1u) % ed->mini_cand_count;
            }
            return;
        }
    }

    if (ed->mini_mode == BRED_MINI_MAKE_TARGET) {
        if ((ctrl && input->keys_pressed['t']) || (alt && input->keys_pressed['f'])) {
            bred_make_picker_cycle_filter(ed);
            return;
        }
        if (alt && input->keys_pressed[KM_KEY_ENTER]) {
            size_t saved_cand_index = ed->mini_cand_index;
            ed->mini_mode           = BRED_MINI_NONE;
            ed->mini_input[0]       = '\0';
            ed->mini_cursor         = 0;
            ed->mini_select_all     = false;
            bred_minibuffer_clear_candidates(ed);
            bred_make_picker_select_index(ed, saved_cand_index, true);
            return;
        }
    }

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
        ed->mini_select_all = false;
        ed->mini_cursor     = 0;
        return;
    }
    if (input->keys_pressed[KM_KEY_END] || (ctrl && input->keys_pressed['e'])) {
        ed->mini_select_all = false;
        ed->mini_cursor     = len;
        return;
    }
    if (input->keys_pressed[KM_KEY_LEFT] || (ctrl && input->keys_pressed['b'])) {
        ed->mini_select_all = false;
        ed->mini_cursor     = bred_utf8_prev(ed->mini_input, len, ed->mini_cursor);
        return;
    }
    if (input->keys_pressed[KM_KEY_RIGHT] || (ctrl && input->keys_pressed['f'])) {
        ed->mini_select_all = false;
        ed->mini_cursor     = bred_utf8_next(ed->mini_input, len, ed->mini_cursor);
        return;
    }
    if (ctrl && input->keys_pressed['k']) {
        ed->mini_select_all             = false;
        ed->mini_input[ed->mini_cursor] = '\0';
        bred_mb_on_input_edited(ed);
        return;
    }
    if (ed->mini_select_all && len > 0 &&
        (input->keys_pressed[KM_KEY_BACKSPACE] || input->keys_pressed[KM_KEY_DELETE] ||
         (ctrl && input->keys_pressed['d']))) {
        ed->mini_input[0]   = '\0';
        ed->mini_cursor     = 0;
        ed->mini_select_all = false;
        len                 = 0;
        bred_mb_on_input_edited(ed);
    } else {
        if (input->keys_pressed[KM_KEY_BACKSPACE] && ed->mini_cursor > 0) {
            const size_t from = bred_utf8_prev(ed->mini_input, len, ed->mini_cursor);
            memmove(ed->mini_input + from, ed->mini_input + ed->mini_cursor, len - ed->mini_cursor + 1u);
            len -= ed->mini_cursor - from;
            ed->mini_cursor = from;
            bred_mb_on_input_edited(ed);
        }
        if ((input->keys_pressed[KM_KEY_DELETE] || (ctrl && input->keys_pressed['d'])) && ed->mini_cursor < len) {
            const size_t next = bred_utf8_next(ed->mini_input, len, ed->mini_cursor);
            memmove(ed->mini_input + ed->mini_cursor, ed->mini_input + next, len - next + 1u);
            len -= next - ed->mini_cursor;
            bred_mb_on_input_edited(ed);
        }
    }

    if (!ctrl && !alt && !gui) {
        if (ed->mini_select_all && bred_has_printable_input(input)) {
            ed->mini_input[0]   = '\0';
            ed->mini_cursor     = 0;
            ed->mini_select_all = false;
            len                 = 0;
            bred_mb_on_input_edited(ed);
        }
        for (size_t i = 0; i < input->text_len; ++i) {
            unsigned char ch = (unsigned char)input->text_input[i];
            if (ch >= 32 && ch < 127 && len + 1u < sizeof(ed->mini_input)) {
                memmove(ed->mini_input + ed->mini_cursor + 1u,
                        ed->mini_input + ed->mini_cursor,
                        len - ed->mini_cursor + 1u);
                ed->mini_input[ed->mini_cursor++] = (char)ch;
                len++;
                bred_mb_on_input_edited(ed);
            }
        }
    }

    if (input->keys_pressed[KM_KEY_ENTER]) {
        bred_mb_submit(ed);
    }
}

bool bred_minibuffer_waiting(const BredEditor* ed) {
    return ed && (ed->mini_mode != BRED_MINI_NONE || ed->describe_key_mode);
}

static bool bred_mini_is_single_key(const BredEditor* ed) {
    switch (ed->mini_mode) {
    case BRED_MINI_SCHEME:
        return ed->prompt.style == BRED_PROMPT_YES_NO;
    case BRED_MINI_QREPL_ACT:
    case BRED_MINI_REG_POINT:
    case BRED_MINI_REG_JUMP:
    case BRED_MINI_REG_COPY:
    case BRED_MINI_REG_INSERT:
    case BRED_MINI_CONFIRM_QUIT:
    case BRED_MINI_CONFIRM_KILL:
    case BRED_MINI_CONFIRM_DIRED_DELETE:
    case BRED_MINI_CONFIRM_COMPILE_SAVE:
    case BRED_MINI_BAGIT_CONFIRM_DISCARD:
    case BRED_MINI_BIBLE_CONFIRM_DOWNLOAD:
        return true;
    default:
        return false;
    }
}

bool bred_minibuffer_answer(BredEditor* ed, const char* text) {
    if (!bred_minibuffer_waiting(ed) || !text || strlen(text) >= sizeof(ed->mini_input))
        return false;

    if (ed->describe_key_mode) {
        BredKeyChord chord = {};
        if (!bred_key_parse_chord(text, &chord)) {
            ed->describe_key_mode = false;
            snprintf(ed->echo, sizeof(ed->echo), "Invalid key chord: %.200s", text);
            ed->bell_triggered = true;
            return true;
        }
        for (uint8_t i = 0; i < chord.len && ed->describe_key_mode; ++i) {
            KmInputState in = {.mods = chord.strokes[i].mods};
            if (chord.strokes[i].key >= 0 && chord.strokes[i].key < KM_KEY_COUNT)
                in.keys_pressed[chord.strokes[i].key] = true;
            bred_editor_update(ed, &in);
        }
        return true;
    }

    if (bred_mini_is_single_key(ed)) {
        const KmInputState in = {.text_input = {text[0]}, .text_len = text[0] ? 1u : 0u};
        bred_minibuffer_handle(ed, &in);
        return true;
    }

    snprintf(ed->mini_input, sizeof(ed->mini_input), "%s", text);
    ed->mini_cursor     = strlen(ed->mini_input);
    ed->mini_select_all = false;

    if (ed->mini_mode == BRED_MINI_ISEARCH_FWD || ed->mini_mode == BRED_MINI_ISEARCH_BWD) {
        const bool fwd = ed->mini_mode == BRED_MINI_ISEARCH_FWD;
        if (!bred_search_run(ed, text, ed->isearch_orig_line, ed->isearch_orig_col, fwd, true, true, fwd)) {
            snprintf(ed->echo, sizeof(ed->echo), "Search failed: %.200s", text);
            ed->bell_triggered = true;
        }
        KmInputState in               = {};
        in.keys_pressed[KM_KEY_ENTER] = true;
        bred_minibuffer_handle(ed, &in);
        return true;
    }

    bred_mb_on_input_edited(ed);
    /* project-find-file reports a miss itself; the other pickers would just close. */
    const bool no_match = bred_mini_is_fuzzy_popup(ed->mini_mode) && ed->mini_cand_count == 0;
    bred_mb_submit(ed);
    if (no_match && !bred_minibuffer_waiting(ed) && !ed->bell_triggered) {
        snprintf(ed->echo, sizeof(ed->echo), "No match for %.200s", text);
        ed->bell_triggered = true;
    }
    return true;
}

void bred_minibuffer_cancel(BredEditor* ed) {
    if (!ed)
        return;
    ed->describe_key_mode = false;
    if (ed->mini_mode != BRED_MINI_NONE) {
        KmInputState in                = {};
        in.keys_pressed[KM_KEY_ESCAPE] = true;
        bred_minibuffer_handle(ed, &in);
    }
    /* An on-cancel procedure may have asked again. */
    ed->mini_mode = BRED_MINI_NONE;
    bred_prompt_release(&ed->prompt);
}

bool bred_editor_exec_command_with_answers(
    BredEditor* ed, const char* cmd_name, const KmHostValue* answers, size_t count, char* err_buf, size_t err_cap) {
    if (!ed || !cmd_name)
        return false;
    if (bred_minibuffer_waiting(ed)) {
        snprintf(err_buf, err_cap, "%.63s: another minibuffer prompt is active", cmd_name);
        return false;
    }
    ed->bell_triggered = false;
    const bool ok      = bred_editor_exec_command(ed, cmd_name);
    bool       usable  = true;
    for (size_t i = 0; usable && i < count && bred_minibuffer_waiting(ed); ++i) {
        const KmHostValue* a    = &answers[i];
        const char*        text = a->kind == KM_HOST_BOOL ? (a->as.boolean ? "y" : "n")
                                                          : (a->kind == KM_HOST_STRING ? a->as.string : nullptr);
        usable                  = bred_minibuffer_answer(ed, text);
    }
    if (!bred_minibuffer_waiting(ed))
        return ok && !ed->bell_triggered;
    char prompt[256] = "Describe key: ";
    if (!ed->describe_key_mode)
        bred_minibuffer_prompt(ed, prompt, sizeof(prompt), nullptr);
    snprintf(err_buf, err_cap, "%.63s: no usable answer for prompt \"%.127s\"", cmd_name, prompt);
    bred_minibuffer_cancel(ed);
    return false;
}
