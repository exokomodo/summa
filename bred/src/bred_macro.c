#include <bred/bred_editor.h>
#include <bred/bred_macro.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ── Keyboard Macros ───────────────────────────────────────────────────────── */

void bred_kmacro_record_input(BredEditor* ed, const KmInputState* input) {
    if (!ed || !input || !ed->kmacro_recording || ed->kmacro_replaying || ed->describe_key_mode)
        return;

    int first_key = -1;
    for (int k = 0; k < KM_KEY_COUNT; ++k) {
        if (input->keys_pressed[k]) {
            first_key = k;
            break;
        }
    }

    size_t tlen = input->text_len;
    if (tlen >= KM_INPUT_TEXT_CAP)
        tlen = KM_INPUT_TEXT_CAP - 1u;

    if (first_key < 0 && tlen == 0)
        return;

    if (ed->kmacro_rec_len == ed->kmacro_rec_cap) {
        size_t next = ed->kmacro_rec_cap ? ed->kmacro_rec_cap * 2u : 64u;
        if (next > (size_t)PTRDIFF_MAX / sizeof(BredMacroEvent))
            return;
        BredMacroEvent* grown = realloc(ed->kmacro_rec, next * sizeof(BredMacroEvent));
        if (!grown)
            return;
        ed->kmacro_rec     = grown;
        ed->kmacro_rec_cap = next;
    }

    BredMacroEvent ev = {
        .key      = first_key,
        .mods     = input->mods,
        .text_len = tlen,
    };
    if (tlen > 0) {
        memcpy(ev.text, input->text_input, tlen);
    }
    ev.text[tlen]                        = '\0';
    ed->kmacro_rec[ed->kmacro_rec_len++] = ev;
}

bool bred_kmacro_start(BredEditor* ed) {
    if (!ed)
        return false;
    if (ed->kmacro_replaying) {
        snprintf(ed->echo, sizeof(ed->echo), "Cannot start keyboard macro during replay");
        ed->bell_triggered = true;
        return false;
    }
    if (ed->kmacro_recording) {
        snprintf(ed->echo, sizeof(ed->echo), "Already defining keyboard macro");
        ed->bell_triggered = true;
        return false;
    }
    ed->kmacro_recording  = true;
    ed->kmacro_rec_len    = 0;
    ed->kmacro_pre_mx_len = 0;
    snprintf(ed->echo, sizeof(ed->echo), "Defining keyboard macro...");
    return true;
}

bool bred_kmacro_end(BredEditor* ed) {
    if (!ed)
        return false;
    if (!ed->kmacro_recording) {
        snprintf(ed->echo, sizeof(ed->echo), "Not defining keyboard macro");
        ed->bell_triggered = true;
        return false;
    }

    if (ed->kmacro_from_mx) {
        if (ed->kmacro_pre_mx_len <= ed->kmacro_rec_len)
            ed->kmacro_rec_len = ed->kmacro_pre_mx_len;
    } else if (ed->kmacro_trigger_strokes > 0) {
        size_t drop = ed->kmacro_trigger_strokes;
        if (drop > ed->kmacro_rec_len)
            drop = ed->kmacro_rec_len;
        ed->kmacro_rec_len -= drop;
    }

    BredMacroEvent* saved = nullptr;
    if (ed->kmacro_rec_len > 0) {
        if (ed->kmacro_rec_len > (size_t)PTRDIFF_MAX / sizeof(BredMacroEvent)) {
            ed->kmacro_recording = false;
            ed->bell_triggered   = true;
            return false;
        }
        saved = malloc(ed->kmacro_rec_len * sizeof(BredMacroEvent));
        if (!saved) {
            ed->kmacro_recording = false;
            ed->bell_triggered   = true;
            return false;
        }
        memcpy(saved, ed->kmacro_rec, ed->kmacro_rec_len * sizeof(BredMacroEvent));
    }

    free(ed->kmacro_saved);
    ed->kmacro_saved     = saved;
    ed->kmacro_saved_len = ed->kmacro_rec_len;
    ed->kmacro_recording = false;
    snprintf(ed->echo, sizeof(ed->echo), "Keyboard macro defined (%zu event(s))", ed->kmacro_saved_len);
    return true;
}

