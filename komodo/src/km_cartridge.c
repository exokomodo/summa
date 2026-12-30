#include "km_console.h"
#include "km_world.h"
#include <komodo/km_cartridge.h>
#include <komodo/km_jobs.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/dron/dron.h>
#define SUMMA_SCHEME_IMPLEMENTATION
#include <summa/scheme/scheme.h>
/* hash_map instantiates hash_set, which scheme.h already does here, so no other TU can host it. */
#define SUMMA_HASH_MAP_IMPLEMENTATION
#include <summa/hash_map/hash_map.h>
#define SUMMA_DRON_SCHEME_IMPLEMENTATION
#include <summa/dron/dron_scheme.h>
#include <summa/spirv/spirv.h>
/* KM_LISP_WORLD and KM_LISP_EDITOR: the lines of the files in komodo/lisp/komodo, from the :lisp genrule. */
#include "komodo/src/km_lisp.inc"

typedef struct KmHostNativeNode {
    KmCartridge*             cart;
    KmHostNativeFn           fn;
    void*                    userdata;
    SummaSchemeSymbolName    name;
    bool                     keep_args;
    size_t                   keep_first;
    struct KmHostNativeNode* next;
} KmHostNativeNode;

struct KmCartridge {
    KmEngine*              engine;
    SummaSchemeEnvironment env;
    SummaSchemeSymbolName  sym_init;
    SummaSchemeSymbolName  sym_update;
    SummaSchemeSymbolName  sym_draw;
    char*                  custom_vert_scm;
    char*                  custom_frag_scm;
    bool                   has_custom_shader;
    KmHostDispatchFn       host_fn;
    void*                  host_userdata;
    KmHostDispatchAllocFn  host_alloc_fn;
    void*                  host_alloc_userdata;
    KmHostNativeNode*      host_natives;
    float                  ui_scroll_slots[KM_UI_SCROLL_STACK_CAP];
    char                   last_host_err[256];
    bool                   host_locked;
    bool                   exited;
    int                    exit_code;
    KmConsole*             console;
    bool                   console_used; /* has evaluated a line, so hook errors may be the user's doing */
    char                   hook_err[256];
    char*                  help_lines; /* what the cartridge added to (help); nullptr when nothing */

    double       speed;
    double       updates_due; /* the part of an update that a speed other than a whole number leaves over */
    uint32_t     steps;       /* asked for with km/step!, run by the next frame */
    KmInputState held;        /* presses, motion, and text that no km-update has seen yet */

    /* The last finished frame. */
    uint64_t frame_start_us;
    uint64_t frame_us;
    uint64_t script_us;
    size_t   draw_commands;
    size_t   draw_instances;
};

static const double KM_SPEED_MIN = 0.1;
static const double KM_SPEED_MAX = 8.0;
enum {
    KM_STEPS_MAX = 10000
};

static char* km_cstr_dup(const char* s) {
    if (!s)
        return nullptr;
    size_t n    = strlen(s);
    char*  copy = malloc(n + 1u);
    if (!copy)
        return nullptr;
    memcpy(copy, s, n + 1u);
    return copy;
}

static void km_set_err(char* err_buf, size_t err_cap, const char* msg) {
    if (err_buf && err_cap > 0) {
        snprintf(err_buf, err_cap, "%s", msg ? msg : "unknown error");
    }
}

static bool km_scm_num(SummaSchemeValue v, double* out) {
    return summa_scheme_number_to_double(&v, out);
}

static bool km_scm_float(SummaSchemeValue v, float* out) {
    double d = 0.0;
    if (!km_scm_num(v, &d))
        return false;
    *out = (float)d;
    return true;
}

static bool km_scm_u8(SummaSchemeValue v, uint8_t* out) {
    double d = 0.0;
    if (!km_scm_num(v, &d) || !isfinite(d))
        return false;
    if (d <= 0.0) {
        *out = 0;
    } else if (d >= 255.0) {
        *out = 255;
    } else {
        *out = (uint8_t)(d + 0.5);
    }
    return true;
}

static bool km_scm_int(SummaSchemeValue v, int64_t* out) {
    return summa_scheme_number_to_i64(&v, out);
}

static const char* km_scm_cstr(SummaSchemeValue v) {
    if (v.type == SummaSchemeStringType && v.value.string.value) {
        return v.value.string.value->value;
    }
    if (v.type == SummaSchemeSymbolType && v.value.symbol.value) {
        return v.value.symbol.value->value;
    }
    return nullptr;
}

static bool km_scm_parse_color(const SummaList args, size_t start, KmColor* out) {
    if (args->length < start + 3u || args->length > start + 4u)
        return false;
    uint8_t r = 0, g = 0, b = 0, a = 255;
    if (!km_scm_u8(args->value[start + 0u], &r))
        return false;
    if (!km_scm_u8(args->value[start + 1u], &g))
        return false;
    if (!km_scm_u8(args->value[start + 2u], &b))
        return false;
    if (args->length == start + 4u && !km_scm_u8(args->value[start + 3u], &a))
        return false;
    *out = km_color_rgba(r, g, b, a);
    return true;
}

typedef struct {
    char*  buf;
    size_t len;
    size_t cap;
} KmStrAcc;

static void km_acc_append_n(KmStrAcc* acc, const char* s, size_t n) {
    if (!acc || !acc->buf || acc->cap == 0 || !s)
        return;
    size_t avail = (acc->cap - 1u > acc->len) ? (acc->cap - 1u - acc->len) : 0;
    size_t copy  = n < avail ? n : avail;
    if (copy > 0) {
        memcpy(acc->buf + acc->len, s, copy);
        acc->len += copy;
    }
    acc->buf[acc->len] = '\0';
}

static void km_acc_append(KmStrAcc* acc, const char* s) {
    if (s)
        km_acc_append_n(acc, s, strlen(s));
}

static size_t km_utf8_encode(uint32_t cp, char out[5]) {
    if (cp <= 0x7Fu) {
        out[0] = (char)cp;
        out[1] = '\0';
        return 1;
    }
    if (cp <= 0x7FFu) {
        out[0] = (char)(0xC0u | (cp >> 6));
        out[1] = (char)(0x80u | (cp & 0x3Fu));
        out[2] = '\0';
        return 2;
    }
    if (cp <= 0xFFFFu) {
        out[0] = (char)(0xE0u | (cp >> 12));
        out[1] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        out[2] = (char)(0x80u | (cp & 0x3Fu));
        out[3] = '\0';
        return 3;
    }
    if (cp <= 0x10FFFFu) {
        out[0] = (char)(0xF0u | (cp >> 18));
        out[1] = (char)(0x80u | ((cp >> 12) & 0x3Fu));
        out[2] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        out[3] = (char)(0x80u | (cp & 0x3Fu));
        out[4] = '\0';
        return 4;
    }
    out[0] = '?';
    out[1] = '\0';
    return 1;
}

static void km_format_scm_val_rec(const SummaSchemeValue* v, KmStrAcc* acc, int depth) {
    if (!v || depth > 32) {
        km_acc_append(acc, "...");
        return;
    }
    switch (v->type) {
    case SummaSchemeBooleanType:
        km_acc_append(acc, v->value.boolean.value ? "#t" : "#f");
        break;
    case SummaSchemeIntegerType:
    case SummaSchemeBigIntType:
    case SummaSchemeRationalType:
    case SummaSchemeFloatingType:
    case SummaSchemeComplexType: {
        char* s = summa_scheme_number_to_cstr(v, 10);
        if (s) {
            km_acc_append(acc, s);
            free(s);
        }
        break;
    }
    case SummaSchemeCharacterType: {
        char ch[5];
        km_utf8_encode(v->value.character.value, ch);
        km_acc_append(acc, "#\\");
        km_acc_append(acc, ch);
        break;
    }
    case SummaSchemeStringType:
        km_acc_append(acc, "\"");
        km_acc_append(acc, v->value.string.value ? v->value.string.value->value : "");
        km_acc_append(acc, "\"");
        break;
    case SummaSchemeSymbolType:
        km_acc_append(acc, v->value.symbol.value ? v->value.symbol.value->value : "<sym>");
        break;
    case SummaSchemeNullType:
        km_acc_append(acc, "()");
        break;
    case SummaSchemePairType: {
        km_acc_append(acc, "(");
        const SummaSchemeValue* cur   = v;
        size_t                  steps = 0;
        while (cur->type == SummaSchemePairType && cur->value.pair) {
            if (steps > 0)
                km_acc_append(acc, " ");
            if (steps >= 1024) {
                km_acc_append(acc, "...");
                cur = nullptr;
                break;
            }
            km_format_scm_val_rec(&cur->value.pair->car, acc, depth + 1);
            cur = &cur->value.pair->cdr;
            steps++;
        }
        if (cur && cur->type != SummaSchemeNullType) {
            km_acc_append(acc, " . ");
            km_format_scm_val_rec(cur, acc, depth + 1);
        }
        km_acc_append(acc, ")");
        break;
    }
    case SummaSchemeVectorType:
        km_acc_append(acc, "#(");
        if (v->value.vector.value) {
            for (size_t i = 0; i < v->value.vector.value->length; ++i) {
                if (i > 0)
                    km_acc_append(acc, " ");
                km_format_scm_val_rec(&v->value.vector.value->value[i], acc, depth + 1);
            }
        }
        km_acc_append(acc, ")");
        break;
    case SummaSchemeBytevectorType: {
        char tmp[32];
        km_acc_append(acc, "#u8(");
        if (v->value.bytevector.value) {
            for (size_t i = 0; i < v->value.bytevector.value->length; ++i) {
                if (i > 0)
                    km_acc_append(acc, " ");
                snprintf(tmp, sizeof(tmp), "%u", (unsigned)v->value.bytevector.value->data[i]);
                km_acc_append(acc, tmp);
            }
        }
        km_acc_append(acc, ")");
        break;
    }
    case SummaSchemeProcedureType:
        km_acc_append(acc, "#<procedure:");
        km_acc_append(acc,
                      (v->value.procedure && v->value.procedure->name) ? v->value.procedure->name->value : "lambda");
        km_acc_append(acc, ">");
        break;
    case SummaSchemeSyntaxType:
        km_acc_append(acc, "#<syntax:");
        km_acc_append(acc, (v->value.syntax && v->value.syntax->name) ? v->value.syntax->name->value : "syntax-rules");
        km_acc_append(acc, ">");
        break;
    case SummaSchemeSynIdType:
        km_acc_append(acc, (v->value.syn_id && v->value.syn_id->sym) ? v->value.syn_id->sym->value : "");
        break;
    case SummaSchemeContinuationType:
        km_acc_append(acc, "#<continuation>");
        break;
    case SummaSchemeEnvType:
        km_acc_append(acc, "#<environment>");
        break;
    case SummaSchemeEofType:
        km_acc_append(acc, "#<eof>");
        break;
    case SummaSchemeParameterType:
        km_acc_append(acc, "#<parameter>");
        break;
    case SummaSchemePortType:
        km_acc_append(acc, "#<port>");
        break;
    case SummaSchemePromiseType:
        km_acc_append(acc, "#<promise>");
        break;
    case SummaSchemeErrorObjType:
        km_acc_append(acc, "#<error-object>");
        break;
    case SummaSchemeRecordDescType:
        km_acc_append(acc, "#<record-type>");
        break;
    case SummaSchemeRecordType:
        km_acc_append(acc, "#<record>");
        break;
    case SummaSchemeValuesType:
        km_acc_append(acc, "#<values>");
        break;
    case SummaSchemeUnspecifiedType:
        km_acc_append(acc, "#<unspecified>");
        break;
    }
}

/* ── Standard math / helper natives ─────────────────────────────────────── */

static SummaSchemeError
km_scm_sin(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)ud;
    double x = 0.0;
    if (args->length != 1 || !km_scm_num(args->value[0], &x))
        return summa_make_error("sin expects 1 number");
    *out = summa_make_scheme_floating(sin(x));
    return summa_success();
}

static SummaSchemeError
km_scm_cos(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)ud;
    double x = 0.0;
    if (args->length != 1 || !km_scm_num(args->value[0], &x))
        return summa_make_error("cos expects 1 number");
    *out = summa_make_scheme_floating(cos(x));
    return summa_success();
}

static SummaSchemeError
km_scm_sqrt(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)ud;
    double x = 0.0;
    if (args->length != 1 || !km_scm_num(args->value[0], &x) || x < 0.0) {
        return summa_make_error("sqrt expects 1 non-negative number");
    }
    *out = summa_make_scheme_floating(sqrt(x));
    return summa_success();
}

static SummaSchemeError
km_scm_abs(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)ud;
    if (args->length != 1)
        return summa_make_error("abs expects 1 number");
    if (args->value[0].type == SummaSchemeIntegerType) {
        int64_t v = args->value[0].value.integer.value;
        *out      = summa_make_scheme_integer(v < 0 ? -v : v);
        return summa_success();
    }
    double d = 0.0;
    if (!km_scm_num(args->value[0], &d))
        return summa_make_error("abs expects a number");
    *out = summa_make_scheme_floating(fabs(d));
    return summa_success();
}

static SummaSchemeError
km_scm_floor(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)ud;
    double x = 0.0;
    if (args->length != 1 || !km_scm_num(args->value[0], &x))
        return summa_make_error("floor expects 1 number");
    *out = summa_make_scheme_integer((int64_t)floor(x));
    return summa_success();
}

static SummaSchemeError
km_scm_min(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)ud;
    if (args->length == 0)
        return summa_make_error("min expects at least 1 number");
    double best = 0.0;
    if (!km_scm_num(args->value[0], &best))
        return summa_make_error("min expects numbers");
    for (size_t i = 1; i < args->length; ++i) {
        double v = 0.0;
        if (!km_scm_num(args->value[i], &v))
            return summa_make_error("min expects numbers");
        if (v < best)
            best = v;
    }
    *out = summa_make_scheme_floating(best);
    return summa_success();
}

static SummaSchemeError
km_scm_max(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)ud;
    if (args->length == 0)
        return summa_make_error("max expects at least 1 number");
    double best = 0.0;
    if (!km_scm_num(args->value[0], &best))
        return summa_make_error("max expects numbers");
    for (size_t i = 1; i < args->length; ++i) {
        double v = 0.0;
        if (!km_scm_num(args->value[i], &v))
            return summa_make_error("max expects numbers");
        if (v > best)
            best = v;
    }
    *out = summa_make_scheme_floating(best);
    return summa_success();
}

/* ── Komodo Host FFI ─────────────────────────────────────────────────────── */

static SummaSchemeError
km_ffi_width(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)args;
    KmCartridge* c = ud;
    *out           = summa_make_scheme_integer((int64_t)c->engine->width);
    return summa_success();
}

static SummaSchemeError
km_ffi_height(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)args;
    KmCartridge* c = ud;
    *out           = summa_make_scheme_integer((int64_t)c->engine->height);
    return summa_success();
}

static SummaSchemeError
km_ffi_frame(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)args;
    KmCartridge* c = ud;
    *out           = summa_make_scheme_integer((int64_t)c->engine->frame);
    return summa_success();
}

static SummaSchemeError
km_ffi_dt(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)args;
    KmCartridge* c = ud;
    *out           = summa_make_scheme_floating((double)c->engine->dt);
    return summa_success();
}

static SummaSchemeError
km_ffi_time(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)args;
    KmCartridge* c = ud;
    *out           = summa_make_scheme_floating(c->engine->elapsed);
    return summa_success();
}

static SummaSchemeError
km_ffi_seed(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)args;
    KmCartridge* c = ud;
    *out           = summa_make_scheme_integer((int64_t)c->engine->seed);
    return summa_success();
}

static SummaSchemeError
km_ffi_rand(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)args;
    KmCartridge* c = ud;
    *out           = summa_make_scheme_floating((double)km_rng_f32(&c->engine->rng));
    return summa_success();
}

static SummaSchemeError
km_ffi_rand_range(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c  = ud;
    float        lo = 0.0f, hi = 1.0f;
    if (args->length != 2 || !km_scm_float(args->value[0], &lo) || !km_scm_float(args->value[1], &hi)) {
        return summa_make_error("km/rand-range expects (lo hi)");
    }
    *out = summa_make_scheme_floating((double)km_rng_range(&c->engine->rng, lo, hi));
    return summa_success();
}

static SummaSchemeError
km_ffi_mouse_capture(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c = ud;
    if (args->length != 1)
        return summa_make_error("km/mouse-capture! expects (captured?)");
    c->engine->mouse_captured = summa_scheme_truthy(&args->value[0]);
    *out                      = summa_make_scheme_boolean(c->engine->mouse_captured);
    return summa_success();
}

static SummaSchemeError
km_ffi_mouse_captured(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)args;
    KmCartridge* c = ud;
    *out           = summa_make_scheme_boolean(c->engine->mouse_captured);
    return summa_success();
}

static SummaSchemeError
km_ffi_console_close(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)args;
    KmCartridge* const c    = ud;
    const bool         open = km_console_is_open(c->console);
    if (open)
        km_console_request_close(c->console);
    *out = summa_make_scheme_boolean(open);
    return summa_success();
}

static SummaSchemeError
km_ffi_speed(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)args;
    const KmCartridge* const c = ud;
    *out                       = summa_make_scheme_floating(c->speed);
    return summa_success();
}

static SummaSchemeError
km_ffi_set_speed(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    KmCartridge* const c     = ud;
    double             speed = 0.0;
    if (args->length != 1 || !km_scm_num(args->value[0], &speed) || !(speed >= KM_SPEED_MIN && speed <= KM_SPEED_MAX))
        return summa_make_error("km/speed! expects a speed from 0.1 to 8");
    c->speed = speed;
    return km_ffi_speed(env, args, ud, out);
}

static SummaSchemeError
km_ffi_step(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* const c = ud;
    int64_t            n = 0;
    if (args->length != 1 || !km_scm_int(args->value[0], &n) || n < 1 || n > KM_STEPS_MAX - (int64_t)c->steps)
        return summa_make_error("km/step! expects a number of frames from 1, with at most 10000 waiting to run");
    c->steps += (uint32_t)n;
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeValue km_scm_make_alist_entry(const char* key, SummaSchemeValue val);

static SummaSchemeError
km_ffi_stats(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)args;
    const KmCartridge* const c         = ud;
    SummaSchemeValue         entries[] = {
        km_scm_make_alist_entry("frame-ms", summa_make_scheme_floating((double)c->frame_us / 1000.0)),
        km_scm_make_alist_entry("script-ms", summa_make_scheme_floating((double)c->script_us / 1000.0)),
        km_scm_make_alist_entry("draw-commands", summa_make_scheme_integer((int64_t)c->draw_commands)),
        km_scm_make_alist_entry("draw-instances", summa_make_scheme_integer((int64_t)c->draw_instances)),
    };
    *out = summa_scheme_list_from_array(entries, sizeof(entries) / sizeof(entries[0]));
    return summa_success();
}

