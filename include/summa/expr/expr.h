#ifndef SUMMA_EXPR_H
#define SUMMA_EXPR_H

/*
 * summa/expr/expr.h — Pratt-parsed safe expression & formula compiler/VM.
 *
 * Includes:
 *   - Single-pass Pratt parser compiling to flat stack bytecode
 *   - Short-circuit &&, ||, ternary ?:, and if(cond, then, else)
 *   - Decimal, scientific, and hex literals; true/false; pi/e/tau
 *   - Pure-C23 math builtins (no <math.h> / -lm required)
 *   - Deduplicated variables, custom C functions with arity validation,
 *     parser depth limit, VM step budget, and byte-offset error diagnostics
 *
 * Zero external dependencies. No <math.h>. C23.
 * Define SUMMA_EXPR_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef enum SummaExprStatus {
    SUMMA_EXPR_OK = 0,
    SUMMA_EXPR_ERR_INVALID_ARG,
    SUMMA_EXPR_ERR_SYNTAX,
    SUMMA_EXPR_ERR_UNEXPECTED_EOF,
    SUMMA_EXPR_ERR_UNKNOWN_IDENT,
    SUMMA_EXPR_ERR_ARITY,
    SUMMA_EXPR_ERR_DIV_BY_ZERO,
    SUMMA_EXPR_ERR_DOMAIN,
    SUMMA_EXPR_ERR_OVERFLOW,
    SUMMA_EXPR_ERR_DEPTH_LIMIT,
    SUMMA_EXPR_ERR_STEP_LIMIT,
    SUMMA_EXPR_ERR_OUT_OF_MEMORY,
} SummaExprStatus;

typedef struct SummaExprError {
    SummaExprStatus status;
    size_t          offset;
    char            message[160];
} SummaExprError;

typedef SummaExprStatus (*SummaExprFn)(const double* args, size_t argc, void* userdata, double* out);

typedef struct SummaExprVarEntry {
    char*  name;
    double value;
} SummaExprVarEntry;

typedef struct SummaExprFnEntry {
    char*       name;
    SummaExprFn fn;
    size_t      min_args;
    size_t      max_args;
    void*       userdata;
} SummaExprFnEntry;

typedef struct SummaExprEnv {
    SummaExprVarEntry* vars;
    size_t             var_count;
    size_t             var_cap;
    SummaExprFnEntry*  fns;
    size_t             fn_count;
    size_t             fn_cap;
} SummaExprEnv;

typedef struct SummaExprInstr {
    uint8_t  op;
    uint8_t  aux;
    uint16_t argc;
    uint32_t arg;
} SummaExprInstr;

typedef struct SummaExprProgram {
    SummaExprInstr* ops;
    size_t          op_count;
    size_t          op_cap;
    double*         consts;
    size_t          const_count;
    size_t          const_cap;
    char**          vars;
    size_t          var_count;
    size_t          var_cap;
    char**          custom_fns;
    size_t          custom_fn_count;
    size_t          custom_fn_cap;
} SummaExprProgram;

/* ── API ──────────────────────────────────────────────────────────────────── */

const char* summa_expr_status_str(SummaExprStatus status);

void            summa_expr_env_init(SummaExprEnv* env);
void            summa_expr_env_free(SummaExprEnv* env);
SummaExprStatus summa_expr_env_set_var(SummaExprEnv* env, const char* name, double value);
bool            summa_expr_env_get_var(const SummaExprEnv* env, const char* name, double* out);
bool            summa_expr_env_unset_var(SummaExprEnv* env, const char* name);
SummaExprStatus summa_expr_env_set_fn(
    SummaExprEnv* env, const char* name, SummaExprFn fn, size_t min_args, size_t max_args, void* userdata);

void            summa_expr_program_init(SummaExprProgram* prog);
void            summa_expr_program_free(SummaExprProgram* prog);
SummaExprStatus summa_expr_compile(const char* src, size_t len, SummaExprProgram* out_prog, SummaExprError* out_err);
SummaExprStatus summa_expr_compile_cstr(const char* src, SummaExprProgram* out_prog, SummaExprError* out_err);
size_t          summa_expr_program_var_count(const SummaExprProgram* prog);
const char*     summa_expr_program_var_name(const SummaExprProgram* prog, size_t idx);

SummaExprStatus
summa_expr_eval(const SummaExprProgram* prog, const SummaExprEnv* env, double* out_val, SummaExprError* out_err);
SummaExprStatus summa_expr_eval_with_limit(
    const SummaExprProgram* prog, const SummaExprEnv* env, size_t max_steps, double* out_val, SummaExprError* out_err);
SummaExprStatus
summa_expr_eval_cstr(const char* src, const SummaExprEnv* env, double* out_val, SummaExprError* out_err);

#endif /* SUMMA_EXPR_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_EXPR_IMPLEMENTATION
#ifndef SUMMA_EXPR_IMPLEMENTATION_ONCE
#define SUMMA_EXPR_IMPLEMENTATION_ONCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SUMMA_EXPR__MAX_DEPTH 64u
#define SUMMA_EXPR__MAX_STACK 256u
#define SUMMA_EXPR__DEFAULT_STEPS 65536u
#define SUMMA_EXPR__MAX_ARGS 64u

/* ── Status & Error Helpers ───────────────────────────────────────────────── */

const char* summa_expr_status_str(SummaExprStatus status) {
    switch (status) {
    case SUMMA_EXPR_OK:
        return "ok";
    case SUMMA_EXPR_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_EXPR_ERR_SYNTAX:
        return "syntax error";
    case SUMMA_EXPR_ERR_UNEXPECTED_EOF:
        return "unexpected end of input";
    case SUMMA_EXPR_ERR_UNKNOWN_IDENT:
        return "unknown identifier";
    case SUMMA_EXPR_ERR_ARITY:
        return "wrong number of arguments";
    case SUMMA_EXPR_ERR_DIV_BY_ZERO:
        return "division by zero";
    case SUMMA_EXPR_ERR_DOMAIN:
        return "math domain error";
    case SUMMA_EXPR_ERR_OVERFLOW:
        return "numeric overflow";
    case SUMMA_EXPR_ERR_DEPTH_LIMIT:
        return "nesting or stack depth limit exceeded";
    case SUMMA_EXPR_ERR_STEP_LIMIT:
        return "evaluation step limit exceeded";
    case SUMMA_EXPR_ERR_OUT_OF_MEMORY:
        return "out of memory";
    }
    return "unknown error";
}

static SummaExprStatus summa_expr__set_err(SummaExprError* err, SummaExprStatus st, size_t offset, const char* msg) {
    if (err) {
        err->status = st;
        err->offset = offset;
        snprintf(err->message, sizeof(err->message), "%.128s", msg ? msg : summa_expr_status_str(st));
    }
    return st;
}

static SummaExprStatus summa_expr__set_err_ident(
    SummaExprError* err, SummaExprStatus st, size_t offset, const char* prefix, const char* ident) {
    if (err) {
        err->status = st;
        err->offset = offset;
        snprintf(err->message, sizeof(err->message), "%.48s '%.64s'", prefix, ident ? ident : "");
    }
    return st;
}

static char* summa_expr__strdup_n(const char* s, size_t n) {
    char* copy = (char*)malloc(n + 1u);
    if (!copy) {
        return nullptr;
    }
    if (n > 0u) {
        memcpy(copy, s, n);
    }
    copy[n] = '\0';
    return copy;
}

/* ── Pure C23 Math Helpers (Zero <math.h>) ────────────────────────────────── */

static const double SUMMA_EXPR__PI      = 3.14159265358979323846;
static const double SUMMA_EXPR__TAU     = 6.28318530717958647692;
static const double SUMMA_EXPR__E       = 2.71828182845904523536;
static const double SUMMA_EXPR__PI_2    = 1.57079632679489661923;
static const double SUMMA_EXPR__PI_6    = 0.52359877559829887308;
static const double SUMMA_EXPR__SQRT2   = 1.41421356237309504880;
static const double SUMMA_EXPR__SQRT3   = 1.73205080756887729353;
static const double SUMMA_EXPR__LN2     = 0.69314718055994530942;
static const double SUMMA_EXPR__LN10    = 2.30258509299404568402;
static const double SUMMA_EXPR__INV_LN2 = 1.44269504088896340736;
static const double SUMMA_EXPR__LN2_HI  = 0.69314718036912381649;
static const double SUMMA_EXPR__LN2_LO  = 1.90821492927058770002e-10;
static const double SUMMA_EXPR__INV_PI2 = 0.63661977236758134308;
static const double SUMMA_EXPR__PI2_HI  = 1.57079632673412561417;
static const double SUMMA_EXPR__PI2_MD  = 6.07710050630396597660e-11;
static const double SUMMA_EXPR__PI2_LO  = 2.02226624879595063154e-21;

static bool summa_expr__is_finite(double x) {
    return (x == x) && ((x - x) == 0.0);
}

static double summa_expr__inf(void) {
    return 1e308 * 1e308;
}

static double summa_expr__fabs(double x) {
    return x < 0.0 ? -x : x;
}

static double summa_expr__trunc(double x) {
    if (!summa_expr__is_finite(x) || summa_expr__fabs(x) >= 4503599627370496.0) {
        return x;
    }
    return (double)(int64_t)x;
}

