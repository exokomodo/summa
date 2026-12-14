#include <komodo/km_cartridge.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/dron/dron.h>
#define SUMMA_SCHEME_IMPLEMENTATION
#include <summa/scheme/scheme.h>
#include <summa/spirv/spirv.h>

typedef struct KmHostNativeNode {
    KmCartridge*             cart;
    KmHostNativeFn           fn;
    void*                    userdata;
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
    char                   last_host_err[256];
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
    if (v.type == SummaSchemeIntegerType) {
        *out = (double)v.value.integer.value;
        return true;
    }
    if (v.type == SummaSchemeFloatingType) {
        *out = v.value.floating.value;
        return true;
    }
    return false;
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
    if (!km_scm_num(v, &d))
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
    if (v.type == SummaSchemeIntegerType) {
        *out = v.value.integer.value;
        return true;
    }
    if (v.type == SummaSchemeFloatingType) {
        *out = (int64_t)v.value.floating.value;
        return true;
    }
    return false;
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

static void km_format_scm_val_rec(const SummaSchemeValue* v, KmStrAcc* acc, int depth) {
    if (!v || depth > 32) {
        km_acc_append(acc, "...");
        return;
    }
    char tmp[128];
    switch (v->type) {
    case SummaSchemeBooleanType:
        km_acc_append(acc, v->value.boolean.value ? "#t" : "#f");
        break;
    case SummaSchemeIntegerType:
        snprintf(tmp, sizeof(tmp), "%" PRId64, v->value.integer.value);
        km_acc_append(acc, tmp);
        break;
    case SummaSchemeFloatingType:
        snprintf(tmp, sizeof(tmp), "%.6g", v->value.floating.value);
        km_acc_append(acc, tmp);
        break;
    case SummaSchemeCharacterType:
        snprintf(tmp, sizeof(tmp), "#\\%c", v->value.character.value);
        km_acc_append(acc, tmp);
        break;
    case SummaSchemeStringType:
        km_acc_append(acc, "\"");
        km_acc_append(acc, v->value.string.value ? v->value.string.value->value : "");
        km_acc_append(acc, "\"");
        break;
    case SummaSchemeSymbolType:
        km_acc_append(acc, v->value.symbol.value ? v->value.symbol.value->value : "<sym>");
        break;
    case SummaSchemeListType:
        km_acc_append(acc, "(");
        if (v->value.list.value) {
            for (size_t i = 0; i < v->value.list.value->length; ++i) {
                if (i > 0)
                    km_acc_append(acc, " ");
                km_format_scm_val_rec(&v->value.list.value->value[i], acc, depth + 1);
            }
        }
        km_acc_append(acc, ")");
        break;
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
    case SummaSchemeProcedureType:
        km_acc_append(acc, "#<procedure:");
        km_acc_append(acc, v->value.procedure.name ? v->value.procedure.name->value : "lambda");
        km_acc_append(acc, ">");
        break;
    }
}

/* ── Standard math / helper natives ─────────────────────────────────────── */

static SummaSchemeError
km_scm_div(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)ud;
    if (args->length == 0)
        return summa_make_error("/ expects at least 1 argument");
    double first = 0.0;
    if (!km_scm_num(args->value[0], &first))
        return summa_make_error("/ expects numbers");
    if (args->length == 1) {
        if (first == 0.0)
            return summa_make_error("division by zero");
        *out = summa_make_scheme_floating(1.0 / first);
        return summa_success();
    }
    double acc = first;
    for (size_t i = 1; i < args->length; ++i) {
        double rhs = 0.0;
        if (!km_scm_num(args->value[i], &rhs))
            return summa_make_error("/ expects numbers");
        if (rhs == 0.0)
            return summa_make_error("division by zero");
        acc /= rhs;
    }
    *out = summa_make_scheme_floating(acc);
    return summa_success();
}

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