static SummaSchemeError
km_ffi_console_help(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)args;
    const KmCartridge* const c = ud;
    *out                       = summa_make_scheme_string(c->help_lines ? c->help_lines : "");
    return summa_success();
}

static SummaSchemeError
km_ffi_add_console_help(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* const c       = ud;
    const char* const  command = args->length == 2 ? km_scm_cstr(args->value[0]) : nullptr;
    const char* const  about   = args->length == 2 ? km_scm_cstr(args->value[1]) : nullptr;
    if (!command || !about)
        return summa_make_error("km/console-help! expects (command description)");
    *out                = summa_scheme_unspecified();
    const size_t cap    = strlen(command) + strlen(about) + 32u;
    const size_t len    = c->help_lines ? strlen(c->help_lines) : 0u;
    char* const  joined = malloc(len + cap);
    if (!joined)
        return summa_make_error("km/console-help!: out of memory");
    if (len > 0u)
        memcpy(joined, c->help_lines, len);
    char* const line = joined + len;
    snprintf(line, cap, "%-20s %s\n", command, about);
    /* A cartridge that is loaded again adds the same lines. */
    for (const char* at = c->help_lines; at && (at = strstr(at, line)) != nullptr; ++at) {
        if (at == c->help_lines || at[-1] == '\n') {
            free(joined);
            return summa_success();
        }
    }
    free(c->help_lines);
    c->help_lines = joined;
    return summa_success();
}

static SummaSchemeError
km_ffi_mouse_x(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)args;
    KmCartridge* c = ud;
    *out           = summa_make_scheme_floating((double)c->engine->input.mouse_x);
    return summa_success();
}

static SummaSchemeError
km_ffi_mouse_y(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)args;
    KmCartridge* c = ud;
    *out           = summa_make_scheme_floating((double)c->engine->input.mouse_y);
    return summa_success();
}

static SummaSchemeError
km_ffi_mouse_dx(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)args;
    KmCartridge* c = ud;
    *out           = summa_make_scheme_floating((double)c->engine->input.mouse_dx);
    return summa_success();
}

static SummaSchemeError
km_ffi_mouse_dy(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)args;
    KmCartridge* c = ud;
    *out           = summa_make_scheme_floating((double)c->engine->input.mouse_dy);
    return summa_success();
}

static SummaSchemeError
km_ffi_scroll_y(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)args;
    KmCartridge* c = ud;
    *out           = summa_make_scheme_floating((double)c->engine->input.scroll_y);
    return summa_success();
}

static SummaSchemeError
km_ffi_mods(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)args;
    KmCartridge* c = ud;
    *out           = summa_make_scheme_integer((int64_t)c->engine->input.mods);
    return summa_success();
}

static SummaSchemeError
km_ffi_mouse_down(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c   = ud;
    int64_t      btn = 0;
    if (args->length > 1 || (args->length == 1 && !km_scm_int(args->value[0], &btn))) {
        return summa_make_error("km/mouse-down? expects ([button])");
    }
    bool v = (btn >= 0 && btn < KM_MOUSE_BUTTON_COUNT) ? c->engine->input.mouse_down[btn] : false;
    *out   = summa_make_scheme_boolean(v);
    return summa_success();
}

static SummaSchemeError
km_ffi_mouse_pressed(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c   = ud;
    int64_t      btn = 0;
    if (args->length > 1 || (args->length == 1 && !km_scm_int(args->value[0], &btn))) {
        return summa_make_error("km/mouse-pressed? expects ([button])");
    }
    bool v = (btn >= 0 && btn < KM_MOUSE_BUTTON_COUNT) ? c->engine->input.mouse_pressed[btn] : false;
    *out   = summa_make_scheme_boolean(v);
    return summa_success();
}

static SummaSchemeError
km_ffi_mouse_released(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c   = ud;
    int64_t      btn = 0;
    if (args->length > 1 || (args->length == 1 && !km_scm_int(args->value[0], &btn))) {
        return summa_make_error("km/mouse-released? expects ([button])");
    }
    bool v = (btn >= 0 && btn < KM_MOUSE_BUTTON_COUNT) ? c->engine->input.mouse_released[btn] : false;
    *out   = summa_make_scheme_boolean(v);
    return summa_success();
}

static SummaSchemeError
km_ffi_key_down(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c    = ud;
    int64_t      code = 0;
    if (args->length != 1 || !km_scm_int(args->value[0], &code)) {
        return summa_make_error("km/key-down? expects keycode");
    }
    bool v = (code >= 0 && code < KM_KEY_COUNT) ? c->engine->input.keys_down[code] : false;
    *out   = summa_make_scheme_boolean(v);
    return summa_success();
}

static SummaSchemeError
km_ffi_key_pressed(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c    = ud;
    int64_t      code = 0;
    if (args->length != 1 || !km_scm_int(args->value[0], &code)) {
        return summa_make_error("km/key-pressed? expects keycode");
    }
    bool v = (code >= 0 && code < KM_KEY_COUNT) ? c->engine->input.keys_pressed[code] : false;
    *out   = summa_make_scheme_boolean(v);
    return summa_success();
}

static SummaSchemeError
km_ffi_key_released(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c    = ud;
    int64_t      code = 0;
    if (args->length != 1 || !km_scm_int(args->value[0], &code)) {
        return summa_make_error("km/key-released? expects keycode");
    }
    bool v = (code >= 0 && code < KM_KEY_COUNT) ? c->engine->input.keys_released[code] : false;
    *out   = summa_make_scheme_boolean(v);
    return summa_success();
}