static double summa_expr__floor(double x) {
    if (!summa_expr__is_finite(x) || summa_expr__fabs(x) >= 4503599627370496.0) {
        return x;
    }
    double t = (double)(int64_t)x;
    return (x < t) ? (t - 1.0) : t;
}

static double summa_expr__ceil(double x) {
    if (!summa_expr__is_finite(x) || summa_expr__fabs(x) >= 4503599627370496.0) {
        return x;
    }
    double t = (double)(int64_t)x;
    return (x > t) ? (t + 1.0) : t;
}

static double summa_expr__round(double x) {
    if (!summa_expr__is_finite(x) || summa_expr__fabs(x) >= 4503599627370496.0) {
        return x;
    }
    return x >= 0.0 ? summa_expr__floor(x + 0.5) : summa_expr__ceil(x - 0.5);
}

static double summa_expr__ldexp(double x, int exp) {
    if (x == 0.0 || !summa_expr__is_finite(x)) {
        return x;
    }
    if (exp > 2100) {
        return x > 0.0 ? summa_expr__inf() : -summa_expr__inf();
    }
    if (exp < -2100) {
        return 0.0;
    }
    while (exp > 512) {
        uint64_t sbits = ((uint64_t)(512 + 1023)) << 52;
        double   s     = 0.0;
        memcpy(&s, &sbits, sizeof(s));
        x *= s;
        exp -= 512;
    }
    while (exp < -512) {
        uint64_t sbits = ((uint64_t)(-512 + 1023)) << 52;
        double   s     = 0.0;
        memcpy(&s, &sbits, sizeof(s));
        x *= s;
        exp += 512;
    }
    uint64_t sbits = ((uint64_t)(exp + 1023)) << 52;
    double   s     = 0.0;
    memcpy(&s, &sbits, sizeof(s));
    return x * s;
}

static double summa_expr__sqrt(double x) {
    if (x <= 0.0) {
        return 0.0;
    }
    if (!summa_expr__is_finite(x)) {
        return x;
    }
    double scale = 1.0;
    if (x < 2.2250738585072014e-308) {
        x *= 18014398509481984.0; /* 2^54 */
        scale = 134217728.0;      /* 2^27 */
    }
    uint64_t bits = 0u;
    memcpy(&bits, &x, sizeof(bits));
    int      exp   = (int)((bits >> 52) & 0x7ffu) - 1023;
    uint64_t gbits = ((uint64_t)((exp / 2) + 1023)) << 52;
    double   g     = 0.0;
    memcpy(&g, &gbits, sizeof(g));
    if (g <= 0.0) {
        g = x;
    }
    for (int i = 0; i < 7; ++i) {
        g = 0.5 * (g + x / g);
    }
    return g / scale;
}

static double summa_expr__cbrt(double x) {
    if (x == 0.0 || !summa_expr__is_finite(x)) {
        return x;
    }
    double sign  = x < 0.0 ? -1.0 : 1.0;
    double ax    = sign * x;
    double scale = 1.0;
    if (ax < 2.2250738585072014e-308) {
        ax *= 18014398509481984.0; /* 2^54 */
        scale = 262144.0;          /* 2^18 */
    }
    uint64_t bits = 0u;
    memcpy(&bits, &ax, sizeof(bits));
    int      exp   = (int)((bits >> 52) & 0x7ffu) - 1023;
    int      ge    = exp >= 0 ? (exp / 3) : ((exp - 2) / 3);
    uint64_t gbits = ((uint64_t)(ge + 1023)) << 52;
    double   g     = 0.0;
    memcpy(&g, &gbits, sizeof(g));
    if (g <= 0.0) {
        g = ax;
    }
    for (int i = 0; i < 8; ++i) {
        g = (2.0 * g + ax / (g * g)) / 3.0;
    }
    return sign * (g / scale);
}

static double summa_expr__exp(double x) {
    if (x > 709.782712893384) {
        return summa_expr__inf();
    }
    if (x < -745.1332191019412) {
        return 0.0;
    }
    double kd   = summa_expr__round(x * SUMMA_EXPR__INV_LN2);
    int    k    = (int)kd;
    double r    = (x - kd * SUMMA_EXPR__LN2_HI) - kd * SUMMA_EXPR__LN2_LO;
    double sum  = 1.0;
    double term = 1.0;
    for (int i = 1; i <= 15; ++i) {
        term *= r / (double)i;
        sum += term;
    }
    return summa_expr__ldexp(sum, k);
}

static double summa_expr__ln(double x) {
    int exp_adj = 0;
    if (x < 2.2250738585072014e-308) {
        x *= 18014398509481984.0; /* 2^54 */
        exp_adj = -54;
    }
    uint64_t bits = 0u;
    memcpy(&bits, &x, sizeof(bits));
    int e    = (int)((bits >> 52) & 0x7ffu) - 1023 + exp_adj;
    bits     = (bits & 0x000fffffffffffffull) | (1023ull << 52);
    double m = 0.0;
    memcpy(&m, &bits, sizeof(m));
    if (m > SUMMA_EXPR__SQRT2) {
        m *= 0.5;
        e += 1;
    }
    double u   = (m - 1.0) / (m + 1.0);
    double u2  = u * u;
    double p   = 1.0;
    double sum = 1.0;
    for (int i = 1; i <= 12; ++i) {
        p *= u2;
        sum += p / (double)(2 * i + 1);
    }
    double lnm = 2.0 * u * sum;
    double de  = (double)e;
    return (de * SUMMA_EXPR__LN2_HI + lnm) + de * SUMMA_EXPR__LN2_LO;
}

static double summa_expr__pow(double x, double y, bool* out_domain) {
    *out_domain = false;
    if (y == 0.0) {
        return 1.0;
    }
    if (x == 1.0) {
        return 1.0;
    }
    if (summa_expr__fabs(y) <= 9.0e18 && summa_expr__trunc(y) == y) {
        if (x == 0.0) {
            if (y < 0.0) {
                *out_domain = true;
            }
            return 0.0;
        }
        bool     neg = y < 0.0;
        uint64_t e   = neg ? (uint64_t)(-y) : (uint64_t)y;
        double   res = 1.0;
        double   b   = x;
        while (e > 0u) {
            if (e & 1u) {
                res *= b;
            }
            e >>= 1u;
            if (e > 0u) {
                b *= b;
            }
        }
        if (neg) {
            if (res == 0.0) {
                return summa_expr__inf();
            }
            return 1.0 / res;
        }
        return res;
    }
    if (x < 0.0) {
        *out_domain = true;
        return 0.0;
    }
    if (x == 0.0) {
        if (y < 0.0) {
            *out_domain = true;
        }
        return 0.0;
    }
    return summa_expr__exp(y * summa_expr__ln(x));
}

static void summa_expr__sin_cos(double x, double* out_sin, double* out_cos) {
    double  qd = summa_expr__round(x * SUMMA_EXPR__INV_PI2);
    int64_t q  = (int64_t)qd;
    double  r  = ((x - qd * SUMMA_EXPR__PI2_HI) - qd * SUMMA_EXPR__PI2_MD) - qd * SUMMA_EXPR__PI2_LO;
    double  r2 = r * r;
    double  s  = r;
    double  ts = r;
    double  c  = 1.0;
    double  tc = 1.0;
    for (int i = 1; i <= 11; ++i) {
        ts *= -r2 / (double)((2 * i) * (2 * i + 1));
        s += ts;
        tc *= -r2 / (double)((2 * i - 1) * (2 * i));
        c += tc;
    }
    switch ((uint64_t)q & 3u) {
    case 0u:
        *out_sin = s;
        *out_cos = c;
        break;
    case 1u:
        *out_sin = c;
        *out_cos = -s;
        break;
    case 2u:
        *out_sin = -s;
        *out_cos = -c;
        break;
    default:
        *out_sin = -c;
        *out_cos = s;
        break;
    }
}

static double summa_expr__atan(double x) {
    double sign = x < 0.0 ? -1.0 : 1.0;
    x *= sign;
    bool invert = false;
    if (x > 1.0) {
        x      = 1.0 / x;
        invert = true;
    }
    bool shifted = false;
    if (x > 0.2679491924311227) {
        x       = (x * SUMMA_EXPR__SQRT3 - 1.0) / (SUMMA_EXPR__SQRT3 + x);
        shifted = true;
    }
    double x2   = x * x;
    double sum  = x;
    double term = x;
    for (int i = 1; i <= 13; ++i) {
        term *= -x2;
        sum += term / (double)(2 * i + 1);
    }
    if (shifted) {
        sum += SUMMA_EXPR__PI_6;
    }
    if (invert) {
        sum = SUMMA_EXPR__PI_2 - sum;
    }
    return sign * sum;
}

static double summa_expr__atan2(double y, double x) {
    if (x > 0.0) {
        return summa_expr__atan(y / x);
    }
    if (x < 0.0) {
        return y >= 0.0 ? (summa_expr__atan(y / x) + SUMMA_EXPR__PI) : (summa_expr__atan(y / x) - SUMMA_EXPR__PI);
    }
    if (y > 0.0) {
        return SUMMA_EXPR__PI_2;
    }
    if (y < 0.0) {
        return -SUMMA_EXPR__PI_2;
    }
    return 0.0;
}