static SummaSchemeError
km_scm_num_to_str(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)ud;
    if (args->length != 1)
        return summa_make_error("number->string expects 1 number");
    char buf[64];
    if (args->value[0].type == SummaSchemeIntegerType) {
        snprintf(buf, sizeof(buf), "%" PRId64, args->value[0].value.integer.value);
    } else if (args->value[0].type == SummaSchemeFloatingType) {
        snprintf(buf, sizeof(buf), "%.4g", args->value[0].value.floating.value);
    } else {
        return summa_make_error("number->string expects a number");
    }
    *out = summa_make_scheme_string(buf);
    return summa_success();
}

static SummaSchemeError
km_scm_str_append(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)ud;
    size_t total = 0;
    for (size_t i = 0; i < args->length; ++i) {
        if (args->value[i].type != SummaSchemeStringType)
            return summa_make_error("string-append expects strings");
        total += strlen(args->value[i].value.string.value->value);
    }
    char* buf = malloc(total + 1u);
    if (!buf)
        return summa_make_error("string-append out of memory");
    size_t pos = 0;
    for (size_t i = 0; i < args->length; ++i) {
        const char* s   = args->value[i].value.string.value->value;
        size_t      len = strlen(s);
        memcpy(buf + pos, s, len);
        pos += len;
    }
    buf[pos] = '\0';
    *out     = summa_make_scheme_string(buf);
    free(buf);
    return summa_success();
}

static SummaSchemeError
km_scm_equal(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)ud;
    if (args->length != 2)
        return summa_make_error("equal? expects 2 arguments");
    *out = summa_make_scheme_boolean(summa_scheme_value_equals(&args->value[0], &args->value[1]));
    return summa_success();
}

static SummaSchemeError
km_scm_length(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)ud;
    if (args->length != 1 || args->value[0].type != SummaSchemeListType) {
        return summa_make_error("length expects 1 list");
    }
    *out = summa_make_scheme_integer((int64_t)args->value[0].value.list.value->length);
    return summa_success();
}