bool bred_kmacro_end_and_call(BredEditor* ed) {
    if (!ed)
        return false;
    if (ed->kmacro_replaying) {
        snprintf(ed->echo, sizeof(ed->echo), "Cannot replay keyboard macro recursively");
        ed->bell_triggered = true;
        return false;
    }

    bool   had_arg = false;
    size_t repeat  = bred_uarg_take(ed, &had_arg);
    if (had_arg && repeat == 0) {
        if (ed->kmacro_recording && !bred_kmacro_end(ed))
            return false;
        snprintf(ed->echo, sizeof(ed->echo), "Macro repeated 0 times");
        return true;
    }

    if (ed->kmacro_recording) {
        if (!bred_kmacro_end(ed))
            return false;
    }

    if (ed->kmacro_saved_len == 0 || !ed->kmacro_saved) {
        snprintf(ed->echo, sizeof(ed->echo), "No keyboard macro defined");
        ed->bell_triggered = true;
        return false;
    }

    ed->kmacro_replaying = true;
    size_t completed     = 0;
    for (size_t iter = 0; iter < repeat; ++iter) {
        ed->bell_triggered = false;
        for (size_t i = 0; i < ed->kmacro_saved_len; ++i) {
            const BredMacroEvent* ev  = &ed->kmacro_saved[i];
            KmInputState          syn = {};
            syn.mods                  = ev->mods;
            if (ev->key >= 0 && ev->key < KM_KEY_COUNT) {
                syn.keys_pressed[ev->key] = true;
                syn.keys_down[ev->key]    = true;
            }
            if (ev->text_len > 0) {
                size_t copy_len = ev->text_len < KM_INPUT_TEXT_CAP ? ev->text_len : (KM_INPUT_TEXT_CAP - 1u);
                memcpy(syn.text_input, ev->text, copy_len);
                syn.text_input[copy_len] = '\0';
                syn.text_len             = copy_len;
            }
            bred_editor_update(ed, &syn);
            if (ed->bell_triggered) {
                ed->pending_len      = 0;
                ed->has_prefix       = false;
                ed->prefix_cx        = false;
                ed->kmacro_replaying = false;
                snprintf(ed->echo, sizeof(ed->echo), "Keyboard macro aborted on error/bell");
                return false;
            }
        }
        completed++;
    }
    ed->kmacro_replaying = false;
    snprintf(ed->echo, sizeof(ed->echo), "Executed keyboard macro (%zu time(s))", completed);
    return true;
}

void bred_kmacro_abort_recording(BredEditor* ed) {
    if (!ed)
        return;
    ed->kmacro_recording  = false;
    ed->kmacro_rec_len    = 0;
    ed->kmacro_pre_mx_len = 0;
}

/* ── Universal Prefix Argument (C-u) ───────────────────────────────────────── */

bool bred_uarg_command(BredEditor* ed) {
    if (!ed)
        return false;
    if (!ed->uarg_active) {
        ed->uarg_active         = true;
        ed->uarg_reading_digits = true;
        ed->uarg_has_digits     = false;
        ed->uarg_count          = 4;
    } else if (!ed->uarg_has_digits) {
        size_t next = ed->uarg_count * 4u;
        if (next > 100000u)
            next = 100000u;
        ed->uarg_count          = next;
        ed->uarg_reading_digits = true;
    } else {
        ed->uarg_reading_digits = false;
    }
    snprintf(ed->echo, sizeof(ed->echo), "C-u %zu-", ed->uarg_count);
    return true;
}

size_t bred_uarg_take(BredEditor* ed, bool* out_had_arg) {
    if (!ed || !ed->uarg_active) {
        if (out_had_arg)
            *out_had_arg = false;
        return 1u;
    }
    if (out_had_arg)
        *out_had_arg = true;
    size_t count = ed->uarg_count;
    bred_uarg_reset(ed);
    return count;
}

void bred_uarg_reset(BredEditor* ed) {
    if (!ed)
        return;
    ed->uarg_active         = false;
    ed->uarg_reading_digits = false;
    ed->uarg_has_digits     = false;
    ed->uarg_count          = 0;
}

void bred_macro_free(struct BredEditor* ed) {
    if (!ed)
        return;
    free(ed->kmacro_rec);
    ed->kmacro_rec     = nullptr;
    ed->kmacro_rec_len = 0;
    ed->kmacro_rec_cap = 0;
    free(ed->kmacro_saved);
    ed->kmacro_saved     = nullptr;
    ed->kmacro_saved_len = 0;
}
