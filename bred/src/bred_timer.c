#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L

#include <bred/bred_extension.h>
#include <bred/bred_scheme.h>
#include <bred/bred_timer.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

/* The Scheme handle is the id, so a handle kept after the timer is gone is harmless. */
struct BredTimer {
    int64_t           id;
    KmHostValue       proc;
    double            due;    /* idle timers: earliest time, whatever the input */
    double            period; /* repeat interval, or the idle time to wait for */
    bool              idle;
    bool              repeat;
    bool              fired;    /* in this idle period */
    uint32_t          failures; /* in a row */
    uint32_t          init_gen; /* as in BredHook */
    uint32_t          owner;
    struct BredTimer* next;
};

static const double BRED_TIMER_MIN_REPEAT_S = 0.001;

/* Real time, since a frame can take longer than the engine's fixed step says. */
static double bred_timer_now(const BredEditor* ed) {
    if (ed->test_clock_s > 0.0)
        return ed->test_clock_s;
    struct timespec ts = {0};
    (void)clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static struct BredTimer** bred_timer_link(BredEditor* ed, int64_t id) {
    struct BredTimer** link = &ed->timers;
    while (*link && (*link)->id != id)
        link = &(*link)->next;
    return link;
}

static bool bred_timer_remove(BredEditor* ed, int64_t id) {
    struct BredTimer** link  = bred_timer_link(ed, id);
    struct BredTimer*  timer = *link;
    if (!timer)
        return false;
    *link = timer->next;
    km_host_value_free(&timer->proc);
    free(timer);
    return true;
}

static double bred_timer_due(const BredEditor* ed, const struct BredTimer* t) {
    const double idle_due = ed->last_input_s + t->period;
    return t->idle && idle_due > t->due ? idle_due : t->due;
}

static void bred_timer_fire(BredEditor* ed, struct BredTimer* t, double now) {
    const int64_t id   = t->id;
    KmHostValue   proc = km_host_value_clone(&t->proc);
    /* Settled before the call, which may cancel this timer or start others. */
    if (!t->repeat) {
        (void)bred_timer_remove(ed, id);
    } else if (t->idle) {
        t->fired = true;
    } else {
        t->due += t->period;
        if (t->due <= now) /* missed calls are skipped, not made up */
            t->due = now + t->period;
    }
    char              err[256] = {0};
    const bool        ok       = bred_scheme_call(ed, &proc, 0u, nullptr, nullptr, err, sizeof(err));
    struct BredTimer* live     = *bred_timer_link(ed, id);
    km_host_value_free(&proc);
    if (ok) {
        if (live)
            live->failures = 0u;
        return;
    }
    const uint32_t failures = live ? ++live->failures : 1u;
    char           msg[320];
    if (failures == 1u) {
        snprintf(msg, sizeof(msg), "Timer error: %.200s", err);
        bred_scheme_report(ed, msg);
    } else if (failures >= BRED_CALLBACK_MAX_FAILURES) {
        (void)bred_timer_remove(ed, id);
        snprintf(msg, sizeof(msg), "Timer removed after %u failures: %.180s", failures, err);
        bred_scheme_report(ed, msg);
    }
}

void bred_timer_poll(BredEditor* ed) {
    /* A keyboard macro runs updates from inside a command; timers wait for it to end. */
    if (!ed || !ed->scheme || ed->command_depth > 0 || ed->hook_depth > 0)
        return;
    const double  now     = bred_timer_now(ed);
    const int64_t last_id = ed->last_timer_id; /* timers started by a callback wait for the next poll */
    for (;;) {
        struct BredTimer* first = nullptr;
        for (struct BredTimer* t = ed->timers; t; t = t->next) {
            const double due = bred_timer_due(ed, t);
            if (t->id <= last_id && !t->fired && due <= now && (!first || due < bred_timer_due(ed, first)))
                first = t;
        }
        if (!first)
            return;
        bred_timer_fire(ed, first, now);
    }
}

void bred_timer_note_input(BredEditor* ed, const KmInputState* input) {
    bool active = input->text_len > 0 || input->scroll_y != 0.0f;
    for (int b = 0; b < KM_MOUSE_BUTTON_COUNT && !active; ++b)
        active = input->mouse_down[b] || input->mouse_pressed[b];
    for (int k = 0; k < KM_KEY_COUNT && !active; ++k)
        active = input->keys_pressed[k];
    if (!active)
        return;
    ed->last_input_s = bred_timer_now(ed);
    for (struct BredTimer* t = ed->timers; t; t = t->next)
        t->fired = false;
}

void bred_timer_drop_stale_init(BredEditor* ed) {
    for (const struct BredTimer *t = ed->timers, *next = nullptr; t; t = next) {
        next = t->next;
        if (t->init_gen != 0u && t->init_gen != ed->init_gen)
            (void)bred_timer_remove(ed, t->id);
    }
}

void bred_timer_drop_owner(BredEditor* ed, uint32_t owner) {
    for (const struct BredTimer *t = ed->timers, *next = nullptr; t; t = next) {
        next = t->next;
        if (t->owner == owner)
            (void)bred_timer_remove(ed, t->id);
    }
}

struct BredTimer* bred_timer_list_copy(const struct BredTimer* list, bool* ok) {
    struct BredTimer*  copy = nullptr;
    struct BredTimer** tail = &copy;
    for (; list; list = list->next) {
        *tail = malloc(sizeof(**tail));
        if (!*tail) {
            *ok = false;
            break;
        }
        **tail        = *list;
        (*tail)->proc = km_host_value_clone(&list->proc);
        (*tail)->next = nullptr;
        tail          = &(*tail)->next;
    }
    return copy;
}

void bred_timer_list_free(struct BredTimer* list) {
    while (list) {
        struct BredTimer* next = list->next;
        km_host_value_free(&list->proc);
        free(list);
        list = next;
    }
}

/* ── Scheme primitives ──────────────────────────────────────────────────────── */

static bool bred_timer_seconds(const KmHostValue* v, double* out) {
    if (v->kind != KM_HOST_INT && v->kind != KM_HOST_FLOAT)
        return false;
    *out = v->kind == KM_HOST_INT ? (double)v->as.integer : v->as.floating;
    return isfinite(*out) && *out >= 0.0;
}

static bool bred_timer_add(
    BredEditor* ed, struct BredTimer spec, const KmHostValue* proc, KmHostValue* out, char* err, size_t err_cap) {
    struct BredTimer* t = malloc(sizeof(*t));
    if (!t) {
        snprintf(err, err_cap, "timer: out of memory");
        return false;
    }
    *t                      = spec;
    t->id                   = ++ed->last_timer_id;
    t->proc                 = km_host_value_clone(proc);
    t->init_gen             = ed->loading_init ? ed->init_gen : 0u;
    t->owner                = bred_ext_current(ed);
    struct BredTimer** tail = &ed->timers; /* at the end, so timers due at the same moment keep their order */
    while (*tail)
        tail = &(*tail)->next;
    *tail = t;
    *out  = km_host_int(t->id);
    return true;
}

bool bred_scm_run_at_time(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed      = ud;
    double      seconds = 0.0;
    double      period  = 0.0;
    bool        valid   = argc == 3u && bred_timer_seconds(&argv[0], &seconds) && argv[2].kind == KM_HOST_PROC;
    const bool  once    = valid && argv[1].kind == KM_HOST_BOOL && !argv[1].as.boolean;
    valid               = valid && (once || (bred_timer_seconds(&argv[1], &period) && period > 0.0));
    if (!valid) {
        snprintf(err, err_cap, "bred/run-at-time expects (seconds repeat-seconds-or-#f procedure)");
        return false;
    }
    if (period < BRED_TIMER_MIN_REPEAT_S)
        period = BRED_TIMER_MIN_REPEAT_S;
    const struct BredTimer spec = {.due = bred_timer_now(ed) + seconds, .period = period, .repeat = !once};
    return bred_timer_add(ed, spec, &argv[2], out, err, err_cap);
}

bool bred_scm_run_with_idle_timer(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed      = ud;
    double      seconds = 0.0;
    if (argc != 3u || !bred_timer_seconds(&argv[0], &seconds) || argv[1].kind != KM_HOST_BOOL ||
        argv[2].kind != KM_HOST_PROC) {
        snprintf(err, err_cap, "bred/run-with-idle-timer expects (seconds repeat? procedure)");
        return false;
    }
    const struct BredTimer spec = {
        .due = bred_timer_now(ed) + seconds, .period = seconds, .idle = true, .repeat = argv[1].as.boolean};
    return bred_timer_add(ed, spec, &argv[2], out, err, err_cap);
}

bool bred_scm_cancel_timer(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    if (argc != 1u || argv[0].kind != KM_HOST_INT) {
        snprintf(err, err_cap, "bred/cancel-timer! expects a timer from bred/run-at-time or bred/run-with-idle-timer");
        return false;
    }
    *out = km_host_bool(bred_timer_remove(ud, argv[0].as.integer));
    return true;
}