static double summa_expr__fmod(double a, double b) {
    double q = a / b;
    if (summa_expr__is_finite(q) && summa_expr__fabs(q) < 4503599627370496.0) {
        return a - summa_expr__trunc(q) * b;
    }
    return 0.0;
}

/* ── Environment ──────────────────────────────────────────────────────────── */

void summa_expr_env_init(SummaExprEnv* env) {
    if (!env) {
        return;
    }
    memset(env, 0, sizeof(*env));
}

void summa_expr_env_free(SummaExprEnv* env) {
    if (!env) {
        return;
    }
    for (size_t i = 0u; i < env->var_count; ++i) {
        free(env->vars[i].name);
    }
    free(env->vars);
    for (size_t i = 0u; i < env->fn_count; ++i) {
        free(env->fns[i].name);
    }
    free(env->fns);
    memset(env, 0, sizeof(*env));
}

SummaExprStatus summa_expr_env_set_var(SummaExprEnv* env, const char* name, double value) {
    if (!env || !name || name[0] == '\0' || !summa_expr__is_finite(value)) {
        return SUMMA_EXPR_ERR_INVALID_ARG;
    }
    for (size_t i = 0u; i < env->var_count; ++i) {
        if (strcmp(env->vars[i].name, name) == 0) {
            env->vars[i].value = value;
            return SUMMA_EXPR_OK;
        }
    }
    if (env->var_count == env->var_cap) {
        size_t             ncap  = env->var_cap == 0u ? 8u : env->var_cap * 2u;
        SummaExprVarEntry* grown = (SummaExprVarEntry*)realloc(env->vars, ncap * sizeof(SummaExprVarEntry));
        if (!grown) {
            return SUMMA_EXPR_ERR_OUT_OF_MEMORY;
        }
        env->vars    = grown;
        env->var_cap = ncap;
    }
    char* copy = summa_expr__strdup_n(name, strlen(name));
    if (!copy) {
        return SUMMA_EXPR_ERR_OUT_OF_MEMORY;
    }
    env->vars[env->var_count].name  = copy;
    env->vars[env->var_count].value = value;
    env->var_count += 1u;
    return SUMMA_EXPR_OK;
}

bool summa_expr_env_get_var(const SummaExprEnv* env, const char* name, double* out) {
    if (!env || !name) {
        return false;
    }
    for (size_t i = 0u; i < env->var_count; ++i) {
        if (strcmp(env->vars[i].name, name) == 0) {
            if (out) {
                *out = env->vars[i].value;
            }
            return true;
        }
    }
    return false;
}

bool summa_expr_env_unset_var(SummaExprEnv* env, const char* name) {
    if (!env || !name) {
        return false;
    }
    for (size_t i = 0u; i < env->var_count; ++i) {
        if (strcmp(env->vars[i].name, name) == 0) {
            free(env->vars[i].name);
            if (i + 1u < env->var_count) {
                memmove(env->vars + i, env->vars + i + 1u, (env->var_count - i - 1u) * sizeof(SummaExprVarEntry));
            }
            env->var_count -= 1u;
            return true;
        }
    }
    return false;
}

SummaExprStatus summa_expr_env_set_fn(
    SummaExprEnv* env, const char* name, SummaExprFn fn, size_t min_args, size_t max_args, void* userdata) {
    if (!env || !name || name[0] == '\0' || !fn || min_args > max_args) {
        return SUMMA_EXPR_ERR_INVALID_ARG;
    }
    for (size_t i = 0u; i < env->fn_count; ++i) {
        if (strcmp(env->fns[i].name, name) == 0) {
            env->fns[i].fn       = fn;
            env->fns[i].min_args = min_args;
            env->fns[i].max_args = max_args;
            env->fns[i].userdata = userdata;
            return SUMMA_EXPR_OK;
        }
    }
    if (env->fn_count == env->fn_cap) {
        size_t            ncap  = env->fn_cap == 0u ? 8u : env->fn_cap * 2u;
        SummaExprFnEntry* grown = (SummaExprFnEntry*)realloc(env->fns, ncap * sizeof(SummaExprFnEntry));
        if (!grown) {
            return SUMMA_EXPR_ERR_OUT_OF_MEMORY;
        }
        env->fns    = grown;
        env->fn_cap = ncap;
    }
    char* copy = summa_expr__strdup_n(name, strlen(name));
    if (!copy) {
        return SUMMA_EXPR_ERR_OUT_OF_MEMORY;
    }
    env->fns[env->fn_count] = (SummaExprFnEntry){
        .name     = copy,
        .fn       = fn,
        .min_args = min_args,
        .max_args = max_args,
        .userdata = userdata,
    };
    env->fn_count += 1u;
    return SUMMA_EXPR_OK;
}

/* ── Program Lifecycle ────────────────────────────────────────────────────── */

void summa_expr_program_init(SummaExprProgram* prog) {
    if (!prog) {
        return;
    }
    memset(prog, 0, sizeof(*prog));
}

void summa_expr_program_free(SummaExprProgram* prog) {
    if (!prog) {
        return;
    }
    free(prog->ops);
    free(prog->consts);
    for (size_t i = 0u; i < prog->var_count; ++i) {
        free(prog->vars[i]);
    }
    free(prog->vars);
    for (size_t i = 0u; i < prog->custom_fn_count; ++i) {
        free(prog->custom_fns[i]);
    }
    free(prog->custom_fns);
    memset(prog, 0, sizeof(*prog));
}

size_t summa_expr_program_var_count(const SummaExprProgram* prog) {
    return prog ? prog->var_count : 0u;
}

const char* summa_expr_program_var_name(const SummaExprProgram* prog, size_t idx) {
    if (!prog || idx >= prog->var_count) {
        return nullptr;
    }
    return prog->vars[idx];
}

/* ── Opcodes & Builtins ───────────────────────────────────────────────────── */

enum SummaExpr__Op {
    OP_CONST = 0,
    OP_VAR,
    OP_NEG,
    OP_NOT,
    OP_TO_BOOL,
    OP_ADD,
    OP_SUB,
    OP_MUL,
    OP_DIV,
    OP_MOD,
    OP_POW,
    OP_EQ,
    OP_NE,
    OP_LT,
    OP_LE,
    OP_GT,
    OP_GE,
    OP_JMP,
    OP_JMP_IF_FALSE,
    OP_JMP_IF_FALSE_BOOL,
    OP_JMP_IF_TRUE_BOOL,
    OP_BUILTIN,
    OP_CALL_CUSTOM,
};

enum SummaExpr__Builtin {
    BI_ABS = 0,
    BI_SIGN,
    BI_FLOOR,
    BI_CEIL,
    BI_ROUND,
    BI_TRUNC,
    BI_SQRT,
    BI_CBRT,
    BI_EXP,
    BI_LN,
    BI_LOG2,
    BI_LOG10,
    BI_SIN,
    BI_COS,
    BI_TAN,
    BI_ATAN,
    BI_POW,
    BI_HYPOT,
    BI_ATAN2,
    BI_CLAMP,
    BI_LERP,
    BI_MIN,
    BI_MAX,
};

typedef struct SummaExpr__BuiltinDef {
    const char* name;
    uint8_t     id;
    uint8_t     min_args;
    uint8_t     max_args;
} SummaExpr__BuiltinDef;

static const SummaExpr__BuiltinDef SUMMA_EXPR__BUILTINS[] = {
    {"abs", BI_ABS, 1u, 1u},
    {"sign", BI_SIGN, 1u, 1u},
    {"floor", BI_FLOOR, 1u, 1u},
    {"ceil", BI_CEIL, 1u, 1u},
    {"round", BI_ROUND, 1u, 1u},
    {"trunc", BI_TRUNC, 1u, 1u},
    {"sqrt", BI_SQRT, 1u, 1u},
    {"cbrt", BI_CBRT, 1u, 1u},
    {"exp", BI_EXP, 1u, 1u},
    {"ln", BI_LN, 1u, 1u},
    {"log", BI_LN, 1u, 1u},
    {"log2", BI_LOG2, 1u, 1u},
    {"log10", BI_LOG10, 1u, 1u},
    {"sin", BI_SIN, 1u, 1u},
    {"cos", BI_COS, 1u, 1u},
    {"tan", BI_TAN, 1u, 1u},
    {"atan", BI_ATAN, 1u, 1u},
    {"pow", BI_POW, 2u, 2u},
    {"hypot", BI_HYPOT, 2u, 2u},
    {"atan2", BI_ATAN2, 2u, 2u},
    {"clamp", BI_CLAMP, 3u, 3u},
    {"lerp", BI_LERP, 3u, 3u},
    {"min", BI_MIN, 1u, SUMMA_EXPR__MAX_ARGS},
    {"max", BI_MAX, 1u, SUMMA_EXPR__MAX_ARGS},
};

static const SummaExpr__BuiltinDef* summa_expr__find_builtin(const char* name) {
    for (size_t i = 0u; i < sizeof(SUMMA_EXPR__BUILTINS) / sizeof(SUMMA_EXPR__BUILTINS[0]); ++i) {
        if (strcmp(SUMMA_EXPR__BUILTINS[i].name, name) == 0) {
            return &SUMMA_EXPR__BUILTINS[i];
        }
    }
    return nullptr;
}