static SummaSchemeError
km_scm_list_ref(const SummaSchemeEnvironment env, const SummaList args, void* ud, SummaSchemeValue* out) {
    (void)env;
    (void)ud;
    int64_t idx = 0;
    if (args->length != 2 || args->value[0].type != SummaSchemeListType || !km_scm_int(args->value[1], &idx)) {
        return summa_make_error("list-ref expects (list index)");
    }
    SummaList lst = args->value[0].value.list.value;
    if (idx < 0 || (size_t)idx >= lst->length)
        return summa_make_error("list-ref index out of range");
    return summa_scheme_value_copy(out, &lst->value[idx]);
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

KmHostValue km_host_list_new(size_t initial_cap) {
    KmHostValue v = {.kind = KM_HOST_LIST};
    if (initial_cap > 0) {
        v.as.list.items = calloc(initial_cap, sizeof(KmHostValue));
        if (v.as.list.items)
            v.as.list.cap = initial_cap;
    }
    return v;
}

bool km_host_list_push(KmHostValue* list, KmHostValue item) {
    if (!list || list->kind != KM_HOST_LIST) {
        km_host_value_free(&item);
        return false;
    }
    if (list->as.list.count == list->as.list.cap) {
        size_t       next  = list->as.list.cap ? list->as.list.cap * 2u : 8u;
        KmHostValue* grown = realloc(list->as.list.items, next * sizeof(KmHostValue));
        if (!grown) {
            km_host_value_free(&item);
            return false;
        }
        list->as.list.items = grown;
        list->as.list.cap   = next;
    }
    list->as.list.items[list->as.list.count++] = item;
    return true;
}

void km_host_value_free(KmHostValue* val) {
    if (!val)
        return;
    if (val->kind == KM_HOST_STRING) {
        free(val->as.string);
    } else if (val->kind == KM_HOST_LIST) {
        for (size_t i = 0; i < val->as.list.count; ++i) {
            km_host_value_free(&val->as.list.items[i]);
        }
        free(val->as.list.items);
    }
    memset(val, 0, sizeof(*val));
}

static KmHostValue km_scm_to_host_val(SummaSchemeValue v) {
    switch (v.type) {
    case SummaSchemeBooleanType:
        return km_host_bool(v.value.boolean.value);
    case SummaSchemeIntegerType:
        return km_host_int(v.value.integer.value);
    case SummaSchemeFloatingType:
        return km_host_float(v.value.floating.value);
    case SummaSchemeStringType:
        return km_host_string_dup(v.value.string.value ? v.value.string.value->value : "");
    case SummaSchemeSymbolType:
        return km_host_string_dup(v.value.symbol.value ? v.value.symbol.value->value : "");
    case SummaSchemeCharacterType: {
        char ch[2] = {v.value.character.value, '\0'};
        return km_host_string_dup(ch);
    }
    case SummaSchemeListType:
    case SummaSchemeVectorType: {
        SummaList   sl  = (v.type == SummaSchemeListType) ? v.value.list.value : v.value.vector.value;
        size_t      len = sl ? sl->length : 0;
        KmHostValue lv  = km_host_list_new(len);
        for (size_t i = 0; i < len; ++i) {
            km_host_list_push(&lv, km_scm_to_host_val(sl->value[i]));
        }
        return lv;
    }
    default:
        return km_host_nil();
    }
}

static SummaSchemeValue km_host_to_scm_val(const KmHostValue* hv) {
    if (!hv)
        return summa_scheme_unspecified();
    switch (hv->kind) {
    case KM_HOST_BOOL:
        return summa_make_scheme_boolean(hv->as.boolean);
    case KM_HOST_INT:
        return summa_make_scheme_integer(hv->as.integer);
    case KM_HOST_FLOAT:
        return summa_make_scheme_floating(hv->as.floating);
    case KM_HOST_STRING:
        return summa_make_scheme_string(hv->as.string ? hv->as.string : "");
    case KM_HOST_LIST: {
        size_t n = hv->as.list.count;
        if (n == 0)
            return summa_make_scheme_list(summa_scheme_list_make_empty());
        SummaList list = summa_scheme_list_make_with_capacity(n);
        for (size_t i = 0; i < n; ++i) {
            SummaSchemeValue elem = km_host_to_scm_val(&hv->as.list.items[i]);
            summa_list_push(list, &elem);
        }
        return summa_make_scheme_list(list);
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
    size_t       argc = args ? args->length : 0;
    KmHostValue* argv = argc > 0 ? calloc(argc, sizeof(KmHostValue)) : nullptr;
    if (argc > 0 && !argv)
        return summa_make_error("host native: out of memory");
    for (size_t i = 0; i < argc; ++i) {
        argv[i] = km_scm_to_host_val(args->value[i]);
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

typedef struct {
    const char*         name;
    SummaSchemeNativeFn fn;
} KmNativeReg;

KmCartridge* km_cartridge_create(KmEngine* engine) {
    if (!engine)
        return nullptr;
    KmCartridge* cart = calloc(1, sizeof(*cart));
    if (!cart)
        return nullptr;
    cart->engine     = engine;
    cart->env        = summa_scheme_environment_make_global();
    cart->sym_init   = summa_scheme_symbol_intern("km-init");
    cart->sym_update = summa_scheme_symbol_intern("km-update");
    cart->sym_draw   = summa_scheme_symbol_intern("km-draw");

    static const KmNativeReg NATIVES[] = {
        {"/", km_scm_div},
        {"sin", km_scm_sin},
        {"cos", km_scm_cos},
        {"sqrt", km_scm_sqrt},
        {"abs", km_scm_abs},
        {"floor", km_scm_floor},
        {"min", km_scm_min},
        {"max", km_scm_max},
        {"number->string", km_scm_num_to_str},
        {"string-append", km_scm_str_append},
        {"equal?", km_scm_equal},
        {"length", km_scm_length},
        {"list-ref", km_scm_list_ref},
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
        {"km/mouse-down?", km_ffi_mouse_down},
        {"km/mouse-pressed?", km_ffi_mouse_pressed},
        {"km/key-down?", km_ffi_key_down},
        {"km/key-pressed?", km_ffi_key_pressed},
        {"km/clear", km_ffi_clear},
        {"km/rect", km_ffi_rect},
        {"km/rect-lines", km_ffi_rect_lines},
        {"km/circle", km_ffi_circle},
        {"km/line", km_ffi_line},
        {"km/text", km_ffi_text},
        {"km/ui-begin-panel", km_ffi_ui_begin_panel},
        {"km/ui-end-panel", km_ffi_ui_end_panel},
        {"km/ui-row", km_ffi_ui_row},
        {"km/ui-label", km_ffi_ui_label},
        {"km/ui-button", km_ffi_ui_button},
        {"km/ui-checkbox", km_ffi_ui_checkbox},
        {"km/ui-slider", km_ffi_ui_slider},
        {"km/ui-swatch", km_ffi_ui_swatch},
        {"km/ui-pointer-over?", km_ffi_ui_pointer_over},
        {"km/compile-spirv", km_ffi_compile_spirv},
        {"km/compile-msl", km_ffi_compile_msl},
        {"km/set-shader!", km_ffi_set_shader},
        {"km/set-state!", km_ffi_set_state},
        {"km/host-call", km_ffi_host_call},
    };
    for (size_t i = 0; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        summa_scheme_environment_define_native(cart->env, NATIVES[i].name, NATIVES[i].fn, cart);
    }
    return cart;
}

void km_cartridge_destroy(KmCartridge* cart) {
    if (!cart)
        return;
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
    node->next         = cart->host_natives;
    cart->host_natives = node;
    SummaSchemeError err =
        summa_scheme_environment_define_native(cart->env, name, km_ffi_host_native_trampoline, node);
    return !err.had;
}

static bool km_call_optional_proc(
    KmCartridge* cart, SummaSchemeSymbolName sym, bool has_arg, double arg_val, char* err_buf, size_t err_cap) {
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
    summa_scheme_value_free(&out);
    if (err.had) {
        km_set_err(err_buf, err_cap, err.message);
        return false;
    }
    return km_call_optional_proc(cart, cart->sym_init, false, 0.0, err_buf, err_cap);
}

bool km_cartridge_load_file(KmCartridge* cart, const char* path, char* err_buf, size_t err_cap) {
    if (!cart || !path) {
        km_set_err(err_buf, err_cap, "invalid cartridge path");
        return false;
    }
    FILE* f = fopen(path, "rb");
    if (!f) {
        km_set_err(err_buf, err_cap, "failed to open cartridge file");
        return false;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        km_set_err(err_buf, err_cap, "failed to seek cartridge file");
        return false;
    }
    long sz = ftell(f);
    if (sz < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        km_set_err(err_buf, err_cap, "failed to measure cartridge file");
        return false;
    }
    char* src = malloc((size_t)sz + 1u);
    if (!src) {
        fclose(f);
        km_set_err(err_buf, err_cap, "out of memory reading cartridge");
        return false;
    }
    size_t n = fread(src, 1, (size_t)sz, f);
    fclose(f);
    src[n]  = '\0';
    bool ok = km_cartridge_load_cstr(cart, src, err_buf, err_cap);
    free(src);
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

bool km_cartridge_step(KmCartridge* cart, float dt, bool rasterize, char* err_buf, size_t err_cap) {
    if (!cart || !cart->engine) {
        km_set_err(err_buf, err_cap, "invalid cartridge");
        return false;
    }
    km_engine_begin_step(cart->engine, dt);
    bool ok = true;
    if (!cart->engine->paused) {
        ok = km_call_optional_proc(cart, cart->sym_update, true, (double)dt, err_buf, err_cap);
    }
    if (ok) {
        ok = km_call_optional_proc(cart, cart->sym_draw, false, 0.0, err_buf, err_cap);
    }
    km_engine_end_step(cart->engine, rasterize);
    return ok;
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