static SummaSchemeError
km_ffi_clear(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c   = ud;
    KmColor      col = {0};
    if (!km_scm_parse_color(args, 0, &col))
        return summa_make_error("km/clear expects (r g b [a])");
    km_clear(&c->engine->draw, col);
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError
km_ffi_rect(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c = ud;
    float        x = 0, y = 0, w = 0, h = 0;
    KmColor      col = {0};
    if (args->length < 7 || !km_scm_float(args->value[0], &x) || !km_scm_float(args->value[1], &y) ||
        !km_scm_float(args->value[2], &w) || !km_scm_float(args->value[3], &h) || !km_scm_parse_color(args, 4, &col)) {
        return summa_make_error("km/rect expects (x y w h r g b [a])");
    }
    km_draw_rect(&c->engine->draw, (KmRect){x, y, w, h}, col);
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError
km_ffi_rect_lines(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c = ud;
    float        x = 0, y = 0, w = 0, h = 0, thick = 1;
    KmColor      col = {0};
    if (args->length < 8 || !km_scm_float(args->value[0], &x) || !km_scm_float(args->value[1], &y) ||
        !km_scm_float(args->value[2], &w) || !km_scm_float(args->value[3], &h) ||
        !km_scm_float(args->value[4], &thick) || !km_scm_parse_color(args, 5, &col)) {
        return summa_make_error("km/rect-lines expects (x y w h thick r g b [a])");
    }
    km_draw_rect_lines(&c->engine->draw, (KmRect){x, y, w, h}, thick, col);
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError
km_ffi_circle(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c  = ud;
    float        cx = 0, cy = 0, rad = 0;
    KmColor      col = {0};
    if (args->length < 6 || !km_scm_float(args->value[0], &cx) || !km_scm_float(args->value[1], &cy) ||
        !km_scm_float(args->value[2], &rad) || !km_scm_parse_color(args, 3, &col)) {
        return summa_make_error("km/circle expects (cx cy radius r g b [a])");
    }
    km_draw_circle(&c->engine->draw, cx, cy, rad, col);
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError
km_ffi_circle_lines(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c  = ud;
    float        cx = 0, cy = 0, rad = 0, thick = 1.0f;
    KmColor      col = {0};
    if (args->length < 7 || !km_scm_float(args->value[0], &cx) || !km_scm_float(args->value[1], &cy) ||
        !km_scm_float(args->value[2], &rad) || !km_scm_float(args->value[3], &thick) ||
        !km_scm_parse_color(args, 4, &col)) {
        return summa_make_error("km/circle-lines expects (cx cy radius thick r g b [a])");
    }
    km_draw_circle_lines(&c->engine->draw, cx, cy, rad, thick, col);
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError
km_ffi_push_clip(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c = ud;
    float        x = 0, y = 0, w = 0, h = 0;
    if (args->length != 4 || !km_scm_float(args->value[0], &x) || !km_scm_float(args->value[1], &y) ||
        !km_scm_float(args->value[2], &w) || !km_scm_float(args->value[3], &h)) {
        return summa_make_error("km/push-clip expects (x y w h)");
    }
    km_draw_push_clip(&c->engine->draw, (KmRect){x, y, w, h});
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError
km_ffi_pop_clip(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)args;
    KmCartridge* c = ud;
    km_draw_pop_clip(&c->engine->draw);
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError
km_ffi_line(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c  = ud;
    float        x0 = 0, y0 = 0, x1 = 0, y1 = 0, thick = 1;
    KmColor      col = {0};
    if (args->length < 8 || !km_scm_float(args->value[0], &x0) || !km_scm_float(args->value[1], &y0) ||
        !km_scm_float(args->value[2], &x1) || !km_scm_float(args->value[3], &y1) ||
        !km_scm_float(args->value[4], &thick) || !km_scm_parse_color(args, 5, &col)) {
        return summa_make_error("km/line expects (x0 y0 x1 y1 thick r g b [a])");
    }
    km_draw_line(&c->engine->draw, x0, y0, x1, y1, thick, col);
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError
km_ffi_triangle(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c  = ud;
    float        x0 = 0, y0 = 0, x1 = 0, y1 = 0, x2 = 0, y2 = 0;
    KmColor      col = {0};
    if (args->length < 9 || !km_scm_float(args->value[0], &x0) || !km_scm_float(args->value[1], &y0) ||
        !km_scm_float(args->value[2], &x1) || !km_scm_float(args->value[3], &y1) ||
        !km_scm_float(args->value[4], &x2) || !km_scm_float(args->value[5], &y2) ||
        !km_scm_parse_color(args, 6, &col)) {
        return summa_make_error("km/triangle expects (x0 y0 x1 y1 x2 y2 r g b [a])");
    }
    km_draw_triangle(&c->engine->draw, x0, y0, x1, y1, x2, y2, col);
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError
km_ffi_text(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c = ud;
    const char*  s = args->length >= 1 ? km_scm_cstr(args->value[0]) : nullptr;
    float        x = 0, y = 0, scale = 1.0f;
    KmColor      col = {0};
    if (!s || args->length < 7 || !km_scm_float(args->value[1], &x) || !km_scm_float(args->value[2], &y) ||
        !km_scm_float(args->value[3], &scale) || !km_scm_parse_color(args, 4, &col)) {
        return summa_make_error("km/text expects (str x y scale r g b [a])");
    }
    km_draw_text(&c->engine->draw, s, x, y, scale, col);
    *out = summa_scheme_unspecified();
    return summa_success();
}

static bool km_scm_list_to_array(SummaSchemeValue v, SummaSchemeValue* buf, size_t cap, size_t* out_len) {
    size_t n = 0u;
    if (!summa_scheme_is_proper_list(&v, &n) || n > cap)
        return false;
    const SummaSchemeValue* cur = &v;
    for (size_t i = 0u; i < n; ++i) {
        buf[i] = cur->value.pair->car;
        cur    = &cur->value.pair->cdr;
    }
    *out_len = n;
    return true;
}

static SummaSchemeError
km_ffi_draw_rects_instanced(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c = ud;
    if (args->length != 1u || !summa_scheme_is_proper_list(&args->value[0], nullptr)) {
        return summa_make_error("km/draw-rects-instanced expects (rects-list)");
    }
    km_draw_instances_begin(&c->engine->draw, 0u, false);
    for (const SummaSchemeValue* cur = &args->value[0]; cur->type == SummaSchemePairType && cur->value.pair;
         cur                         = &cur->value.pair->cdr) {
        SummaSchemeValue items[8];
        size_t           n = 0u;
        if (!km_scm_list_to_array(cur->value.pair->car, items, 8u, &n) || (n != 7u && n != 8u)) {
            km_draw_instances_end(&c->engine->draw);
            return summa_make_error("km/draw-rects-instanced item expects (x y w h r g b [a])");
        }
        float   x = 0, y = 0, w = 0, h = 0;
        uint8_t r = 255, g = 255, b = 255, a = 255;
        if (!km_scm_float(items[0], &x) || !km_scm_float(items[1], &y) || !km_scm_float(items[2], &w) ||
            !km_scm_float(items[3], &h) || !km_scm_u8(items[4], &r) || !km_scm_u8(items[5], &g) ||
            !km_scm_u8(items[6], &b) || (n == 8u && !km_scm_u8(items[7], &a))) {
            km_draw_instances_end(&c->engine->draw);
            return summa_make_error("km/draw-rects-instanced invalid rect item");
        }
        km_draw_instances_push(&c->engine->draw,
                               (KmDrawInstance){
                                   .dst      = {x, y, w, h},
                                   .src      = {0.0f, 0.0f, 0.0f, 0.0f},
                                   .color    = km_color_rgba(r, g, b, a),
                                   .rotation = 0.0f,
                                   .flags    = 0u,
                               });
    }
    km_draw_instances_end(&c->engine->draw);
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError km_ffi_draw_sprites_instanced(const SummaSchemeEnvironment env,
                                                      const SummaList              args,
                                                      void*                        ud,
                                                      SummaSchemeValue*            out) {
    (void)env;
    KmCartridge* c   = ud;
    int64_t      tex = 0;
    if (args->length != 2u || !km_scm_int(args->value[0], &tex) || tex <= 0 ||
        !summa_scheme_is_proper_list(&args->value[1], nullptr)) {
        return summa_make_error("km/draw-sprites-instanced expects (tex-id instances-list)");
    }
    km_draw_instances_begin(&c->engine->draw, (KmTextureId)tex, true);
    for (const SummaSchemeValue* cur = &args->value[1]; cur->type == SummaSchemePairType && cur->value.pair;
         cur                         = &cur->value.pair->cdr) {
        SummaSchemeValue items[15];
        size_t           n = 0u;
        if (!km_scm_list_to_array(cur->value.pair->car, items, 15u, &n) || n < 8u) {
            km_draw_instances_end(&c->engine->draw);
            return summa_make_error(
                "km/draw-sprites-instanced item expects (sx sy sw sh dx dy dw dh [rot fx fy r g b a])");
        }
        float sx = 0, sy = 0, sw = 0, sh = 0, dx = 0, dy = 0, dw = 0, dh = 0, rot = 0;
        if (!km_scm_float(items[0], &sx) || !km_scm_float(items[1], &sy) || !km_scm_float(items[2], &sw) ||
            !km_scm_float(items[3], &sh) || !km_scm_float(items[4], &dx) || !km_scm_float(items[5], &dy) ||
            !km_scm_float(items[6], &dw) || !km_scm_float(items[7], &dh)) {
            km_draw_instances_end(&c->engine->draw);
            return summa_make_error("km/draw-sprites-instanced invalid coords");
        }
        uint32_t flags = 0u;
        if (n >= 9u && !km_scm_float(items[8], &rot)) {
            km_draw_instances_end(&c->engine->draw);
            return summa_make_error("km/draw-sprites-instanced invalid rotation");
        }
        if (n >= 10u && summa_scheme_truthy(&items[9]))
            flags |= KM_INSTANCE_FLIP_X;
        if (n >= 11u && summa_scheme_truthy(&items[10]))
            flags |= KM_INSTANCE_FLIP_Y;
        uint8_t r = 255, g = 255, b = 255, a = 255;
        if (n >= 14u) {
            if (!km_scm_u8(items[11], &r) || !km_scm_u8(items[12], &g) || !km_scm_u8(items[13], &b) ||
                (n == 15u && !km_scm_u8(items[14], &a))) {
                km_draw_instances_end(&c->engine->draw);
                return summa_make_error("km/draw-sprites-instanced invalid color");
            }
        }
        km_draw_instances_push(&c->engine->draw,
                               (KmDrawInstance){
                                   .dst      = {dx, dy, dw, dh},
                                   .src      = {sx, sy, sw, sh},
                                   .color    = km_color_rgba(r, g, b, a),
                                   .rotation = rot,
                                   .flags    = flags,
                               });
    }
    km_draw_instances_end(&c->engine->draw);
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError
km_ffi_ui_begin_panel(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c     = ud;
    const char*  title = args->length >= 1 ? km_scm_cstr(args->value[0]) : nullptr;
    float        x = 0, y = 0, w = 0, h = 0;
    if (!title || args->length != 5 || !km_scm_float(args->value[1], &x) || !km_scm_float(args->value[2], &y) ||
        !km_scm_float(args->value[3], &w) || !km_scm_float(args->value[4], &h)) {
        return summa_make_error("km/ui-begin-panel expects (title x y w h)");
    }
    *out = summa_make_scheme_boolean(km_ui_begin_panel(&c->engine->ui, title, (KmRect){x, y, w, h}));
    return summa_success();
}

static SummaSchemeError
km_ffi_ui_end_panel(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)args;
    KmCartridge* c = ud;
    km_ui_end_panel(&c->engine->ui);
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError
km_ffi_ui_row(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c    = ud;
    float        h    = 24.0f;
    int64_t      cols = 1;
    if (args->length != 2 || !km_scm_float(args->value[0], &h) || !km_scm_int(args->value[1], &cols)) {
        return summa_make_error("km/ui-row expects (height cols)");
    }
    km_ui_row(&c->engine->ui, h, (int)cols);
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError
km_ffi_ui_label(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c   = ud;
    const char*  txt = args->length == 1 ? km_scm_cstr(args->value[0]) : nullptr;
    if (!txt)
        return summa_make_error("km/ui-label expects (text)");
    km_ui_label(&c->engine->ui, txt);
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError
km_ffi_ui_button(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c   = ud;
    const char*  id  = args->length >= 1 ? km_scm_cstr(args->value[0]) : nullptr;
    const char*  lbl = args->length == 2 ? km_scm_cstr(args->value[1]) : id;
    if (!id || !lbl || args->length < 1 || args->length > 2) {
        return summa_make_error("km/ui-button expects (id [label])");
    }
    *out = summa_make_scheme_boolean(km_ui_button(&c->engine->ui, id, lbl));
    return summa_success();
}

static SummaSchemeError
km_ffi_ui_checkbox(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c   = ud;
    const char*  id  = args->length >= 1 ? km_scm_cstr(args->value[0]) : nullptr;
    const char*  lbl = args->length >= 2 ? km_scm_cstr(args->value[1]) : nullptr;
    if (!id || !lbl || args->length != 3)
        return summa_make_error("km/ui-checkbox expects (id label checked?)");
    bool val = summa_scheme_truthy(&args->value[2]);
    km_ui_checkbox(&c->engine->ui, id, lbl, &val);
    *out = summa_make_scheme_boolean(val);
    return summa_success();
}

static SummaSchemeError
km_ffi_ui_slider(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c   = ud;
    const char*  id  = args->length >= 1 ? km_scm_cstr(args->value[0]) : nullptr;
    const char*  lbl = args->length >= 2 ? km_scm_cstr(args->value[1]) : nullptr;
    float        val = 0, lo = 0, hi = 1;
    if (!id || !lbl || args->length != 5 || !km_scm_float(args->value[2], &val) ||
        !km_scm_float(args->value[3], &lo) || !km_scm_float(args->value[4], &hi)) {
        return summa_make_error("km/ui-slider expects (id label val min max)");
    }
    km_ui_slider(&c->engine->ui, id, lbl, &val, lo, hi);
    *out = summa_make_scheme_floating((double)val);
    return summa_success();
}

static SummaSchemeError
km_ffi_ui_swatch(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c   = ud;
    const char*  id  = args->length >= 1 ? km_scm_cstr(args->value[0]) : nullptr;
    const char*  lbl = args->length >= 2 ? km_scm_cstr(args->value[1]) : nullptr;
    uint8_t      r = 0, g = 0, b = 0;
    if (!id || !lbl || args->length != 6 || !km_scm_u8(args->value[2], &r) || !km_scm_u8(args->value[3], &g) ||
        !km_scm_u8(args->value[4], &b)) {
        return summa_make_error("km/ui-swatch expects (id label r g b selected?)");
    }
    bool sel = summa_scheme_truthy(&args->value[5]);
    *out     = summa_make_scheme_boolean(km_ui_swatch(&c->engine->ui, id, lbl, km_color_rgb(r, g, b), sel));
    return summa_success();
}

static SummaSchemeError
km_ffi_ui_pointer_over(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)args;
    KmCartridge* c = ud;
    *out           = summa_make_scheme_boolean(km_ui_is_pointer_over_ui(&c->engine->ui));
    return summa_success();
}

static SummaSchemeError
km_ffi_ui_begin_scroll(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c        = ud;
    const char*  id       = args->length >= 1u ? km_scm_cstr(args->value[0]) : nullptr;
    float        h        = 120.0f;
    float        scroll_y = 0.0f;
    if (!id || args->length != 3u || !km_scm_float(args->value[1], &h) || !km_scm_float(args->value[2], &scroll_y)) {
        return summa_make_error("km/ui-begin-scroll expects (id height scroll-y)");
    }
    size_t slot = c->engine->ui.scroll_stack_depth;
    if (slot >= KM_UI_SCROLL_STACK_CAP) {
        *out = summa_make_scheme_floating((double)scroll_y);
        return summa_success();
    }
    c->ui_scroll_slots[slot] = scroll_y;
    km_ui_begin_scroll(&c->engine->ui, id, h, &c->ui_scroll_slots[slot]);
    *out = summa_make_scheme_floating((double)c->ui_scroll_slots[slot]);
    return summa_success();
}

static SummaSchemeError
km_ffi_ui_end_scroll(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)args;
    KmCartridge* c     = ud;
    float        res_y = 0.0f;
    if (c->engine->ui.scroll_stack_depth > 0u) {
        size_t slot = c->engine->ui.scroll_stack_depth - 1u;
        km_ui_end_scroll(&c->engine->ui);
        res_y = c->ui_scroll_slots[slot];
    }
    *out = summa_make_scheme_floating((double)res_y);
    return summa_success();
}

static SummaSchemeError
km_ffi_ui_text_input(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c   = ud;
    const char*  id  = args->length >= 1u ? km_scm_cstr(args->value[0]) : nullptr;
    const char*  txt = args->length == 2u ? km_scm_cstr(args->value[1]) : nullptr;
    if (!id || !txt) {
        return summa_make_error("km/ui-text-input expects (id text)");
    }
    char buf[1024];
    snprintf(buf, sizeof(buf), "%.1023s", txt);
    km_ui_text_input(&c->engine->ui, id, buf, sizeof(buf));
    *out = summa_make_scheme_string(buf);
    return summa_success();
}

static SummaSchemeError
km_ffi_ui_tabs(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c          = ud;
    const char*  id         = args->length >= 1u ? km_scm_cstr(args->value[0]) : nullptr;
    size_t       count      = 0u;
    int64_t      active_i64 = 0;
    if (!id || args->length != 3u || !summa_scheme_is_proper_list(&args->value[1], &count) || count == 0u ||
        !km_scm_int(args->value[2], &active_i64)) {
        return summa_make_error("km/ui-tabs expects (id labels-list active-idx)");
    }
    const char** labels = calloc(count, sizeof(const char*));
    if (!labels)
        return summa_make_error("km/ui-tabs: out of memory");
    const SummaSchemeValue* cur = &args->value[1];
    for (size_t i = 0u; i < count; ++i) {
        const char* lbl = km_scm_cstr(cur->value.pair->car);
        if (!lbl) {
            free(labels);
            return summa_make_error("km/ui-tabs expects string labels");
        }
        labels[i] = lbl;
        cur       = &cur->value.pair->cdr;
    }
    int active = (int)active_i64;
    km_ui_tabs(&c->engine->ui, id, labels, count, &active);
    free(labels);
    *out = summa_make_scheme_integer((int64_t)active);
    return summa_success();
}

typedef struct {
    const char* name;
    size_t      offset;
} KmThemeColorField;

static const KmThemeColorField KM_THEME_COLOR_FIELDS[] = {
    {"panel-bg", offsetof(KmUiTheme, panel_bg)},
    {"panel-border", offsetof(KmUiTheme, panel_border)},
    {"header-bg", offsetof(KmUiTheme, header_bg)},
    {"header-text", offsetof(KmUiTheme, header_text)},
    {"widget-bg", offsetof(KmUiTheme, widget_bg)},
    {"widget-hover", offsetof(KmUiTheme, widget_hover)},
    {"widget-active", offsetof(KmUiTheme, widget_active)},
    {"widget-border", offsetof(KmUiTheme, widget_border)},
    {"widget-hover-border", offsetof(KmUiTheme, widget_hover_border)},
    {"accent", offsetof(KmUiTheme, accent)},
    {"slider-fill", offsetof(KmUiTheme, slider_fill)},
    {"input-bg", offsetof(KmUiTheme, input_bg)},
    {"swatch-selected-border", offsetof(KmUiTheme, swatch_selected_border)},
    {"text", offsetof(KmUiTheme, text)},
    {"muted-text", offsetof(KmUiTheme, muted_text)},
};

typedef struct {
    const char* name;
    size_t      offset;
} KmThemeFloatField;

static const KmThemeFloatField KM_THEME_FLOAT_FIELDS[] = {
    {"font-scale", offsetof(KmUiTheme, font_scale)},
    {"padding", offsetof(KmUiTheme, padding)},
    {"spacing", offsetof(KmUiTheme, spacing)},
    {"header-height", offsetof(KmUiTheme, header_height)},
    {"border-width", offsetof(KmUiTheme, border_width)},
    {"widget-padding-x", offsetof(KmUiTheme, widget_padding_x)},
};

static int km_hex_nibble(char ch) {
    if (ch >= '0' && ch <= '9')
        return ch - '0';
    if (ch >= 'a' && ch <= 'f')
        return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F')
        return ch - 'A' + 10;
    return -1;
}

static bool km_parse_hex_byte(const char* p, uint8_t* out) {
    int hi = km_hex_nibble(p[0]);
    int lo = km_hex_nibble(p[1]);
    if (hi < 0 || lo < 0)
        return false;
    *out = (uint8_t)((hi << 4) | lo);
    return true;
}

static bool km_scm_parse_theme_color(SummaSchemeValue v, KmColor* out) {
    if (v.type == SummaSchemeStringType && v.value.string.value && v.value.string.value->value) {
        const char* s = v.value.string.value->value;
        size_t      n = strlen(s);
        if ((n != 7u && n != 9u) || s[0] != '#')
            return false;
        uint8_t r = 0, g = 0, b = 0, a = 255;
        if (!km_parse_hex_byte(s + 1, &r) || !km_parse_hex_byte(s + 3, &g) || !km_parse_hex_byte(s + 5, &b))
            return false;
        if (n == 9u && !km_parse_hex_byte(s + 7, &a))
            return false;
        *out = km_color_rgba(r, g, b, a);
        return true;
    }

    size_t len = 0u;
    if (!summa_scheme_is_proper_list(&v, &len) || (len != 3u && len != 4u))
        return false;
    uint8_t                 rgba[4] = {0, 0, 0, 255};
    const SummaSchemeValue* cur     = &v;
    for (size_t i = 0u; i < len; ++i) {
        if (!km_scm_u8(cur->value.pair->car, &rgba[i]))
            return false;
        cur = &cur->value.pair->cdr;
    }
    *out = km_color_rgba(rgba[0], rgba[1], rgba[2], rgba[3]);
    return true;
}

static SummaSchemeValue km_scm_make_color_list(KmColor col) {
    SummaSchemeValue items[4] = {
        summa_make_scheme_integer((int64_t)col.r),
        summa_make_scheme_integer((int64_t)col.g),
        summa_make_scheme_integer((int64_t)col.b),
        summa_make_scheme_integer((int64_t)col.a),
    };
    return summa_scheme_list_from_array(items, 4u);
}

static SummaSchemeValue km_scm_make_alist_entry(const char* key, SummaSchemeValue val) {
    return summa_scheme_pair_make(summa_make_scheme_symbol(key), val);
}

static bool
km_scm_extract_alist_entry(const SummaSchemeValue* pair_val, const char** out_key, SummaSchemeValue* out_val) {
    if (!pair_val || pair_val->type != SummaSchemePairType || !pair_val->value.pair)
        return false;
    const char* key = km_scm_cstr(pair_val->value.pair->car);
    if (!key || !*key)
        return false;
    if (key[0] == ':')
        key++;
    if (!*key)
        return false;
    const SummaSchemeValue* cdr = &pair_val->value.pair->cdr;
    if (cdr->type == SummaSchemePairType && cdr->value.pair && cdr->value.pair->cdr.type == SummaSchemeNullType) {
        *out_val = cdr->value.pair->car;
    } else {
        *out_val = *cdr;
    }
    *out_key = key;
    return true;
}

static SummaSchemeError
km_scm_apply_theme_alist(KmCartridge* c, const char* fn_name, SummaSchemeValue alist, KmUiTheme* io_theme) {
    if (!summa_scheme_is_proper_list(&alist, nullptr)) {
        snprintf(c->last_host_err, sizeof(c->last_host_err), "%.32s: expected theme alist", fn_name);
        return summa_make_error(c->last_host_err);
    }

    /* Pass 1: validate entries and apply `preset` first so explicit overrides win. */
    for (const SummaSchemeValue* cur = &alist; cur->type == SummaSchemePairType && cur->value.pair;
         cur                         = &cur->value.pair->cdr) {
        const char*      key = nullptr;
        SummaSchemeValue val = {0};
        if (!km_scm_extract_alist_entry(&cur->value.pair->car, &key, &val)) {
            snprintf(c->last_host_err, sizeof(c->last_host_err), "%.32s: invalid theme alist entry", fn_name);
            return summa_make_error(c->last_host_err);
        }
        if (strcmp(key, "preset") == 0) {
            const char* pname = km_scm_cstr(val);
            if (!pname || !km_ui_theme_preset(pname, io_theme)) {
                snprintf(c->last_host_err,
                         sizeof(c->last_host_err),
                         "%.32s: unknown preset '%.48s'",
                         fn_name,
                         pname ? pname : "<non-string>");
                return summa_make_error(c->last_host_err);
            }
        }
    }

    /* Pass 2: apply individual field overrides. */
    for (const SummaSchemeValue* cur = &alist; cur->type == SummaSchemePairType && cur->value.pair;
         cur                         = &cur->value.pair->cdr) {
        const char*      key = nullptr;
        SummaSchemeValue val = {0};
        km_scm_extract_alist_entry(&cur->value.pair->car, &key, &val);
        if (strcmp(key, "preset") == 0)
            continue;

        bool matched = false;
        for (size_t i = 0u; i < sizeof(KM_THEME_COLOR_FIELDS) / sizeof(KM_THEME_COLOR_FIELDS[0]); ++i) {
            if (strcmp(key, KM_THEME_COLOR_FIELDS[i].name) == 0) {
                KmColor col = {0};
                if (!km_scm_parse_theme_color(val, &col)) {
                    snprintf(
                        c->last_host_err, sizeof(c->last_host_err), "%.32s: invalid color for '%.48s'", fn_name, key);
                    return summa_make_error(c->last_host_err);
                }
                *(KmColor*)((char*)io_theme + KM_THEME_COLOR_FIELDS[i].offset) = col;
                matched                                                        = true;
                break;
            }
        }
        if (matched)
            continue;

        for (size_t i = 0u; i < sizeof(KM_THEME_FLOAT_FIELDS) / sizeof(KM_THEME_FLOAT_FIELDS[0]); ++i) {
            if (strcmp(key, KM_THEME_FLOAT_FIELDS[i].name) == 0) {
                float fv = 0.0f;
                if (!km_scm_float(val, &fv) || !isfinite(fv)) {
                    snprintf(
                        c->last_host_err, sizeof(c->last_host_err), "%.32s: invalid number for '%.48s'", fn_name, key);
                    return summa_make_error(c->last_host_err);
                }
                *(float*)((char*)io_theme + KM_THEME_FLOAT_FIELDS[i].offset) = fv;
                matched                                                      = true;
                break;
            }
        }
        if (matched)
            continue;

        if (strcmp(key, "font-id") == 0) {
            int64_t fid = 0;
            if (!km_scm_int(val, &fid) || fid < 0 || fid > (int64_t)UINT32_MAX) {
                snprintf(c->last_host_err, sizeof(c->last_host_err), "%.32s: invalid font-id", fn_name);
                return summa_make_error(c->last_host_err);
            }
            io_theme->font_id = (KmFontId)fid;
            continue;
        }
        if (strcmp(key, "ellipsis") == 0) {
            if (val.type != SummaSchemeBooleanType) {
                snprintf(c->last_host_err, sizeof(c->last_host_err), "%.32s: ellipsis expects boolean", fn_name);
                return summa_make_error(c->last_host_err);
            }
            io_theme->enable_ellipsis = val.value.boolean.value;
            continue;
        }

        snprintf(c->last_host_err, sizeof(c->last_host_err), "%.32s: unknown theme key '%.48s'", fn_name, key);
        return summa_make_error(c->last_host_err);
    }
    return summa_success();
}

static SummaSchemeError
km_ffi_ui_theme_presets(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)ud;
    if (args->length != 0u)
        return summa_make_error("km/ui-theme-presets expects 0 arguments");
    size_t n = km_ui_theme_preset_count();
    if (n == 0u) {
        *out = summa_make_scheme_null();
        return summa_success();
    }
    SummaSchemeValue* items = calloc(n, sizeof(*items));
    if (!items)
        return summa_make_error("km/ui-theme-presets: out of memory");
    for (size_t i = 0u; i < n; ++i) {
        const char* name = km_ui_theme_preset_name(i);
        items[i]         = summa_make_scheme_string(name ? name : "");
    }
    *out = summa_scheme_list_from_array(items, n);
    free(items);
    return summa_success();
}

static SummaSchemeError
km_ffi_ui_theme_preset(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c    = ud;
    const char*  name = args->length == 1u ? km_scm_cstr(args->value[0]) : nullptr;
    if (!name)
        return summa_make_error("km/ui-theme-preset! expects (name)");
    *out = summa_make_scheme_boolean(km_ui_set_theme_preset(&c->engine->ui, name));
    return summa_success();
}

static SummaSchemeError
km_ffi_ui_set_theme(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c = ud;
    if (args->length != 1u)
        return summa_make_error("km/ui-set-theme! expects (alist-or-preset)");
    if (args->value[0].type == SummaSchemeStringType || args->value[0].type == SummaSchemeSymbolType) {
        const char* pname = km_scm_cstr(args->value[0]);
        *out              = summa_make_scheme_boolean(pname && km_ui_set_theme_preset(&c->engine->ui, pname));
        return summa_success();
    }
    KmUiTheme        next = km_ui_get_theme(&c->engine->ui);
    SummaSchemeError err  = km_scm_apply_theme_alist(c, "km/ui-set-theme!", args->value[0], &next);
    if (err.had)
        return err;
    km_ui_set_theme(&c->engine->ui, next);
    *out = summa_make_scheme_boolean(true);
    return summa_success();
}

static SummaSchemeError
km_ffi_ui_push_theme(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c = ud;
    if (args->length > 1u)
        return summa_make_error("km/ui-push-theme! expects ([preset-name-or-alist])");
    if (args->length == 0u) {
        *out = summa_make_scheme_boolean(km_ui_push_theme(&c->engine->ui, km_ui_get_theme(&c->engine->ui)));
        return summa_success();
    }
    if (args->value[0].type == SummaSchemeStringType || args->value[0].type == SummaSchemeSymbolType) {
        const char* pname = km_scm_cstr(args->value[0]);
        KmUiTheme   next  = {0};
        if (!pname || !km_ui_theme_preset(pname, &next)) {
            *out = summa_make_scheme_boolean(false);
            return summa_success();
        }
        *out = summa_make_scheme_boolean(km_ui_push_theme(&c->engine->ui, next));
        return summa_success();
    }
    KmUiTheme        next = km_ui_get_theme(&c->engine->ui);
    SummaSchemeError err  = km_scm_apply_theme_alist(c, "km/ui-push-theme!", args->value[0], &next);
    if (err.had)
        return err;
    *out = summa_make_scheme_boolean(km_ui_push_theme(&c->engine->ui, next));
    return summa_success();
}

static SummaSchemeError
km_ffi_ui_pop_theme(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c = ud;
    if (args->length != 0u)
        return summa_make_error("km/ui-pop-theme! expects 0 arguments");
    *out = summa_make_scheme_boolean(km_ui_pop_theme(&c->engine->ui));
    return summa_success();
}

static SummaSchemeError
km_ffi_ui_get_theme(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c = ud;
    if (args->length != 0u)
        return summa_make_error("km/ui-get-theme expects 0 arguments");
    KmUiTheme        t           = km_ui_get_theme(&c->engine->ui);
    SummaSchemeValue entries[23] = {0};
    size_t           idx         = 0u;
    for (size_t i = 0u; i < sizeof(KM_THEME_COLOR_FIELDS) / sizeof(KM_THEME_COLOR_FIELDS[0]); ++i) {
        KmColor col    = *(const KmColor*)((const char*)&t + KM_THEME_COLOR_FIELDS[i].offset);
        entries[idx++] = km_scm_make_alist_entry(KM_THEME_COLOR_FIELDS[i].name, km_scm_make_color_list(col));
    }
    for (size_t i = 0u; i < sizeof(KM_THEME_FLOAT_FIELDS) / sizeof(KM_THEME_FLOAT_FIELDS[0]); ++i) {
        float fv = *(const float*)((const char*)&t + KM_THEME_FLOAT_FIELDS[i].offset);
        entries[idx++] =
            km_scm_make_alist_entry(KM_THEME_FLOAT_FIELDS[i].name, summa_make_scheme_floating((double)fv));
    }
    entries[idx++] = km_scm_make_alist_entry("font-id", summa_make_scheme_integer((int64_t)t.font_id));
    entries[idx++] = km_scm_make_alist_entry("ellipsis", summa_make_scheme_boolean(t.enable_ellipsis));
    *out           = summa_scheme_list_from_array(entries, idx);
    return summa_success();
}

static SummaSchemeError
km_ffi_ui_measure_text(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c = ud;
    const char*  s = args->length == 1u ? km_scm_cstr(args->value[0]) : nullptr;
    if (!s)
        return summa_make_error("km/ui-measure-text expects (str)");
    KmVec2           m   = km_ui_measure_text(&c->engine->ui, s);
    SummaSchemeValue v[] = {
        summa_make_scheme_floating((double)m.x),
        summa_make_scheme_floating((double)m.y),
    };
    *out = summa_scheme_list_from_array(v, 2u);
    return summa_success();
}

static SummaSchemeError
km_ffi_ui_fit_text(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c     = ud;
    const char*  s     = args->length >= 1u ? km_scm_cstr(args->value[0]) : nullptr;
    float        max_w = 0.0f;
    if (!s || args->length != 2u || !km_scm_float(args->value[1], &max_w))
        return summa_make_error("km/ui-fit-text expects (str max-width)");
    char   stack_buf[512];
    size_t need     = strlen(s) + 8u;
    char*  heap_buf = need > sizeof(stack_buf) ? malloc(need) : nullptr;
    if (need > sizeof(stack_buf) && !heap_buf)
        return summa_make_error("km/ui-fit-text: out of memory");
    char*  buf = heap_buf ? heap_buf : stack_buf;
    size_t cap = heap_buf ? need : sizeof(stack_buf);
    km_ui_fit_text(&c->engine->ui, s, max_w, buf, cap);
    *out = summa_make_scheme_string(buf);
    free(heap_buf);
    return summa_success();
}

static SummaSchemeError
km_ffi_compile_spirv(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)ud;
    const char* src = args->length == 1 ? km_scm_cstr(args->value[0]) : nullptr;
    if (!src)
        return summa_make_error("km/compile-spirv expects 1 string");
    SummaSpirvResult res = summa_spirv_compile(src);
    if (!res.ok) {
        summa_spirv_free(&res);
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    size_t wc = res.word_count;
    summa_spirv_free(&res);
    *out = summa_make_scheme_integer((int64_t)wc);
    return summa_success();
}

static SummaSchemeError
km_ffi_compile_msl(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)ud;
    const char* src = args->length == 1 ? km_scm_cstr(args->value[0]) : nullptr;
    if (!src)
        return summa_make_error("km/compile-msl expects 1 string");
    SummaSpirvTextResult res = summa_spirv_compile_msl(src);
    if (!res.ok) {
        summa_spirv_text_free(&res);
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    *out = summa_make_scheme_string(res.source);
    summa_spirv_text_free(&res);
    return summa_success();
}

static SummaSchemeError
km_ffi_set_shader(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c  = ud;
    const char*  vs = args->length >= 1 ? km_scm_cstr(args->value[0]) : nullptr;
    const char*  fs = args->length == 2 ? km_scm_cstr(args->value[1]) : nullptr;
    if (!vs || !fs)
        return summa_make_error("km/set-shader! expects (vert-src frag-src)");
    SummaSpirvResult     vsp = summa_spirv_compile(vs);
    SummaSpirvResult     fsp = summa_spirv_compile(fs);
    SummaSpirvTextResult vml = summa_spirv_compile_msl(vs);
    SummaSpirvTextResult fml = summa_spirv_compile_msl(fs);
    bool                 ok  = vsp.ok && fsp.ok && vml.ok && fml.ok;
    summa_spirv_free(&vsp);
    summa_spirv_free(&fsp);
    summa_spirv_text_free(&vml);
    summa_spirv_text_free(&fml);
    if (ok) {
        free(c->custom_vert_scm);
        free(c->custom_frag_scm);
        c->custom_vert_scm   = km_cstr_dup(vs);
        c->custom_frag_scm   = km_cstr_dup(fs);
        c->has_custom_shader = (c->custom_vert_scm && c->custom_frag_scm);
    }
    *out = summa_make_scheme_boolean(ok);
    return summa_success();
}

static SummaSchemeError
km_ffi_set_state(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c   = ud;
    const char*  key = args->length >= 1 ? km_scm_cstr(args->value[0]) : nullptr;
    if (!key || args->length != 2)
        return summa_make_error("km/set-state! expects (key val)");
    SummaSchemeValue val = args->value[1];
    SummaDron        dv  = summa_dron_make_nil();
    switch (val.type) {
    case SummaSchemeBooleanType:
        dv = summa_dron_make_bool(val.value.boolean.value);
        break;
    case SummaSchemeIntegerType:
        dv = summa_dron_make_int(val.value.integer.value);
        break;
    case SummaSchemeBigIntType:
    case SummaSchemeRationalType: {
        double d = 0.0;
        summa_scheme_number_to_double(&val, &d);
        dv = summa_dron_make_float(d);
        break;
    }
    case SummaSchemeFloatingType:
        dv = summa_dron_make_float(val.value.floating.value);
        break;
    case SummaSchemeStringType:
        dv = summa_dron_make_string(val.value.string.value ? val.value.string.value->value : "");
        break;
    case SummaSchemeSymbolType:
        dv = summa_dron_make_symbol(val.value.symbol.value ? val.value.symbol.value->value : "");
        break;
    default:
        dv = summa_dron_make_nil();
        break;
    }
    km_engine_set_state(c->engine, key, dv);
    *out = summa_scheme_unspecified();
    return summa_success();
}

KmHostValue km_host_nil(void) {
    return (KmHostValue){.kind = KM_HOST_NIL};
}

KmHostValue km_host_bool(bool b) {
    KmHostValue v = {.kind = KM_HOST_BOOL};
    v.as.boolean  = b;
    return v;
}

KmHostValue km_host_int(int64_t i) {
    KmHostValue v = {.kind = KM_HOST_INT};
    v.as.integer  = i;
    return v;
}

KmHostValue km_host_uint64(uint64_t u) {
    KmHostValue v = {.kind = KM_HOST_UINT64};
    v.as.uinteger = u;
    return v;
}

KmHostValue km_host_float(double d) {
    KmHostValue v = {.kind = KM_HOST_FLOAT};
    v.as.floating = d;
    return v;
}

KmHostValue km_host_string_dup(const char* s) {
    KmHostValue v = {.kind = KM_HOST_STRING};
    v.as.string   = km_cstr_dup(s ? s : "");
    return v;
}

KmHostValue km_host_string_take(char* owned) {
    KmHostValue v = {.kind = KM_HOST_STRING};
    v.as.string   = owned;
    return v;
}

KmHostValue km_host_symbol_dup(const char* s) {
    KmHostValue v = {.kind = KM_HOST_SYMBOL};
    v.as.string   = km_cstr_dup(s ? s : "");
    return v;
}

KmHostValue km_host_pair_new(KmHostValue car, KmHostValue cdr) {
    KmHostValue* pcar = calloc(1u, sizeof(KmHostValue));
    KmHostValue* pcdr = calloc(1u, sizeof(KmHostValue));
    if (!pcar || !pcdr) {
        free(pcar);
        free(pcdr);
        km_host_value_free(&car);
        km_host_value_free(&cdr);
        return km_host_nil();
    }
    *pcar         = car;
    *pcdr         = cdr;
    KmHostValue v = {.kind = KM_HOST_PAIR};
    v.as.pair.car = pcar;
    v.as.pair.cdr = pcdr;
    return v;
}

KmHostValue km_host_list_new(size_t initial_cap) {
    KmHostValue v = {.kind = KM_HOST_LIST};
    if (initial_cap > 0) {
        v.as.list.items = calloc(initial_cap, sizeof(KmHostValue));
        if (v.as.list.items)
            v.as.list.cap = initial_cap;
    }
    return v;
}

static bool km_host_seq_push(KmHostValue* seq, KmHostValue item) {
    if (seq->as.list.count == seq->as.list.cap) {
        size_t       next  = seq->as.list.cap ? seq->as.list.cap * 2u : 8u;
        KmHostValue* grown = realloc(seq->as.list.items, next * sizeof(KmHostValue));
        if (!grown) {
            km_host_value_free(&item);
            return false;
        }
        seq->as.list.items = grown;
        seq->as.list.cap   = next;
    }
    seq->as.list.items[seq->as.list.count++] = item;
    return true;
}

bool km_host_list_push(KmHostValue* list, KmHostValue item) {
    if (!list || list->kind != KM_HOST_LIST) {
        km_host_value_free(&item);
        return false;
    }
    return km_host_seq_push(list, item);
}

KmHostValue km_host_vector_new(size_t initial_cap) {
    KmHostValue v = {.kind = KM_HOST_VECTOR};
    if (initial_cap > 0) {
        v.as.list.items = calloc(initial_cap, sizeof(KmHostValue));
        if (v.as.list.items)
            v.as.list.cap = initial_cap;
    }
    return v;
}

bool km_host_vector_push(KmHostValue* vec, KmHostValue item) {
    if (!vec || vec->kind != KM_HOST_VECTOR) {
        km_host_value_free(&item);
        return false;
    }
    return km_host_seq_push(vec, item);
}

KmHostValue km_host_bytevector_dup(const uint8_t* bytes, size_t len) {
    KmHostValue v = {.kind = KM_HOST_BYTEVECTOR};
    if (len > 0 && bytes) {
        v.as.bytes.data = malloc(len);
        if (v.as.bytes.data) {
            memcpy(v.as.bytes.data, bytes, len);
            v.as.bytes.len = len;
        }
    }
    return v;
}

static KmHostValue km_host_retain(KmHostValueKind kind, const SummaSchemeValue* value) {
    SummaSchemeValue* held = calloc(1, sizeof(*held));
    if (!held)
        return km_host_nil();
    summa_scheme_value_copy(held, value);
    return (KmHostValue){.kind = kind, .as.proc = held};
}

KmHostValue km_host_value_clone(const KmHostValue* src) {
    if (!src)
        return km_host_nil();
    switch (src->kind) {
    case KM_HOST_BOOL:
        return km_host_bool(src->as.boolean);
    case KM_HOST_INT:
        return km_host_int(src->as.integer);
    case KM_HOST_UINT64:
        return km_host_uint64(src->as.uinteger);
    case KM_HOST_FLOAT:
        return km_host_float(src->as.floating);
    case KM_HOST_STRING:
        return km_host_string_dup(src->as.string ? src->as.string : "");
    case KM_HOST_SYMBOL:
        return km_host_symbol_dup(src->as.string ? src->as.string : "");
    case KM_HOST_PAIR:
        return km_host_pair_new(km_host_value_clone(src->as.pair.car), km_host_value_clone(src->as.pair.cdr));
    case KM_HOST_LIST: {
        KmHostValue lv = km_host_list_new(src->as.list.count);
        for (size_t i = 0; i < src->as.list.count; ++i) {
            km_host_list_push(&lv, km_host_value_clone(&src->as.list.items[i]));
        }
        return lv;
    }
    case KM_HOST_VECTOR: {
        KmHostValue vec = km_host_vector_new(src->as.list.count);
        for (size_t i = 0; i < src->as.list.count; ++i) {
            km_host_vector_push(&vec, km_host_value_clone(&src->as.list.items[i]));
        }
        return vec;
    }
    case KM_HOST_BYTEVECTOR:
        return km_host_bytevector_dup(src->as.bytes.data, src->as.bytes.len);
    case KM_HOST_PROC:
    case KM_HOST_VALUE:
        return src->as.proc ? km_host_retain(src->kind, src->as.proc) : km_host_nil();
    case KM_HOST_NIL:
    default:
        return km_host_nil();
    }
}

bool km_host_proc_same(const KmHostValue* a, const KmHostValue* b) {
    if (!a || !b || a->kind != KM_HOST_PROC || b->kind != KM_HOST_PROC || !a->as.proc || !b->as.proc)
        return false;
    const SummaSchemeValue* va = a->as.proc;
    const SummaSchemeValue* vb = b->as.proc;
    if (va->type != vb->type)
        return false;
    switch (va->type) {
    case SummaSchemeContinuationType:
        return va->value.continuation == vb->value.continuation;
    case SummaSchemeParameterType:
        return va->value.parameter == vb->value.parameter;
    default:
        return va->value.procedure == vb->value.procedure;
    }
}

bool km_host_value_same(const KmHostValue* a, const KmHostValue* b) {
    if (!a || !b || a->kind != KM_HOST_VALUE || b->kind != KM_HOST_VALUE || !a->as.proc || !b->as.proc)
        return false;
    const SummaSchemeValue* va = a->as.proc;
    switch (va->type) {
    case SummaSchemeBooleanType:
    case SummaSchemeIntegerType:
    case SummaSchemeSymbolType:
    case SummaSchemeStringType:
        return summa_scheme_value_equals(va, b->as.proc);
    default:
        return false;
    }
}

void km_host_value_free(KmHostValue* val) {
    if (!val)
        return;
    if (val->kind == KM_HOST_STRING || val->kind == KM_HOST_SYMBOL) {
        free(val->as.string);
    } else if (val->kind == KM_HOST_PAIR) {
        if (val->as.pair.car) {
            km_host_value_free(val->as.pair.car);
            free(val->as.pair.car);
        }
        if (val->as.pair.cdr) {
            km_host_value_free(val->as.pair.cdr);
            free(val->as.pair.cdr);
        }
    } else if (val->kind == KM_HOST_LIST || val->kind == KM_HOST_VECTOR) {
        for (size_t i = 0; i < val->as.list.count; ++i) {
            km_host_value_free(&val->as.list.items[i]);
        }
        free(val->as.list.items);
    } else if (val->kind == KM_HOST_BYTEVECTOR) {
        free(val->as.bytes.data);
    } else if ((val->kind == KM_HOST_PROC || val->kind == KM_HOST_VALUE) && val->as.proc) {
        summa_scheme_value_free(val->as.proc);
        free(val->as.proc);
    }
    memset(val, 0, sizeof(*val));
}

static KmHostValue km_scm_to_host_val(SummaSchemeValue v) {
    switch (v.type) {
    case SummaSchemeBooleanType:
        return km_host_bool(v.value.boolean.value);
    case SummaSchemeIntegerType:
        return km_host_int(v.value.integer.value);
    case SummaSchemeBigIntType:
    case SummaSchemeRationalType: {
        double d = 0.0;
        summa_scheme_number_to_double(&v, &d);
        return km_host_float(d);
    }
    case SummaSchemeFloatingType:
        return km_host_float(v.value.floating.value);
    case SummaSchemeStringType:
        return km_host_string_dup(v.value.string.value ? v.value.string.value->value : "");
    case SummaSchemeSymbolType:
        return km_host_string_dup(v.value.symbol.value ? v.value.symbol.value->value : "");
    case SummaSchemeSynIdType:
        return km_host_string_dup((v.value.syn_id && v.value.syn_id->sym) ? v.value.syn_id->sym->value : "");
    case SummaSchemeCharacterType: {
        char ch[5];
        km_utf8_encode(v.value.character.value, ch);
        return km_host_string_dup(ch);
    }
    case SummaSchemeNullType:
        return km_host_list_new(0);
    case SummaSchemePairType: {
        KmHostValue             lv           = km_host_list_new(0);
        const SummaSchemeValue* cur          = &v;
        const SummaSchemeValue* slow         = &v;
        const SummaSchemeValue* fast         = &v;
        bool                    advance_slow = false;
        while (cur->type == SummaSchemePairType && cur->value.pair) {
            km_host_list_push(&lv, km_scm_to_host_val(cur->value.pair->car));
            cur = &cur->value.pair->cdr;
            if (fast->type == SummaSchemePairType && fast->value.pair)
                fast = &fast->value.pair->cdr;
            if (advance_slow) {
                if (slow->type == SummaSchemePairType && slow->value.pair)
                    slow = &slow->value.pair->cdr;
                if (fast->type == SummaSchemePairType && slow->type == SummaSchemePairType &&
                    fast->value.pair == slow->value.pair)
                    break;
            }
            advance_slow = !advance_slow;
        }
        if (cur->type != SummaSchemeNullType && cur->type != SummaSchemePairType) {
            /* Dotted: keep the tail, so an alist entry such as ("NAME" . "value") arrives as a KM_HOST_PAIR. */
            KmHostValue acc = km_scm_to_host_val(*cur);
            for (size_t i = lv.as.list.count; i > 0; --i)
                acc = km_host_pair_new(lv.as.list.items[i - 1], acc);
            free(lv.as.list.items);
            return acc;
        }
        return lv;
    }
    case SummaSchemeVectorType: {
        SummaList   sl  = v.value.vector.value;
        size_t      len = sl ? sl->length : 0;
        KmHostValue lv  = km_host_list_new(len);
        for (size_t i = 0; i < len; ++i) {
            km_host_list_push(&lv, km_scm_to_host_val(sl->value[i]));
        }
        return lv;
    }
    case SummaSchemeBytevectorType: {
        SummaSchemeBytevectorData bv  = v.value.bytevector.value;
        size_t                    len = bv ? bv->length : 0;
        KmHostValue               lv  = km_host_list_new(len);
        for (size_t i = 0; i < len; ++i) {
            km_host_list_push(&lv, km_host_int((int64_t)bv->data[i]));
        }
        return lv;
    }
    case SummaSchemeProcedureType:
    case SummaSchemeContinuationType:
    case SummaSchemeParameterType:
        return km_host_retain(KM_HOST_PROC, &v);
    default:
        return km_host_nil();
    }
}

KmHostValue km_host_value_convert(const KmHostValue* val) {
    return val && val->kind == KM_HOST_VALUE && val->as.proc
               ? km_scm_to_host_val(*(const SummaSchemeValue*)val->as.proc)
               : km_host_value_clone(val);
}

static SummaSchemeValue km_host_to_scm_val(const KmHostValue* hv) {
    if (!hv)
        return summa_scheme_unspecified();
    switch (hv->kind) {
    case KM_HOST_BOOL:
        return summa_make_scheme_boolean(hv->as.boolean);
    case KM_HOST_INT:
        return summa_make_scheme_integer(hv->as.integer);
    case KM_HOST_UINT64:
        if (hv->as.uinteger <= (uint64_t)INT64_MAX) {
            return summa_make_scheme_integer((int64_t)hv->as.uinteger);
        }
        {
            char num[32];
            snprintf(num, sizeof(num), "%llu", (unsigned long long)hv->as.uinteger);
            SummaSchemeValue parsed = summa_make_scheme_integer(0);
            SummaSchemeError err    = summa_scheme_read(nullptr, num, nullptr, &parsed);
            if (err.had)
                return summa_make_scheme_floating((double)hv->as.uinteger);
            return parsed;
        }
    case KM_HOST_FLOAT:
        return summa_make_scheme_floating(hv->as.floating);
    case KM_HOST_STRING:
        return summa_make_scheme_string(hv->as.string ? hv->as.string : "");
    case KM_HOST_SYMBOL:
        return summa_make_scheme_symbol(hv->as.string ? hv->as.string : "");
    case KM_HOST_PAIR:
        return summa_scheme_pair_make(km_host_to_scm_val(hv->as.pair.car), km_host_to_scm_val(hv->as.pair.cdr));
    case KM_HOST_LIST: {
        size_t           n   = hv->as.list.count;
        SummaSchemeValue acc = summa_make_scheme_null();
        for (size_t i = n; i > 0; --i) {
            SummaSchemeValue elem = km_host_to_scm_val(&hv->as.list.items[i - 1]);
            acc                   = summa_scheme_pair_make(elem, acc);
        }
        return acc;
    }
    case KM_HOST_VECTOR: {
        size_t            n    = hv->as.list.count;
        SummaSchemeValue* vals = n > 0 ? calloc(n, sizeof(SummaSchemeValue)) : nullptr;
        if (n > 0 && !vals)
            return summa_make_scheme_vector(summa_scheme_list_make_empty());
        for (size_t i = 0; i < n; ++i) {
            vals[i] = km_host_to_scm_val(&hv->as.list.items[i]);
        }
        SummaList sl = (n > 0) ? summa_scheme_list_make(vals, n) : summa_scheme_list_make_empty();
        free(vals);
        return summa_make_scheme_vector(sl);
    }
    case KM_HOST_BYTEVECTOR: {
        SummaSchemeBytevectorData bv =
            (hv->as.bytes.len > 0 && hv->as.bytes.data)
                ? summa_scheme_bytevector_make_from_bytes(hv->as.bytes.data, hv->as.bytes.len)
                : summa_scheme_bytevector_make(0u, 0u);
        return summa_make_scheme_bytevector(bv);
    }
    case KM_HOST_PROC:
    case KM_HOST_VALUE: {
        if (!hv->as.proc)
            return summa_scheme_unspecified();
        SummaSchemeValue proc = {};
        summa_scheme_value_copy(&proc, hv->as.proc);
        return proc;
    }
    case KM_HOST_NIL:
    default:
        return summa_scheme_unspecified();
    }
}

static SummaSchemeError km_ffi_host_native_trampoline(const SummaSchemeEnvironment env,
                                                      const SummaList              args,
                                                      void*                        ud,
                                                      SummaSchemeValue*            out) {
    (void)env;
    KmHostNativeNode* node = ud;
    if (!node || !node->fn || !node->cart)
        return summa_make_error("host native: invalid registration");
    if (node->cart->host_locked)
        return summa_make_error("the host cannot be called from here");
    size_t       argc = args ? args->length : 0;
    KmHostValue* argv = argc > 0 ? calloc(argc, sizeof(KmHostValue)) : nullptr;
    if (argc > 0 && !argv)
        return summa_make_error("host native: out of memory");
    for (size_t i = 0; i < argc; ++i) {
        argv[i] = node->keep_args && i >= node->keep_first ? km_host_retain(KM_HOST_VALUE, &args->value[i])
                                                           : km_scm_to_host_val(args->value[i]);
    }
    KmHostValue host_out     = km_host_nil();
    char        err_buf[256] = {0};
    bool        ok           = node->fn(argc, argv, &host_out, err_buf, sizeof(err_buf), node->userdata);
    for (size_t i = 0; i < argc; ++i) {
        km_host_value_free(&argv[i]);
    }
    free(argv);
    if (!ok) {
        km_host_value_free(&host_out);
        snprintf(node->cart->last_host_err,
                 sizeof(node->cart->last_host_err),
                 "%.255s",
                 err_buf[0] ? err_buf : "host native failed");
        return summa_make_error(node->cart->last_host_err);
    }
    *out = km_host_to_scm_val(&host_out);
    km_host_value_free(&host_out);
    return summa_success();
}

static SummaSchemeError
km_ffi_host_call(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c   = ud;
    const char*  cmd = args->length >= 1 ? km_scm_cstr(args->value[0]) : nullptr;
    const char*  arg = args->length >= 2 ? km_scm_cstr(args->value[1]) : "";
    if (!cmd || args->length < 1 || args->length > 2)
        return summa_make_error("km/host-call expects (cmd [arg])");
    if (c->host_locked)
        return summa_make_error("the host cannot be called from here");
    if (c->host_alloc_fn) {
        char* owned        = nullptr;
        char  err_buf[256] = {0};
        if (!c->host_alloc_fn(cmd, arg ? arg : "", &owned, err_buf, sizeof(err_buf), c->host_alloc_userdata)) {
            free(owned);
            snprintf(
                c->last_host_err, sizeof(c->last_host_err), "%.255s", err_buf[0] ? err_buf : "km/host-call failed");
            return summa_make_error(c->last_host_err);
        }
        *out = summa_make_scheme_string(owned ? owned : "");
        free(owned);
        return summa_success();
    }
    if (!c->host_fn)
        return summa_make_error("km/host-call: no host dispatcher attached");
    const size_t fallback_cap = 65536u;
    char*        resp         = calloc(1, fallback_cap);
    if (!resp)
        return summa_make_error("km/host-call: out of memory");
    if (!c->host_fn(cmd, arg ? arg : "", resp, fallback_cap, c->host_userdata)) {
        snprintf(c->last_host_err, sizeof(c->last_host_err), "%.255s", resp[0] ? resp : "km/host-call failed");
        free(resp);
        return summa_make_error(c->last_host_err);
    }
    *out = summa_make_scheme_string(resp);
    free(resp);
    return summa_success();
}

/* ── Media Host FFI (Textures, TTF Fonts, Audio) ────────────────────────── */

static KmTextureFilter km_parse_filter_arg(SummaSchemeValue v, KmTextureFilter fallback) {
    const char* s = km_scm_cstr(v);
    if (!s) {
        if (v.type == SummaSchemeBooleanType)
            return v.value.boolean.value ? KM_FILTER_LINEAR : KM_FILTER_NEAREST;
        return fallback;
    }
    if (strcmp(s, "nearest") == 0 || strcmp(s, ":nearest") == 0)
        return KM_FILTER_NEAREST;
    if (strcmp(s, "linear") == 0 || strcmp(s, ":linear") == 0)
        return KM_FILTER_LINEAR;
    return fallback;
}

static KmWaveKind km_parse_wave_arg(SummaSchemeValue v) {
    const char* s = km_scm_cstr(v);
    if (!s)
        return KM_WAVE_SINE;
    if (strcmp(s, "square") == 0 || strcmp(s, ":square") == 0)
        return KM_WAVE_SQUARE;
    if (strcmp(s, "triangle") == 0 || strcmp(s, ":triangle") == 0)
        return KM_WAVE_TRIANGLE;
    if (strcmp(s, "saw") == 0 || strcmp(s, ":saw") == 0)
        return KM_WAVE_SAW;
    if (strcmp(s, "noise") == 0 || strcmp(s, ":noise") == 0)
        return KM_WAVE_NOISE;
    return KM_WAVE_SINE;
}

static SummaSchemeError
km_ffi_load_texture(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c    = ud;
    const char*  path = args->length >= 1 ? km_scm_cstr(args->value[0]) : nullptr;
    if (!path || args->length < 1 || args->length > 2)
        return summa_make_error("km/load-texture expects (path [filter])");
    KmTextureFilter flt = args->length == 2 ? km_parse_filter_arg(args->value[1], KM_FILTER_LINEAR) : KM_FILTER_LINEAR;
    KmTextureId     id  = km_texture_load_file(&c->engine->textures, path, flt);
    *out                = summa_make_scheme_integer((int64_t)id);
    return summa_success();
}

static SummaSchemeError
km_ffi_create_texture(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c = ud;
    int64_t      w = 0, h = 0;
    if (args->length < 2 || args->length > 3 || !km_scm_int(args->value[0], &w) || !km_scm_int(args->value[1], &h) ||
        w <= 0 || h <= 0) {
        return summa_make_error("km/create-texture expects (width height [filter])");
    }
    KmTextureFilter flt =
        args->length == 3 ? km_parse_filter_arg(args->value[2], KM_FILTER_NEAREST) : KM_FILTER_NEAREST;
    KmTextureId id = km_texture_create_rgba(&c->engine->textures, (uint32_t)w, (uint32_t)h, nullptr, flt);
    *out           = summa_make_scheme_integer((int64_t)id);
    return summa_success();
}

static SummaSchemeError
km_ffi_texture_set_pixel(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c  = ud;
    int64_t      id = 0, x = 0, y = 0;
    KmColor      col = {0};
    if (args->length < 6 || !km_scm_int(args->value[0], &id) || !km_scm_int(args->value[1], &x) ||
        !km_scm_int(args->value[2], &y) || x < 0 || y < 0 || !km_scm_parse_color(args, 3, &col)) {
        return summa_make_error("km/texture-set-pixel! expects (tex-id x y r g b [a])");
    }
    bool ok = km_texture_set_pixel(&c->engine->textures, (KmTextureId)id, (uint32_t)x, (uint32_t)y, col);
    *out    = summa_make_scheme_boolean(ok);
    return summa_success();
}

static SummaSchemeError
km_ffi_texture_width(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c  = ud;
    int64_t      id = 0;
    if (args->length != 1 || !km_scm_int(args->value[0], &id))
        return summa_make_error("km/texture-width expects (tex-id)");
    const KmTexture* t = km_texture_get(&c->engine->textures, (KmTextureId)id);
    *out               = summa_make_scheme_integer(t ? (int64_t)t->width : 0);
    return summa_success();
}

static SummaSchemeError
km_ffi_texture_height(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c  = ud;
    int64_t      id = 0;
    if (args->length != 1 || !km_scm_int(args->value[0], &id))
        return summa_make_error("km/texture-height expects (tex-id)");
    const KmTexture* t = km_texture_get(&c->engine->textures, (KmTextureId)id);
    *out               = summa_make_scheme_integer(t ? (int64_t)t->height : 0);
    return summa_success();
}

static SummaSchemeError
km_ffi_texture(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c  = ud;
    int64_t      id = 0;
    float        x = 0, y = 0, w = 0, h = 0;
    if (args->length < 5 || !km_scm_int(args->value[0], &id) || !km_scm_float(args->value[1], &x) ||
        !km_scm_float(args->value[2], &y) || !km_scm_float(args->value[3], &w) || !km_scm_float(args->value[4], &h)) {
        return summa_make_error("km/texture expects (tex-id x y w h [r g b [a]])");
    }
    KmColor tint = km_color_rgba(255, 255, 255, 255);
    if (args->length > 5 && !km_scm_parse_color(args, 5, &tint))
        return summa_make_error("km/texture invalid tint color");
    km_draw_texture_rect(&c->engine->draw, (KmTextureId)id, (KmRect){x, y, w, h}, tint);
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError
km_ffi_sprite(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c  = ud;
    int64_t      id = 0;
    float        sx = 0, sy = 0, sw = 0, sh = 0, dx = 0, dy = 0, dw = 0, dh = 0;
    if (args->length < 9 || !km_scm_int(args->value[0], &id) || !km_scm_float(args->value[1], &sx) ||
        !km_scm_float(args->value[2], &sy) || !km_scm_float(args->value[3], &sw) ||
        !km_scm_float(args->value[4], &sh) || !km_scm_float(args->value[5], &dx) ||
        !km_scm_float(args->value[6], &dy) || !km_scm_float(args->value[7], &dw) ||
        !km_scm_float(args->value[8], &dh)) {
        return summa_make_error("km/sprite expects (tex-id sx sy sw sh dx dy dw dh [rot flip-x flip-y r g b a])");
    }
    float   rot    = 0.0f;
    bool    flip_x = false;
    bool    flip_y = false;
    KmColor tint   = km_color_rgba(255, 255, 255, 255);
    if (args->length >= 10 && !km_scm_float(args->value[9], &rot))
        return summa_make_error("km/sprite invalid rotation");
    if (args->length >= 11)
        flip_x = summa_scheme_truthy(&args->value[10]);
    if (args->length >= 12)
        flip_y = summa_scheme_truthy(&args->value[11]);
    if (args->length >= 13 && !km_scm_parse_color(args, 12, &tint))
        return summa_make_error("km/sprite invalid tint color");
    km_draw_sprite(&c->engine->draw,
                   (KmTextureId)id,
                   (KmRect){sx, sy, sw, sh},
                   (KmRect){dx, dy, dw, dh},
                   rot,
                   flip_x,
                   flip_y,
                   tint);
    *out = summa_scheme_unspecified();
    return summa_success();
}

/* ── 3D meshes ── */

/* Steps through a proper list or a vector; the length is checked up front, so a circular list is not one. */
typedef struct {
    const SummaSchemeValue* pair;
    const SummaSchemeValue* items;
    size_t                  left;
} KmScmSeq;

static bool km_scm_seq_open(const SummaSchemeValue* v, KmScmSeq* out) {
    *out = (KmScmSeq){0};
    if (v->type == SummaSchemeVectorType && v->value.vector.value) {
        out->items = v->value.vector.value->value;
        out->left  = v->value.vector.value->length;
        return true;
    }
    out->pair = v;
    return summa_scheme_is_proper_list(v, &out->left);
}

static const SummaSchemeValue* km_scm_seq_next(KmScmSeq* seq) {
    if (seq->left == 0u)
        return nullptr;
    seq->left--;
    if (seq->items)
        return seq->items++;
    const SummaSchemeValue* item = &seq->pair->value.pair->car;
    seq->pair                    = &seq->pair->value.pair->cdr;
    return item;
}

/* A number that is still finite as a float. */
static bool km_scm_finite_float(SummaSchemeValue v, float* out) {
    return km_scm_float(v, out) && isfinite(*out);
}

static bool km_scm_finite_vec3(const SummaList args, size_t start, KmVec3* out) {
    return args->length >= start + 3u && km_scm_finite_float(args->value[start], &out->x) &&
           km_scm_finite_float(args->value[start + 1u], &out->y) &&
           km_scm_finite_float(args->value[start + 2u], &out->z);
}

/* 0, which names no mesh, for anything that is not the handle of a live one. */
static KmMeshId km_scm_mesh(const KmCartridge* c, SummaSchemeValue v) {
    int64_t id = 0;
    if (!km_scm_int(v, &id) || id <= 0 || id > (int64_t)UINT32_MAX || !km_mesh_get(&c->engine->meshes, (KmMeshId)id))
        return 0u;
    return (KmMeshId)id;
}

/* Builds what follows the mesh handle in km/mesh-set!: (positions normals colors indices [uvs tex-id]). On an error
 * returns false with the problem in `why`; otherwise the caller frees both arrays. */
static bool km_scm_parse_mesh(const KmCartridge* c,
                              const SummaList    args,
                              size_t             start,
                              KmMeshVertex**     out_vertices,
                              size_t*            out_vertex_count,
                              uint32_t**         out_indices,
                              size_t*            out_index_count,
                              KmTextureId*       out_texture,
                              const char**       why) {
    KmScmSeq   positions, normals, colors, indices, uvs = {0};
    const bool has_uvs = args->length > start + 4u;
    if (args->length != start + 4u && args->length != start + 6u) {
        *why = "expects positions, normals, colors, indices, and optionally uvs and a tex-id";
        return false;
    }
    if (!km_scm_seq_open(&args->value[start], &positions) || !km_scm_seq_open(&args->value[start + 1u], &normals) ||
        !km_scm_seq_open(&args->value[start + 2u], &colors) || !km_scm_seq_open(&args->value[start + 3u], &indices) ||
        (has_uvs && !km_scm_seq_open(&args->value[start + 4u], &uvs))) {
        *why = "expects each part of the mesh to be a list or vector of numbers";
        return false;
    }
    const size_t vertex_count = positions.left / 3u;
    const size_t index_count  = indices.left;
    const bool   has_alpha    = vertex_count > 0u && colors.left == vertex_count * 4u;
    if (positions.left % 3u != 0u || normals.left != positions.left ||
        (!has_alpha && colors.left != vertex_count * 3u) || (has_uvs && uvs.left != vertex_count * 2u)) {
        *why = "expects 3 position, 3 normal, 3 or 4 color, and 2 uv numbers for every vertex";
        return false;
    }
    if (index_count % 3u != 0u) {
        *why = "expects 3 indices for every triangle";
        return false;
    }
    int64_t texture = 0;
    if (has_uvs && (!km_scm_int(args->value[start + 5u], &texture) || texture <= 0 || texture > KM_MAX_TEXTURES ||
                    !km_texture_get(&c->engine->textures, (KmTextureId)texture))) {
        *why = "expects the tex-id of a texture";
        return false;
    }

    /* One extra so that an empty mesh does not ask for zero bytes. */
    KmMeshVertex* vertices = calloc(vertex_count + 1u, sizeof(*vertices));
    uint32_t*     idx      = calloc(index_count + 1u, sizeof(*idx));
    if (!vertices || !idx)
        *why = "out of memory";
    for (size_t i = 0u; !*why && i < vertex_count; ++i) {
        KmMeshVertex* v         = &vertices[i];
        float* const  floats[8] = {&v->position.x,
                                   &v->position.y,
                                   &v->position.z,
                                   &v->normal.x,
                                   &v->normal.y,
                                   &v->normal.z,
                                   &v->uv.x,
                                   &v->uv.y};
        bool          ok        = true;
        for (int k = 0; ok && k < (has_uvs ? 8 : 6); ++k)
            ok = km_scm_finite_float(*km_scm_seq_next(k < 3 ? &positions : (k < 6 ? &normals : &uvs)), floats[k]);
        v->color.a                = 255u;
        uint8_t* const channel[4] = {&v->color.r, &v->color.g, &v->color.b, &v->color.a};
        for (int k = 0; ok && k < (has_alpha ? 4 : 3); ++k)
            ok = km_scm_u8(*km_scm_seq_next(&colors), channel[k]);
        if (!ok)
            *why = "expects finite numbers";
    }
    for (size_t i = 0u; !*why && i < index_count; ++i) {
        double d = 0.0;
        if (!km_scm_num(*km_scm_seq_next(&indices), &d) || !(d >= 0.0 && d < (double)vertex_count) || d != floor(d))
            *why = "index out of range";
        else
            idx[i] = (uint32_t)d;
    }
    if (*why) {
        free(vertices);
        free(idx);
        return false;
    }
    *out_vertices     = vertices;
    *out_vertex_count = vertex_count;
    *out_indices      = idx;
    *out_index_count  = index_count;
    *out_texture      = (KmTextureId)texture;
    return true;
}

static SummaSchemeError km_mesh_error(KmCartridge* c, const char* fn_name, const char* why) {
    snprintf(c->last_host_err, sizeof(c->last_host_err), "%.32s: %.200s", fn_name, why);
    return summa_make_error(c->last_host_err);
}

static SummaSchemeError
km_ffi_create_mesh(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge*  c            = ud;
    KmMeshVertex* vertices     = nullptr;
    uint32_t*     indices      = nullptr;
    size_t        vertex_count = 0u, index_count = 0u;
    KmTextureId   texture = 0u;
    const char*   why     = nullptr;
    if (!km_scm_parse_mesh(c, args, 0u, &vertices, &vertex_count, &indices, &index_count, &texture, &why))
        return km_mesh_error(c, "km/create-mesh", why);
    const KmMeshId id = km_mesh_create(&c->engine->meshes, vertices, vertex_count, indices, index_count, texture);
    free(vertices);
    free(indices);
    if (id == 0u)
        return km_mesh_error(c, "km/create-mesh", "out of memory or too many meshes");
    *out = summa_make_scheme_integer((int64_t)id);
    return summa_success();
}

static SummaSchemeError
km_ffi_mesh_set(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge*   c  = ud;
    const KmMeshId id = args->length > 0u ? km_scm_mesh(c, args->value[0]) : 0u;
    if (id == 0u)
        return summa_make_error("km/mesh-set!: not a mesh");
    KmMeshVertex* vertices     = nullptr;
    uint32_t*     indices      = nullptr;
    size_t        vertex_count = 0u, index_count = 0u;
    KmTextureId   texture = 0u;
    const char*   why     = nullptr;
    if (!km_scm_parse_mesh(c, args, 1u, &vertices, &vertex_count, &indices, &index_count, &texture, &why))
        return km_mesh_error(c, "km/mesh-set!", why);
    const bool ok = km_mesh_set(&c->engine->meshes, id, vertices, vertex_count, indices, index_count, texture);
    free(vertices);
    free(indices);
    if (!ok)
        return summa_make_error("km/mesh-set!: out of memory");
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError
km_ffi_free_mesh(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c = ud;
    if (args->length != 1u || !km_mesh_destroy(&c->engine->meshes, km_scm_mesh(c, args->value[0])))
        return summa_make_error("km/free-mesh! expects (mesh)");
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError
km_ffi_camera(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c = ud;
    double       x = 0.0, y = 0.0, z = 0.0;
    float        fov = 0.0f;
    KmVec3       dir = {0};
    KmVec3       up  = {0.0f, 1.0f, 0.0f};
    if ((args->length != 7u && args->length != 10u) || !km_scm_num(args->value[0], &x) ||
        !km_scm_num(args->value[1], &y) || !km_scm_num(args->value[2], &z) || !km_scm_finite_vec3(args, 3u, &dir) ||
        !km_scm_float(args->value[6], &fov) || (args->length == 10u && !km_scm_finite_vec3(args, 7u, &up)) ||
        !km_scene_set_camera(&c->engine->draw.scene, x, y, z, dir, up, fov)) {
        return summa_make_error("km/camera! expects (x y z dx dy dz fov [ux uy uz]): finite, a direction that is not "
                                "zero, and fov in radians between 0 and pi");
    }
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError
km_ffi_sun(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c   = ud;
    KmVec3       dir = {0};
    KmColor      col = {179, 179, 179, 255};
    if ((args->length != 3u && args->length != 6u) || !km_scm_finite_vec3(args, 0u, &dir) ||
        (args->length == 6u && !km_scm_parse_color(args, 3u, &col)) ||
        !km_scene_set_sun(&c->engine->draw.scene, dir, col)) {
        return summa_make_error("km/sun! expects (dx dy dz [r g b]) with a direction toward the sun that is not zero");
    }
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError
km_ffi_ambient(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c   = ud;
    KmColor      col = {0};
    if (args->length != 3u || !km_scm_parse_color(args, 0u, &col))
        return summa_make_error("km/ambient! expects (r g b)");
    km_scene_set_ambient(&c->engine->draw.scene, col);
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError
km_ffi_haze(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c     = ud;
    float        start = 0.0f, end = 0.0f;
    KmColor      col = {0};
    if (args->length != 5u || !km_scm_float(args->value[0], &start) || !km_scm_float(args->value[1], &end) ||
        !km_scm_parse_color(args, 2u, &col) || !km_scene_set_haze(&c->engine->draw.scene, start, end, col)) {
        return summa_make_error("km/haze! expects (start end r g b) with finite distances and 0 <= start < end");
    }
    *out = summa_scheme_unspecified();
    return summa_success();
}

/* A transform of 3, 6, 9, or 12 numbers, followed by r g b a when `tint` is not null and there are 4 more. */
static bool km_scm_parse_transform(const SummaSchemeValue* v, KmTransform* out, KmColor* tint) {
    KmScmSeq seq;
    if (!km_scm_seq_open(v, &seq))
        return false;
    const bool   has_tint = tint && seq.left % 3u == 1u;
    const size_t n        = has_tint && seq.left >= 4u ? seq.left - 4u : seq.left;
    if (n != 3u && n != 6u && n != 9u && n != 12u)
        return false;
    double d[12];
    float  f[12];
    for (size_t i = 0u; i < n; ++i) {
        if (!km_scm_num(*km_scm_seq_next(&seq), &d[i]) || !isfinite(d[i]))
            return false;
        /* Positions stay doubles; anything else has to fit a float. */
        const bool is_position = n == 12u ? i % 4u == 3u : i < 3u;
        f[i]                   = is_position ? 0.0f : (float)d[i];
        if (!isfinite(f[i]))
            return false;
    }
    if (has_tint) {
        uint8_t* const channel[4] = {&tint->r, &tint->g, &tint->b, &tint->a};
        for (int k = 0; k < 4; ++k) {
            if (!km_scm_u8(*km_scm_seq_next(&seq), channel[k]))
                return false;
        }
    }
    if (n == 12u) {
        *out = (KmTransform){
            .basis = {{f[0], f[1], f[2]}, {f[4], f[5], f[6]}, {f[8], f[9], f[10]}},
            .x     = d[3],
            .y     = d[7],
            .z     = d[11],
        };
    } else if (n == 3u) {
        *out = (KmTransform){
            .basis = {{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}}, .x = d[0], .y = d[1], .z = d[2]};
    } else {
        const bool scaled = n == 9u;
        *out              = km_transform_euler(
            d[0], d[1], d[2], f[3], f[4], f[5], scaled ? f[6] : 1.0f, scaled ? f[7] : 1.0f, scaled ? f[8] : 1.0f);
    }
    return true;
}

static SummaSchemeError
km_ffi_draw_mesh(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge*   c  = ud;
    const KmMeshId id = args->length > 0u ? km_scm_mesh(c, args->value[0]) : 0u;
    if (id == 0u)
        return summa_make_error("km/draw-mesh: not a mesh");
    KmScene* scene = &c->engine->draw.scene;
    if (!scene->has_camera)
        return summa_make_error("km/draw-mesh: call km/camera! first in every frame");
    KmTransform transform = {0};
    KmColor     tint      = {255, 255, 255, 255};
    if (args->length < 2u || !km_scm_parse_transform(&args->value[1], &transform, nullptr) ||
        (args->length > 2u && !km_scm_parse_color(args, 2u, &tint))) {
        return summa_make_error("km/draw-mesh expects (mesh transform [r g b [a]]) with a transform of 3, 6, 9, or 12 "
                                "finite numbers");
    }
    if (!km_scene_draw(scene, id, &transform, tint))
        return summa_make_error("km/draw-mesh: out of memory");
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError
km_ffi_draw_meshes(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge*   c  = ud;
    const KmMeshId id = args->length > 0u ? km_scm_mesh(c, args->value[0]) : 0u;
    if (id == 0u)
        return summa_make_error("km/draw-meshes: not a mesh");
    KmScene* scene = &c->engine->draw.scene;
    if (!scene->has_camera)
        return summa_make_error("km/draw-meshes: call km/camera! first in every frame");
    KmScmSeq copies;
    if (args->length != 2u || !km_scm_seq_open(&args->value[1], &copies))
        return summa_make_error("km/draw-meshes expects (mesh copies)");
    const size_t before = scene->draw_count;
    for (const SummaSchemeValue* v = km_scm_seq_next(&copies); v; v = km_scm_seq_next(&copies)) {
        KmTransform transform = {0};
        KmColor     tint      = {255, 255, 255, 255};
        if (!km_scm_parse_transform(v, &transform, &tint)) {
            scene->draw_count = before;
            return summa_make_error("km/draw-meshes: each copy is a transform of 3, 6, 9, or 12 finite numbers, "
                                    "optionally followed by r g b a");
        }
        if (!km_scene_draw(scene, id, &transform, tint)) {
            scene->draw_count = before;
            return summa_make_error("km/draw-meshes: out of memory");
        }
    }
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError
km_ffi_load_font(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c    = ud;
    const char*  path = args->length >= 1 ? km_scm_cstr(args->value[0]) : nullptr;
    float        sz   = 16.0f;
    if (!path || args->length != 2 || !km_scm_float(args->value[1], &sz))
        return summa_make_error("km/load-font expects (path pixel-height)");
    KmFontId id = km_font_load_ttf_file(&c->engine->fonts, &c->engine->textures, path, sz);
    *out        = summa_make_scheme_integer((int64_t)id);
    return summa_success();
}

static SummaSchemeError
km_ffi_text_font(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c   = ud;
    int64_t      fid = 0;
    const char*  s   = args->length >= 2 ? km_scm_cstr(args->value[1]) : nullptr;
    float        x = 0, y = 0;
    if (!s || args->length < 4 || !km_scm_int(args->value[0], &fid) || !km_scm_float(args->value[2], &x) ||
        !km_scm_float(args->value[3], &y)) {
        return summa_make_error("km/text-font expects (font-id str x y [r g b [a]])");
    }
    KmColor col = km_color_rgba(255, 255, 255, 255);
    if (args->length > 4 && !km_scm_parse_color(args, 4, &col))
        return summa_make_error("km/text-font invalid color");
    km_draw_text_font(&c->engine->draw, (KmFontId)fid, s, x, y, col);
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError
km_ffi_measure_text_font(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c   = ud;
    int64_t      fid = 0;
    const char*  s   = args->length == 2 ? km_scm_cstr(args->value[1]) : nullptr;
    if (!s || !km_scm_int(args->value[0], &fid))
        return summa_make_error("km/measure-text-font expects (font-id str)");
    KmVec2           m   = km_font_measure_text(&c->engine->fonts, (KmFontId)fid, s);
    SummaSchemeValue v[] = {
        summa_make_scheme_floating((double)m.x),
        summa_make_scheme_floating((double)m.y),
    };
    *out = summa_scheme_list_from_array(v, 2u);
    return summa_success();
}

static SummaSchemeError
km_ffi_load_sound(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c    = ud;
    const char*  path = args->length == 1 ? km_scm_cstr(args->value[0]) : nullptr;
    if (!path)
        return summa_make_error("km/load-sound expects (path)");
    KmSoundId id = km_audio_load_wav_file(&c->engine->audio, path);
    *out         = summa_make_scheme_integer((int64_t)id);
    return summa_success();
}

static SummaSchemeError
km_ffi_play_sound(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c   = ud;
    int64_t      sid = 0;
    if (args->length < 1 || args->length > 5 || !km_scm_int(args->value[0], &sid))
        return summa_make_error("km/play-sound expects (sound-id [vol pan pitch loop?])");
    float vol = 1.0f, pan = 0.0f, pitch = 1.0f;
    bool  loop = false;
    if (args->length >= 2 && !km_scm_float(args->value[1], &vol))
        return summa_make_error("km/play-sound invalid volume");
    if (args->length >= 3 && !km_scm_float(args->value[2], &pan))
        return summa_make_error("km/play-sound invalid pan");
    if (args->length >= 4 && !km_scm_float(args->value[3], &pitch))
        return summa_make_error("km/play-sound invalid pitch");
    if (args->length == 5)
        loop = summa_scheme_truthy(&args->value[4]);
    KmVoiceId vid = km_audio_play_sound(&c->engine->audio, (KmSoundId)sid, vol, pan, pitch, loop);
    *out          = summa_make_scheme_integer((int64_t)vid);
    return summa_success();
}

static SummaSchemeError
km_ffi_play_tone(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c = ud;
    if (args->length < 3 || args->length > 5)
        return summa_make_error("km/play-tone expects (wave freq-hz duration-sec [vol pan])");
    KmWaveKind wave = km_parse_wave_arg(args->value[0]);
    float      freq = 440.0f;
    double     dur  = 0.1;
    float      vol  = 0.5f;
    float      pan  = 0.0f;
    if (!km_scm_float(args->value[1], &freq) || !km_scm_num(args->value[2], &dur))
        return summa_make_error("km/play-tone invalid frequency or duration");
    if (args->length >= 4 && !km_scm_float(args->value[3], &vol))
        return summa_make_error("km/play-tone invalid volume");
    if (args->length == 5 && !km_scm_float(args->value[4], &pan))
        return summa_make_error("km/play-tone invalid pan");
    KmVoiceId vid = km_audio_play_tone(&c->engine->audio, wave, freq, dur, vol, pan);
    *out          = summa_make_scheme_integer((int64_t)vid);
    return summa_success();
}

static SummaSchemeError
km_ffi_stop_sound(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c   = ud;
    int64_t      vid = 0;
    if (args->length != 1 || !km_scm_int(args->value[0], &vid))
        return summa_make_error("km/stop-sound expects (voice-id)");
    if (vid == 0)
        km_audio_stop_all(&c->engine->audio);
    else
        km_audio_stop_voice(&c->engine->audio, (KmVoiceId)vid);
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError
km_ffi_audio_volume(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    KmCartridge* c = ud;
    float        v = 1.0f;
    if (args->length != 1 || !km_scm_float(args->value[0], &v))
        return summa_make_error("km/audio-volume! expects (volume)");
    km_audio_set_master_volume(&c->engine->audio, v);
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError
km_ffi_audio_voices(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)args;
    KmCartridge* c = ud;
    *out           = summa_make_scheme_integer((int64_t)km_audio_active_voice_count(&c->engine->audio));
    return summa_success();
}

typedef struct {
    const char*         name;
    SummaSchemeNativeFn fn;
} KmNativeReg;

static SummaSchemeValue km_make_library_name(const char* const* parts, size_t part_count);

/* The engine's own libraries, compiled in as source and loaded by the first import. */
static const char* const            KM_LIB_WORLD[]  = {"komodo", "world"};
static const char* const            KM_LIB_EDITOR[] = {"komodo", "editor"};
static const SummaSchemeEmbeddedLib KM_LIBS[]       = {
    {KM_LIB_WORLD, 2u, KM_LISP_WORLD},
    {KM_LIB_EDITOR, 2u, KM_LISP_EDITOR},
    {},
};

static void km_register_natives(KmCartridge* cart, const char* const* name, size_t parts, SummaSchemeEnvironment env) {
    env->immutable       = true;
    SummaSchemeValue lib = km_make_library_name(name, parts);
    summa_scheme_lib_registry_put(summa_scheme_env_get_registry(cart->env), &lib, env, nullptr);
    summa_scheme_value_free(&lib);
    summa_scheme_environment_release(env);
}

KmCartridge* km_cartridge_create(KmEngine* engine) {
    if (!engine)
        return nullptr;
    KmCartridge* cart = calloc(1, sizeof(*cart));
    if (!cart)
        return nullptr;
    cart->engine     = engine;
    cart->speed      = 1.0;
    cart->env        = summa_scheme_environment_make_global();
    cart->sym_init   = summa_scheme_symbol_intern("km-init");
    cart->sym_update = summa_scheme_symbol_intern("km-update");
    cart->sym_draw   = summa_scheme_symbol_intern("km-draw");

    static const KmNativeReg NATIVES[] = {
        {"sin", km_scm_sin},
        {"cos", km_scm_cos},
        {"sqrt", km_scm_sqrt},
        {"abs", km_scm_abs},
        {"floor", km_scm_floor},
        {"min", km_scm_min},
        {"max", km_scm_max},
        {"km/width", km_ffi_width},
        {"km/height", km_ffi_height},
        {"km/frame", km_ffi_frame},
        {"km/dt", km_ffi_dt},
        {"km/time", km_ffi_time},
        {"km/seed", km_ffi_seed},
        {"km/rand", km_ffi_rand},
        {"km/rand-range", km_ffi_rand_range},
        {"km/mouse-x", km_ffi_mouse_x},
        {"km/mouse-y", km_ffi_mouse_y},
        {"km/mouse-dx", km_ffi_mouse_dx},
        {"km/mouse-dy", km_ffi_mouse_dy},
        {"km/scroll-y", km_ffi_scroll_y},
        {"km/mods", km_ffi_mods},
        {"km/mouse-down?", km_ffi_mouse_down},
        {"km/mouse-pressed?", km_ffi_mouse_pressed},
        {"km/mouse-released?", km_ffi_mouse_released},
        {"km/mouse-capture!", km_ffi_mouse_capture},
        {"km/mouse-captured?", km_ffi_mouse_captured},
        {"km/console-close!", km_ffi_console_close},
        {"km/console-help", km_ffi_console_help},
        {"km/console-help!", km_ffi_add_console_help},
        {"km/speed", km_ffi_speed},
        {"km/speed!", km_ffi_set_speed},
        {"km/step!", km_ffi_step},
        {"km/stats", km_ffi_stats},
        {"km/key-down?", km_ffi_key_down},
        {"km/key-pressed?", km_ffi_key_pressed},
        {"km/key-released?", km_ffi_key_released},
        {"km/clear", km_ffi_clear},
        {"km/rect", km_ffi_rect},
        {"km/rect-lines", km_ffi_rect_lines},
        {"km/circle", km_ffi_circle},
        {"km/circle-lines", km_ffi_circle_lines},
        {"km/line", km_ffi_line},
        {"km/triangle", km_ffi_triangle},
        {"km/push-clip", km_ffi_push_clip},
        {"km/pop-clip", km_ffi_pop_clip},
        {"km/text", km_ffi_text},
        {"km/draw-rects-instanced", km_ffi_draw_rects_instanced},
        {"km/draw-sprites-instanced", km_ffi_draw_sprites_instanced},
        {"km/ui-begin-panel", km_ffi_ui_begin_panel},
        {"km/ui-end-panel", km_ffi_ui_end_panel},
        {"km/ui-begin-scroll", km_ffi_ui_begin_scroll},
        {"km/ui-end-scroll", km_ffi_ui_end_scroll},
        {"km/ui-row", km_ffi_ui_row},
        {"km/ui-label", km_ffi_ui_label},
        {"km/ui-button", km_ffi_ui_button},
        {"km/ui-checkbox", km_ffi_ui_checkbox},
        {"km/ui-slider", km_ffi_ui_slider},
        {"km/ui-swatch", km_ffi_ui_swatch},
        {"km/ui-text-input", km_ffi_ui_text_input},
        {"km/ui-tabs", km_ffi_ui_tabs},
        {"km/ui-pointer-over?", km_ffi_ui_pointer_over},
        {"km/ui-theme-presets", km_ffi_ui_theme_presets},
        {"km/ui-theme-preset!", km_ffi_ui_theme_preset},
        {"km/ui-set-theme!", km_ffi_ui_set_theme},
        {"km/ui-push-theme!", km_ffi_ui_push_theme},
        {"km/ui-pop-theme!", km_ffi_ui_pop_theme},
        {"km/ui-get-theme", km_ffi_ui_get_theme},
        {"km/ui-measure-text", km_ffi_ui_measure_text},
        {"km/ui-fit-text", km_ffi_ui_fit_text},
        {"km/compile-spirv", km_ffi_compile_spirv},
        {"km/compile-msl", km_ffi_compile_msl},
        {"km/set-shader!", km_ffi_set_shader},
        {"km/set-state!", km_ffi_set_state},
        {"km/host-call", km_ffi_host_call},
        {"km/load-texture", km_ffi_load_texture},
        {"km/create-texture", km_ffi_create_texture},
        {"km/texture-set-pixel!", km_ffi_texture_set_pixel},
        {"km/texture-width", km_ffi_texture_width},
        {"km/texture-height", km_ffi_texture_height},
        {"km/texture", km_ffi_texture},
        {"km/sprite", km_ffi_sprite},
        {"km/create-mesh", km_ffi_create_mesh},
        {"km/mesh-set!", km_ffi_mesh_set},
        {"km/free-mesh!", km_ffi_free_mesh},
        {"km/camera!", km_ffi_camera},
        {"km/sun!", km_ffi_sun},
        {"km/ambient!", km_ffi_ambient},
        {"km/haze!", km_ffi_haze},
        {"km/draw-mesh", km_ffi_draw_mesh},
        {"km/draw-meshes", km_ffi_draw_meshes},
        {"km/load-font", km_ffi_load_font},
        {"km/text-font", km_ffi_text_font},
        {"km/measure-text-font", km_ffi_measure_text_font},
        {"km/load-sound", km_ffi_load_sound},
        {"km/play-sound", km_ffi_play_sound},
        {"km/play-tone", km_ffi_play_tone},
        {"km/stop-sound", km_ffi_stop_sound},
        {"km/audio-volume!", km_ffi_audio_volume},
        {"km/audio-voices", km_ffi_audio_voices},
    };
    /* A library body cannot see the cartridge's globals, so (komodo) exports the km/ bindings to it. */
    const SummaSchemeEnvironment km = summa_scheme_environment_make(nullptr);
    for (size_t i = 0; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        summa_scheme_environment_define_native(cart->env, NATIVES[i].name, NATIVES[i].fn, cart);
        if (strncmp(NATIVES[i].name, "km/", 3u) == 0)
            summa_scheme_environment_define_native(km, NATIVES[i].name, NATIVES[i].fn, cart);
    }
    static const char* const INTERNAL_LIB[] = {"komodo", "internal"};
    km_register_natives(cart, INTERNAL_LIB, 1u, km);
    const SummaSchemeEnvironment internal = summa_scheme_environment_make(nullptr);
    km_world_register(internal, engine);
    km_register_natives(cart, INTERNAL_LIB, 2u, internal);
    summa_scheme_env_get_registry(cart->env)->host_libs = KM_LIBS;
    static const char* const DRON_LIB[]                 = {"summa", "dron"};
    km_cartridge_register_binding(cart, DRON_LIB, 2, summa_dron_scheme_register, false);
    return cart;
}

void km_cartridge_destroy(KmCartridge* cart) {
    if (!cart)
        return;
    km_console_free(cart->console);
    free(cart->help_lines);
    free(cart->custom_vert_scm);
    free(cart->custom_frag_scm);
    if (cart->env) {
        summa_scheme_environment_free(cart->env);
        summa_scheme_collect_cycles();
    }
    KmHostNativeNode* node = cart->host_natives;
    while (node) {
        KmHostNativeNode* next = node->next;
        free(node);
        node = next;
    }
    free(cart);
}

KmEngine* km_cartridge_engine(KmCartridge* cart) {
    return cart ? cart->engine : nullptr;
}

void km_cartridge_set_host_dispatch(KmCartridge* cart, KmHostDispatchFn fn, void* userdata) {
    if (!cart)
        return;
    cart->host_fn       = fn;
    cart->host_userdata = userdata;
}

void km_cartridge_set_host_dispatch_alloc(KmCartridge* cart, KmHostDispatchAllocFn fn, void* userdata) {
    if (!cart)
        return;
    cart->host_alloc_fn       = fn;
    cart->host_alloc_userdata = userdata;
}

bool km_cartridge_define_native(KmCartridge* cart, const char* name, KmHostNativeFn fn, void* userdata) {
    if (!cart || !cart->env || !name || !*name || !fn)
        return false;
    KmHostNativeNode* node = calloc(1, sizeof(*node));
    if (!node)
        return false;
    node->cart         = cart;
    node->fn           = fn;
    node->userdata     = userdata;
    node->name         = summa_scheme_symbol_intern(name);
    node->next         = cart->host_natives;
    cart->host_natives = node;
    SummaSchemeError err =
        summa_scheme_environment_define_native(cart->env, name, km_ffi_host_native_trampoline, node);
    return !err.had;
}

bool km_cartridge_keep_native_args(KmCartridge* cart, const char* name, size_t first) {
    bool found = false;
    for (KmHostNativeNode* node = cart && name ? cart->host_natives : nullptr; node; node = node->next) {
        if (!node->name || strcmp(node->name->value, name) != 0)
            continue;
        node->keep_args  = true;
        node->keep_first = first;
        found            = true;
    }
    return found;
}

bool km_cartridge_lock_host(KmCartridge* cart, bool locked) {
    const bool was    = cart->host_locked;
    cart->host_locked = locked;
    return was;
}

const char* km_cartridge_native_name(const KmCartridge* cart, size_t index) {
    const KmHostNativeNode* node = cart ? cart->host_natives : nullptr;
    while (node && index > 0) {
        node = node->next;
        --index;
    }
    return (node && node->name) ? node->name->value : nullptr;
}

bool km_cartridge_add_library_path(KmCartridge* cart, const char* dir_path) {
    if (!cart || !cart->env || !dir_path || !*dir_path)
        return false;
    summa_scheme_environment_add_library_path(cart->env, dir_path);
    return true;
}

static SummaSchemeValue km_make_library_name(const char* const* parts, size_t part_count) {
    SummaSchemeValue name = summa_make_scheme_null();
    for (size_t i = part_count; i > 0; --i) {
        name = summa_scheme_pair_make(summa_make_scheme_symbol(parts[i - 1u]), name);
    }
    return name;
}

bool km_cartridge_register_library(KmCartridge*             cart,
                                   const char* const*       lib_name_parts,
                                   size_t                   part_count,
                                   const KmHostNativeEntry* entries,
                                   size_t                   entry_count) {
    if (!cart || !cart->env || !lib_name_parts || part_count == 0 || (entry_count > 0 && !entries))
        return false;
    for (size_t i = 0; i < part_count; ++i) {
        if (!lib_name_parts[i] || !*lib_name_parts[i])
            return false;
    }
    for (size_t i = 0; i < entry_count; ++i) {
        if (!entries[i].name || !*entries[i].name || !entries[i].fn)
            return false;
    }

    SummaSchemeLibRegistry reg = summa_scheme_env_get_registry(cart->env);
    if (!reg)
        return false;

    SummaSchemeValue       norm_name   = km_make_library_name(lib_name_parts, part_count);
    SummaSchemeEnvironment exports_env = summa_scheme_environment_make_with_capacity(nullptr, entry_count);
    for (size_t i = 0; i < entry_count; ++i) {
        KmHostNativeNode* node = calloc(1, sizeof(*node));
        if (!node) {
            summa_scheme_environment_release(exports_env);
            summa_scheme_value_free(&norm_name);
            return false;
        }
        node->cart         = cart;
        node->fn           = entries[i].fn;
        node->userdata     = entries[i].userdata;
        node->name         = summa_scheme_symbol_intern(entries[i].name);
        node->next         = cart->host_natives;
        cart->host_natives = node;

        SummaSchemeError err =
            summa_scheme_environment_define_native(exports_env, entries[i].name, km_ffi_host_native_trampoline, node);
        if (err.had) {
            summa_scheme_environment_release(exports_env);
            summa_scheme_value_free(&norm_name);
            return false;
        }
    }

    exports_env->immutable = true;
    summa_scheme_lib_registry_put(reg, &norm_name, exports_env, nullptr);
    summa_scheme_environment_release(exports_env);
    summa_scheme_value_free(&norm_name);
    return true;
}

bool km_cartridge_register_binding(
    KmCartridge* cart, const char* const* lib_name_parts, size_t part_count, KmSchemeRegisterFn fn, bool has_prelude) {
    if (!cart || !cart->env || !lib_name_parts || part_count == 0 || !fn)
        return false;
    for (size_t i = 0; i < part_count; ++i) {
        if (!lib_name_parts[i] || !*lib_name_parts[i])
            return false;
    }
    const SummaSchemeLibRegistry reg = summa_scheme_env_get_registry(cart->env);
    if (!reg)
        return false;

    const SummaSchemeEnvironment body =
        has_prelude ? summa_scheme_environment_make_global() : summa_scheme_environment_make(nullptr);
    const size_t base = body->bindings.length; /* everything after this came from `fn` */
    if (!fn(body)) {
        summa_scheme_environment_release(body);
        return false;
    }

    SummaSchemeEnvironment exports = body;
    if (has_prelude) {
        exports = summa_scheme_environment_make_with_capacity(nullptr, body->bindings.length - base);
        for (size_t i = base; i < body->bindings.length; ++i) {
            const SummaSchemeBinding* b = &body->bindings.value[i];
            if (b->name->value[0] == '%' || strncmp(b->name->value, "summa-", 6u) == 0)
                continue;
            SummaSchemeValue copy = {};
            summa_scheme_value_copy(&copy, &b->value);
            summa_scheme_environment_set(exports, summa_scheme_binding_make(b->name, copy));
        }
    }
    exports->immutable = true;

    SummaSchemeValue name = km_make_library_name(lib_name_parts, part_count);
    summa_scheme_lib_registry_put(reg, &name, exports, has_prelude ? body : nullptr);
    summa_scheme_value_free(&name);
    if (has_prelude)
        summa_scheme_environment_release(exports);
    summa_scheme_environment_release(body);
    return true;
}

/* The interpreter clears its exit flag when the next evaluation starts, so latch it on the cartridge right after each
 * one whose `exit` should end the run. */
static void km_latch_exit(KmCartridge* cart) {
    int code = 0;
    if (!cart->exited && summa_scheme_did_exit(&code)) {
        cart->exited    = true;
        cart->exit_code = code;
    }
}

static bool km_call_optional_proc(
    KmCartridge* cart, SummaSchemeSymbolName sym, bool has_arg, double arg_val, char* err_buf, size_t err_cap) {
    if (cart->exited)
        return true;
    SummaSchemeBinding b   = {};
    SummaSchemeError   err = summa_scheme_environment_get_name(cart->env, sym, &b);
    if (err.had)
        return true; /* optional hook not defined */
    if (b.value.type != SummaSchemeProcedureType)
        return true;

    SummaList_t args = {};
    summa_list_init_with_capacity(&args, has_arg ? 1u : 0u);
    if (has_arg) {
        SummaSchemeValue v = summa_make_scheme_floating(arg_val);
        summa_list_push(&args, &v);
    }
    SummaSchemeValue res = {};
    err                  = summa_scheme_call_procedure(cart->env, b.value.value.procedure, &args, &res);
    km_latch_exit(cart);
    summa_list_dispose(&args);
    summa_scheme_value_free(&res);
    if (err.had) {
        km_set_err(err_buf, err_cap, err.message);
        return false;
    }
    return true;
}

bool km_cartridge_load_cstr(KmCartridge* cart, const char* source, char* err_buf, size_t err_cap) {
    if (!cart || !source) {
        km_set_err(err_buf, err_cap, "invalid cartridge or source");
        return false;
    }
    SummaSchemeValue out = {};
    SummaSchemeError err = summa_scheme_eval_cstr(cart->env, source, &out);
    km_latch_exit(cart);
    summa_scheme_value_free(&out);
    if (err.had) {
        km_set_err(err_buf, err_cap, err.message);
        return false;
    }
    return km_call_optional_proc(cart, cart->sym_init, false, 0.0, err_buf, err_cap);
}

static char* km_read_source(const char* path, char* err_buf, size_t err_cap) {
    FILE* f = fopen(path, "rb");
    if (!f) {
        km_set_err(err_buf, err_cap, "failed to open cartridge file");
        return nullptr;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        km_set_err(err_buf, err_cap, "failed to seek cartridge file");
        return nullptr;
    }
    long sz = ftell(f);
    if (sz < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        km_set_err(err_buf, err_cap, "failed to measure cartridge file");
        return nullptr;
    }
    char* src = malloc((size_t)sz + 1u);
    if (!src) {
        fclose(f);
        km_set_err(err_buf, err_cap, "out of memory reading cartridge");
        return nullptr;
    }
    size_t n = fread(src, 1, (size_t)sz, f);
    fclose(f);
    src[n] = '\0';
    return src;
}

bool km_cartridge_load_file(KmCartridge* cart, const char* path, char* err_buf, size_t err_cap) {
    if (!cart || !path) {
        km_set_err(err_buf, err_cap, "invalid cartridge path");
        return false;
    }
    char* src = km_read_source(path, err_buf, err_cap);
    if (!src)
        return false;
    bool ok = km_cartridge_load_cstr(cart, src, err_buf, err_cap);
    free(src);
    return ok;
}

typedef struct {
    SummaSchemeValue form;
    size_t           line;
} KmSourceForm;

/* ponytail: each form is read on its own, so #!fold-case only covers the first; share reader state if that matters. */
static bool km_read_forms(KmCartridge*   cart,
                          const char*    src,
                          KmSourceForm** out_forms,
                          size_t*        out_count,
                          size_t*        out_line,
                          char*          err_buf,
                          size_t         err_cap) {
    size_t      cap     = 0;
    size_t      line    = 1;
    const char* counted = src;
    const char* cursor  = src;
    while (*cursor) {
        for (; counted < cursor; ++counted)
            line += *counted == '\n';
        *out_line = line;
        if (*out_count == cap) {
            const size_t  next  = cap ? cap * 2u : 32u;
            KmSourceForm* grown = realloc(*out_forms, next * sizeof(*grown));
            if (!grown) {
                km_set_err(err_buf, err_cap, "out of memory reading cartridge");
                return false;
            }
            *out_forms = grown;
            cap        = next;
        }
        SummaSchemeValue       form = {};
        const SummaSchemeError err  = summa_scheme_read(cart->env, cursor, &cursor, &form);
        if (err.had) {
            km_set_err(err_buf, err_cap, err.message);
            return false;
        }
        (*out_forms)[(*out_count)++] = (KmSourceForm){.form = form, .line = line};
    }
    return true;
}

bool km_cartridge_load_file_atomic(
    KmCartridge* cart, const char* path, size_t* out_line, char* err_buf, size_t err_cap) {
    size_t line = 0;
    if (out_line)
        *out_line = 0;
    if (!cart || !path) {
        km_set_err(err_buf, err_cap, "invalid cartridge path");
        return false;
    }
    char* text = km_read_source(path, err_buf, err_cap);
    if (!text)
        return false;
    /* The reader skips blanks and comments after a datum but rejects input that has only those, so start with one. */
    const size_t cap = strlen(text) + 4u;
    char*        src = malloc(cap);
    if (src)
        snprintf(src, cap, "#t %s", text);
    free(text);
    if (!src) {
        km_set_err(err_buf, err_cap, "out of memory reading cartridge");
        return false;
    }

    KmSourceForm* forms = nullptr;
    size_t        count = 0;
    bool          ok    = km_read_forms(cart, src, &forms, &count, &line, err_buf, err_cap);
    free(src);

    /* Bindings are only ever appended, so the first `nsaved` keep their position. */
    const size_t        nsaved = cart->env->bindings.length;
    SummaSchemeBinding* saved  = ok ? calloc(nsaved ? nsaved : 1u, sizeof(*saved)) : nullptr;
    if (ok && !saved) {
        km_set_err(err_buf, err_cap, "out of memory loading cartridge");
        ok = false;
    }
    for (size_t i = 0; saved && i < nsaved; ++i) {
        saved[i] = cart->env->bindings.value[i];
        summa_scheme_value_copy(&saved[i].value, &cart->env->bindings.value[i].value);
    }
    for (size_t i = 0; ok && i < count && !summa_scheme_did_exit(nullptr); ++i) {
        line                       = forms[i].line;
        SummaSchemeValue       res = {};
        const SummaSchemeError err = summa_scheme_evaluate(cart->env, forms[i].form, &res);
        km_latch_exit(cart);
        if (err.had) {
            km_set_err(err_buf, err_cap, err.message);
            ok = false;
        } else {
            summa_scheme_value_free(&res);
        }
    }
    for (size_t i = 0; saved && i < nsaved; ++i) {
        const SummaSchemeValue* now = &cart->env->bindings.value[i].value;
        if (!ok &&
            (now->type != saved[i].value.type || memcmp(&now->value, &saved[i].value.value, sizeof(now->value)) != 0))
            (void)summa_scheme_environment_set(cart->env, saved[i]);
        else
            summa_scheme_value_free(&saved[i].value);
    }
    free(saved);
    for (size_t i = 0; i < count; ++i)
        summa_scheme_value_free(&forms[i].form);
    free(forms);
    if (!ok && out_line)
        *out_line = line;
    return ok;
}

bool km_cartridge_eval(
    KmCartridge* cart, const char* expr, char* out_buf, size_t out_cap, char* err_buf, size_t err_cap) {
    if (!cart || !expr) {
        km_set_err(err_buf, err_cap, "invalid eval argument");
        return false;
    }
    SummaSchemeValue res = {};
    SummaSchemeError err = summa_scheme_eval_cstr(cart->env, expr, &res);
    if (err.had) {
        km_set_err(err_buf, err_cap, err.message);
        return false;
    }
    if (out_buf && out_cap > 0) {
        out_buf[0]   = '\0';
        KmStrAcc acc = {.buf = out_buf, .len = 0, .cap = out_cap};
        km_format_scm_val_rec(&res, &acc, 0);
    }
    summa_scheme_value_free(&res);
    return true;
}

static SummaSchemeEnvironment
km_make_bound_child_env(KmCartridge* cart, const KmHostBinding* bindings, size_t binding_count) {
    SummaSchemeEnvironment child = summa_scheme_environment_make_with_capacity(cart->env, binding_count);
    if (!child)
        return nullptr;
    for (size_t i = 0; i < binding_count; ++i) {
        if (!bindings[i].name || !bindings[i].name[0])
            continue;
        SummaSchemeSymbolName sym = summa_scheme_symbol_intern(bindings[i].name);
        SummaSchemeValue      val = km_host_to_scm_val(&bindings[i].value);
        (void)summa_scheme_environment_set(child, summa_scheme_binding_make(sym, val));
    }
    return child;
}

bool km_cartridge_eval_with_bindings(KmCartridge*         cart,
                                     const KmHostBinding* bindings,
                                     size_t               binding_count,
                                     const char*          expr,
                                     char*                out_buf,
                                     size_t               out_cap,
                                     char*                err_buf,
                                     size_t               err_cap) {
    if (!cart || !expr) {
        km_set_err(err_buf, err_cap, "invalid eval argument");
        return false;
    }
    SummaSchemeEnvironment child = km_make_bound_child_env(cart, bindings, binding_count);
    if (!child) {
        km_set_err(err_buf, err_cap, "out of memory creating child env");
        return false;
    }
    SummaSchemeValue res = {};
    SummaSchemeError err = summa_scheme_eval_cstr(child, expr, &res);
    summa_scheme_environment_release(child);
    if (err.had) {
        km_set_err(err_buf, err_cap, err.message);
        return false;
    }
    if (out_buf && out_cap > 0) {
        out_buf[0]   = '\0';
        KmStrAcc acc = {.buf = out_buf, .len = 0, .cap = out_cap};
        km_format_scm_val_rec(&res, &acc, 0);
    }
    summa_scheme_value_free(&res);
    return true;
}

bool km_cartridge_eval_with_bindings_bool(KmCartridge*         cart,
                                          const KmHostBinding* bindings,
                                          size_t               binding_count,
                                          const char*          expr,
                                          bool*                out_bool,
                                          char*                err_buf,
                                          size_t               err_cap) {
    if (out_bool)
        *out_bool = false;
    if (!cart || !expr) {
        km_set_err(err_buf, err_cap, "invalid eval argument");
        return false;
    }
    SummaSchemeEnvironment child = km_make_bound_child_env(cart, bindings, binding_count);
    if (!child) {
        km_set_err(err_buf, err_cap, "out of memory creating child env");
        return false;
    }
    SummaSchemeValue res = {};
    SummaSchemeError err = summa_scheme_eval_cstr(child, expr, &res);
    summa_scheme_environment_release(child);
    if (err.had) {
        km_set_err(err_buf, err_cap, err.message);
        return false;
    }
    if (out_bool)
        *out_bool = summa_scheme_truthy(&res);
    summa_scheme_value_free(&res);
    return true;
}

static KmHostValue km_scm_to_host_val_rich(SummaSchemeValue v, int depth) {
    if (depth > 6)
        return km_host_nil();
    switch (v.type) {
    case SummaSchemeBooleanType:
        return km_host_bool(v.value.boolean.value);
    case SummaSchemeIntegerType:
        return km_host_int(v.value.integer.value);
    case SummaSchemeBigIntType:
    case SummaSchemeRationalType: {
        double d = 0.0;
        summa_scheme_number_to_double(&v, &d);
        return km_host_float(d);
    }
    case SummaSchemeFloatingType:
        return km_host_float(v.value.floating.value);
    case SummaSchemeStringType:
        return km_host_string_dup(v.value.string.value ? v.value.string.value->value : "");
    case SummaSchemeSymbolType:
        return km_host_symbol_dup(v.value.symbol.value ? v.value.symbol.value->value : "");
    case SummaSchemeSynIdType:
        return km_host_symbol_dup((v.value.syn_id && v.value.syn_id->sym) ? v.value.syn_id->sym->value : "");
    case SummaSchemeCharacterType: {
        char ch[5];
        km_utf8_encode(v.value.character.value, ch);
        return km_host_string_dup(ch);
    }
    case SummaSchemeNullType:
        return km_host_list_new(0u);
    case SummaSchemePairType: {
        if (!v.value.pair)
            return km_host_nil();
        size_t len = 0u;
        if (summa_scheme_is_proper_list(&v, &len)) {
            KmHostValue             lv  = km_host_list_new(len);
            const SummaSchemeValue* cur = &v;
            while (cur->type == SummaSchemePairType && cur->value.pair) {
                km_host_list_push(&lv, km_scm_to_host_val_rich(cur->value.pair->car, depth + 1));
                cur = &cur->value.pair->cdr;
            }
            return lv;
        }
        return km_host_pair_new(km_scm_to_host_val_rich(v.value.pair->car, depth + 1),
                                km_scm_to_host_val_rich(v.value.pair->cdr, depth + 1));
    }
    case SummaSchemeVectorType: {
        SummaList   sl  = v.value.vector.value;
        size_t      len = sl ? sl->length : 0u;
        KmHostValue vec = km_host_vector_new(len);
        for (size_t i = 0; i < len; ++i) {
            km_host_vector_push(&vec, km_scm_to_host_val_rich(sl->value[i], depth + 1));
        }
        return vec;
    }
    case SummaSchemeBytevectorType: {
        SummaSchemeBytevectorData bv = v.value.bytevector.value;
        return km_host_bytevector_dup(bv ? bv->data : nullptr, bv ? bv->length : 0u);
    }
    case SummaSchemeProcedureType:
        return km_host_retain(KM_HOST_PROC, &v);
    default:
        return km_host_nil();
    }
}

bool km_cartridge_eval_with_bindings_value(KmCartridge*         cart,
                                           const KmHostBinding* bindings,
                                           size_t               binding_count,
                                           const char*          expr,
                                           KmHostValue*         out_val,
                                           char*                out_buf,
                                           size_t               out_cap,
                                           char*                err_buf,
                                           size_t               err_cap) {
    if (out_val)
        memset(out_val, 0, sizeof(*out_val));
    if (!cart || !expr) {
        km_set_err(err_buf, err_cap, "invalid eval argument");
        return false;
    }
    SummaSchemeEnvironment child = km_make_bound_child_env(cart, bindings, binding_count);
    if (!child) {
        km_set_err(err_buf, err_cap, "out of memory creating child env");
        return false;
    }
    SummaSchemeValue res = {};
    SummaSchemeError err = summa_scheme_eval_cstr(child, expr, &res);
    summa_scheme_environment_release(child);
    if (err.had) {
        km_set_err(err_buf, err_cap, err.message);
        return false;
    }
    if (out_buf && out_cap > 0) {
        out_buf[0]   = '\0';
        KmStrAcc acc = {.buf = out_buf, .len = 0, .cap = out_cap};
        km_format_scm_val_rec(&res, &acc, 0);
    }
    if (out_val)
        *out_val = km_scm_to_host_val_rich(res, 0);
    summa_scheme_value_free(&res);
    return true;
}

bool km_cartridge_call_expr_with_value(KmCartridge*       cart,
                                       const char*        proc_expr,
                                       const KmHostValue* arg,
                                       char*              out_buf,
                                       size_t             out_cap,
                                       char*              err_buf,
                                       size_t             err_cap) {
    if (!cart || !proc_expr || !arg) {
        km_set_err(err_buf, err_cap, "invalid printer call argument");
        return false;
    }
    KmHostBinding b = {.name = "__bred_dbg_val__", .value = *arg};
    char          call_src[1024];
    snprintf(call_src, sizeof(call_src), "(%s __bred_dbg_val__)", proc_expr);
    return km_cartridge_eval_with_bindings(cart, &b, 1u, call_src, out_buf, out_cap, err_buf, err_cap);
}

static void km_read_tmpfile_into(FILE* fp, char* buf, size_t cap) {
    if (!buf || cap == 0)
        return;
    buf[0] = '\0';
    if (!fp)
        return;
    fflush(fp);
    if (fseek(fp, 0, SEEK_SET) != 0)
        return;
    size_t n = fread(buf, 1u, cap - 1u, fp);
    buf[n]   = '\0';
}

bool km_cartridge_eval_capture(KmCartridge* cart,
                               const char*  expr,
                               char*        result_buf,
                               size_t       result_cap,
                               char*        stdout_buf,
                               size_t       stdout_cap,
                               char*        stderr_buf,
                               size_t       stderr_cap,
                               char*        err_buf,
                               size_t       err_cap) {
    if (result_buf && result_cap > 0)
        result_buf[0] = '\0';
    if (stdout_buf && stdout_cap > 0)
        stdout_buf[0] = '\0';
    if (stderr_buf && stderr_cap > 0)
        stderr_buf[0] = '\0';
    if (!cart || !expr) {
        km_set_err(err_buf, err_cap, "invalid eval argument");
        return false;
    }

    FILE* out_fp = (stdout_buf && stdout_cap > 0) ? tmpfile() : nullptr;
    FILE* err_fp = (stderr_buf && stderr_cap > 0) ? tmpfile() : nullptr;
    if (out_fp)
        summa_scheme_set_output(out_fp);
    if (err_fp)
        summa_scheme_set_error_output(err_fp);

    SummaSchemeValue res = {};
    SummaSchemeError err = summa_scheme_eval_cstr(cart->env, expr, &res);

    if (out_fp)
        summa_scheme_set_output(nullptr);
    if (err_fp)
        summa_scheme_set_error_output(nullptr);

    km_read_tmpfile_into(out_fp, stdout_buf, stdout_cap);
    km_read_tmpfile_into(err_fp, stderr_buf, stderr_cap);
    if (out_fp)
        fclose(out_fp);
    if (err_fp)
        fclose(err_fp);

    if (err.had) {
        km_set_err(err_buf, err_cap, err.message);
        return false;
    }
    if (result_buf && result_cap > 0) {
        result_buf[0] = '\0';
        KmStrAcc acc  = {.buf = result_buf, .len = 0, .cap = result_cap};
        km_format_scm_val_rec(&res, &acc, 0);
    }
    summa_scheme_value_free(&res);
    return true;
}

static void km_define_unless_bound(KmCartridge* cart, const char* name, const char* source) {
    SummaSchemeBinding found = {};
    if (!summa_scheme_environment_get_name(cart->env, summa_scheme_symbol_intern(name), &found).had)
        return;
    SummaSchemeValue out = {};
    (void)summa_scheme_eval_cstr(cart->env, source, &out);
    summa_scheme_value_free(&out);
}

bool km_cartridge_enable_console(KmCartridge* cart) {
    if (!cart)
        return false;
    if (cart->console)
        return true;
    cart->console = km_console_create();
    if (!cart->console)
        return false;
    km_define_unless_bound(cart,
                           "help",
                           "(define (help)\n"
                           "  (display \""
                           "Enter                evaluate the line in the running game\n"
                           "Up, Down             recall earlier lines\n"
                           "Page Up, Page Down   scroll the log\n"
                           "~, Escape            close the console\n"
                           "(help)               show this list\n"
                           "(editor)             open the cartridge's editor, if it has one\n"
                           "(km/console-close!)  close the console\n"
                           "(km/speed! 0.5)      set the game's speed, from 0.1 to 8\n"
                           "(km/step! 1)         run the paused game for that many frames\n"
                           "(km/stats)           show frame time, script time, and how much was drawn\n"
                           "(exit)               quit the game\n\")\n"
                           "  (display (km/console-help)))");
    km_define_unless_bound(
        cart, "editor", "(define (editor) (display \"This cartridge has no editor. It can define (editor).\"))");
    return true;
}

bool km_cartridge_console_is_open(const KmCartridge* cart) {
    return cart && km_console_is_open(cart->console);
}

const char* km_cartridge_console_log(const KmCartridge* cart) {
    return km_console_log_text(cart ? cart->console : nullptr);
}

const char* km_cartridge_console_line(const KmCartridge* cart) {
    return km_console_line(cart ? cart->console : nullptr);
}

static bool km_console_eval(KmCartridge* cart, const char* line, char* err, size_t err_cap) {
    char       result[8192]  = {};
    char       printed[8192] = {};
    char       warned[1024]  = {};
    const bool ok            = km_cartridge_eval_capture(
        cart, line, result, sizeof(result), printed, sizeof(printed), warned, sizeof(warned), err, err_cap);
    km_latch_exit(cart);
    if (printed[0])
        km_console_log(cart->console, "", printed);
    if (warned[0])
        km_console_log(cart->console, "", warned);
    if (!ok)
        km_console_log(cart->console, "error: ", err);
    else if (strcmp(result, "#<unspecified>") != 0)
        km_console_log(cart->console, "", result);
    return ok;
}

bool km_cartridge_console_eval(KmCartridge* cart, const char* line, char* err_buf, size_t err_cap) {
    if (!cart || !cart->console || !line) {
        km_set_err(err_buf, err_cap, "no console: call km_cartridge_enable_console first");
        return false;
    }
    char err[1024] = {};
    km_console_log(cart->console, "> ", line);
    if (km_console_eval(cart, line, err, sizeof(err)))
        return true;
    km_set_err(err_buf, err_cap, err);
    return false;
}

/* Adds the frame's presses, motion, and text to those still waiting for a km-update. */
static void km_hold_input(KmInputState* held, const KmInputState* in) {
    KmInputState next = *in;
    next.mouse_dx += held->mouse_dx;
    next.mouse_dy += held->mouse_dy;
    next.scroll_y += held->scroll_y;
    for (size_t b = 0; b < KM_MOUSE_BUTTON_COUNT; ++b) {
        next.mouse_pressed[b]  = next.mouse_pressed[b] || held->mouse_pressed[b];
        next.mouse_released[b] = next.mouse_released[b] || held->mouse_released[b];
        if (held->mouse_clicks[b] > next.mouse_clicks[b])
            next.mouse_clicks[b] = held->mouse_clicks[b];
    }
    for (size_t k = 0; k < KM_KEY_COUNT; ++k) {
        next.keys_pressed[k]  = next.keys_pressed[k] || held->keys_pressed[k];
        next.keys_released[k] = next.keys_released[k] || held->keys_released[k];
    }
    memcpy(next.text_input, held->text_input, sizeof(next.text_input));
    next.text_len = held->text_len;
    km_input_push_text(&next, in->text_input);
    *held = next;
}

/* Runs km-update as often as the speed and km/step! ask for this frame. Each one covers the same time, so a game does
 * the same thing at any speed, and sees each press once. */
static bool km_run_updates(KmCartridge* cart, char* err, size_t err_cap) {
    KmEngine* const eng     = cart->engine;
    uint32_t        updates = cart->steps;
    cart->steps             = 0u;
    if (!eng->paused) {
        cart->updates_due += cart->speed;
        const double whole = floor(cart->updates_due + 1e-9); /* ten times 0.1 is one */
        cart->updates_due -= whole;
        updates += (uint32_t)whole;
    } else if (updates == 0u) {
        return true;
    }
    km_hold_input(&cart->held, &eng->input);
    if (updates == 0u)
        return true;

    const KmInputState drawn = eng->input;
    bool               ok    = true;
    eng->input               = cart->held;
    for (uint32_t i = 0; i < updates && ok && !cart->exited; ++i) {
        km_engine_advance(eng);
        ok = km_call_optional_proc(cart, cart->sym_update, true, (double)eng->dt, err, err_cap);
        km_input_begin_frame(&eng->input);
    }
    eng->input = drawn;
    km_input_begin_frame(&cart->held);
    return ok;
}

/* Shows a hook's error in the console, once, and pauses the game there. */
static void km_console_hook_error(KmCartridge* cart, const char* hook, const char* err) {
    if (strcmp(cart->hook_err, err) != 0) {
        km_set_err(cart->hook_err, sizeof(cart->hook_err), err);
        char prefix[64];
        snprintf(prefix, sizeof(prefix), "error: %s: ", hook);
        km_console_log(cart->console, prefix, err);
    }
    km_console_open(cart->console, cart->engine);
}

bool km_cartridge_step(KmCartridge* cart, float dt, bool rasterize, char* err_buf, size_t err_cap) {
    if (!cart || !cart->engine) {
        km_set_err(err_buf, err_cap, "invalid cartridge");
        return false;
    }
    const uint64_t now   = km_time_now_us();
    cart->frame_us       = cart->frame_start_us ? now - cart->frame_start_us : 0u;
    cart->frame_start_us = now;
    KmConsole* const con = cart->console;
    if (con)
        km_console_begin_frame(con, cart->engine);
    km_engine_begin_frame(cart->engine, dt);
    if (con) {
        const char* const line = km_console_edit(con, cart->engine);
        if (line) {
            char line_err[1024] = {};
            (void)km_console_eval(cart, line, line_err, sizeof(line_err));
            cart->console_used = true;
            cart->hook_err[0]  = '\0';
        }
    }
    char           err[sizeof(cart->hook_err)] = {};
    const char*    hook                        = "km-update";
    const uint64_t script_start                = km_time_now_us();
    bool           ok                          = km_run_updates(cart, err, sizeof(err));
    if (ok) {
        hook = "km-draw";
        ok   = km_call_optional_proc(cart, cart->sym_draw, false, 0.0, err, sizeof(err));
    }
    cart->script_us      = km_time_now_us() - script_start;
    cart->draw_commands  = cart->engine->draw.count;
    cart->draw_instances = cart->engine->draw.instance_count;
    if (con)
        km_console_draw(con, cart->engine);
    km_engine_end_step(cart->engine, rasterize);
    if (con)
        km_console_end_frame(con, cart->engine);
    if (ok)
        return true;
    if (con && cart->console_used) {
        km_console_hook_error(cart, hook, err);
        return true;
    }
    km_set_err(err_buf, err_cap, err);
    return false;
}

bool km_cartridge_exit_requested(const KmCartridge* cart, int* out_code) {
    if (!cart || !cart->exited)
        return false;
    if (out_code)
        *out_code = cart->exit_code;
    return true;
}

bool km_cartridge_has_custom_shader(const KmCartridge* cart, const char** out_vert_src, const char** out_frag_src) {
    if (!cart || !cart->has_custom_shader)
        return false;
    if (out_vert_src)
        *out_vert_src = cart->custom_vert_scm;
    if (out_frag_src)
        *out_frag_src = cart->custom_frag_scm;
    return true;
}