/* ── Lexer ────────────────────────────────────────────────────────────────── */

typedef enum SummaExpr__TokKind {
    SUMMA_EXPR__TOK_EOF = 0,
    SUMMA_EXPR__TOK_NUM,
    SUMMA_EXPR__TOK_IDENT,
    SUMMA_EXPR__TOK_PLUS,
    SUMMA_EXPR__TOK_MINUS,
    SUMMA_EXPR__TOK_STAR,
    SUMMA_EXPR__TOK_POW,
    SUMMA_EXPR__TOK_SLASH,
    SUMMA_EXPR__TOK_PERCENT,
    SUMMA_EXPR__TOK_BANG,
    SUMMA_EXPR__TOK_EQ,
    SUMMA_EXPR__TOK_NE,
    SUMMA_EXPR__TOK_LT,
    SUMMA_EXPR__TOK_LE,
    SUMMA_EXPR__TOK_GT,
    SUMMA_EXPR__TOK_GE,
    SUMMA_EXPR__TOK_AND,
    SUMMA_EXPR__TOK_OR,
    SUMMA_EXPR__TOK_QMARK,
    SUMMA_EXPR__TOK_COLON,
    SUMMA_EXPR__TOK_LPAREN,
    SUMMA_EXPR__TOK_RPAREN,
    SUMMA_EXPR__TOK_COMMA,
} SummaExpr__TokKind;

typedef struct SummaExpr__Tok {
    SummaExpr__TokKind kind;
    size_t             offset;
    size_t             len;
    double             num;
} SummaExpr__Tok;

typedef struct SummaExpr__Parser {
    const char*       src;
    size_t            len;
    size_t            pos;
    SummaExpr__Tok    tok;
    SummaExprProgram* prog;
    SummaExprError*   err;
    size_t            depth;
} SummaExpr__Parser;

static bool summa_expr__is_space(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

static bool summa_expr__is_digit(char c) {
    return c >= '0' && c <= '9';
}

static bool summa_expr__is_ident_start(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static bool summa_expr__is_ident_cont(char c) {
    return summa_expr__is_ident_start(c) || summa_expr__is_digit(c);
}

static int summa_expr__hex_val(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return 10 + (c - 'a');
    }
    if (c >= 'A' && c <= 'F') {
        return 10 + (c - 'A');
    }
    return -1;
}

static SummaExprStatus summa_expr__next_tok(SummaExpr__Parser* p) {
    while (p->pos < p->len && summa_expr__is_space(p->src[p->pos])) {
        p->pos += 1u;
    }
    if (p->pos >= p->len) {
        p->tok = (SummaExpr__Tok){.kind = SUMMA_EXPR__TOK_EOF, .offset = p->pos};
        return SUMMA_EXPR_OK;
    }

    size_t start = p->pos;
    char   c     = p->src[p->pos];

    /* Hex literal 0x... */
    if (c == '0' && p->pos + 1u < p->len && (p->src[p->pos + 1u] == 'x' || p->src[p->pos + 1u] == 'X')) {
        p->pos += 2u;
        size_t digits = 0u;
        double val    = 0.0;
        while (p->pos < p->len) {
            int hv = summa_expr__hex_val(p->src[p->pos]);
            if (hv < 0) {
                break;
            }
            val = val * 16.0 + (double)hv;
            p->pos += 1u;
            digits += 1u;
        }
        if (digits == 0u || !summa_expr__is_finite(val)) {
            return summa_expr__set_err(p->err,
                                       digits == 0u ? SUMMA_EXPR_ERR_SYNTAX : SUMMA_EXPR_ERR_OVERFLOW,
                                       start,
                                       digits == 0u ? "invalid hexadecimal literal" : "hexadecimal literal overflow");
        }
        p->tok = (SummaExpr__Tok){.kind = SUMMA_EXPR__TOK_NUM, .offset = start, .len = p->pos - start, .num = val};
        return SUMMA_EXPR_OK;
    }

    /* Decimal / floating / scientific literal */
    if (summa_expr__is_digit(c) || (c == '.' && p->pos + 1u < p->len && summa_expr__is_digit(p->src[p->pos + 1u]))) {
        while (p->pos < p->len && summa_expr__is_digit(p->src[p->pos])) {
            p->pos += 1u;
        }
        if (p->pos < p->len && p->src[p->pos] == '.') {
            p->pos += 1u;
            while (p->pos < p->len && summa_expr__is_digit(p->src[p->pos])) {
                p->pos += 1u;
            }
        }
        if (p->pos < p->len && (p->src[p->pos] == 'e' || p->src[p->pos] == 'E')) {
            p->pos += 1u;
            if (p->pos < p->len && (p->src[p->pos] == '+' || p->src[p->pos] == '-')) {
                p->pos += 1u;
            }
            size_t edigits = 0u;
            while (p->pos < p->len && summa_expr__is_digit(p->src[p->pos])) {
                p->pos += 1u;
                edigits += 1u;
            }
            if (edigits == 0u) {
                return summa_expr__set_err(p->err, SUMMA_EXPR_ERR_SYNTAX, start, "invalid exponent in number literal");
            }
        }
        size_t tlen = p->pos - start;
        char*  tmp  = summa_expr__strdup_n(p->src + start, tlen);
        if (!tmp) {
            return summa_expr__set_err(p->err, SUMMA_EXPR_ERR_OUT_OF_MEMORY, start, nullptr);
        }
        char*  end = nullptr;
        double val = strtod(tmp, &end);
        bool   ok  = (end == tmp + tlen) && summa_expr__is_finite(val);
        free(tmp);
        if (!ok) {
            return summa_expr__set_err(p->err, SUMMA_EXPR_ERR_OVERFLOW, start, "numeric literal out of range");
        }
        p->tok = (SummaExpr__Tok){.kind = SUMMA_EXPR__TOK_NUM, .offset = start, .len = tlen, .num = val};
        return SUMMA_EXPR_OK;
    }

    if (summa_expr__is_ident_start(c)) {
        p->pos += 1u;
        while (p->pos < p->len && summa_expr__is_ident_cont(p->src[p->pos])) {
            p->pos += 1u;
        }
        p->tok = (SummaExpr__Tok){.kind = SUMMA_EXPR__TOK_IDENT, .offset = start, .len = p->pos - start};
        return SUMMA_EXPR_OK;
    }

    char next = (p->pos + 1u < p->len) ? p->src[p->pos + 1u] : '\0';
    p->pos += 1u;
    switch (c) {
    case '+':
        p->tok = (SummaExpr__Tok){.kind = SUMMA_EXPR__TOK_PLUS, .offset = start, .len = 1u};
        return SUMMA_EXPR_OK;
    case '-':
        p->tok = (SummaExpr__Tok){.kind = SUMMA_EXPR__TOK_MINUS, .offset = start, .len = 1u};
        return SUMMA_EXPR_OK;
    case '*':
        if (next == '*') {
            p->pos += 1u;
            p->tok = (SummaExpr__Tok){.kind = SUMMA_EXPR__TOK_POW, .offset = start, .len = 2u};
        } else {
            p->tok = (SummaExpr__Tok){.kind = SUMMA_EXPR__TOK_STAR, .offset = start, .len = 1u};
        }
        return SUMMA_EXPR_OK;
    case '^':
        p->tok = (SummaExpr__Tok){.kind = SUMMA_EXPR__TOK_POW, .offset = start, .len = 1u};
        return SUMMA_EXPR_OK;
    case '/':
        p->tok = (SummaExpr__Tok){.kind = SUMMA_EXPR__TOK_SLASH, .offset = start, .len = 1u};
        return SUMMA_EXPR_OK;
    case '%':
        p->tok = (SummaExpr__Tok){.kind = SUMMA_EXPR__TOK_PERCENT, .offset = start, .len = 1u};
        return SUMMA_EXPR_OK;
    case '!':
        if (next == '=') {
            p->pos += 1u;
            p->tok = (SummaExpr__Tok){.kind = SUMMA_EXPR__TOK_NE, .offset = start, .len = 2u};
        } else {
            p->tok = (SummaExpr__Tok){.kind = SUMMA_EXPR__TOK_BANG, .offset = start, .len = 1u};
        }
        return SUMMA_EXPR_OK;
    case '=':
        if (next == '=') {
            p->pos += 1u;
            p->tok = (SummaExpr__Tok){.kind = SUMMA_EXPR__TOK_EQ, .offset = start, .len = 2u};
            return SUMMA_EXPR_OK;
        }
        return summa_expr__set_err(p->err, SUMMA_EXPR_ERR_SYNTAX, start, "unexpected '=' (use '==' for equality)");
    case '<':
        if (next == '=') {
            p->pos += 1u;
            p->tok = (SummaExpr__Tok){.kind = SUMMA_EXPR__TOK_LE, .offset = start, .len = 2u};
        } else {
            p->tok = (SummaExpr__Tok){.kind = SUMMA_EXPR__TOK_LT, .offset = start, .len = 1u};
        }
        return SUMMA_EXPR_OK;
    case '>':
        if (next == '=') {
            p->pos += 1u;
            p->tok = (SummaExpr__Tok){.kind = SUMMA_EXPR__TOK_GE, .offset = start, .len = 2u};
        } else {
            p->tok = (SummaExpr__Tok){.kind = SUMMA_EXPR__TOK_GT, .offset = start, .len = 1u};
        }
        return SUMMA_EXPR_OK;
    case '&':
        if (next == '&') {
            p->pos += 1u;
            p->tok = (SummaExpr__Tok){.kind = SUMMA_EXPR__TOK_AND, .offset = start, .len = 2u};
            return SUMMA_EXPR_OK;
        }
        return summa_expr__set_err(p->err, SUMMA_EXPR_ERR_SYNTAX, start, "unexpected '&' (use '&&' for logical and)");
    case '|':
        if (next == '|') {
            p->pos += 1u;
            p->tok = (SummaExpr__Tok){.kind = SUMMA_EXPR__TOK_OR, .offset = start, .len = 2u};
            return SUMMA_EXPR_OK;
        }
        return summa_expr__set_err(p->err, SUMMA_EXPR_ERR_SYNTAX, start, "unexpected '|' (use '||' for logical or)");
    case '?':
        p->tok = (SummaExpr__Tok){.kind = SUMMA_EXPR__TOK_QMARK, .offset = start, .len = 1u};
        return SUMMA_EXPR_OK;
    case ':':
        p->tok = (SummaExpr__Tok){.kind = SUMMA_EXPR__TOK_COLON, .offset = start, .len = 1u};
        return SUMMA_EXPR_OK;
    case '(':
        p->tok = (SummaExpr__Tok){.kind = SUMMA_EXPR__TOK_LPAREN, .offset = start, .len = 1u};
        return SUMMA_EXPR_OK;
    case ')':
        p->tok = (SummaExpr__Tok){.kind = SUMMA_EXPR__TOK_RPAREN, .offset = start, .len = 1u};
        return SUMMA_EXPR_OK;
    case ',':
        p->tok = (SummaExpr__Tok){.kind = SUMMA_EXPR__TOK_COMMA, .offset = start, .len = 1u};
        return SUMMA_EXPR_OK;
    default:
        return summa_expr__set_err(p->err, SUMMA_EXPR_ERR_SYNTAX, start, "unexpected character");
    }
}

/* ── Codegen Helpers ──────────────────────────────────────────────────────── */

static SummaExprStatus summa_expr__emit(SummaExpr__Parser* p, SummaExprInstr ins, size_t* out_idx) {
    SummaExprProgram* prog = p->prog;
    if (prog->op_count == prog->op_cap) {
        size_t          ncap  = prog->op_cap == 0u ? 32u : prog->op_cap * 2u;
        SummaExprInstr* grown = (SummaExprInstr*)realloc(prog->ops, ncap * sizeof(SummaExprInstr));
        if (!grown) {
            return summa_expr__set_err(p->err, SUMMA_EXPR_ERR_OUT_OF_MEMORY, p->tok.offset, nullptr);
        }
        prog->ops    = grown;
        prog->op_cap = ncap;
    }
    if (out_idx) {
        *out_idx = prog->op_count;
    }
    prog->ops[prog->op_count++] = ins;
    return SUMMA_EXPR_OK;
}

static SummaExprStatus summa_expr__add_const(SummaExpr__Parser* p, double val, uint32_t* out_idx) {
    SummaExprProgram* prog = p->prog;
    if (prog->const_count == prog->const_cap) {
        size_t  ncap  = prog->const_cap == 0u ? 16u : prog->const_cap * 2u;
        double* grown = (double*)realloc(prog->consts, ncap * sizeof(double));
        if (!grown) {
            return summa_expr__set_err(p->err, SUMMA_EXPR_ERR_OUT_OF_MEMORY, p->tok.offset, nullptr);
        }
        prog->consts    = grown;
        prog->const_cap = ncap;
    }
    *out_idx                          = (uint32_t)prog->const_count;
    prog->consts[prog->const_count++] = val;
    return SUMMA_EXPR_OK;
}

static SummaExprStatus summa_expr__intern_name(
    char*** arr, size_t* count, size_t* cap, const char* name, SummaExprError* err, size_t offset, uint32_t* out_idx) {
    for (size_t i = 0u; i < *count; ++i) {
        if (strcmp((*arr)[i], name) == 0) {
            *out_idx = (uint32_t)i;
            return SUMMA_EXPR_OK;
        }
    }
    if (*count == *cap) {
        size_t ncap  = *cap == 0u ? 8u : *cap * 2u;
        char** grown = (char**)realloc(*arr, ncap * sizeof(char*));
        if (!grown) {
            return summa_expr__set_err(err, SUMMA_EXPR_ERR_OUT_OF_MEMORY, offset, nullptr);
        }
        *arr = grown;
        *cap = ncap;
    }
    char* copy = summa_expr__strdup_n(name, strlen(name));
    if (!copy) {
        return summa_expr__set_err(err, SUMMA_EXPR_ERR_OUT_OF_MEMORY, offset, nullptr);
    }
    *out_idx           = (uint32_t)(*count);
    (*arr)[(*count)++] = copy;
    return SUMMA_EXPR_OK;
}

/* ── Pratt Parser ─────────────────────────────────────────────────────────── */

static SummaExprStatus summa_expr__parse_bp(SummaExpr__Parser* p, int min_bp);

static SummaExprStatus summa_expr__parse_ternary_tail(SummaExpr__Parser* p, size_t jfalse_idx) {
    size_t          jmp_end_idx = 0u;
    SummaExprStatus st          = summa_expr__emit(p, (SummaExprInstr){.op = OP_JMP}, &jmp_end_idx);
    if (st != SUMMA_EXPR_OK) {
        return st;
    }
    p->prog->ops[jfalse_idx].arg = (uint32_t)p->prog->op_count;
    st                           = summa_expr__parse_bp(p, 9);
    if (st != SUMMA_EXPR_OK) {
        return st;
    }
    p->prog->ops[jmp_end_idx].arg = (uint32_t)p->prog->op_count;
    return SUMMA_EXPR_OK;
}

static SummaExprStatus summa_expr__parse_call(SummaExpr__Parser* p, const char* name, size_t call_off) {
    SummaExprStatus st = summa_expr__next_tok(p); /* consume '(' */
    if (st != SUMMA_EXPR_OK) {
        return st;
    }

    if (strcmp(name, "if") == 0) {
        if (p->tok.kind == SUMMA_EXPR__TOK_RPAREN) {
            return summa_expr__set_err_ident(p->err, SUMMA_EXPR_ERR_ARITY, call_off, "function expects 3 args:", name);
        }
        st = summa_expr__parse_bp(p, 0);
        if (st != SUMMA_EXPR_OK) {
            return st;
        }
        if (p->tok.kind != SUMMA_EXPR__TOK_COMMA) {
            return summa_expr__set_err(p->err, SUMMA_EXPR_ERR_ARITY, p->tok.offset, "if() expects 3 arguments");
        }
        st = summa_expr__next_tok(p);
        if (st != SUMMA_EXPR_OK) {
            return st;
        }
        size_t jfalse_idx = 0u;
        st                = summa_expr__emit(p, (SummaExprInstr){.op = OP_JMP_IF_FALSE}, &jfalse_idx);
        if (st != SUMMA_EXPR_OK) {
            return st;
        }
        st = summa_expr__parse_bp(p, 0);
        if (st != SUMMA_EXPR_OK) {
            return st;
        }
        if (p->tok.kind != SUMMA_EXPR__TOK_COMMA) {
            return summa_expr__set_err(p->err, SUMMA_EXPR_ERR_ARITY, p->tok.offset, "if() expects 3 arguments");
        }
        st = summa_expr__next_tok(p);
        if (st != SUMMA_EXPR_OK) {
            return st;
        }
        size_t jmp_end_idx = 0u;
        st                 = summa_expr__emit(p, (SummaExprInstr){.op = OP_JMP}, &jmp_end_idx);
        if (st != SUMMA_EXPR_OK) {
            return st;
        }
        p->prog->ops[jfalse_idx].arg = (uint32_t)p->prog->op_count;
        st                           = summa_expr__parse_bp(p, 0);
        if (st != SUMMA_EXPR_OK) {
            return st;
        }
        if (p->tok.kind != SUMMA_EXPR__TOK_RPAREN) {
            return summa_expr__set_err(p->err, SUMMA_EXPR_ERR_ARITY, p->tok.offset, "if() expects 3 arguments");
        }
        p->prog->ops[jmp_end_idx].arg = (uint32_t)p->prog->op_count;
        return summa_expr__next_tok(p);
    }

    size_t argc = 0u;
    if (p->tok.kind != SUMMA_EXPR__TOK_RPAREN) {
        for (;;) {
            if (argc >= SUMMA_EXPR__MAX_ARGS) {
                return summa_expr__set_err_ident(p->err, SUMMA_EXPR_ERR_ARITY, call_off, "too many args for", name);
            }
            st = summa_expr__parse_bp(p, 0);
            if (st != SUMMA_EXPR_OK) {
                return st;
            }
            argc += 1u;
            if (p->tok.kind == SUMMA_EXPR__TOK_COMMA) {
                st = summa_expr__next_tok(p);
                if (st != SUMMA_EXPR_OK) {
                    return st;
                }
                continue;
            }
            break;
        }
    }
    if (p->tok.kind != SUMMA_EXPR__TOK_RPAREN) {
        return summa_expr__set_err(p->err,
                                   p->tok.kind == SUMMA_EXPR__TOK_EOF ? SUMMA_EXPR_ERR_UNEXPECTED_EOF
                                                                      : SUMMA_EXPR_ERR_SYNTAX,
                                   p->tok.offset,
                                   "expected ')' after arguments");
    }
    st = summa_expr__next_tok(p);
    if (st != SUMMA_EXPR_OK) {
        return st;
    }

    const SummaExpr__BuiltinDef* bi = summa_expr__find_builtin(name);
    if (bi) {
        if (argc < bi->min_args || argc > bi->max_args) {
            return summa_expr__set_err_ident(p->err, SUMMA_EXPR_ERR_ARITY, call_off, "wrong arg count for", name);
        }
        return summa_expr__emit(p, (SummaExprInstr){.op = OP_BUILTIN, .aux = bi->id, .argc = (uint16_t)argc}, nullptr);
    }

    uint32_t fn_idx = 0u;
    st              = summa_expr__intern_name(
        &p->prog->custom_fns, &p->prog->custom_fn_count, &p->prog->custom_fn_cap, name, p->err, call_off, &fn_idx);
    if (st != SUMMA_EXPR_OK) {
        return st;
    }
    return summa_expr__emit(p, (SummaExprInstr){.op = OP_CALL_CUSTOM, .argc = (uint16_t)argc, .arg = fn_idx}, nullptr);
}

static SummaExprStatus summa_expr__parse_bp(SummaExpr__Parser* p, int min_bp) {
    if (p->depth >= SUMMA_EXPR__MAX_DEPTH) {
        return summa_expr__set_err(p->err, SUMMA_EXPR_ERR_DEPTH_LIMIT, p->tok.offset, nullptr);
    }
    p->depth += 1u;

    SummaExprStatus st = SUMMA_EXPR_OK;
    SummaExpr__Tok  t  = p->tok;

    if (t.kind == SUMMA_EXPR__TOK_EOF) {
        st = summa_expr__set_err(p->err, SUMMA_EXPR_ERR_UNEXPECTED_EOF, t.offset, "expected expression");
        goto done;
    }

    if (t.kind == SUMMA_EXPR__TOK_NUM) {
        uint32_t cidx = 0u;
        st            = summa_expr__add_const(p, t.num, &cidx);
        if (st == SUMMA_EXPR_OK) {
            st = summa_expr__emit(p, (SummaExprInstr){.op = OP_CONST, .arg = cidx}, nullptr);
        }
        if (st == SUMMA_EXPR_OK) {
            st = summa_expr__next_tok(p);
        }
    } else if (t.kind == SUMMA_EXPR__TOK_IDENT) {
        char* name = summa_expr__strdup_n(p->src + t.offset, t.len);
        if (!name) {
            st = summa_expr__set_err(p->err, SUMMA_EXPR_ERR_OUT_OF_MEMORY, t.offset, nullptr);
            goto done;
        }
        st = summa_expr__next_tok(p);
        if (st != SUMMA_EXPR_OK) {
            free(name);
            goto done;
        }
        if (p->tok.kind == SUMMA_EXPR__TOK_LPAREN) {
            st = summa_expr__parse_call(p, name, t.offset);
        } else if (strcmp(name, "true") == 0) {
            uint32_t cidx = 0u;
            st            = summa_expr__add_const(p, 1.0, &cidx);
            if (st == SUMMA_EXPR_OK) {
                st = summa_expr__emit(p, (SummaExprInstr){.op = OP_CONST, .arg = cidx}, nullptr);
            }
        } else if (strcmp(name, "false") == 0) {
            uint32_t cidx = 0u;
            st            = summa_expr__add_const(p, 0.0, &cidx);
            if (st == SUMMA_EXPR_OK) {
                st = summa_expr__emit(p, (SummaExprInstr){.op = OP_CONST, .arg = cidx}, nullptr);
            }
        } else if (strcmp(name, "pi") == 0) {
            uint32_t cidx = 0u;
            st            = summa_expr__add_const(p, SUMMA_EXPR__PI, &cidx);
            if (st == SUMMA_EXPR_OK) {
                st = summa_expr__emit(p, (SummaExprInstr){.op = OP_CONST, .arg = cidx}, nullptr);
            }
        } else if (strcmp(name, "e") == 0) {
            uint32_t cidx = 0u;
            st            = summa_expr__add_const(p, SUMMA_EXPR__E, &cidx);
            if (st == SUMMA_EXPR_OK) {
                st = summa_expr__emit(p, (SummaExprInstr){.op = OP_CONST, .arg = cidx}, nullptr);
            }
        } else if (strcmp(name, "tau") == 0) {
            uint32_t cidx = 0u;
            st            = summa_expr__add_const(p, SUMMA_EXPR__TAU, &cidx);
            if (st == SUMMA_EXPR_OK) {
                st = summa_expr__emit(p, (SummaExprInstr){.op = OP_CONST, .arg = cidx}, nullptr);
            }
        } else {
            uint32_t vidx = 0u;
            st            = summa_expr__intern_name(
                &p->prog->vars, &p->prog->var_count, &p->prog->var_cap, name, p->err, t.offset, &vidx);
            if (st == SUMMA_EXPR_OK) {
                st = summa_expr__emit(p, (SummaExprInstr){.op = OP_VAR, .arg = vidx}, nullptr);
            }
        }
        free(name);
    } else if (t.kind == SUMMA_EXPR__TOK_PLUS) {
        st = summa_expr__next_tok(p);
        if (st == SUMMA_EXPR_OK) {
            st = summa_expr__parse_bp(p, 75);
        }
    } else if (t.kind == SUMMA_EXPR__TOK_MINUS) {
        st = summa_expr__next_tok(p);
        if (st == SUMMA_EXPR_OK) {
            st = summa_expr__parse_bp(p, 75);
        }
        if (st == SUMMA_EXPR_OK) {
            st = summa_expr__emit(p, (SummaExprInstr){.op = OP_NEG}, nullptr);
        }
    } else if (t.kind == SUMMA_EXPR__TOK_BANG) {
        st = summa_expr__next_tok(p);
        if (st == SUMMA_EXPR_OK) {
            st = summa_expr__parse_bp(p, 75);
        }
        if (st == SUMMA_EXPR_OK) {
            st = summa_expr__emit(p, (SummaExprInstr){.op = OP_NOT}, nullptr);
        }
    } else if (t.kind == SUMMA_EXPR__TOK_LPAREN) {
        st = summa_expr__next_tok(p);
        if (st == SUMMA_EXPR_OK) {
            st = summa_expr__parse_bp(p, 0);
        }
        if (st == SUMMA_EXPR_OK) {
            if (p->tok.kind != SUMMA_EXPR__TOK_RPAREN) {
                st = summa_expr__set_err(p->err,
                                         p->tok.kind == SUMMA_EXPR__TOK_EOF ? SUMMA_EXPR_ERR_UNEXPECTED_EOF
                                                                            : SUMMA_EXPR_ERR_SYNTAX,
                                         p->tok.offset,
                                         "expected ')'");
            } else {
                st = summa_expr__next_tok(p);
            }
        }
    } else {
        st = summa_expr__set_err(p->err, SUMMA_EXPR_ERR_SYNTAX, t.offset, "expected expression");
    }

    if (st != SUMMA_EXPR_OK) {
        goto done;
    }

    for (;;) {
        SummaExpr__TokKind op  = p->tok.kind;
        int                lbp = 0;
        int                rbp = 0;
        switch (op) {
        case SUMMA_EXPR__TOK_QMARK:
            lbp = 10;
            rbp = 9;
            break;
        case SUMMA_EXPR__TOK_OR:
            lbp = 20;
            rbp = 21;
            break;
        case SUMMA_EXPR__TOK_AND:
            lbp = 30;
            rbp = 31;
            break;
        case SUMMA_EXPR__TOK_EQ:
        case SUMMA_EXPR__TOK_NE:
            lbp = 40;
            rbp = 41;
            break;
        case SUMMA_EXPR__TOK_LT:
        case SUMMA_EXPR__TOK_LE:
        case SUMMA_EXPR__TOK_GT:
        case SUMMA_EXPR__TOK_GE:
            lbp = 50;
            rbp = 51;
            break;
        case SUMMA_EXPR__TOK_PLUS:
        case SUMMA_EXPR__TOK_MINUS:
            lbp = 60;
            rbp = 61;
            break;
        case SUMMA_EXPR__TOK_STAR:
        case SUMMA_EXPR__TOK_SLASH:
        case SUMMA_EXPR__TOK_PERCENT:
            lbp = 70;
            rbp = 71;
            break;
        case SUMMA_EXPR__TOK_POW:
            lbp = 80;
            rbp = 79;
            break;
        default:
            goto done;
        }
        if (lbp < min_bp) {
            break;
        }
        st = summa_expr__next_tok(p);
        if (st != SUMMA_EXPR_OK) {
            goto done;
        }

        if (op == SUMMA_EXPR__TOK_QMARK) {
            size_t jfalse_idx = 0u;
            st                = summa_expr__emit(p, (SummaExprInstr){.op = OP_JMP_IF_FALSE}, &jfalse_idx);
            if (st != SUMMA_EXPR_OK) {
                goto done;
            }
            st = summa_expr__parse_bp(p, 0);
            if (st != SUMMA_EXPR_OK) {
                goto done;
            }
            if (p->tok.kind != SUMMA_EXPR__TOK_COLON) {
                st = summa_expr__set_err(p->err,
                                         p->tok.kind == SUMMA_EXPR__TOK_EOF ? SUMMA_EXPR_ERR_UNEXPECTED_EOF
                                                                            : SUMMA_EXPR_ERR_SYNTAX,
                                         p->tok.offset,
                                         "expected ':' in ternary expression");
                goto done;
            }
            st = summa_expr__next_tok(p);
            if (st != SUMMA_EXPR_OK) {
                goto done;
            }
            st = summa_expr__parse_ternary_tail(p, jfalse_idx);
            if (st != SUMMA_EXPR_OK) {
                goto done;
            }
            continue;
        }

        if (op == SUMMA_EXPR__TOK_AND || op == SUMMA_EXPR__TOK_OR) {
            size_t jmp_idx = 0u;
            st             = summa_expr__emit(
                p,
                (SummaExprInstr){.op = (op == SUMMA_EXPR__TOK_AND) ? OP_JMP_IF_FALSE_BOOL : OP_JMP_IF_TRUE_BOOL},
                &jmp_idx);
            if (st != SUMMA_EXPR_OK) {
                goto done;
            }
            st = summa_expr__parse_bp(p, rbp);
            if (st != SUMMA_EXPR_OK) {
                goto done;
            }
            st = summa_expr__emit(p, (SummaExprInstr){.op = OP_TO_BOOL}, nullptr);
            if (st != SUMMA_EXPR_OK) {
                goto done;
            }
            p->prog->ops[jmp_idx].arg = (uint32_t)p->prog->op_count;
            continue;
        }

        st = summa_expr__parse_bp(p, rbp);
        if (st != SUMMA_EXPR_OK) {
            goto done;
        }
        uint8_t vm_op = OP_ADD;
        switch (op) {
        case SUMMA_EXPR__TOK_PLUS:
            vm_op = OP_ADD;
            break;
        case SUMMA_EXPR__TOK_MINUS:
            vm_op = OP_SUB;
            break;
        case SUMMA_EXPR__TOK_STAR:
            vm_op = OP_MUL;
            break;
        case SUMMA_EXPR__TOK_SLASH:
            vm_op = OP_DIV;
            break;
        case SUMMA_EXPR__TOK_PERCENT:
            vm_op = OP_MOD;
            break;
        case SUMMA_EXPR__TOK_POW:
            vm_op = OP_POW;
            break;
        case SUMMA_EXPR__TOK_EQ:
            vm_op = OP_EQ;
            break;
        case SUMMA_EXPR__TOK_NE:
            vm_op = OP_NE;
            break;
        case SUMMA_EXPR__TOK_LT:
            vm_op = OP_LT;
            break;
        case SUMMA_EXPR__TOK_LE:
            vm_op = OP_LE;
            break;
        case SUMMA_EXPR__TOK_GT:
            vm_op = OP_GT;
            break;
        case SUMMA_EXPR__TOK_GE:
            vm_op = OP_GE;
            break;
        default:
            break;
        }
        st = summa_expr__emit(p, (SummaExprInstr){.op = vm_op}, nullptr);
        if (st != SUMMA_EXPR_OK) {
            goto done;
        }
    }

done:
    p->depth -= 1u;
    return st;
}

SummaExprStatus summa_expr_compile(const char* src, size_t len, SummaExprProgram* out_prog, SummaExprError* out_err) {
    if (out_err) {
        memset(out_err, 0, sizeof(*out_err));
    }
    if (!out_prog || (len > 0u && !src)) {
        return summa_expr__set_err(out_err, SUMMA_EXPR_ERR_INVALID_ARG, 0u, nullptr);
    }
    summa_expr_program_init(out_prog);

    SummaExpr__Parser parser = {
        .src  = src ? src : "",
        .len  = len,
        .pos  = 0u,
        .prog = out_prog,
        .err  = out_err,
    };
    SummaExprStatus st = summa_expr__next_tok(&parser);
    if (st == SUMMA_EXPR_OK) {
        st = summa_expr__parse_bp(&parser, 0);
    }
    if (st == SUMMA_EXPR_OK && parser.tok.kind != SUMMA_EXPR__TOK_EOF) {
        st = summa_expr__set_err(out_err, SUMMA_EXPR_ERR_SYNTAX, parser.tok.offset, "unexpected trailing token");
    }
    if (st != SUMMA_EXPR_OK) {
        summa_expr_program_free(out_prog);
    }
    return st;
}

SummaExprStatus summa_expr_compile_cstr(const char* src, SummaExprProgram* out_prog, SummaExprError* out_err) {
    if (!src) {
        if (out_err) {
            memset(out_err, 0, sizeof(*out_err));
        }
        return summa_expr__set_err(out_err, SUMMA_EXPR_ERR_INVALID_ARG, 0u, nullptr);
    }
    return summa_expr_compile(src, strlen(src), out_prog, out_err);
}

/* ── Bytecode VM ──────────────────────────────────────────────────────────── */

static SummaExprStatus
summa_expr__eval_builtin(uint8_t id, const double* args, size_t argc, double* out, SummaExprError* out_err) {
    bool   dom = false;
    double res = 0.0;
    switch (id) {
    case BI_ABS:
        res = summa_expr__fabs(args[0]);
        break;
    case BI_SIGN:
        res = (args[0] > 0.0) ? 1.0 : ((args[0] < 0.0) ? -1.0 : 0.0);
        break;
    case BI_FLOOR:
        res = summa_expr__floor(args[0]);
        break;
    case BI_CEIL:
        res = summa_expr__ceil(args[0]);
        break;
    case BI_ROUND:
        res = summa_expr__round(args[0]);
        break;
    case BI_TRUNC:
        res = summa_expr__trunc(args[0]);
        break;
    case BI_SQRT:
        if (args[0] < 0.0) {
            return summa_expr__set_err(out_err, SUMMA_EXPR_ERR_DOMAIN, 0u, "sqrt of negative value");
        }
        res = summa_expr__sqrt(args[0]);
        break;
    case BI_CBRT:
        res = summa_expr__cbrt(args[0]);
        break;
    case BI_EXP:
        res = summa_expr__exp(args[0]);
        break;
    case BI_LN:
        if (args[0] <= 0.0) {
            return summa_expr__set_err(out_err, SUMMA_EXPR_ERR_DOMAIN, 0u, "log of non-positive value");
        }
        res = summa_expr__ln(args[0]);
        break;
    case BI_LOG2:
        if (args[0] <= 0.0) {
            return summa_expr__set_err(out_err, SUMMA_EXPR_ERR_DOMAIN, 0u, "log2 of non-positive value");
        }
        res = summa_expr__ln(args[0]) / SUMMA_EXPR__LN2;
        break;
    case BI_LOG10:
        if (args[0] <= 0.0) {
            return summa_expr__set_err(out_err, SUMMA_EXPR_ERR_DOMAIN, 0u, "log10 of non-positive value");
        }
        res = summa_expr__ln(args[0]) / SUMMA_EXPR__LN10;
        break;
    case BI_SIN: {
        double s = 0.0, c = 0.0;
        summa_expr__sin_cos(args[0], &s, &c);
        res = s;
        break;
    }
    case BI_COS: {
        double s = 0.0, c = 0.0;
        summa_expr__sin_cos(args[0], &s, &c);
        res = c;
        break;
    }
    case BI_TAN: {
        double s = 0.0, c = 0.0;
        summa_expr__sin_cos(args[0], &s, &c);
        if (summa_expr__fabs(c) < 1e-15) {
            return summa_expr__set_err(out_err, SUMMA_EXPR_ERR_DOMAIN, 0u, "tan singularity");
        }
        res = s / c;
        break;
    }
    case BI_ATAN:
        res = summa_expr__atan(args[0]);
        break;
    case BI_POW:
        res = summa_expr__pow(args[0], args[1], &dom);
        if (dom) {
            return summa_expr__set_err(out_err, SUMMA_EXPR_ERR_DOMAIN, 0u, "pow domain error");
        }
        break;
    case BI_HYPOT: {
        double ax = summa_expr__fabs(args[0]);
        double ay = summa_expr__fabs(args[1]);
        if (ax < ay) {
            double tmp = ax;
            ax         = ay;
            ay         = tmp;
        }
        if (ax == 0.0) {
            res = 0.0;
        } else {
            double r = ay / ax;
            res      = ax * summa_expr__sqrt(1.0 + r * r);
        }
        break;
    }
    case BI_ATAN2:
        res = summa_expr__atan2(args[0], args[1]);
        break;
    case BI_CLAMP:
        if (args[1] > args[2]) {
            return summa_expr__set_err(out_err, SUMMA_EXPR_ERR_INVALID_ARG, 0u, "clamp requires lo <= hi");
        }
        res = args[0] < args[1] ? args[1] : (args[0] > args[2] ? args[2] : args[0]);
        break;
    case BI_LERP:
        res = args[0] + (args[1] - args[0]) * args[2];
        break;
    case BI_MIN:
        res = args[0];
        for (size_t i = 1u; i < argc; ++i) {
            if (args[i] < res) {
                res = args[i];
            }
        }
        break;
    case BI_MAX:
        res = args[0];
        for (size_t i = 1u; i < argc; ++i) {
            if (args[i] > res) {
                res = args[i];
            }
        }
        break;
    default:
        return summa_expr__set_err(out_err, SUMMA_EXPR_ERR_INVALID_ARG, 0u, "unknown builtin");
    }
    if (!summa_expr__is_finite(res)) {
        return summa_expr__set_err(out_err, SUMMA_EXPR_ERR_OVERFLOW, 0u, nullptr);
    }
    *out = res;
    return SUMMA_EXPR_OK;
}

SummaExprStatus summa_expr_eval_with_limit(const SummaExprProgram* prog,
                                           const SummaExprEnv*     env,
                                           size_t                  max_steps,
                                           double*                 out_val,
                                           SummaExprError*         out_err) {
    if (out_err) {
        memset(out_err, 0, sizeof(*out_err));
    }
    if (!prog || !out_val || prog->op_count == 0u) {
        return summa_expr__set_err(out_err, SUMMA_EXPR_ERR_INVALID_ARG, 0u, nullptr);
    }
    double stack[SUMMA_EXPR__MAX_STACK];
    size_t sp    = 0u;
    size_t ip    = 0u;
    size_t steps = 0u;

    while (ip < prog->op_count) {
        if (max_steps > 0u && steps >= max_steps) {
            return summa_expr__set_err(out_err, SUMMA_EXPR_ERR_STEP_LIMIT, 0u, nullptr);
        }
        steps += 1u;
        const SummaExprInstr ins = prog->ops[ip++];

        switch (ins.op) {
        case OP_CONST:
            if (sp >= SUMMA_EXPR__MAX_STACK) {
                return summa_expr__set_err(out_err, SUMMA_EXPR_ERR_DEPTH_LIMIT, 0u, nullptr);
            }
            stack[sp++] = prog->consts[ins.arg];
            break;
        case OP_VAR: {
            if (sp >= SUMMA_EXPR__MAX_STACK) {
                return summa_expr__set_err(out_err, SUMMA_EXPR_ERR_DEPTH_LIMIT, 0u, nullptr);
            }
            const char* name = prog->vars[ins.arg];
            double      val  = 0.0;
            if (!summa_expr_env_get_var(env, name, &val)) {
                return summa_expr__set_err_ident(out_err, SUMMA_EXPR_ERR_UNKNOWN_IDENT, 0u, "unknown variable", name);
            }
            stack[sp++] = val;
            break;
        }
        case OP_NEG:
            stack[sp - 1u] = -stack[sp - 1u];
            break;
        case OP_NOT:
            stack[sp - 1u] = (stack[sp - 1u] == 0.0) ? 1.0 : 0.0;
            break;
        case OP_TO_BOOL:
            stack[sp - 1u] = (stack[sp - 1u] != 0.0) ? 1.0 : 0.0;
            break;
        case OP_ADD:
        case OP_SUB:
        case OP_MUL:
        case OP_DIV:
        case OP_MOD:
        case OP_POW:
        case OP_EQ:
        case OP_NE:
        case OP_LT:
        case OP_LE:
        case OP_GT:
        case OP_GE: {
            double b   = stack[--sp];
            double a   = stack[sp - 1u];
            double res = 0.0;
            switch (ins.op) {
            case OP_ADD:
                res = a + b;
                break;
            case OP_SUB:
                res = a - b;
                break;
            case OP_MUL:
                res = a * b;
                break;
            case OP_DIV:
                if (b == 0.0) {
                    return summa_expr__set_err(out_err, SUMMA_EXPR_ERR_DIV_BY_ZERO, 0u, nullptr);
                }
                res = a / b;
                break;
            case OP_MOD:
                if (b == 0.0) {
                    return summa_expr__set_err(out_err, SUMMA_EXPR_ERR_DIV_BY_ZERO, 0u, "modulo by zero");
                }
                res = summa_expr__fmod(a, b);
                break;
            case OP_POW: {
                bool dom = false;
                res      = summa_expr__pow(a, b, &dom);
                if (dom) {
                    return summa_expr__set_err(out_err, SUMMA_EXPR_ERR_DOMAIN, 0u, "power domain error");
                }
                break;
            }
            case OP_EQ:
                res = (a == b) ? 1.0 : 0.0;
                break;
            case OP_NE:
                res = (a != b) ? 1.0 : 0.0;
                break;
            case OP_LT:
                res = (a < b) ? 1.0 : 0.0;
                break;
            case OP_LE:
                res = (a <= b) ? 1.0 : 0.0;
                break;
            case OP_GT:
                res = (a > b) ? 1.0 : 0.0;
                break;
            case OP_GE:
                res = (a >= b) ? 1.0 : 0.0;
                break;
            default:
                break;
            }
            if (!summa_expr__is_finite(res)) {
                return summa_expr__set_err(out_err, SUMMA_EXPR_ERR_OVERFLOW, 0u, nullptr);
            }
            stack[sp - 1u] = res;
            break;
        }
        case OP_JMP:
            ip = ins.arg;
            break;
        case OP_JMP_IF_FALSE:
            if (stack[--sp] == 0.0) {
                ip = ins.arg;
            }
            break;
        case OP_JMP_IF_FALSE_BOOL:
            if (stack[--sp] == 0.0) {
                stack[sp++] = 0.0;
                ip          = ins.arg;
            }
            break;
        case OP_JMP_IF_TRUE_BOOL:
            if (stack[--sp] != 0.0) {
                stack[sp++] = 1.0;
                ip          = ins.arg;
            }
            break;
        case OP_BUILTIN: {
            size_t          argc = ins.argc;
            double          res  = 0.0;
            const double*   args = stack + (sp - argc);
            SummaExprStatus st   = summa_expr__eval_builtin(ins.aux, args, argc, &res, out_err);
            if (st != SUMMA_EXPR_OK) {
                return st;
            }
            sp -= argc;
            stack[sp++] = res;
            break;
        }
        case OP_CALL_CUSTOM: {
            const char*             name  = prog->custom_fns[ins.arg];
            const SummaExprFnEntry* entry = nullptr;
            if (env) {
                for (size_t i = 0u; i < env->fn_count; ++i) {
                    if (strcmp(env->fns[i].name, name) == 0) {
                        entry = &env->fns[i];
                        break;
                    }
                }
            }
            if (!entry) {
                return summa_expr__set_err_ident(out_err, SUMMA_EXPR_ERR_UNKNOWN_IDENT, 0u, "unknown function", name);
            }
            size_t argc = ins.argc;
            if (argc < entry->min_args || argc > entry->max_args) {
                return summa_expr__set_err_ident(out_err, SUMMA_EXPR_ERR_ARITY, 0u, "wrong arg count for", name);
            }
            double          res  = 0.0;
            const double*   args = stack + (sp - argc);
            SummaExprStatus st   = entry->fn(args, argc, entry->userdata, &res);
            if (st != SUMMA_EXPR_OK) {
                return summa_expr__set_err_ident(out_err, st, 0u, "function error in", name);
            }
            if (!summa_expr__is_finite(res)) {
                return summa_expr__set_err(out_err, SUMMA_EXPR_ERR_OVERFLOW, 0u, nullptr);
            }
            sp -= argc;
            stack[sp++] = res;
            break;
        }
        default:
            return summa_expr__set_err(out_err, SUMMA_EXPR_ERR_INVALID_ARG, 0u, "invalid bytecode opcode");
        }
    }

    if (sp != 1u) {
        return summa_expr__set_err(out_err, SUMMA_EXPR_ERR_SYNTAX, 0u, "unbalanced bytecode stack");
    }
    *out_val = stack[0];
    return SUMMA_EXPR_OK;
}

SummaExprStatus
summa_expr_eval(const SummaExprProgram* prog, const SummaExprEnv* env, double* out_val, SummaExprError* out_err) {
    return summa_expr_eval_with_limit(prog, env, SUMMA_EXPR__DEFAULT_STEPS, out_val, out_err);
}

SummaExprStatus
summa_expr_eval_cstr(const char* src, const SummaExprEnv* env, double* out_val, SummaExprError* out_err) {
    SummaExprProgram prog;
    SummaExprStatus  st = summa_expr_compile_cstr(src, &prog, out_err);
    if (st != SUMMA_EXPR_OK) {
        return st;
    }
    st = summa_expr_eval(&prog, env, out_val, out_err);
    summa_expr_program_free(&prog);
    return st;
}

#endif /* SUMMA_EXPR_IMPLEMENTATION_ONCE */
#endif /* SUMMA_EXPR_IMPLEMENTATION */
