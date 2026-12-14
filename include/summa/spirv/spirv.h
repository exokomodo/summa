#ifndef SUMMA_SPIRV_H
#define SUMMA_SPIRV_H

/* spirv.h — Direct Scheme S-expression shader compiler targeting SPIR-V 1.3
 * and Metal Shading Language (MSL).
 *
 * Single-file STB-style C23 header with zero external dependencies. Define
 * SUMMA_SPIRV_IMPLEMENTATION in one translation unit before including. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    SummaSpirvOk = 0,
    SummaSpirvErrSyntax,
    SummaSpirvErrType,
    SummaSpirvErrUndefined,
    SummaSpirvErrInvalidFormat,
    SummaSpirvErrAlloc,
    SummaSpirvErrInvalidArg,
} SummaSpirvErrorCode;

typedef struct {
    SummaSpirvErrorCode code;
    size_t              line;
    size_t              column;
    char                message[160];
} SummaSpirvError;

typedef struct {
    bool            ok;
    uint32_t*       words;
    size_t          word_count;
    SummaSpirvError error;
} SummaSpirvResult;

typedef struct {
    bool            ok;
    char*           source;
    size_t          len;
    SummaSpirvError error;
} SummaSpirvTextResult;

SummaSpirvResult summa_spirv_compile(const char* source);
SummaSpirvResult summa_spirv_compile_len(const char* source, size_t len);
void             summa_spirv_free(SummaSpirvResult* res);

SummaSpirvTextResult summa_spirv_compile_msl(const char* source);
SummaSpirvTextResult summa_spirv_compile_msl_len(const char* source, size_t len);
void                 summa_spirv_text_free(SummaSpirvTextResult* res);

bool summa_spirv_validate(const uint32_t* words, size_t word_count, SummaSpirvError* out_err);

#endif /* SUMMA_SPIRV_H */

#ifdef SUMMA_SPIRV_IMPLEMENTATION
#ifndef SUMMA_SPIRV_IMPLEMENTATION_ONCE
#define SUMMA_SPIRV_IMPLEMENTATION_ONCE

#include <ctype.h>
#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ── SPIR-V Constants ────────────────────────────────────────────────────── */

#define SUMMA_SPV_MAGIC 0x07230203u
#define SUMMA_SPV_VERSION_1_3 0x00010300u

#define SUMMA_SPV_OP_NAME 5u
#define SUMMA_SPV_OP_EXT_INST_IMPORT 11u
#define SUMMA_SPV_OP_EXT_INST 12u
#define SUMMA_SPV_OP_MEMORY_MODEL 14u
#define SUMMA_SPV_OP_ENTRY_POINT 15u
#define SUMMA_SPV_OP_EXECUTION_MODE 16u
#define SUMMA_SPV_OP_CAPABILITY 17u
#define SUMMA_SPV_OP_TYPE_VOID 19u
#define SUMMA_SPV_OP_TYPE_BOOL 20u
#define SUMMA_SPV_OP_TYPE_INT 21u
#define SUMMA_SPV_OP_TYPE_FLOAT 22u
#define SUMMA_SPV_OP_TYPE_VECTOR 23u
#define SUMMA_SPV_OP_TYPE_MATRIX 24u
#define SUMMA_SPV_OP_TYPE_STRUCT 30u
#define SUMMA_SPV_OP_TYPE_POINTER 32u
#define SUMMA_SPV_OP_TYPE_FUNCTION 33u
#define SUMMA_SPV_OP_TYPE_IMAGE 25u
#define SUMMA_SPV_OP_TYPE_SAMPLED_IMAGE 27u
#define SUMMA_SPV_OP_CONSTANT_TRUE 41u
#define SUMMA_SPV_OP_CONSTANT_FALSE 42u
#define SUMMA_SPV_OP_CONSTANT 43u
#define SUMMA_SPV_OP_CONSTANT_COMPOSITE 44u
#define SUMMA_SPV_OP_FUNCTION 54u
#define SUMMA_SPV_OP_FUNCTION_END 56u
#define SUMMA_SPV_OP_VARIABLE 59u
#define SUMMA_SPV_OP_LOAD 61u
#define SUMMA_SPV_OP_STORE 62u
#define SUMMA_SPV_OP_ACCESS_CHAIN 65u
#define SUMMA_SPV_OP_DECORATE 71u
#define SUMMA_SPV_OP_MEMBER_DECORATE 72u
#define SUMMA_SPV_OP_VECTOR_SHUFFLE 79u
#define SUMMA_SPV_OP_COMPOSITE_CONSTRUCT 80u
#define SUMMA_SPV_OP_COMPOSITE_EXTRACT 81u
#define SUMMA_SPV_OP_IMAGE_SAMPLE_IMPLICIT_LOD 87u
#define SUMMA_SPV_OP_SNegate 126u
#define SUMMA_SPV_OP_FNegate 127u
#define SUMMA_SPV_OP_IAdd 128u
#define SUMMA_SPV_OP_FAdd 129u
#define SUMMA_SPV_OP_ISub 130u
#define SUMMA_SPV_OP_FSub 131u
#define SUMMA_SPV_OP_IMul 132u
#define SUMMA_SPV_OP_FMul 133u
#define SUMMA_SPV_OP_SDiv 135u
#define SUMMA_SPV_OP_FDiv 136u
#define SUMMA_SPV_OP_VECTOR_TIMES_SCALAR 142u
#define SUMMA_SPV_OP_MATRIX_TIMES_SCALAR 143u
#define SUMMA_SPV_OP_VECTOR_TIMES_MATRIX 144u
#define SUMMA_SPV_OP_MATRIX_TIMES_VECTOR 145u
#define SUMMA_SPV_OP_MATRIX_TIMES_MATRIX 146u
#define SUMMA_SPV_OP_DOT 148u
#define SUMMA_SPV_OP_LOGICAL_EQUAL 164u
#define SUMMA_SPV_OP_LOGICAL_NOT_EQUAL 165u
#define SUMMA_SPV_OP_LOGICAL_OR 166u
#define SUMMA_SPV_OP_LOGICAL_AND 167u
#define SUMMA_SPV_OP_LOGICAL_NOT 168u
#define SUMMA_SPV_OP_IEQUAL 170u
#define SUMMA_SPV_OP_INOT_EQUAL 171u
#define SUMMA_SPV_OP_SLESS_THAN 177u
#define SUMMA_SPV_OP_SGREATER_THAN 173u
#define SUMMA_SPV_OP_SLESS_THAN_EQUAL 179u
#define SUMMA_SPV_OP_SGREATER_THAN_EQUAL 175u
#define SUMMA_SPV_OP_FORD_EQUAL 180u
#define SUMMA_SPV_OP_FORD_NOT_EQUAL 182u
#define SUMMA_SPV_OP_FORD_LESS_THAN 184u
#define SUMMA_SPV_OP_FORD_GREATER_THAN 186u
#define SUMMA_SPV_OP_FORD_LESS_THAN_EQUAL 188u
#define SUMMA_SPV_OP_FORD_GREATER_THAN_EQUAL 190u
#define SUMMA_SPV_OP_SELECT 169u
#define SUMMA_SPV_OP_SELECTION_MERGE 247u
#define SUMMA_SPV_OP_LABEL 248u
#define SUMMA_SPV_OP_BRANCH 249u
#define SUMMA_SPV_OP_BRANCH_CONDITIONAL 250u
#define SUMMA_SPV_OP_RETURN 253u

#define SUMMA_SPV_CAP_SHADER 1u
#define SUMMA_SPV_ADDR_LOGICAL 0u
#define SUMMA_SPV_MEM_GLSL450 1u
#define SUMMA_SPV_EXEC_VERTEX 0u
#define SUMMA_SPV_EXEC_FRAGMENT 4u
#define SUMMA_SPV_EXECMODE_ORIGIN_UPPER_LEFT 7u

#define SUMMA_SPV_SC_UNIFORM_CONSTANT 0u
#define SUMMA_SPV_SC_INPUT 1u
#define SUMMA_SPV_SC_UNIFORM 2u
#define SUMMA_SPV_SC_OUTPUT 3u
#define SUMMA_SPV_SC_FUNCTION 7u

#define SUMMA_SPV_DEC_BLOCK 2u
#define SUMMA_SPV_DEC_COLMAJOR 5u
#define SUMMA_SPV_DEC_BUILTIN 11u
#define SUMMA_SPV_DEC_LOCATION 30u
#define SUMMA_SPV_DEC_BINDING 33u
#define SUMMA_SPV_DEC_DESCRIPTOR_SET 34u
#define SUMMA_SPV_DEC_OFFSET 35u
#define SUMMA_SPV_DEC_MATRIX_STRIDE 7u

#define SUMMA_SPV_BUILTIN_POSITION 0u

#define SUMMA_GLSL_FABS 4u
#define SUMMA_GLSL_FLOOR 8u
#define SUMMA_GLSL_CEIL 9u
#define SUMMA_GLSL_FRACT 10u
#define SUMMA_GLSL_SIN 13u
#define SUMMA_GLSL_COS 14u
#define SUMMA_GLSL_TAN 15u
#define SUMMA_GLSL_POW 26u
#define SUMMA_GLSL_EXP 27u
#define SUMMA_GLSL_LOG 28u
#define SUMMA_GLSL_SQRT 31u
#define SUMMA_GLSL_FMIN 37u
#define SUMMA_GLSL_FMAX 40u
#define SUMMA_GLSL_FCLAMP 43u
#define SUMMA_GLSL_FMIX 46u
#define SUMMA_GLSL_STEP 48u
#define SUMMA_GLSL_SMOOTHSTEP 49u
#define SUMMA_GLSL_LENGTH 66u
#define SUMMA_GLSL_DISTANCE 67u
#define SUMMA_GLSL_CROSS 68u
#define SUMMA_GLSL_NORMALIZE 69u
#define SUMMA_GLSL_REFLECT 71u

/* ── Error & Dynamic Buffer Helpers ──────────────────────────────────────── */

static SummaSpirvError
summa_spv__err(const SummaSpirvErrorCode code, const size_t line, const size_t col, const char* fmt, ...) {
    SummaSpirvError e = {.code = code, .line = line, .column = col, .message = {}};
    va_list         ap;
    va_start(ap, fmt);
    vsnprintf(e.message, sizeof(e.message), fmt, ap);
    va_end(ap);
    return e;
}

static char* summa_spv__dup(const char* const s, const size_t n) {
    char* out = (char*)malloc(n + 1u);
    if (!out) {
        return nullptr;
    }
    if (n > 0u) {
        memcpy(out, s, n);
    }
    out[n] = '\0';
    return out;
}

typedef struct {
    uint32_t* data;
    size_t    len;
    size_t    cap;
} SummaSpvWordBuf;

static bool summa_spv__wpush(SummaSpvWordBuf* const b, const uint32_t w) {
    if (b->len == b->cap) {
        const size_t nc = b->cap == 0u ? 64u : b->cap * 2u;
        uint32_t*    nr = (uint32_t*)realloc(b->data, nc * sizeof(uint32_t));
        if (!nr) {
            return false;
        }
        b->data = nr;
        b->cap  = nc;
    }
    b->data[b->len++] = w;
    return true;
}

static bool summa_spv__wappend(SummaSpvWordBuf* const dst, const SummaSpvWordBuf* const src) {
    for (size_t i = 0u; i < src->len; i++) {
        if (!summa_spv__wpush(dst, src->data[i])) {
            return false;
        }
    }
    return true;
}

static bool summa_spv__emit_op(SummaSpvWordBuf* const b, const uint16_t op, const size_t argc, const uint32_t* args) {
    const uint32_t wc = (uint32_t)(1u + argc);
    if (!summa_spv__wpush(b, (wc << 16) | (uint32_t)op)) {
        return false;
    }
    for (size_t i = 0u; i < argc; i++) {
        if (!summa_spv__wpush(b, args[i])) {
            return false;
        }
    }
    return true;
}

static size_t summa_spv__str_words(const char* const s) {
    return (strlen(s) + 1u + 3u) / 4u;
}

static bool summa_spv__push_str_words(SummaSpvWordBuf* const b, const char* const s) {
    const size_t slen  = strlen(s);
    const size_t total = slen + 1u;
    const size_t words = (total + 3u) / 4u;
    for (size_t i = 0u; i < words; i++) {
        uint32_t w = 0u;
        for (size_t j = 0u; j < 4u; j++) {
            const size_t idx = i * 4u + j;
            if (idx < slen) {
                w |= ((uint32_t)(uint8_t)s[idx]) << (j * 8u);
            }
        }
        if (!summa_spv__wpush(b, w)) {
            return false;
        }
    }
    return true;
}

typedef struct {
    char*  data;
    size_t len;
    size_t cap;
} SummaSpvStrBuf;

static bool summa_spv__sappend(SummaSpvStrBuf* const b, const char* const s, const size_t n) {
    if (b->len + n + 1u > b->cap) {
        size_t nc = b->cap == 0u ? 256u : b->cap;
        while (nc < b->len + n + 1u) {
            nc *= 2u;
        }
        char* nr = (char*)realloc(b->data, nc);
        if (!nr) {
            return false;
        }
        b->data = nr;
        b->cap  = nc;
    }
    if (n > 0u) {
        memcpy(b->data + b->len, s, n);
    }
    b->len += n;
    b->data[b->len] = '\0';
    return true;
}

static bool summa_spv__sprintf(SummaSpvStrBuf* const b, const char* fmt, ...) {
    char    tmp[512];
    va_list ap;
    va_start(ap, fmt);
    const int n = vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    if (n < 0) {
        return false;
    }
    if ((size_t)n < sizeof(tmp)) {
        return summa_spv__sappend(b, tmp, (size_t)n);
    }
    char* dyn = (char*)malloc((size_t)n + 1u);
    if (!dyn) {
        return false;
    }
    va_start(ap, fmt);
    vsnprintf(dyn, (size_t)n + 1u, fmt, ap);
    va_end(ap);
    const bool ok = summa_spv__sappend(b, dyn, (size_t)n);
    free(dyn);
    return ok;
}

/* ── Minimal S-Expression Reader ─────────────────────────────────────────── */

typedef enum {
    SpvSexpSymbol,
    SpvSexpKeyword,
    SpvSexpBool,
    SpvSexpInt,
    SpvSexpFloat,
    SpvSexpList,
} SpvSexpKind;

typedef struct SpvSexp_t SpvSexp;

struct SpvSexp_t {
    SpvSexpKind kind;
    size_t      line;
    size_t      col;
    union {
        char*   str;
        bool    b;
        int64_t i;
        double  f;
        struct {
            SpvSexp* items;
            size_t   len;
            size_t   cap;
        } list;
    } as;
};

static void summa_spv__sexp_free(SpvSexp* const s) {
    if (!s) {
        return;
    }
    switch (s->kind) {
    case SpvSexpSymbol:
    case SpvSexpKeyword:
        free(s->as.str);
        break;
    case SpvSexpList:
        for (size_t i = 0u; i < s->as.list.len; i++) {
            summa_spv__sexp_free(&s->as.list.items[i]);
        }
        free(s->as.list.items);
        break;
    case SpvSexpBool:
    case SpvSexpInt:
    case SpvSexpFloat:
        break;
    }
    *s = (SpvSexp){.kind = SpvSexpBool};
}

typedef struct {
    const char* src;
    size_t      len;
    size_t      pos;
    size_t      line;
    size_t      col;
} SpvReader;

static void summa_spv__adv(SpvReader* const r) {
    if (r->pos >= r->len) {
        return;
    }
    if (r->src[r->pos] == '\n') {
        r->line++;
        r->col = 1u;
    } else {
        r->col++;
    }
    r->pos++;
}

static void summa_spv__skip_ws(SpvReader* const r) {
    while (r->pos < r->len) {
        const unsigned char c = (unsigned char)r->src[r->pos];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            summa_spv__adv(r);
        } else if (c == ';') {
            while (r->pos < r->len && r->src[r->pos] != '\n') {
                summa_spv__adv(r);
            }
        } else {
            break;
        }
    }
}

static bool summa_spv__is_delim(const unsigned char c) {
    return c <= 0x20u || c == '(' || c == ')' || c == ';';
}

static bool
summa_spv__parse_sexp(SpvReader* const r, SpvSexp* const out, const size_t depth, SummaSpirvError* const err) {
    summa_spv__skip_ws(r);
    if (r->pos >= r->len) {
        *err = summa_spv__err(SummaSpirvErrSyntax, r->line, r->col, "unexpected end of shader source");
        return false;
    }
    if (depth > 128u) {
        *err = summa_spv__err(SummaSpirvErrSyntax, r->line, r->col, "shader nesting depth exceeded");
        return false;
    }
    const size_t        ln = r->line;
    const size_t        cl = r->col;
    const unsigned char c  = (unsigned char)r->src[r->pos];

    if (c == '(') {
        summa_spv__adv(r);
        SpvSexp lst = {.kind = SpvSexpList, .line = ln, .col = cl};
        for (;;) {
            summa_spv__skip_ws(r);
            if (r->pos >= r->len) {
                summa_spv__sexp_free(&lst);
                *err = summa_spv__err(SummaSpirvErrSyntax, ln, cl, "unterminated '('");
                return false;
            }
            if (r->src[r->pos] == ')') {
                summa_spv__adv(r);
                *out = lst;
                return true;
            }
            SpvSexp item = {};
            if (!summa_spv__parse_sexp(r, &item, depth + 1u, err)) {
                summa_spv__sexp_free(&lst);
                return false;
            }
            if (lst.as.list.len == lst.as.list.cap) {
                const size_t nc = lst.as.list.cap == 0u ? 8u : lst.as.list.cap * 2u;
                SpvSexp*     nr = (SpvSexp*)realloc(lst.as.list.items, nc * sizeof(SpvSexp));
                if (!nr) {
                    summa_spv__sexp_free(&item);
                    summa_spv__sexp_free(&lst);
                    *err = summa_spv__err(SummaSpirvErrAlloc, ln, cl, "out of memory");
                    return false;
                }
                lst.as.list.items = nr;
                lst.as.list.cap   = nc;
            }
            lst.as.list.items[lst.as.list.len++] = item;
        }
    }

    if (c == ')') {
        *err = summa_spv__err(SummaSpirvErrSyntax, ln, cl, "unexpected ')'");
        return false;
    }

    const size_t start = r->pos;
    while (r->pos < r->len && !summa_spv__is_delim((unsigned char)r->src[r->pos])) {
        summa_spv__adv(r);
    }
    const size_t tlen = r->pos - start;
    const char*  tok  = r->src + start;

    if (tlen == 2u && memcmp(tok, "#t", 2u) == 0) {
        *out = (SpvSexp){.kind = SpvSexpBool, .line = ln, .col = cl, .as.b = true};
        return true;
    }
    if (tlen == 2u && memcmp(tok, "#f", 2u) == 0) {
        *out = (SpvSexp){.kind = SpvSexpBool, .line = ln, .col = cl, .as.b = false};
        return true;
    }
    if (tok[0] == ':') {
        if (tlen < 2u) {
            *err = summa_spv__err(SummaSpirvErrSyntax, ln, cl, "empty keyword ':'");
            return false;
        }
        char* s = summa_spv__dup(tok + 1u, tlen - 1u);
        if (!s) {
            *err = summa_spv__err(SummaSpirvErrAlloc, ln, cl, "out of memory");
            return false;
        }
        *out = (SpvSexp){.kind = SpvSexpKeyword, .line = ln, .col = cl, .as.str = s};
        return true;
    }

    const bool num_start = (tok[0] >= '0' && tok[0] <= '9') ||
                           ((tok[0] == '-' || tok[0] == '+') && tlen > 1u && tok[1] >= '0' && tok[1] <= '9');
    if (num_start) {
        bool is_float = false;
        for (size_t i = 0u; i < tlen; i++) {
            if (tok[i] == '.' || tok[i] == 'e' || tok[i] == 'E') {
                is_float = true;
                break;
            }
        }
        char* tmp = summa_spv__dup(tok, tlen);
        if (!tmp) {
            *err = summa_spv__err(SummaSpirvErrAlloc, ln, cl, "out of memory");
            return false;
        }
        char* end = nullptr;
        if (is_float) {
            const double d  = strtod(tmp, &end);
            const bool   ok = (end == tmp + tlen) && isfinite(d);
            free(tmp);
            if (!ok) {
                *err = summa_spv__err(SummaSpirvErrSyntax, ln, cl, "invalid float literal");
                return false;
            }
            *out = (SpvSexp){.kind = SpvSexpFloat, .line = ln, .col = cl, .as.f = d};
            return true;
        }
        const long long v  = strtoll(tmp, &end, 10);
        const bool      ok = (end == tmp + tlen);
        free(tmp);
        if (!ok) {
            *err = summa_spv__err(SummaSpirvErrSyntax, ln, cl, "invalid integer literal");
            return false;
        }
        *out = (SpvSexp){.kind = SpvSexpInt, .line = ln, .col = cl, .as.i = (int64_t)v};
        return true;
    }

    char* s = summa_spv__dup(tok, tlen);
    if (!s) {
        *err = summa_spv__err(SummaSpirvErrAlloc, ln, cl, "out of memory");
        return false;
    }
    *out = (SpvSexp){.kind = SpvSexpSymbol, .line = ln, .col = cl, .as.str = s};
    return true;
}

/* ── Shader Type System & Declarations ───────────────────────────────────── */

typedef enum {
    SpvValVoid = 0,
    SpvValBool,
    SpvValInt,
    SpvValFloat,
    SpvValVec2,
    SpvValVec3,
    SpvValVec4,
    SpvValMat4,
} SpvValType;

typedef enum {
    SpvStageVertex = 0,
    SpvStageFragment,
} SpvStage;

typedef enum {
    SpvVarInput = 0,
    SpvVarOutput,
    SpvVarUniform,
    SpvVarSampler,
    SpvVarLocal,
    SpvVarBuiltinPos,
} SpvVarKind;

typedef struct {
    char*      name;
    SpvValType type;
    SpvVarKind kind;
    uint32_t   location; /* or uniform member index / sampler slot */
    uint32_t   ubo_offset;
    uint32_t   var_id;
} SpvVarDecl;

typedef struct {
    SpvStage    stage;
    SpvVarDecl* vars;
    size_t      var_count;
    size_t      var_cap;
    size_t      uniform_count;
    size_t      sampler_count;
    uint32_t    ubo_size;
    SpvSexp*    body; /* slice of SpvSexp statements borrowed from AST */
    size_t      body_len;
} SpvShaderSpec;

static bool summa_spv__parse_val_type(const SpvSexp* const s, SpvValType* const out) {
    if (s->kind != SpvSexpKeyword) {
        return false;
    }
    const char* t = s->as.str;
    if (strcmp(t, "bool") == 0) {
        *out = SpvValBool;
    } else if (strcmp(t, "int") == 0) {
        *out = SpvValInt;
    } else if (strcmp(t, "float") == 0) {
        *out = SpvValFloat;
    } else if (strcmp(t, "vec2") == 0) {
        *out = SpvValVec2;
    } else if (strcmp(t, "vec3") == 0) {
        *out = SpvValVec3;
    } else if (strcmp(t, "vec4") == 0) {
        *out = SpvValVec4;
    } else if (strcmp(t, "mat4") == 0) {
        *out = SpvValMat4;
    } else {
        return false;
    }
    return true;
}

static uint32_t summa_spv__std140_align(const SpvValType t) {
    switch (t) {
    case SpvValBool:
    case SpvValInt:
    case SpvValFloat:
        return 4u;
    case SpvValVec2:
        return 8u;
    case SpvValVec3:
    case SpvValVec4:
    case SpvValMat4:
        return 16u;
    case SpvValVoid:
        return 4u;
    }
    return 4u;
}

static uint32_t summa_spv__std140_size(const SpvValType t) {
    switch (t) {
    case SpvValBool:
    case SpvValInt:
    case SpvValFloat:
        return 4u;
    case SpvValVec2:
        return 8u;
    case SpvValVec3:
        return 12u;
    case SpvValVec4:
        return 16u;
    case SpvValMat4:
        return 64u;
    case SpvValVoid:
        return 0u;
    }
    return 0u;
}

static uint32_t summa_spv__vec_len(const SpvValType t) {
    switch (t) {
    case SpvValFloat:
    case SpvValInt:
    case SpvValBool:
        return 1u;
    case SpvValVec2:
        return 2u;
    case SpvValVec3:
        return 3u;
    case SpvValVec4:
        return 4u;
    default:
        return 0u;
    }
}

static bool summa_spv__is_vec(const SpvValType t) {
    return t == SpvValVec2 || t == SpvValVec3 || t == SpvValVec4;
}

static SpvValType summa_spv__vec_of_len(const uint32_t n) {
    switch (n) {
    case 1u:
        return SpvValFloat;
    case 2u:
        return SpvValVec2;
    case 3u:
        return SpvValVec3;
    case 4u:
        return SpvValVec4;
    default:
        return SpvValVoid;
    }
}

static SpvVarDecl* summa_spv__find_var(SpvShaderSpec* const spec, const char* const name) {
    for (size_t i = spec->var_count; i > 0u; i--) {
        if (strcmp(spec->vars[i - 1u].name, name) == 0) {
            return &spec->vars[i - 1u];
        }
    }
    return nullptr;
}

static SpvVarDecl* summa_spv__add_var(SpvShaderSpec* const spec,
                                      const char* const    name,
                                      const SpvValType     type,
                                      const SpvVarKind     kind,
                                      const uint32_t       loc,
                                      const uint32_t       ubo_off) {
    if (spec->var_count == spec->var_cap) {
        const size_t nc = spec->var_cap == 0u ? 16u : spec->var_cap * 2u;
        SpvVarDecl*  nr = (SpvVarDecl*)realloc(spec->vars, nc * sizeof(SpvVarDecl));
        if (!nr) {
            return nullptr;
        }
        spec->vars    = nr;
        spec->var_cap = nc;
    }
    char* copy = summa_spv__dup(name, strlen(name));
    if (!copy) {
        return nullptr;
    }
    SpvVarDecl* d = &spec->vars[spec->var_count++];
    *d            = (SpvVarDecl){
        .name       = copy,
        .type       = type,
        .kind       = kind,
        .location   = loc,
        .ubo_offset = ubo_off,
        .var_id     = 0u,
    };
    return d;
}

static void summa_spv__spec_free(SpvShaderSpec* const spec) {
    for (size_t i = 0u; i < spec->var_count; i++) {
        free(spec->vars[i].name);
    }
    free(spec->vars);
    *spec = (SpvShaderSpec){};
}

static bool summa_spv__parse_spec(const SpvSexp* const root, SpvShaderSpec* const spec, SummaSpirvError* const err) {
    if (root->kind != SpvSexpList || root->as.list.len < 3u) {
        *err = summa_spv__err(SummaSpirvErrSyntax, root->line, root->col, "expected (shader :stage ... (body ...))");
        return false;
    }
    const SpvSexp* head = &root->as.list.items[0];
    if (head->kind != SpvSexpSymbol || strcmp(head->as.str, "shader") != 0) {
        *err = summa_spv__err(SummaSpirvErrSyntax, head->line, head->col, "expected 'shader' form");
        return false;
    }
    const SpvSexp* stage_kw = &root->as.list.items[1];
    if (stage_kw->kind != SpvSexpKeyword) {
        *err = summa_spv__err(SummaSpirvErrSyntax, stage_kw->line, stage_kw->col, "expected :vertex or :fragment");
        return false;
    }
    if (strcmp(stage_kw->as.str, "vertex") == 0) {
        spec->stage = SpvStageVertex;
        if (!summa_spv__add_var(spec, "gl-position", SpvValVec4, SpvVarBuiltinPos, 0u, 0u)) {
            *err = summa_spv__err(SummaSpirvErrAlloc, root->line, root->col, "out of memory");
            return false;
        }
    } else if (strcmp(stage_kw->as.str, "fragment") == 0) {
        spec->stage = SpvStageFragment;
    } else {
        *err = summa_spv__err(
            SummaSpirvErrSyntax, stage_kw->line, stage_kw->col, "unsupported shader stage :%s", stage_kw->as.str);
        return false;
    }

    uint32_t ubo_cursor = 0u;
    bool     seen_body  = false;
    for (size_t i = 2u; i < root->as.list.len; i++) {
        const SpvSexp* sec = &root->as.list.items[i];
        if (sec->kind != SpvSexpList || sec->as.list.len == 0u || sec->as.list.items[0].kind != SpvSexpSymbol) {
            *err = summa_spv__err(SummaSpirvErrSyntax, sec->line, sec->col, "expected shader section");
            return false;
        }
        const char* sec_name = sec->as.list.items[0].as.str;
        if (strcmp(sec_name, "body") == 0) {
            if (seen_body) {
                *err = summa_spv__err(SummaSpirvErrSyntax, sec->line, sec->col, "duplicate body section");
                return false;
            }
            seen_body      = true;
            spec->body     = sec->as.list.items + 1u;
            spec->body_len = sec->as.list.len - 1u;
        } else if (strcmp(sec_name, "inputs") == 0 || strcmp(sec_name, "outputs") == 0 ||
                   strcmp(sec_name, "uniforms") == 0) {
            const bool is_in  = strcmp(sec_name, "inputs") == 0;
            const bool is_ubo = strcmp(sec_name, "uniforms") == 0;
            for (size_t j = 1u; j < sec->as.list.len; j++) {
                const SpvSexp* d = &sec->as.list.items[j];
                if (d->kind != SpvSexpList || d->as.list.len != 3u || d->as.list.items[0].kind != SpvSexpInt ||
                    d->as.list.items[0].as.i < 0 || d->as.list.items[2].kind != SpvSexpSymbol) {
                    *err =
                        summa_spv__err(SummaSpirvErrSyntax, d->line, d->col, "declaration must be (slot :type name)");
                    return false;
                }
                SpvValType vt = SpvValVoid;
                if (!summa_spv__parse_val_type(&d->as.list.items[1], &vt)) {
                    *err = summa_spv__err(
                        SummaSpirvErrType, d->as.list.items[1].line, d->as.list.items[1].col, "unknown type");
                    return false;
                }
                const char* vname = d->as.list.items[2].as.str;
                if (summa_spv__find_var(spec, vname)) {
                    *err =
                        summa_spv__err(SummaSpirvErrSyntax, d->line, d->col, "duplicate shader variable '%s'", vname);
                    return false;
                }
                const uint32_t slot = (uint32_t)d->as.list.items[0].as.i;
                if (is_ubo) {
                    const uint32_t align = summa_spv__std140_align(vt);
                    const uint32_t sz    = summa_spv__std140_size(vt);
                    ubo_cursor           = (ubo_cursor + align - 1u) & ~(align - 1u);
                    if (!summa_spv__add_var(
                            spec, vname, vt, SpvVarUniform, (uint32_t)spec->uniform_count++, ubo_cursor)) {
                        *err = summa_spv__err(SummaSpirvErrAlloc, d->line, d->col, "out of memory");
                        return false;
                    }
                    ubo_cursor += sz;
                } else {
                    if (!summa_spv__add_var(spec, vname, vt, is_in ? SpvVarInput : SpvVarOutput, slot, 0u)) {
                        *err = summa_spv__err(SummaSpirvErrAlloc, d->line, d->col, "out of memory");
                        return false;
                    }
                }
            }
        } else if (strcmp(sec_name, "samplers") == 0) {
            if (spec->stage != SpvStageFragment) {
                *err = summa_spv__err(
                    SummaSpirvErrSyntax, sec->line, sec->col, "samplers section is only supported in :fragment stage");
                return false;
            }
            for (size_t j = 1u; j < sec->as.list.len; j++) {
                const SpvSexp* d = &sec->as.list.items[j];
                if (d->kind != SpvSexpList || d->as.list.len != 2u || d->as.list.items[0].kind != SpvSexpInt ||
                    d->as.list.items[0].as.i < 0 || d->as.list.items[1].kind != SpvSexpSymbol) {
                    *err = summa_spv__err(SummaSpirvErrSyntax, d->line, d->col, "sampler must be (slot name)");
                    return false;
                }
                const uint32_t slot  = (uint32_t)d->as.list.items[0].as.i;
                const char*    vname = d->as.list.items[1].as.str;
                if (summa_spv__find_var(spec, vname)) {
                    *err =
                        summa_spv__err(SummaSpirvErrSyntax, d->line, d->col, "duplicate shader variable '%s'", vname);
                    return false;
                }
                for (size_t k = 0u; k < spec->var_count; k++) {
                    if (spec->vars[k].kind == SpvVarSampler && spec->vars[k].location == slot) {
                        *err = summa_spv__err(SummaSpirvErrSyntax, d->line, d->col, "duplicate sampler slot %u", slot);
                        return false;
                    }
                }
                if (!summa_spv__add_var(spec, vname, SpvValVec4, SpvVarSampler, slot, 0u)) {
                    *err = summa_spv__err(SummaSpirvErrAlloc, d->line, d->col, "out of memory");
                    return false;
                }
                spec->sampler_count++;
            }
        } else {
            *err = summa_spv__err(SummaSpirvErrSyntax, sec->line, sec->col, "unknown shader section '%s'", sec_name);
            return false;
        }
    }

    if (!seen_body) {
        *err = summa_spv__err(SummaSpirvErrSyntax, root->line, root->col, "shader missing (body ...) section");
        return false;
    }
    if (ubo_cursor > 0u) {
        spec->ubo_size = (ubo_cursor + 15u) & ~15u;
    }
    return true;
}

/* ── SPIR-V Module Builder ───────────────────────────────────────────────── */

typedef struct {
    uint32_t val_bits;
    uint32_t id;
} SpvConst32;

typedef struct {
    SpvValType type;
    uint32_t   sc;
    uint32_t   id;
} SpvPtrType;

typedef struct {
    SpvShaderSpec* spec;
    uint32_t       next_id;

    SummaSpvWordBuf cap_sec;
    SummaSpvWordBuf ext_sec;
    SummaSpvWordBuf mem_sec;
    SummaSpvWordBuf ep_sec;
    SummaSpvWordBuf em_sec;
    SummaSpvWordBuf dbg_sec;
    SummaSpvWordBuf dec_sec;
    SummaSpvWordBuf type_sec;
    SummaSpvWordBuf fn_vars_sec;
    SummaSpvWordBuf fn_body_sec;

    uint32_t glsl_ext_id;
    uint32_t ty_void;
    uint32_t ty_bool;
    uint32_t ty_i32;
    uint32_t ty_f32;
    uint32_t ty_vec2;
    uint32_t ty_vec3;
    uint32_t ty_vec4;
    uint32_t ty_mat4;
    uint32_t ty_fn_void;
    uint32_t ty_image_2d;
    uint32_t ty_sampled_image;
    uint32_t ty_ptr_sampled_image;

    uint32_t const_true;
    uint32_t const_false;
    uint32_t ubo_struct_ty;
    uint32_t ubo_var_id;
    uint32_t gl_per_vertex_ty;
    uint32_t gl_out_var_id;

    SpvConst32* i32_consts;
    size_t      i32_len, i32_cap;
    SpvConst32* f32_consts;
    size_t      f32_len, f32_cap;
    SpvPtrType* ptr_types;
    size_t      ptr_len, ptr_cap;
} SpvBuilder;

static void summa_spv__builder_free(SpvBuilder* const b) {
    free(b->cap_sec.data);
    free(b->ext_sec.data);
    free(b->mem_sec.data);
    free(b->ep_sec.data);
    free(b->em_sec.data);
    free(b->dbg_sec.data);
    free(b->dec_sec.data);
    free(b->type_sec.data);
    free(b->fn_vars_sec.data);
    free(b->fn_body_sec.data);
    free(b->i32_consts);
    free(b->f32_consts);
    free(b->ptr_types);
    *b = (SpvBuilder){};
}

static uint32_t summa_spv__id(SpvBuilder* const b) {
    return b->next_id++;
}

static uint32_t summa_spv__type_id(SpvBuilder* const b, const SpvValType t) {
    switch (t) {
    case SpvValVoid:
        if (!b->ty_void) {
            b->ty_void         = summa_spv__id(b);
            const uint32_t a[] = {b->ty_void};
            summa_spv__emit_op(&b->type_sec, SUMMA_SPV_OP_TYPE_VOID, 1u, a);
        }
        return b->ty_void;
    case SpvValBool:
        if (!b->ty_bool) {
            b->ty_bool         = summa_spv__id(b);
            const uint32_t a[] = {b->ty_bool};
            summa_spv__emit_op(&b->type_sec, SUMMA_SPV_OP_TYPE_BOOL, 1u, a);
        }
        return b->ty_bool;
    case SpvValInt:
        if (!b->ty_i32) {
            b->ty_i32          = summa_spv__id(b);
            const uint32_t a[] = {b->ty_i32, 32u, 1u};
            summa_spv__emit_op(&b->type_sec, SUMMA_SPV_OP_TYPE_INT, 3u, a);
        }
        return b->ty_i32;
    case SpvValFloat:
        if (!b->ty_f32) {
            b->ty_f32          = summa_spv__id(b);
            const uint32_t a[] = {b->ty_f32, 32u};
            summa_spv__emit_op(&b->type_sec, SUMMA_SPV_OP_TYPE_FLOAT, 2u, a);
        }
        return b->ty_f32;
    case SpvValVec2:
        if (!b->ty_vec2) {
            const uint32_t f   = summa_spv__type_id(b, SpvValFloat);
            b->ty_vec2         = summa_spv__id(b);
            const uint32_t a[] = {b->ty_vec2, f, 2u};
            summa_spv__emit_op(&b->type_sec, SUMMA_SPV_OP_TYPE_VECTOR, 3u, a);
        }
        return b->ty_vec2;
    case SpvValVec3:
        if (!b->ty_vec3) {
            const uint32_t f   = summa_spv__type_id(b, SpvValFloat);
            b->ty_vec3         = summa_spv__id(b);
            const uint32_t a[] = {b->ty_vec3, f, 3u};
            summa_spv__emit_op(&b->type_sec, SUMMA_SPV_OP_TYPE_VECTOR, 3u, a);
        }
        return b->ty_vec3;
    case SpvValVec4:
        if (!b->ty_vec4) {
            const uint32_t f   = summa_spv__type_id(b, SpvValFloat);
            b->ty_vec4         = summa_spv__id(b);
            const uint32_t a[] = {b->ty_vec4, f, 4u};
            summa_spv__emit_op(&b->type_sec, SUMMA_SPV_OP_TYPE_VECTOR, 3u, a);
        }
        return b->ty_vec4;
    case SpvValMat4:
        if (!b->ty_mat4) {
            const uint32_t v4  = summa_spv__type_id(b, SpvValVec4);
            b->ty_mat4         = summa_spv__id(b);
            const uint32_t a[] = {b->ty_mat4, v4, 4u};
            summa_spv__emit_op(&b->type_sec, SUMMA_SPV_OP_TYPE_MATRIX, 3u, a);
        }
        return b->ty_mat4;
    }
    return 0u;
}

static uint32_t summa_spv__ptr_type(SpvBuilder* const b, const uint32_t sc, const SpvValType t) {
    for (size_t i = 0u; i < b->ptr_len; i++) {
        if (b->ptr_types[i].sc == sc && b->ptr_types[i].type == t) {
            return b->ptr_types[i].id;
        }
    }
    const uint32_t base = summa_spv__type_id(b, t);
    const uint32_t id   = summa_spv__id(b);
    const uint32_t a[]  = {id, sc, base};
    summa_spv__emit_op(&b->type_sec, SUMMA_SPV_OP_TYPE_POINTER, 3u, a);
    if (b->ptr_len == b->ptr_cap) {
        const size_t nc = b->ptr_cap == 0u ? 16u : b->ptr_cap * 2u;
        SpvPtrType*  nr = (SpvPtrType*)realloc(b->ptr_types, nc * sizeof(SpvPtrType));
        if (!nr) {
            return 0u;
        }
        b->ptr_types = nr;
        b->ptr_cap   = nc;
    }
    b->ptr_types[b->ptr_len++] = (SpvPtrType){.type = t, .sc = sc, .id = id};
    return id;
}

static uint32_t summa_spv__const_bool(SpvBuilder* const b, const bool v) {
    const uint32_t tb = summa_spv__type_id(b, SpvValBool);
    if (v) {
        if (!b->const_true) {
            b->const_true      = summa_spv__id(b);
            const uint32_t a[] = {tb, b->const_true};
            summa_spv__emit_op(&b->type_sec, SUMMA_SPV_OP_CONSTANT_TRUE, 2u, a);
        }
        return b->const_true;
    }
    if (!b->const_false) {
        b->const_false     = summa_spv__id(b);
        const uint32_t a[] = {tb, b->const_false};
        summa_spv__emit_op(&b->type_sec, SUMMA_SPV_OP_CONSTANT_FALSE, 2u, a);
    }
    return b->const_false;
}

static uint32_t summa_spv__const32(SpvBuilder* const  b,
                                   SpvConst32** const arr,
                                   size_t* const      len,
                                   size_t* const      cap,
                                   const uint32_t     ty_id,
                                   const uint32_t     bits) {
    for (size_t i = 0u; i < *len; i++) {
        if ((*arr)[i].val_bits == bits) {
            return (*arr)[i].id;
        }
    }
    const uint32_t id  = summa_spv__id(b);
    const uint32_t a[] = {ty_id, id, bits};
    summa_spv__emit_op(&b->type_sec, SUMMA_SPV_OP_CONSTANT, 3u, a);
    if (*len == *cap) {
        const size_t nc = *cap == 0u ? 16u : (*cap) * 2u;
        SpvConst32*  nr = (SpvConst32*)realloc(*arr, nc * sizeof(SpvConst32));
        if (!nr) {
            return 0u;
        }
        *arr = nr;
        *cap = nc;
    }
    (*arr)[(*len)++] = (SpvConst32){.val_bits = bits, .id = id};
    return id;
}

static uint32_t summa_spv__const_i32(SpvBuilder* const b, const int32_t v) {
    const uint32_t ti = summa_spv__type_id(b, SpvValInt);
    return summa_spv__const32(b, &b->i32_consts, &b->i32_len, &b->i32_cap, ti, (uint32_t)v);
}

static uint32_t summa_spv__const_f32(SpvBuilder* const b, const float v) {
    const uint32_t tf   = summa_spv__type_id(b, SpvValFloat);
    uint32_t       bits = 0u;
    memcpy(&bits, &v, sizeof(bits));
    return summa_spv__const32(b, &b->f32_consts, &b->f32_len, &b->f32_cap, tf, bits);
}

static void summa_spv__op_name(SpvBuilder* const b, const uint32_t id, const char* const name) {
    const size_t sw = summa_spv__str_words(name);
    summa_spv__wpush(&b->dbg_sec, ((uint32_t)(2u + sw) << 16) | SUMMA_SPV_OP_NAME);
    summa_spv__wpush(&b->dbg_sec, id);
    summa_spv__push_str_words(&b->dbg_sec, name);
}

static void
summa_spv__dec(SpvBuilder* const b, const uint32_t id, const uint32_t dec, const uint32_t val, const bool has_val) {
    if (has_val) {
        const uint32_t a[] = {id, dec, val};
        summa_spv__emit_op(&b->dec_sec, SUMMA_SPV_OP_DECORATE, 3u, a);
    } else {
        const uint32_t a[] = {id, dec};
        summa_spv__emit_op(&b->dec_sec, SUMMA_SPV_OP_DECORATE, 2u, a);
    }
}

static void summa_spv__mdec(SpvBuilder* const b,
                            const uint32_t    st,
                            const uint32_t    member,
                            const uint32_t    dec,
                            const uint32_t    val,
                            const bool        has_val) {
    if (has_val) {
        const uint32_t a[] = {st, member, dec, val};
        summa_spv__emit_op(&b->dec_sec, SUMMA_SPV_OP_MEMBER_DECORATE, 4u, a);
    } else {
        const uint32_t a[] = {st, member, dec};
        summa_spv__emit_op(&b->dec_sec, SUMMA_SPV_OP_MEMBER_DECORATE, 3u, a);
    }
}

static uint32_t summa_spv__alloc_local(SpvBuilder* const b, const SpvValType t, const char* const name) {
    const uint32_t ptr_t = summa_spv__ptr_type(b, SUMMA_SPV_SC_FUNCTION, t);
    const uint32_t id    = summa_spv__id(b);
    const uint32_t a[]   = {ptr_t, id, SUMMA_SPV_SC_FUNCTION};
    summa_spv__emit_op(&b->fn_vars_sec, SUMMA_SPV_OP_VARIABLE, 3u, a);
    if (name) {
        summa_spv__op_name(b, id, name);
    }
    return id;
}

/* ── SPIR-V Expression & Statement Lowering ──────────────────────────────── */

typedef struct {
    uint32_t   id;
    SpvValType type;
} SpvExprVal;

static bool summa_spv__swizzle_comp(const char ch, uint32_t* const out_idx) {
    switch (ch) {
    case 'x':
    case 'r':
        *out_idx = 0u;
        return true;
    case 'y':
    case 'g':
        *out_idx = 1u;
        return true;
    case 'z':
    case 'b':
        *out_idx = 2u;
        return true;
    case 'w':
    case 'a':
        *out_idx = 3u;
        return true;
    default:
        return false;
    }
}

static bool summa_spv__compile_expr(SpvBuilder* const      b,
                                    const SpvSexp* const   e,
                                    SpvExprVal* const      out,
                                    SummaSpirvError* const err);

static bool summa_spv__compile_stmt(SpvBuilder* const b, const SpvSexp* const s, SummaSpirvError* const err);

static bool summa_spv__compile_var_ref(SpvBuilder* const      b,
                                       const SpvVarDecl*      v,
                                       uint32_t* const        out_ptr_id,
                                       SummaSpirvError* const err) {
    if (v->kind == SpvVarBuiltinPos) {
        const uint32_t p_out = summa_spv__ptr_type(b, SUMMA_SPV_SC_OUTPUT, SpvValVec4);
        const uint32_t c0    = summa_spv__const_i32(b, 0);
        const uint32_t ptr   = summa_spv__id(b);
        const uint32_t a[]   = {p_out, ptr, b->gl_out_var_id, c0};
        summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_ACCESS_CHAIN, 4u, a);
        *out_ptr_id = ptr;
        return true;
    }
    if (v->kind == SpvVarUniform) {
        const uint32_t p_uni = summa_spv__ptr_type(b, SUMMA_SPV_SC_UNIFORM, v->type);
        const uint32_t cidx  = summa_spv__const_i32(b, (int32_t)v->location);
        const uint32_t ptr   = summa_spv__id(b);
        const uint32_t a[]   = {p_uni, ptr, b->ubo_var_id, cidx};
        summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_ACCESS_CHAIN, 4u, a);
        *out_ptr_id = ptr;
        return true;
    }
    if (v->var_id == 0u) {
        *err = summa_spv__err(SummaSpirvErrUndefined, 0u, 0u, "uninitialized variable '%s'", v->name);
        return false;
    }
    *out_ptr_id = v->var_id;
    return true;
}

static bool summa_spv__compile_swizzle(SpvBuilder* const      b,
                                       const char* const      swiz,
                                       const SpvSexp* const   arg,
                                       SpvExprVal* const      out,
                                       SummaSpirvError* const err) {
    SpvExprVal base = {};
    if (!summa_spv__compile_expr(b, arg, &base, err)) {
        return false;
    }
    const uint32_t base_n = summa_spv__vec_len(base.type);
    if (!summa_spv__is_vec(base.type)) {
        *err = summa_spv__err(SummaSpirvErrType, arg->line, arg->col, "swizzle '.%s' requires vector", swiz);
        return false;
    }
    const size_t slen = strlen(swiz);
    if (slen < 1u || slen > 4u) {
        *err = summa_spv__err(SummaSpirvErrSyntax, arg->line, arg->col, "invalid swizzle '.%s'", swiz);
        return false;
    }
    uint32_t comps[4] = {};
    for (size_t i = 0u; i < slen; i++) {
        if (!summa_spv__swizzle_comp(swiz[i], &comps[i]) || comps[i] >= base_n) {
            *err = summa_spv__err(SummaSpirvErrType, arg->line, arg->col, "swizzle '.%s' out of range", swiz);
            return false;
        }
    }
    if (slen == 1u) {
        const uint32_t tf  = summa_spv__type_id(b, SpvValFloat);
        const uint32_t id  = summa_spv__id(b);
        const uint32_t a[] = {tf, id, base.id, comps[0]};
        summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_COMPOSITE_EXTRACT, 4u, a);
        *out = (SpvExprVal){.id = id, .type = SpvValFloat};
        return true;
    }
    const SpvValType res_t  = summa_spv__vec_of_len((uint32_t)slen);
    const uint32_t   res_ti = summa_spv__type_id(b, res_t);
    const uint32_t   id     = summa_spv__id(b);
    uint32_t         a[8]   = {res_ti, id, base.id, base.id};
    for (size_t i = 0u; i < slen; i++) {
        a[4u + i] = comps[i];
    }
    summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_VECTOR_SHUFFLE, 4u + slen, a);
    *out = (SpvExprVal){.id = id, .type = res_t};
    return true;
}

static bool summa_spv__compile_vec_ctor(SpvBuilder* const      b,
                                        const uint32_t         target_dim,
                                        const SpvSexp* const   form,
                                        SpvExprVal* const      out,
                                        SummaSpirvError* const err) {
    if (form->as.list.len < 2u) {
        *err = summa_spv__err(SummaSpirvErrType, form->line, form->col, "vector constructor requires arguments");
        return false;
    }
    uint32_t comps[4] = {};
    uint32_t count    = 0u;
    for (size_t i = 1u; i < form->as.list.len; i++) {
        SpvExprVal ev = {};
        if (!summa_spv__compile_expr(b, &form->as.list.items[i], &ev, err)) {
            return false;
        }
        if (ev.type == SpvValFloat) {
            if (count >= target_dim) {
                *err = summa_spv__err(
                    SummaSpirvErrType, form->line, form->col, "too many components in vec%u", target_dim);
                return false;
            }
            comps[count++] = ev.id;
        } else if (summa_spv__is_vec(ev.type)) {
            const uint32_t n  = summa_spv__vec_len(ev.type);
            const uint32_t tf = summa_spv__type_id(b, SpvValFloat);
            for (uint32_t k = 0u; k < n; k++) {
                if (count >= target_dim) {
                    *err = summa_spv__err(
                        SummaSpirvErrType, form->line, form->col, "too many components in vec%u", target_dim);
                    return false;
                }
                const uint32_t cid = summa_spv__id(b);
                const uint32_t a[] = {tf, cid, ev.id, k};
                summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_COMPOSITE_EXTRACT, 4u, a);
                comps[count++] = cid;
            }
        } else {
            *err = summa_spv__err(SummaSpirvErrType,
                                  form->as.list.items[i].line,
                                  form->as.list.items[i].col,
                                  "vec%u requires float/vec args",
                                  target_dim);
            return false;
        }
    }
    if (count == 1u && target_dim > 1u) {
        for (uint32_t i = 1u; i < target_dim; i++) {
            comps[i] = comps[0];
        }
        count = target_dim;
    }
    if (count != target_dim) {
        *err = summa_spv__err(SummaSpirvErrType,
                              form->line,
                              form->col,
                              "vec%u expects %u components, got %u",
                              target_dim,
                              target_dim,
                              count);
        return false;
    }
    const SpvValType vt   = summa_spv__vec_of_len(target_dim);
    const uint32_t   vti  = summa_spv__type_id(b, vt);
    const uint32_t   id   = summa_spv__id(b);
    uint32_t         a[6] = {vti, id};
    for (uint32_t i = 0u; i < target_dim; i++) {
        a[2u + i] = comps[i];
    }
    summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_COMPOSITE_CONSTRUCT, 2u + target_dim, a);
    *out = (SpvExprVal){.id = id, .type = vt};
    return true;
}

static bool summa_spv__splat_if_needed(SpvBuilder* const b,
                                       const SpvExprVal  src,
                                       const SpvValType  target_t,
                                       SpvExprVal* const out) {
    if (src.type == target_t) {
        *out = src;
        return true;
    }
    if (src.type == SpvValFloat && summa_spv__is_vec(target_t)) {
        const uint32_t dim  = summa_spv__vec_len(target_t);
        const uint32_t vti  = summa_spv__type_id(b, target_t);
        const uint32_t id   = summa_spv__id(b);
        uint32_t       a[6] = {vti, id};
        for (uint32_t i = 0u; i < dim; i++) {
            a[2u + i] = src.id;
        }
        summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_COMPOSITE_CONSTRUCT, 2u + dim, a);
        *out = (SpvExprVal){.id = id, .type = target_t};
        return true;
    }
    return false;
}

static bool summa_spv__compile_glsl_call(SpvBuilder* const      b,
                                         const char* const      fn_name,
                                         const SpvSexp* const   form,
                                         SpvExprVal* const      out,
                                         SummaSpirvError* const err) {
    uint32_t glsl_op    = 0u;
    size_t   arity      = 0u;
    bool     is_dot     = false;
    bool     scalar_res = false;

    if (strcmp(fn_name, "abs") == 0) {
        glsl_op = SUMMA_GLSL_FABS;
        arity   = 1u;
    } else if (strcmp(fn_name, "floor") == 0) {
        glsl_op = SUMMA_GLSL_FLOOR;
        arity   = 1u;
    } else if (strcmp(fn_name, "ceil") == 0) {
        glsl_op = SUMMA_GLSL_CEIL;
        arity   = 1u;
    } else if (strcmp(fn_name, "fract") == 0) {
        glsl_op = SUMMA_GLSL_FRACT;
        arity   = 1u;
    } else if (strcmp(fn_name, "sin") == 0) {
        glsl_op = SUMMA_GLSL_SIN;
        arity   = 1u;
    } else if (strcmp(fn_name, "cos") == 0) {
        glsl_op = SUMMA_GLSL_COS;
        arity   = 1u;
    } else if (strcmp(fn_name, "tan") == 0) {
        glsl_op = SUMMA_GLSL_TAN;
        arity   = 1u;
    } else if (strcmp(fn_name, "sqrt") == 0) {
        glsl_op = SUMMA_GLSL_SQRT;
        arity   = 1u;
    } else if (strcmp(fn_name, "exp") == 0) {
        glsl_op = SUMMA_GLSL_EXP;
        arity   = 1u;
    } else if (strcmp(fn_name, "log") == 0) {
        glsl_op = SUMMA_GLSL_LOG;
        arity   = 1u;
    } else if (strcmp(fn_name, "length") == 0) {
        glsl_op    = SUMMA_GLSL_LENGTH;
        arity      = 1u;
        scalar_res = true;
    } else if (strcmp(fn_name, "normalize") == 0) {
        glsl_op = SUMMA_GLSL_NORMALIZE;
        arity   = 1u;
    } else if (strcmp(fn_name, "pow") == 0) {
        glsl_op = SUMMA_GLSL_POW;
        arity   = 2u;
    } else if (strcmp(fn_name, "min") == 0) {
        glsl_op = SUMMA_GLSL_FMIN;
        arity   = 2u;
    } else if (strcmp(fn_name, "max") == 0) {
        glsl_op = SUMMA_GLSL_FMAX;
        arity   = 2u;
    } else if (strcmp(fn_name, "step") == 0) {
        glsl_op = SUMMA_GLSL_STEP;
        arity   = 2u;
    } else if (strcmp(fn_name, "distance") == 0) {
        glsl_op    = SUMMA_GLSL_DISTANCE;
        arity      = 2u;
        scalar_res = true;
    } else if (strcmp(fn_name, "cross") == 0) {
        glsl_op = SUMMA_GLSL_CROSS;
        arity   = 2u;
    } else if (strcmp(fn_name, "reflect") == 0) {
        glsl_op = SUMMA_GLSL_REFLECT;
        arity   = 2u;
    } else if (strcmp(fn_name, "dot") == 0) {
        is_dot     = true;
        arity      = 2u;
        scalar_res = true;
    } else if (strcmp(fn_name, "clamp") == 0) {
        glsl_op = SUMMA_GLSL_FCLAMP;
        arity   = 3u;
    } else if (strcmp(fn_name, "mix") == 0) {
        glsl_op = SUMMA_GLSL_FMIX;
        arity   = 3u;
    } else if (strcmp(fn_name, "smoothstep") == 0) {
        glsl_op = SUMMA_GLSL_SMOOTHSTEP;
        arity   = 3u;
    } else {
        return false;
    }

    if (form->as.list.len != 1u + arity) {
        *err = summa_spv__err(SummaSpirvErrType, form->line, form->col, "%s expects %zu arguments", fn_name, arity);
        return false;
    }

    SpvExprVal argv[3] = {};
    SpvValType common  = SpvValFloat;
    for (size_t i = 0u; i < arity; i++) {
        if (!summa_spv__compile_expr(b, &form->as.list.items[1u + i], &argv[i], err)) {
            return false;
        }
        if (argv[i].type != SpvValFloat && !summa_spv__is_vec(argv[i].type)) {
            *err = summa_spv__err(SummaSpirvErrType, form->line, form->col, "%s expects float/vec operands", fn_name);
            return false;
        }
        if (summa_spv__is_vec(argv[i].type)) {
            common = argv[i].type;
        }
    }
    if (is_dot && !summa_spv__is_vec(common)) {
        *err = summa_spv__err(SummaSpirvErrType, form->line, form->col, "dot expects vector operands");
        return false;
    }
    if (strcmp(fn_name, "cross") == 0 && (argv[0].type != SpvValVec3 || argv[1].type != SpvValVec3)) {
        *err = summa_spv__err(SummaSpirvErrType, form->line, form->col, "cross expects two vec3 operands");
        return false;
    }
    for (size_t i = 0u; i < arity; i++) {
        if (!summa_spv__splat_if_needed(b, argv[i], common, &argv[i])) {
            *err = summa_spv__err(SummaSpirvErrType, form->line, form->col, "%s operand type mismatch", fn_name);
            return false;
        }
    }

    const SpvValType res_t  = scalar_res ? SpvValFloat : common;
    const uint32_t   res_ti = summa_spv__type_id(b, res_t);
    const uint32_t   id     = summa_spv__id(b);

    if (is_dot) {
        const uint32_t a[] = {res_ti, id, argv[0].id, argv[1].id};
        summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_DOT, 4u, a);
    } else {
        uint32_t a[8] = {res_ti, id, b->glsl_ext_id, glsl_op};
        for (size_t i = 0u; i < arity; i++) {
            a[4u + i] = argv[i].id;
        }
        summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_EXT_INST, 4u + arity, a);
    }

    *out = (SpvExprVal){.id = id, .type = res_t};
    return true;
}

static bool summa_spv__compile_expr(SpvBuilder* const      b,
                                    const SpvSexp* const   e,
                                    SpvExprVal* const      out,
                                    SummaSpirvError* const err) {
    if (e->kind == SpvSexpBool) {
        *out = (SpvExprVal){.id = summa_spv__const_bool(b, e->as.b), .type = SpvValBool};
        return true;
    }
    if (e->kind == SpvSexpInt) {
        if (e->as.i < INT32_MIN || e->as.i > INT32_MAX) {
            *err = summa_spv__err(SummaSpirvErrType, e->line, e->col, "int literal out of 32-bit range");
            return false;
        }
        *out = (SpvExprVal){.id = summa_spv__const_i32(b, (int32_t)e->as.i), .type = SpvValInt};
        return true;
    }
    if (e->kind == SpvSexpFloat) {
        *out = (SpvExprVal){.id = summa_spv__const_f32(b, (float)e->as.f), .type = SpvValFloat};
        return true;
    }
    if (e->kind == SpvSexpSymbol) {
        const SpvVarDecl* v = summa_spv__find_var(b->spec, e->as.str);
        if (!v) {
            *err = summa_spv__err(SummaSpirvErrUndefined, e->line, e->col, "unbound shader symbol '%s'", e->as.str);
            return false;
        }
        if (v->kind == SpvVarOutput || v->kind == SpvVarBuiltinPos) {
            *err = summa_spv__err(SummaSpirvErrType, e->line, e->col, "cannot read write-only output '%s'", v->name);
            return false;
        }
        if (v->kind == SpvVarSampler) {
            *err = summa_spv__err(SummaSpirvErrType, e->line, e->col, "cannot read sampler '%s' directly", v->name);
            return false;
        }
        uint32_t ptr_id = 0u;
        if (!summa_spv__compile_var_ref(b, v, &ptr_id, err)) {
            return false;
        }
        const uint32_t tid = summa_spv__type_id(b, v->type);
        const uint32_t id  = summa_spv__id(b);
        const uint32_t a[] = {tid, id, ptr_id};
        summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_LOAD, 3u, a);
        *out = (SpvExprVal){.id = id, .type = v->type};
        return true;
    }

    if (e->kind != SpvSexpList || e->as.list.len == 0u || e->as.list.items[0].kind != SpvSexpSymbol) {
        *err = summa_spv__err(SummaSpirvErrSyntax, e->line, e->col, "expected shader expression");
        return false;
    }

    const char* const op = e->as.list.items[0].as.str;

    /* Swizzles: (.xy v), (.rgb color), etc. */
    if (op[0] == '.' && op[1] != '\0') {
        if (e->as.list.len != 2u) {
            *err = summa_spv__err(SummaSpirvErrSyntax, e->line, e->col, "swizzle '%s' expects 1 argument", op);
            return false;
        }
        return summa_spv__compile_swizzle(b, op + 1u, &e->as.list.items[1], out, err);
    }

    /* Vector constructors */
    if (strcmp(op, "vec2") == 0) {
        return summa_spv__compile_vec_ctor(b, 2u, e, out, err);
    }
    if (strcmp(op, "vec3") == 0) {
        return summa_spv__compile_vec_ctor(b, 3u, e, out, err);
    }
    if (strcmp(op, "vec4") == 0) {
        return summa_spv__compile_vec_ctor(b, 4u, e, out, err);
    }

    /* (sample sampler-name vec2-uv) */
    if (strcmp(op, "sample") == 0) {
        if (b->spec->stage != SpvStageFragment) {
            *err = summa_spv__err(SummaSpirvErrType, e->line, e->col, "'sample' is only valid in :fragment shaders");
            return false;
        }
        if (e->as.list.len != 3u || e->as.list.items[1].kind != SpvSexpSymbol) {
            *err = summa_spv__err(SummaSpirvErrSyntax, e->line, e->col, "sample expects (sample sampler uv)");
            return false;
        }
        const char*       sname = e->as.list.items[1].as.str;
        const SpvVarDecl* sv    = summa_spv__find_var(b->spec, sname);
        if (!sv || sv->kind != SpvVarSampler) {
            *err = summa_spv__err(SummaSpirvErrUndefined,
                                  e->as.list.items[1].line,
                                  e->as.list.items[1].col,
                                  "unknown sampler '%s'",
                                  sname);
            return false;
        }
        SpvExprVal uv = {};
        if (!summa_spv__compile_expr(b, &e->as.list.items[2], &uv, err)) {
            return false;
        }
        if (uv.type != SpvValVec2) {
            *err = summa_spv__err(
                SummaSpirvErrType, e->as.list.items[2].line, e->as.list.items[2].col, "sample uv must be vec2");
            return false;
        }
        const uint32_t loaded   = summa_spv__id(b);
        const uint32_t l_args[] = {b->ty_sampled_image, loaded, sv->var_id};
        summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_LOAD, 3u, l_args);
        const uint32_t res_id   = summa_spv__id(b);
        const uint32_t ty_v4    = summa_spv__type_id(b, SpvValVec4);
        const uint32_t s_args[] = {ty_v4, res_id, loaded, uv.id};
        summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_IMAGE_SAMPLE_IMPLICIT_LOD, 4u, s_args);
        *out = (SpvExprVal){.id = res_id, .type = SpvValVec4};
        return true;
    }

    /* (let ((x expr) ...) body...) */
    if (strcmp(op, "let") == 0) {
        if (e->as.list.len < 3u || e->as.list.items[1].kind != SpvSexpList) {
            *err = summa_spv__err(SummaSpirvErrSyntax, e->line, e->col, "invalid let form");
            return false;
        }
        const size_t   saved_vars = b->spec->var_count;
        const SpvSexp* bindings   = &e->as.list.items[1];
        for (size_t i = 0u; i < bindings->as.list.len; i++) {
            const SpvSexp* bd = &bindings->as.list.items[i];
            if (bd->kind != SpvSexpList || bd->as.list.len != 2u || bd->as.list.items[0].kind != SpvSexpSymbol) {
                b->spec->var_count = saved_vars;
                *err               = summa_spv__err(SummaSpirvErrSyntax, bd->line, bd->col, "invalid let binding");
                return false;
            }
            SpvExprVal init = {};
            if (!summa_spv__compile_expr(b, &bd->as.list.items[1], &init, err)) {
                b->spec->var_count = saved_vars;
                return false;
            }
            const char*    name = bd->as.list.items[0].as.str;
            const uint32_t lid  = summa_spv__alloc_local(b, init.type, name);
            const uint32_t sa[] = {lid, init.id};
            summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_STORE, 2u, sa);
            SpvVarDecl* vd = summa_spv__add_var(b->spec, name, init.type, SpvVarLocal, 0u, 0u);
            if (!vd) {
                b->spec->var_count = saved_vars;
                *err               = summa_spv__err(SummaSpirvErrAlloc, bd->line, bd->col, "out of memory");
                return false;
            }
            vd->var_id = lid;
        }
        SpvExprVal last = {};
        for (size_t i = 2u; i + 1u < e->as.list.len; i++) {
            if (!summa_spv__compile_stmt(b, &e->as.list.items[i], err)) {
                b->spec->var_count = saved_vars;
                return false;
            }
        }
        const bool ok = summa_spv__compile_expr(b, &e->as.list.items[e->as.list.len - 1u], &last, err);
        /* Pop lexical names cleanly while keeping their backing var_ids valid in entry block. */
        for (size_t i = saved_vars; i < b->spec->var_count; i++) {
            free(b->spec->vars[i].name);
        }
        b->spec->var_count = saved_vars;
        *out               = last;
        return ok;
    }

    /* (if cond then-expr else-expr) */
    if (strcmp(op, "if") == 0) {
        if (e->as.list.len != 4u) {
            *err = summa_spv__err(SummaSpirvErrSyntax, e->line, e->col, "if expression expects 3 args");
            return false;
        }
        SpvExprVal cond = {};
        if (!summa_spv__compile_expr(b, &e->as.list.items[1], &cond, err)) {
            return false;
        }
        if (cond.type != SpvValBool) {
            *err = summa_spv__err(
                SummaSpirvErrType, e->as.list.items[1].line, e->as.list.items[1].col, "if condition must be bool");
            return false;
        }
        const uint32_t then_lbl  = summa_spv__id(b);
        const uint32_t else_lbl  = summa_spv__id(b);
        const uint32_t merge_lbl = summa_spv__id(b);

        const uint32_t sm[] = {merge_lbl, 0u};
        summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_SELECTION_MERGE, 2u, sm);
        const uint32_t bc[] = {cond.id, then_lbl, else_lbl};
        summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_BRANCH_CONDITIONAL, 3u, bc);

        /* Emit then */
        summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_LABEL, 1u, &then_lbl);
        SpvExprVal tv = {};
        if (!summa_spv__compile_expr(b, &e->as.list.items[2], &tv, err)) {
            return false;
        }
        const uint32_t tmp_ptr   = summa_spv__alloc_local(b, tv.type, nullptr);
        const uint32_t st_then[] = {tmp_ptr, tv.id};
        summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_STORE, 2u, st_then);
        summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_BRANCH, 1u, &merge_lbl);

        /* Emit else */
        summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_LABEL, 1u, &else_lbl);
        SpvExprVal ev = {};
        if (!summa_spv__compile_expr(b, &e->as.list.items[3], &ev, err)) {
            return false;
        }
        if (ev.type != tv.type) {
            *err = summa_spv__err(SummaSpirvErrType, e->line, e->col, "if branches must have matching types");
            return false;
        }
        const uint32_t st_else[] = {tmp_ptr, ev.id};
        summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_STORE, 2u, st_else);
        summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_BRANCH, 1u, &merge_lbl);

        /* Merge & load */
        summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_LABEL, 1u, &merge_lbl);
        const uint32_t tid  = summa_spv__type_id(b, tv.type);
        const uint32_t res  = summa_spv__id(b);
        const uint32_t ld[] = {tid, res, tmp_ptr};
        summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_LOAD, 3u, ld);
        *out = (SpvExprVal){.id = res, .type = tv.type};
        return true;
    }

    /* Unary negation or subtraction */
    if (strcmp(op, "-") == 0 && e->as.list.len == 2u) {
        SpvExprVal a = {};
        if (!summa_spv__compile_expr(b, &e->as.list.items[1], &a, err)) {
            return false;
        }
        if (a.type != SpvValInt && a.type != SpvValFloat && !summa_spv__is_vec(a.type)) {
            *err = summa_spv__err(SummaSpirvErrType, e->line, e->col, "unary '-' requires numeric/vector operand");
            return false;
        }
        const uint32_t tid    = summa_spv__type_id(b, a.type);
        const uint32_t res    = summa_spv__id(b);
        const uint16_t spv_op = a.type == SpvValInt ? SUMMA_SPV_OP_SNegate : SUMMA_SPV_OP_FNegate;
        const uint32_t args[] = {tid, res, a.id};
        summa_spv__emit_op(&b->fn_body_sec, spv_op, 3u, args);
        *out = (SpvExprVal){.id = res, .type = a.type};
        return true;
    }

    /* Logical not */
    if (strcmp(op, "not") == 0 && e->as.list.len == 2u) {
        SpvExprVal a = {};
        if (!summa_spv__compile_expr(b, &e->as.list.items[1], &a, err)) {
            return false;
        }
        if (a.type != SpvValBool) {
            *err = summa_spv__err(SummaSpirvErrType, e->line, e->col, "'not' expects bool operand");
            return false;
        }
        const uint32_t tid    = summa_spv__type_id(b, SpvValBool);
        const uint32_t res    = summa_spv__id(b);
        const uint32_t args[] = {tid, res, a.id};
        summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_LOGICAL_NOT, 3u, args);
        *out = (SpvExprVal){.id = res, .type = SpvValBool};
        return true;
    }

    /* Arithmetic & Comparisons */
    if (strcmp(op, "+") == 0 || strcmp(op, "-") == 0 || strcmp(op, "*") == 0 || strcmp(op, "/") == 0) {
        if (e->as.list.len < 3u) {
            *err = summa_spv__err(SummaSpirvErrSyntax, e->line, e->col, "'%s' expects at least 2 operands", op);
            return false;
        }
        SpvExprVal acc = {};
        if (!summa_spv__compile_expr(b, &e->as.list.items[1], &acc, err)) {
            return false;
        }
        for (size_t i = 2u; i < e->as.list.len; i++) {
            SpvExprVal rhs = {};
            if (!summa_spv__compile_expr(b, &e->as.list.items[i], &rhs, err)) {
                return false;
            }
            if (strcmp(op, "*") == 0) {
                if (acc.type == SpvValMat4 && rhs.type == SpvValVec4) {
                    const uint32_t res = summa_spv__id(b);
                    const uint32_t a[] = {summa_spv__type_id(b, SpvValVec4), res, acc.id, rhs.id};
                    summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_MATRIX_TIMES_VECTOR, 4u, a);
                    acc = (SpvExprVal){.id = res, .type = SpvValVec4};
                    continue;
                }
                if (acc.type == SpvValVec4 && rhs.type == SpvValMat4) {
                    const uint32_t res = summa_spv__id(b);
                    const uint32_t a[] = {summa_spv__type_id(b, SpvValVec4), res, acc.id, rhs.id};
                    summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_VECTOR_TIMES_MATRIX, 4u, a);
                    acc = (SpvExprVal){.id = res, .type = SpvValVec4};
                    continue;
                }
                if (acc.type == SpvValMat4 && rhs.type == SpvValMat4) {
                    const uint32_t res = summa_spv__id(b);
                    const uint32_t a[] = {summa_spv__type_id(b, SpvValMat4), res, acc.id, rhs.id};
                    summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_MATRIX_TIMES_MATRIX, 4u, a);
                    acc = (SpvExprVal){.id = res, .type = SpvValMat4};
                    continue;
                }
                if (summa_spv__is_vec(acc.type) && rhs.type == SpvValFloat) {
                    const uint32_t res = summa_spv__id(b);
                    const uint32_t a[] = {summa_spv__type_id(b, acc.type), res, acc.id, rhs.id};
                    summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_VECTOR_TIMES_SCALAR, 4u, a);
                    acc.id = res;
                    continue;
                }
                if (acc.type == SpvValFloat && summa_spv__is_vec(rhs.type)) {
                    const uint32_t res = summa_spv__id(b);
                    const uint32_t a[] = {summa_spv__type_id(b, rhs.type), res, rhs.id, acc.id};
                    summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_VECTOR_TIMES_SCALAR, 4u, a);
                    acc = (SpvExprVal){.id = res, .type = rhs.type};
                    continue;
                }
            }
            if (summa_spv__is_vec(acc.type) && rhs.type == SpvValFloat) {
                summa_spv__splat_if_needed(b, rhs, acc.type, &rhs);
            } else if (acc.type == SpvValFloat && summa_spv__is_vec(rhs.type)) {
                summa_spv__splat_if_needed(b, acc, rhs.type, &acc);
            }
            if (acc.type != rhs.type ||
                (acc.type != SpvValInt && acc.type != SpvValFloat && !summa_spv__is_vec(acc.type))) {
                *err = summa_spv__err(SummaSpirvErrType, e->line, e->col, "incompatible operands for '%s'", op);
                return false;
            }
            uint16_t spv_op = 0u;
            if (acc.type == SpvValInt) {
                spv_op = strcmp(op, "+") == 0
                             ? SUMMA_SPV_OP_IAdd
                             : (strcmp(op, "-") == 0 ? SUMMA_SPV_OP_ISub
                                                     : (strcmp(op, "*") == 0 ? SUMMA_SPV_OP_IMul : SUMMA_SPV_OP_SDiv));
            } else {
                spv_op = strcmp(op, "+") == 0
                             ? SUMMA_SPV_OP_FAdd
                             : (strcmp(op, "-") == 0 ? SUMMA_SPV_OP_FSub
                                                     : (strcmp(op, "*") == 0 ? SUMMA_SPV_OP_FMul : SUMMA_SPV_OP_FDiv));
            }
            const uint32_t res = summa_spv__id(b);
            const uint32_t a[] = {summa_spv__type_id(b, acc.type), res, acc.id, rhs.id};
            summa_spv__emit_op(&b->fn_body_sec, spv_op, 4u, a);
            acc.id = res;
        }
        *out = acc;
        return true;
    }

    if (strcmp(op, "<") == 0 || strcmp(op, "<=") == 0 || strcmp(op, ">") == 0 || strcmp(op, ">=") == 0 ||
        strcmp(op, "=") == 0 || strcmp(op, "and") == 0 || strcmp(op, "or") == 0) {
        if (e->as.list.len != 3u) {
            *err = summa_spv__err(SummaSpirvErrSyntax, e->line, e->col, "'%s' expects 2 operands", op);
            return false;
        }
        SpvExprVal lhs = {}, rhs = {};
        if (!summa_spv__compile_expr(b, &e->as.list.items[1], &lhs, err) ||
            !summa_spv__compile_expr(b, &e->as.list.items[2], &rhs, err)) {
            return false;
        }
        if (lhs.type != rhs.type) {
            *err = summa_spv__err(SummaSpirvErrType, e->line, e->col, "'%s' operand type mismatch", op);
            return false;
        }
        uint16_t spv_op = 0u;
        if (strcmp(op, "and") == 0 || strcmp(op, "or") == 0) {
            if (lhs.type != SpvValBool) {
                *err = summa_spv__err(SummaSpirvErrType, e->line, e->col, "'%s' expects bool operands", op);
                return false;
            }
            spv_op = strcmp(op, "and") == 0 ? SUMMA_SPV_OP_LOGICAL_AND : SUMMA_SPV_OP_LOGICAL_OR;
        } else if (lhs.type == SpvValInt) {
            spv_op = strcmp(op, "<") == 0
                         ? SUMMA_SPV_OP_SLESS_THAN
                         : (strcmp(op, "<=") == 0
                                ? SUMMA_SPV_OP_SLESS_THAN_EQUAL
                                : (strcmp(op, ">") == 0 ? SUMMA_SPV_OP_SGREATER_THAN
                                                        : (strcmp(op, ">=") == 0 ? SUMMA_SPV_OP_SGREATER_THAN_EQUAL
                                                                                 : SUMMA_SPV_OP_IEQUAL)));
        } else if (lhs.type == SpvValFloat) {
            spv_op = strcmp(op, "<") == 0
                         ? SUMMA_SPV_OP_FORD_LESS_THAN
                         : (strcmp(op, "<=") == 0
                                ? SUMMA_SPV_OP_FORD_LESS_THAN_EQUAL
                                : (strcmp(op, ">") == 0 ? SUMMA_SPV_OP_FORD_GREATER_THAN
                                                        : (strcmp(op, ">=") == 0 ? SUMMA_SPV_OP_FORD_GREATER_THAN_EQUAL
                                                                                 : SUMMA_SPV_OP_FORD_EQUAL)));
        } else {
            *err = summa_spv__err(SummaSpirvErrType, e->line, e->col, "unsupported type for '%s'", op);
            return false;
        }
        const uint32_t res = summa_spv__id(b);
        const uint32_t a[] = {summa_spv__type_id(b, SpvValBool), res, lhs.id, rhs.id};
        summa_spv__emit_op(&b->fn_body_sec, spv_op, 4u, a);
        *out = (SpvExprVal){.id = res, .type = SpvValBool};
        return true;
    }

    if (summa_spv__compile_glsl_call(b, op, e, out, err)) {
        return true;
    }
    if (err->code != SummaSpirvOk) {
        return false;
    }

    *err = summa_spv__err(SummaSpirvErrUndefined, e->line, e->col, "unknown shader function '%s'", op);
    return false;
}

static bool summa_spv__compile_stmt(SpvBuilder* const b, const SpvSexp* const s, SummaSpirvError* const err) {
    if (s->kind != SpvSexpList || s->as.list.len == 0u || s->as.list.items[0].kind != SpvSexpSymbol) {
        *err = summa_spv__err(SummaSpirvErrSyntax, s->line, s->col, "expected shader statement");
        return false;
    }
    const char* const head = s->as.list.items[0].as.str;

    if (strcmp(head, "set!") == 0) {
        if (s->as.list.len != 3u || s->as.list.items[1].kind != SpvSexpSymbol) {
            *err = summa_spv__err(SummaSpirvErrSyntax, s->line, s->col, "(set! var expr) expected");
            return false;
        }
        const SpvVarDecl* target = summa_spv__find_var(b->spec, s->as.list.items[1].as.str);
        if (!target) {
            *err = summa_spv__err(SummaSpirvErrUndefined,
                                  s->as.list.items[1].line,
                                  s->as.list.items[1].col,
                                  "unknown target '%s'",
                                  s->as.list.items[1].as.str);
            return false;
        }
        if (target->kind == SpvVarInput || target->kind == SpvVarUniform || target->kind == SpvVarSampler) {
            *err = summa_spv__err(SummaSpirvErrType,
                                  s->as.list.items[1].line,
                                  s->as.list.items[1].col,
                                  "cannot assign to read-only '%s'",
                                  target->name);
            return false;
        }
        SpvExprVal rhs = {};
        if (!summa_spv__compile_expr(b, &s->as.list.items[2], &rhs, err)) {
            return false;
        }
        if (rhs.type != target->type) {
            *err = summa_spv__err(SummaSpirvErrType, s->line, s->col, "type mismatch assigning to '%s'", target->name);
            return false;
        }
        uint32_t ptr_id = 0u;
        if (!summa_spv__compile_var_ref(b, target, &ptr_id, err)) {
            return false;
        }
        const uint32_t a[] = {ptr_id, rhs.id};
        summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_STORE, 2u, a);
        return true;
    }

    if (strcmp(head, "begin") == 0) {
        for (size_t i = 1u; i < s->as.list.len; i++) {
            if (!summa_spv__compile_stmt(b, &s->as.list.items[i], err)) {
                return false;
            }
        }
        return true;
    }

    if (strcmp(head, "let") == 0) {
        if (s->as.list.len < 3u || s->as.list.items[1].kind != SpvSexpList) {
            *err = summa_spv__err(SummaSpirvErrSyntax, s->line, s->col, "invalid let statement");
            return false;
        }
        const size_t   saved_vars = b->spec->var_count;
        const SpvSexp* bindings   = &s->as.list.items[1];
        for (size_t i = 0u; i < bindings->as.list.len; i++) {
            const SpvSexp* bd = &bindings->as.list.items[i];
            if (bd->kind != SpvSexpList || bd->as.list.len != 2u || bd->as.list.items[0].kind != SpvSexpSymbol) {
                b->spec->var_count = saved_vars;
                *err               = summa_spv__err(SummaSpirvErrSyntax, bd->line, bd->col, "invalid let binding");
                return false;
            }
            SpvExprVal init = {};
            if (!summa_spv__compile_expr(b, &bd->as.list.items[1], &init, err)) {
                b->spec->var_count = saved_vars;
                return false;
            }
            const char*    name = bd->as.list.items[0].as.str;
            const uint32_t lid  = summa_spv__alloc_local(b, init.type, name);
            const uint32_t sa[] = {lid, init.id};
            summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_STORE, 2u, sa);
            SpvVarDecl* vd = summa_spv__add_var(b->spec, name, init.type, SpvVarLocal, 0u, 0u);
            if (!vd) {
                b->spec->var_count = saved_vars;
                *err               = summa_spv__err(SummaSpirvErrAlloc, bd->line, bd->col, "out of memory");
                return false;
            }
            vd->var_id = lid;
        }
        bool ok = true;
        for (size_t i = 2u; i < s->as.list.len; i++) {
            if (!summa_spv__compile_stmt(b, &s->as.list.items[i], err)) {
                ok = false;
                break;
            }
        }
        for (size_t i = saved_vars; i < b->spec->var_count; i++) {
            free(b->spec->vars[i].name);
        }
        b->spec->var_count = saved_vars;
        return ok;
    }

    if (strcmp(head, "if") == 0) {
        if (s->as.list.len < 3u || s->as.list.len > 4u) {
            *err = summa_spv__err(SummaSpirvErrSyntax, s->line, s->col, "if statement expects 2 or 3 args");
            return false;
        }
        SpvExprVal cond = {};
        if (!summa_spv__compile_expr(b, &s->as.list.items[1], &cond, err)) {
            return false;
        }
        if (cond.type != SpvValBool) {
            *err = summa_spv__err(
                SummaSpirvErrType, s->as.list.items[1].line, s->as.list.items[1].col, "if condition must be bool");
            return false;
        }
        const uint32_t then_lbl  = summa_spv__id(b);
        const uint32_t merge_lbl = summa_spv__id(b);
        const uint32_t else_lbl  = s->as.list.len == 4u ? summa_spv__id(b) : merge_lbl;

        const uint32_t sm[] = {merge_lbl, 0u};
        summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_SELECTION_MERGE, 2u, sm);
        const uint32_t bc[] = {cond.id, then_lbl, else_lbl};
        summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_BRANCH_CONDITIONAL, 3u, bc);

        summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_LABEL, 1u, &then_lbl);
        if (!summa_spv__compile_stmt(b, &s->as.list.items[2], err)) {
            return false;
        }
        summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_BRANCH, 1u, &merge_lbl);

        if (s->as.list.len == 4u) {
            summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_LABEL, 1u, &else_lbl);
            if (!summa_spv__compile_stmt(b, &s->as.list.items[3], err)) {
                return false;
            }
            summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_BRANCH, 1u, &merge_lbl);
        }

        summa_spv__emit_op(&b->fn_body_sec, SUMMA_SPV_OP_LABEL, 1u, &merge_lbl);
        return true;
    }

    *err = summa_spv__err(SummaSpirvErrSyntax, s->line, s->col, "unsupported statement '%s'", head);
    return false;
}

/* ── Top-level SPIR-V Emission ───────────────────────────────────────────── */

static SummaSpirvResult summa_spv__emit_module(SpvShaderSpec* const spec) {
    SpvBuilder b = {.spec = spec, .next_id = 1u};

    const uint32_t cap = SUMMA_SPV_CAP_SHADER;
    summa_spv__emit_op(&b.cap_sec, SUMMA_SPV_OP_CAPABILITY, 1u, &cap);

    b.glsl_ext_id       = summa_spv__id(&b);
    const size_t ext_sw = summa_spv__str_words("GLSL.std.450");
    summa_spv__wpush(&b.ext_sec, ((uint32_t)(2u + ext_sw) << 16) | SUMMA_SPV_OP_EXT_INST_IMPORT);
    summa_spv__wpush(&b.ext_sec, b.glsl_ext_id);
    summa_spv__push_str_words(&b.ext_sec, "GLSL.std.450");

    const uint32_t mm[] = {SUMMA_SPV_ADDR_LOGICAL, SUMMA_SPV_MEM_GLSL450};
    summa_spv__emit_op(&b.mem_sec, SUMMA_SPV_OP_MEMORY_MODEL, 2u, mm);

    const uint32_t main_id = summa_spv__id(&b);
    summa_spv__op_name(&b, main_id, "main");

    if (spec->stage == SpvStageFragment) {
        const uint32_t em[] = {main_id, SUMMA_SPV_EXECMODE_ORIGIN_UPPER_LEFT};
        summa_spv__emit_op(&b.em_sec, SUMMA_SPV_OP_EXECUTION_MODE, 2u, em);
    }

    const uint32_t t_void = summa_spv__type_id(&b, SpvValVoid);
    b.ty_fn_void          = summa_spv__id(&b);
    const uint32_t fnt[]  = {b.ty_fn_void, t_void};
    summa_spv__emit_op(&b.type_sec, SUMMA_SPV_OP_TYPE_FUNCTION, 2u, fnt);

    /* Ensure gl_PerVertex Block struct for vertex shader BuiltIn Position */
    if (spec->stage == SpvStageVertex) {
        const uint32_t t_v4 = summa_spv__type_id(&b, SpvValVec4);
        b.gl_per_vertex_ty  = summa_spv__id(&b);
        const uint32_t st[] = {b.gl_per_vertex_ty, t_v4};
        summa_spv__emit_op(&b.type_sec, SUMMA_SPV_OP_TYPE_STRUCT, 2u, st);
        summa_spv__mdec(&b, b.gl_per_vertex_ty, 0u, SUMMA_SPV_DEC_BUILTIN, SUMMA_SPV_BUILTIN_POSITION, true);
        summa_spv__dec(&b, b.gl_per_vertex_ty, SUMMA_SPV_DEC_BLOCK, 0u, false);
        summa_spv__op_name(&b, b.gl_per_vertex_ty, "gl_PerVertex");

        const uint32_t p_gv = summa_spv__id(&b);
        const uint32_t pt[] = {p_gv, SUMMA_SPV_SC_OUTPUT, b.gl_per_vertex_ty};
        summa_spv__emit_op(&b.type_sec, SUMMA_SPV_OP_TYPE_POINTER, 3u, pt);

        b.gl_out_var_id     = summa_spv__id(&b);
        const uint32_t gv[] = {p_gv, b.gl_out_var_id, SUMMA_SPV_SC_OUTPUT};
        summa_spv__emit_op(&b.type_sec, SUMMA_SPV_OP_VARIABLE, 3u, gv);
        summa_spv__op_name(&b, b.gl_out_var_id, "gl_out");
    }

    /* Collect Uniform Block if uniforms exist */
    if (spec->uniform_count > 0u) {
        uint32_t* member_types = (uint32_t*)malloc((1u + spec->uniform_count) * sizeof(uint32_t));
        if (!member_types) {
            summa_spv__builder_free(&b);
            return (SummaSpirvResult){
                .ok    = false,
                .error = summa_spv__err(SummaSpirvErrAlloc, 0u, 0u, "out of memory"),
            };
        }
        b.ubo_struct_ty = summa_spv__id(&b);
        member_types[0] = b.ubo_struct_ty;
        size_t m_idx    = 0u;
        for (size_t i = 0u; i < spec->var_count; i++) {
            const SpvVarDecl* v = &spec->vars[i];
            if (v->kind == SpvVarUniform) {
                member_types[1u + m_idx] = summa_spv__type_id(&b, v->type);
                summa_spv__mdec(&b, b.ubo_struct_ty, (uint32_t)m_idx, SUMMA_SPV_DEC_OFFSET, v->ubo_offset, true);
                if (v->type == SpvValMat4) {
                    summa_spv__mdec(&b, b.ubo_struct_ty, (uint32_t)m_idx, SUMMA_SPV_DEC_COLMAJOR, 0u, false);
                    summa_spv__mdec(&b, b.ubo_struct_ty, (uint32_t)m_idx, SUMMA_SPV_DEC_MATRIX_STRIDE, 16u, true);
                }
                m_idx++;
            }
        }
        summa_spv__emit_op(&b.type_sec, SUMMA_SPV_OP_TYPE_STRUCT, 1u + spec->uniform_count, member_types);
        free(member_types);

        summa_spv__dec(&b, b.ubo_struct_ty, SUMMA_SPV_DEC_BLOCK, 0u, false);
        summa_spv__op_name(&b, b.ubo_struct_ty, "Uniforms");

        const uint32_t p_ubo = summa_spv__id(&b);
        const uint32_t pt[]  = {p_ubo, SUMMA_SPV_SC_UNIFORM, b.ubo_struct_ty};
        summa_spv__emit_op(&b.type_sec, SUMMA_SPV_OP_TYPE_POINTER, 3u, pt);

        b.ubo_var_id        = summa_spv__id(&b);
        const uint32_t uv[] = {p_ubo, b.ubo_var_id, SUMMA_SPV_SC_UNIFORM};
        summa_spv__emit_op(&b.type_sec, SUMMA_SPV_OP_VARIABLE, 3u, uv);
        summa_spv__op_name(&b, b.ubo_var_id, "ubo");

        /* SDL3 GPU SPIR-V uniform set convention: 1 for vertex, 3 for fragment */
        const uint32_t desc_set = spec->stage == SpvStageVertex ? 1u : 3u;
        summa_spv__dec(&b, b.ubo_var_id, SUMMA_SPV_DEC_DESCRIPTOR_SET, desc_set, true);
        summa_spv__dec(&b, b.ubo_var_id, SUMMA_SPV_DEC_BINDING, 0u, true);
    }

    /* Emit Sampler (OpTypeImage / OpTypeSampledImage) variables if samplers exist */
    if (spec->sampler_count > 0u) {
        const uint32_t tf    = summa_spv__type_id(&b, SpvValFloat);
        b.ty_image_2d        = summa_spv__id(&b);
        const uint32_t img[] = {b.ty_image_2d, tf, 1u, 0u, 0u, 0u, 1u, 0u};
        summa_spv__emit_op(&b.type_sec, SUMMA_SPV_OP_TYPE_IMAGE, 8u, img);

        b.ty_sampled_image  = summa_spv__id(&b);
        const uint32_t si[] = {b.ty_sampled_image, b.ty_image_2d};
        summa_spv__emit_op(&b.type_sec, SUMMA_SPV_OP_TYPE_SAMPLED_IMAGE, 2u, si);

        b.ty_ptr_sampled_image = summa_spv__id(&b);
        const uint32_t psi[]   = {b.ty_ptr_sampled_image, SUMMA_SPV_SC_UNIFORM_CONSTANT, b.ty_sampled_image};
        summa_spv__emit_op(&b.type_sec, SUMMA_SPV_OP_TYPE_POINTER, 3u, psi);

        const uint32_t desc_set = spec->stage == SpvStageVertex ? 0u : 2u;
        for (size_t i = 0u; i < spec->var_count; i++) {
            SpvVarDecl* v = &spec->vars[i];
            if (v->kind == SpvVarSampler) {
                v->var_id           = summa_spv__id(&b);
                const uint32_t va[] = {b.ty_ptr_sampled_image, v->var_id, SUMMA_SPV_SC_UNIFORM_CONSTANT};
                summa_spv__emit_op(&b.type_sec, SUMMA_SPV_OP_VARIABLE, 3u, va);
                summa_spv__dec(&b, v->var_id, SUMMA_SPV_DEC_DESCRIPTOR_SET, desc_set, true);
                summa_spv__dec(&b, v->var_id, SUMMA_SPV_DEC_BINDING, v->location, true);
                summa_spv__op_name(&b, v->var_id, v->name);
            }
        }
    }

    /* Emit Input and Output global variables and record EntryPoint interface list */
    SummaSpvWordBuf iface = {};
    if (spec->stage == SpvStageVertex) {
        summa_spv__wpush(&iface, b.gl_out_var_id);
    }
    for (size_t i = 0u; i < spec->var_count; i++) {
        SpvVarDecl* v = &spec->vars[i];
        if (v->kind == SpvVarInput || v->kind == SpvVarOutput) {
            const uint32_t sc   = v->kind == SpvVarInput ? SUMMA_SPV_SC_INPUT : SUMMA_SPV_SC_OUTPUT;
            const uint32_t pty  = summa_spv__ptr_type(&b, sc, v->type);
            v->var_id           = summa_spv__id(&b);
            const uint32_t va[] = {pty, v->var_id, sc};
            summa_spv__emit_op(&b.type_sec, SUMMA_SPV_OP_VARIABLE, 3u, va);
            summa_spv__dec(&b, v->var_id, SUMMA_SPV_DEC_LOCATION, v->location, true);
            summa_spv__op_name(&b, v->var_id, v->name);
            summa_spv__wpush(&iface, v->var_id);
        }
    }

    /* EntryPoint instruction */
    const size_t ep_sw = summa_spv__str_words("main");
    summa_spv__wpush(&b.ep_sec, ((uint32_t)(3u + ep_sw + iface.len) << 16) | SUMMA_SPV_OP_ENTRY_POINT);
    summa_spv__wpush(&b.ep_sec, spec->stage == SpvStageVertex ? SUMMA_SPV_EXEC_VERTEX : SUMMA_SPV_EXEC_FRAGMENT);
    summa_spv__wpush(&b.ep_sec, main_id);
    summa_spv__push_str_words(&b.ep_sec, "main");
    summa_spv__wappend(&b.ep_sec, &iface);
    free(iface.data);

    /* Compile body statements */
    SummaSpirvError err = {.code = SummaSpirvOk};
    for (size_t i = 0u; i < spec->body_len; i++) {
        if (!summa_spv__compile_stmt(&b, &spec->body[i], &err)) {
            summa_spv__builder_free(&b);
            return (SummaSpirvResult){.ok = false, .error = err};
        }
    }

    /* Assemble final SPIR-V binary word stream */
    SummaSpvWordBuf out = {};
    summa_spv__wpush(&out, SUMMA_SPV_MAGIC);
    summa_spv__wpush(&out, SUMMA_SPV_VERSION_1_3);
    summa_spv__wpush(&out, 0u);
    summa_spv__wpush(&out, b.next_id);
    summa_spv__wpush(&out, 0u);

    summa_spv__wappend(&out, &b.cap_sec);
    summa_spv__wappend(&out, &b.ext_sec);
    summa_spv__wappend(&out, &b.mem_sec);
    summa_spv__wappend(&out, &b.ep_sec);
    summa_spv__wappend(&out, &b.em_sec);
    summa_spv__wappend(&out, &b.dbg_sec);
    summa_spv__wappend(&out, &b.dec_sec);
    summa_spv__wappend(&out, &b.type_sec);

    /* Function: OpFunction -> OpLabel -> local Function OpVariables -> body -> OpReturn -> OpFunctionEnd */
    const uint32_t fn_args[] = {t_void, main_id, 0u, b.ty_fn_void};
    summa_spv__emit_op(&out, SUMMA_SPV_OP_FUNCTION, 4u, fn_args);
    const uint32_t entry_lbl = summa_spv__id(&b);
    /* Update bound in header to include entry_lbl */
    out.data[3] = b.next_id;
    summa_spv__emit_op(&out, SUMMA_SPV_OP_LABEL, 1u, &entry_lbl);
    summa_spv__wappend(&out, &b.fn_vars_sec);
    summa_spv__wappend(&out, &b.fn_body_sec);
    summa_spv__emit_op(&out, SUMMA_SPV_OP_RETURN, 0u, nullptr);
    summa_spv__emit_op(&out, SUMMA_SPV_OP_FUNCTION_END, 0u, nullptr);

    summa_spv__builder_free(&b);
    return (SummaSpirvResult){
        .ok         = true,
        .words      = out.data,
        .word_count = out.len,
        .error      = {.code = SummaSpirvOk},
    };
}

/* ── MSL Codegen (from same typed AST/spec) ──────────────────────────────── */

static const char* summa_spv__msl_type_name(const SpvValType t) {
    switch (t) {
    case SpvValBool:
        return "bool";
    case SpvValInt:
        return "int";
    case SpvValFloat:
        return "float";
    case SpvValVec2:
        return "float2";
    case SpvValVec3:
        return "float3";
    case SpvValVec4:
        return "float4";
    case SpvValMat4:
        return "float4x4";
    case SpvValVoid:
        return "void";
    }
    return "void";
}

static void summa_spv__msl_ident(SummaSpvStrBuf* const out, const char* const name) {
    for (size_t i = 0u; name[i] != '\0'; i++) {
        const char ch = name[i] == '-' ? '_' : name[i];
        summa_spv__sappend(out, &ch, 1u);
    }
}

static bool summa_spv__msl_expr(SpvShaderSpec* const   spec,
                                const SpvSexp* const   e,
                                SummaSpvStrBuf* const  out,
                                SpvValType* const      out_type,
                                SummaSpirvError* const err);

static bool summa_spv__msl_stmt(SpvShaderSpec* const   spec,
                                const SpvSexp* const   s,
                                SummaSpvStrBuf* const  out,
                                const size_t           indent,
                                SummaSpirvError* const err);

static void summa_spv__msl_indent(SummaSpvStrBuf* const out, const size_t indent) {
    for (size_t i = 0u; i < indent; i++) {
        summa_spv__sappend(out, "    ", 4u);
    }
}

static bool summa_spv__msl_expr(SpvShaderSpec* const   spec,
                                const SpvSexp* const   e,
                                SummaSpvStrBuf* const  out,
                                SpvValType* const      out_type,
                                SummaSpirvError* const err) {
    if (e->kind == SpvSexpBool) {
        summa_spv__sprintf(out, "%s", e->as.b ? "true" : "false");
        *out_type = SpvValBool;
        return true;
    }
    if (e->kind == SpvSexpInt) {
        summa_spv__sprintf(out, "%" PRId64, e->as.i);
        *out_type = SpvValInt;
        return true;
    }
    if (e->kind == SpvSexpFloat) {
        char buf[64];
        snprintf(buf, sizeof(buf), "%.9g", e->as.f);
        if (!strchr(buf, '.') && !strchr(buf, 'e') && !strchr(buf, 'E')) {
            strncat(buf, ".0", sizeof(buf) - strlen(buf) - 1u);
        }
        summa_spv__sprintf(out, "%sf", buf);
        *out_type = SpvValFloat;
        return true;
    }
    if (e->kind == SpvSexpSymbol) {
        const SpvVarDecl* v = summa_spv__find_var(spec, e->as.str);
        if (!v) {
            *err = summa_spv__err(SummaSpirvErrUndefined, e->line, e->col, "unbound shader symbol '%s'", e->as.str);
            return false;
        }
        if (v->kind == SpvVarInput) {
            summa_spv__sprintf(out, "in.");
        } else if (v->kind == SpvVarUniform) {
            summa_spv__sprintf(out, "u.");
        } else if (v->kind == SpvVarSampler) {
            *err = summa_spv__err(SummaSpirvErrType, e->line, e->col, "cannot read sampler '%s' directly", v->name);
            return false;
        } else if (v->kind != SpvVarLocal) {
            *err = summa_spv__err(SummaSpirvErrType, e->line, e->col, "cannot read output '%s'", v->name);
            return false;
        }
        summa_spv__msl_ident(out, v->name);
        *out_type = v->type;
        return true;
    }
    if (e->kind != SpvSexpList || e->as.list.len == 0u || e->as.list.items[0].kind != SpvSexpSymbol) {
        *err = summa_spv__err(SummaSpirvErrSyntax, e->line, e->col, "expected shader expression");
        return false;
    }
    const char* const op = e->as.list.items[0].as.str;

    if (op[0] == '.' && op[1] != '\0') {
        if (e->as.list.len != 2u) {
            *err = summa_spv__err(SummaSpirvErrSyntax, e->line, e->col, "swizzle '%s' expects 1 argument", op);
            return false;
        }
        SpvValType vt = SpvValVoid;
        summa_spv__sprintf(out, "(");
        if (!summa_spv__msl_expr(spec, &e->as.list.items[1], out, &vt, err)) {
            return false;
        }
        summa_spv__sprintf(out, ")%s", op);
        const size_t swlen = strlen(op + 1u);
        *out_type          = summa_spv__vec_of_len((uint32_t)swlen);
        return true;
    }

    if (strcmp(op, "vec2") == 0 || strcmp(op, "vec3") == 0 || strcmp(op, "vec4") == 0) {
        const uint32_t dim = (uint32_t)(op[3] - '0');
        summa_spv__sprintf(out, "float%u(", dim);
        for (size_t i = 1u; i < e->as.list.len; i++) {
            if (i > 1u) {
                summa_spv__sprintf(out, ", ");
            }
            SpvValType at = SpvValVoid;
            if (!summa_spv__msl_expr(spec, &e->as.list.items[i], out, &at, err)) {
                return false;
            }
        }
        summa_spv__sprintf(out, ")");
        *out_type = summa_spv__vec_of_len(dim);
        return true;
    }

    if (strcmp(op, "sample") == 0) {
        if (spec->stage != SpvStageFragment) {
            *err = summa_spv__err(SummaSpirvErrType, e->line, e->col, "'sample' is only valid in :fragment shaders");
            return false;
        }
        if (e->as.list.len != 3u || e->as.list.items[1].kind != SpvSexpSymbol) {
            *err = summa_spv__err(SummaSpirvErrSyntax, e->line, e->col, "sample expects (sample sampler uv)");
            return false;
        }
        const SpvVarDecl* sv = summa_spv__find_var(spec, e->as.list.items[1].as.str);
        if (!sv || sv->kind != SpvVarSampler) {
            *err = summa_spv__err(SummaSpirvErrUndefined,
                                  e->as.list.items[1].line,
                                  e->as.list.items[1].col,
                                  "unknown sampler '%s'",
                                  e->as.list.items[1].as.str);
            return false;
        }
        SummaSpvStrBuf uv_s = {};
        SpvValType     uv_t = SpvValVoid;
        if (!summa_spv__msl_expr(spec, &e->as.list.items[2], &uv_s, &uv_t, err)) {
            free(uv_s.data);
            return false;
        }
        if (uv_t != SpvValVec2) {
            free(uv_s.data);
            *err = summa_spv__err(
                SummaSpirvErrType, e->as.list.items[2].line, e->as.list.items[2].col, "sample uv must be vec2");
            return false;
        }
        summa_spv__msl_ident(out, sv->name);
        summa_spv__sprintf(out, ".sample(");
        summa_spv__msl_ident(out, sv->name);
        summa_spv__sprintf(out, "_smp, %s)", uv_s.data);
        free(uv_s.data);
        *out_type = SpvValVec4;
        return true;
    }

    if (strcmp(op, "if") == 0) {
        if (e->as.list.len != 4u) {
            *err = summa_spv__err(SummaSpirvErrSyntax, e->line, e->col, "if expects 3 arguments");
            return false;
        }
        SpvValType ct = SpvValVoid, tt = SpvValVoid, et = SpvValVoid;
        summa_spv__sprintf(out, "(");
        if (!summa_spv__msl_expr(spec, &e->as.list.items[1], out, &ct, err)) {
            return false;
        }
        summa_spv__sprintf(out, " ? ");
        if (!summa_spv__msl_expr(spec, &e->as.list.items[2], out, &tt, err)) {
            return false;
        }
        summa_spv__sprintf(out, " : ");
        if (!summa_spv__msl_expr(spec, &e->as.list.items[3], out, &et, err)) {
            return false;
        }
        summa_spv__sprintf(out, ")");
        *out_type = tt;
        return true;
    }

    if (strcmp(op, "let") == 0) {
        /* Emit immediately-invoked C++14 lambda for expression-position let */
        if (e->as.list.len < 3u || e->as.list.items[1].kind != SpvSexpList) {
            *err = summa_spv__err(SummaSpirvErrSyntax, e->line, e->col, "invalid let form");
            return false;
        }
        const size_t saved_vars = spec->var_count;
        summa_spv__sprintf(out, "([&]() {\n");
        const SpvSexp* bindings = &e->as.list.items[1];
        for (size_t i = 0u; i < bindings->as.list.len; i++) {
            const SpvSexp* bd = &bindings->as.list.items[i];
            if (bd->kind != SpvSexpList || bd->as.list.len != 2u || bd->as.list.items[0].kind != SpvSexpSymbol) {
                spec->var_count = saved_vars;
                *err            = summa_spv__err(SummaSpirvErrSyntax, bd->line, bd->col, "invalid let binding");
                return false;
            }
            SpvValType     vt  = SpvValVoid;
            SummaSpvStrBuf rhs = {};
            if (!summa_spv__msl_expr(spec, &bd->as.list.items[1], &rhs, &vt, err)) {
                free(rhs.data);
                spec->var_count = saved_vars;
                return false;
            }
            const char* name = bd->as.list.items[0].as.str;
            summa_spv__sprintf(out, "        %s ", summa_spv__msl_type_name(vt));
            summa_spv__msl_ident(out, name);
            summa_spv__sprintf(out, " = %s;\n", rhs.data);
            free(rhs.data);
            if (!summa_spv__add_var(spec, name, vt, SpvVarLocal, 0u, 0u)) {
                spec->var_count = saved_vars;
                *err            = summa_spv__err(SummaSpirvErrAlloc, bd->line, bd->col, "out of memory");
                return false;
            }
        }
        for (size_t i = 2u; i + 1u < e->as.list.len; i++) {
            if (!summa_spv__msl_stmt(spec, &e->as.list.items[i], out, 2u, err)) {
                spec->var_count = saved_vars;
                return false;
            }
        }
        SpvValType     rt       = SpvValVoid;
        SummaSpvStrBuf ret_expr = {};
        const bool     ok = summa_spv__msl_expr(spec, &e->as.list.items[e->as.list.len - 1u], &ret_expr, &rt, err);
        if (ok) {
            summa_spv__sprintf(out, "        return %s;\n    }())", ret_expr.data);
        }
        free(ret_expr.data);
        for (size_t i = saved_vars; i < spec->var_count; i++) {
            free(spec->vars[i].name);
        }
        spec->var_count = saved_vars;
        *out_type       = rt;
        return ok;
    }

    if (strcmp(op, "-") == 0 && e->as.list.len == 2u) {
        summa_spv__sprintf(out, "(-");
        if (!summa_spv__msl_expr(spec, &e->as.list.items[1], out, out_type, err)) {
            return false;
        }
        summa_spv__sprintf(out, ")");
        return true;
    }
    if (strcmp(op, "not") == 0 && e->as.list.len == 2u) {
        summa_spv__sprintf(out, "(!");
        if (!summa_spv__msl_expr(spec, &e->as.list.items[1], out, out_type, err)) {
            return false;
        }
        summa_spv__sprintf(out, ")");
        *out_type = SpvValBool;
        return true;
    }

    if (strcmp(op, "+") == 0 || strcmp(op, "-") == 0 || strcmp(op, "*") == 0 || strcmp(op, "/") == 0) {
        summa_spv__sprintf(out, "(");
        SpvValType lhs_t = SpvValVoid;
        for (size_t i = 1u; i < e->as.list.len; i++) {
            if (i > 1u) {
                summa_spv__sprintf(out, " %s ", op);
            }
            SpvValType bt = SpvValVoid;
            if (!summa_spv__msl_expr(spec, &e->as.list.items[i], out, &bt, err)) {
                return false;
            }
            if (i == 1u) {
                lhs_t = bt;
            } else if (strcmp(op, "*") == 0 && lhs_t == SpvValMat4 && bt == SpvValVec4) {
                lhs_t = SpvValVec4;
            } else if (summa_spv__is_vec(bt) && lhs_t == SpvValFloat) {
                lhs_t = bt;
            }
        }
        summa_spv__sprintf(out, ")");
        *out_type = lhs_t;
        return true;
    }

    if (strcmp(op, "<") == 0 || strcmp(op, "<=") == 0 || strcmp(op, ">") == 0 || strcmp(op, ">=") == 0 ||
        strcmp(op, "=") == 0 || strcmp(op, "and") == 0 || strcmp(op, "or") == 0) {
        const char* mop =
            strcmp(op, "=") == 0 ? "==" : (strcmp(op, "and") == 0 ? "&&" : (strcmp(op, "or") == 0 ? "||" : op));
        SpvValType lt = SpvValVoid, rt = SpvValVoid;
        summa_spv__sprintf(out, "(");
        if (!summa_spv__msl_expr(spec, &e->as.list.items[1], out, &lt, err)) {
            return false;
        }
        summa_spv__sprintf(out, " %s ", mop);
        if (!summa_spv__msl_expr(spec, &e->as.list.items[2], out, &rt, err)) {
            return false;
        }
        summa_spv__sprintf(out, ")");
        *out_type = SpvValBool;
        return true;
    }

    /* Builtin math functions (same names in Metal!) */
    const char* mfn        = op;
    bool        scalar_res = false;
    if (strcmp(op, "length") == 0 || strcmp(op, "distance") == 0 || strcmp(op, "dot") == 0) {
        scalar_res = true;
    }
    summa_spv__sprintf(out, "%s(", mfn);
    SpvValType first_t = SpvValFloat;
    for (size_t i = 1u; i < e->as.list.len; i++) {
        if (i > 1u) {
            summa_spv__sprintf(out, ", ");
        }
        SpvValType at = SpvValVoid;
        if (!summa_spv__msl_expr(spec, &e->as.list.items[i], out, &at, err)) {
            return false;
        }
        if (summa_spv__is_vec(at)) {
            first_t = at;
        }
    }
    summa_spv__sprintf(out, ")");
    *out_type = scalar_res ? SpvValFloat : first_t;
    return true;
}

static bool summa_spv__msl_stmt(SpvShaderSpec* const   spec,
                                const SpvSexp* const   s,
                                SummaSpvStrBuf* const  out,
                                const size_t           indent,
                                SummaSpirvError* const err) {
    if (s->kind != SpvSexpList || s->as.list.len == 0u || s->as.list.items[0].kind != SpvSexpSymbol) {
        *err = summa_spv__err(SummaSpirvErrSyntax, s->line, s->col, "expected shader statement");
        return false;
    }
    const char* const head = s->as.list.items[0].as.str;

    if (strcmp(head, "set!") == 0) {
        const SpvVarDecl* target = summa_spv__find_var(spec, s->as.list.items[1].as.str);
        if (!target) {
            *err = summa_spv__err(SummaSpirvErrUndefined, s->line, s->col, "unknown target");
            return false;
        }
        SummaSpvStrBuf rhs = {};
        SpvValType     rt  = SpvValVoid;
        if (!summa_spv__msl_expr(spec, &s->as.list.items[2], &rhs, &rt, err)) {
            free(rhs.data);
            return false;
        }
        summa_spv__msl_indent(out, indent);
        if (target->kind == SpvVarOutput || target->kind == SpvVarBuiltinPos) {
            summa_spv__sprintf(out, "out.");
        }
        summa_spv__msl_ident(out, target->name);
        summa_spv__sprintf(out, " = %s;\n", rhs.data);
        free(rhs.data);
        return true;
    }

    if (strcmp(head, "begin") == 0) {
        for (size_t i = 1u; i < s->as.list.len; i++) {
            if (!summa_spv__msl_stmt(spec, &s->as.list.items[i], out, indent, err)) {
                return false;
            }
        }
        return true;
    }

    if (strcmp(head, "let") == 0) {
        const size_t saved_vars = spec->var_count;
        summa_spv__msl_indent(out, indent);
        summa_spv__sprintf(out, "{\n");
        const SpvSexp* bindings = &s->as.list.items[1];
        for (size_t i = 0u; i < bindings->as.list.len; i++) {
            const SpvSexp* bd  = &bindings->as.list.items[i];
            SummaSpvStrBuf rhs = {};
            SpvValType     vt  = SpvValVoid;
            if (!summa_spv__msl_expr(spec, &bd->as.list.items[1], &rhs, &vt, err)) {
                free(rhs.data);
                spec->var_count = saved_vars;
                return false;
            }
            const char* name = bd->as.list.items[0].as.str;
            summa_spv__msl_indent(out, indent + 1u);
            summa_spv__sprintf(out, "%s ", summa_spv__msl_type_name(vt));
            summa_spv__msl_ident(out, name);
            summa_spv__sprintf(out, " = %s;\n", rhs.data);
            free(rhs.data);
            summa_spv__add_var(spec, name, vt, SpvVarLocal, 0u, 0u);
        }
        bool ok = true;
        for (size_t i = 2u; i < s->as.list.len; i++) {
            if (!summa_spv__msl_stmt(spec, &s->as.list.items[i], out, indent + 1u, err)) {
                ok = false;
                break;
            }
        }
        for (size_t i = saved_vars; i < spec->var_count; i++) {
            free(spec->vars[i].name);
        }
        spec->var_count = saved_vars;
        summa_spv__msl_indent(out, indent);
        summa_spv__sprintf(out, "}\n");
        return ok;
    }

    if (strcmp(head, "if") == 0) {
        SummaSpvStrBuf cond = {};
        SpvValType     ct   = SpvValVoid;
        if (!summa_spv__msl_expr(spec, &s->as.list.items[1], &cond, &ct, err)) {
            free(cond.data);
            return false;
        }
        summa_spv__msl_indent(out, indent);
        summa_spv__sprintf(out, "if (%s) {\n", cond.data);
        free(cond.data);
        if (!summa_spv__msl_stmt(spec, &s->as.list.items[2], out, indent + 1u, err)) {
            return false;
        }
        summa_spv__msl_indent(out, indent);
        if (s->as.list.len == 4u) {
            summa_spv__sprintf(out, "} else {\n");
            if (!summa_spv__msl_stmt(spec, &s->as.list.items[3], out, indent + 1u, err)) {
                return false;
            }
            summa_spv__msl_indent(out, indent);
        }
        summa_spv__sprintf(out, "}\n");
        return true;
    }

    *err = summa_spv__err(SummaSpirvErrSyntax, s->line, s->col, "unsupported statement '%s'", head);
    return false;
}

static SummaSpirvTextResult summa_spv__emit_msl(SpvShaderSpec* const spec) {
    SummaSpvStrBuf msl = {};
    summa_spv__sprintf(&msl, "#include <metal_stdlib>\nusing namespace metal;\n\n");

    if (spec->uniform_count > 0u) {
        summa_spv__sprintf(&msl, "struct Uniforms {\n");
        uint32_t offset_cursor = 0u;
        size_t   pad_idx       = 0u;
        for (size_t i = 0u; i < spec->var_count; i++) {
            const SpvVarDecl* v = &spec->vars[i];
            if (v->kind == SpvVarUniform) {
                if (v->ubo_offset > offset_cursor) {
                    const uint32_t gap = v->ubo_offset - offset_cursor;
                    summa_spv__sprintf(&msl, "    uint8_t _pad%zu[%u];\n", pad_idx++, gap);
                }
                summa_spv__sprintf(&msl, "    %s ", summa_spv__msl_type_name(v->type));
                summa_spv__msl_ident(&msl, v->name);
                summa_spv__sprintf(&msl, ";\n");
                offset_cursor = v->ubo_offset + summa_spv__std140_size(v->type);
            }
        }
        summa_spv__sprintf(&msl, "};\n\n");
    }

    bool has_in = false;
    for (size_t i = 0u; i < spec->var_count; i++) {
        if (spec->vars[i].kind == SpvVarInput) {
            has_in = true;
            break;
        }
    }
    const char* const in_struct  = spec->stage == SpvStageVertex ? "VertexIn" : "FragmentIn";
    const char* const out_struct = spec->stage == SpvStageVertex ? "VertexOut" : "FragmentOut";

    if (has_in) {
        summa_spv__sprintf(&msl, "struct %s {\n", in_struct);
        for (size_t i = 0u; i < spec->var_count; i++) {
            const SpvVarDecl* v = &spec->vars[i];
            if (v->kind == SpvVarInput) {
                summa_spv__sprintf(&msl, "    %s ", summa_spv__msl_type_name(v->type));
                summa_spv__msl_ident(&msl, v->name);
                if (spec->stage == SpvStageVertex) {
                    summa_spv__sprintf(&msl, " [[attribute(%u)]];\n", v->location);
                } else {
                    summa_spv__sprintf(&msl, " [[user(locn%u)]];\n", v->location);
                }
            }
        }
        summa_spv__sprintf(&msl, "};\n\n");
    }

    summa_spv__sprintf(&msl, "struct %s {\n", out_struct);
    for (size_t i = 0u; i < spec->var_count; i++) {
        const SpvVarDecl* v = &spec->vars[i];
        if (v->kind == SpvVarBuiltinPos) {
            summa_spv__sprintf(&msl, "    float4 gl_position [[position]];\n");
        } else if (v->kind == SpvVarOutput) {
            summa_spv__sprintf(&msl, "    %s ", summa_spv__msl_type_name(v->type));
            summa_spv__msl_ident(&msl, v->name);
            if (spec->stage == SpvStageVertex) {
                summa_spv__sprintf(&msl, " [[user(locn%u)]];\n", v->location);
            } else {
                summa_spv__sprintf(&msl, " [[color(%u)]];\n", v->location);
            }
        }
    }
    summa_spv__sprintf(&msl, "};\n\n");

    summa_spv__sprintf(&msl, "%s %s main0(", spec->stage == SpvStageVertex ? "vertex" : "fragment", out_struct);
    bool first_param = true;
    if (has_in) {
        summa_spv__sprintf(&msl, "%s in [[stage_in]]", in_struct);
        first_param = false;
    }
    if (spec->uniform_count > 0u) {
        if (!first_param) {
            summa_spv__sprintf(&msl, ", ");
        }
        summa_spv__sprintf(&msl, "constant Uniforms& u [[buffer(0)]]");
        first_param = false;
    }
    for (size_t i = 0u; i < spec->var_count; i++) {
        const SpvVarDecl* v = &spec->vars[i];
        if (v->kind == SpvVarSampler) {
            if (!first_param) {
                summa_spv__sprintf(&msl, ", ");
            }
            summa_spv__sprintf(&msl, "texture2d<float> ");
            summa_spv__msl_ident(&msl, v->name);
            summa_spv__sprintf(&msl, " [[texture(%u)]], sampler ", v->location);
            summa_spv__msl_ident(&msl, v->name);
            summa_spv__sprintf(&msl, "_smp [[sampler(%u)]]", v->location);
            first_param = false;
        }
    }
    summa_spv__sprintf(&msl, ") {\n    %s out = {};\n", out_struct);

    SummaSpirvError err = {.code = SummaSpirvOk};
    for (size_t i = 0u; i < spec->body_len; i++) {
        if (!summa_spv__msl_stmt(spec, &spec->body[i], &msl, 1u, &err)) {
            free(msl.data);
            return (SummaSpirvTextResult){.ok = false, .error = err};
        }
    }
    summa_spv__sprintf(&msl, "    return out;\n}\n");

    return (SummaSpirvTextResult){
        .ok     = true,
        .source = msl.data,
        .len    = msl.len,
        .error  = {.code = SummaSpirvOk},
    };
}

/* ── Public API Entry Points & Validator ─────────────────────────────────── */

static bool summa_spv__parse_source(const char* const      source,
                                    const size_t           len,
                                    SpvSexp* const         root,
                                    SpvShaderSpec* const   spec,
                                    SummaSpirvError* const err) {
    if (!source) {
        *err = summa_spv__err(SummaSpirvErrInvalidArg, 0u, 0u, "null shader source");
        return false;
    }
    SpvReader reader = {.src = source, .len = len, .pos = 0u, .line = 1u, .col = 1u};
    if (!summa_spv__parse_sexp(&reader, root, 0u, err)) {
        return false;
    }
    summa_spv__skip_ws(&reader);
    if (reader.pos < reader.len) {
        summa_spv__sexp_free(root);
        *err = summa_spv__err(SummaSpirvErrSyntax, reader.line, reader.col, "trailing forms after shader");
        return false;
    }
    if (!summa_spv__parse_spec(root, spec, err)) {
        summa_spv__sexp_free(root);
        summa_spv__spec_free(spec);
        return false;
    }
    return true;
}

SummaSpirvResult summa_spirv_compile_len(const char* const source, const size_t len) {
    SpvSexp         root = {};
    SpvShaderSpec   spec = {};
    SummaSpirvError err  = {};
    if (!summa_spv__parse_source(source, len, &root, &spec, &err)) {
        return (SummaSpirvResult){.ok = false, .error = err};
    }
    SummaSpirvResult res = summa_spv__emit_module(&spec);
    summa_spv__sexp_free(&root);
    summa_spv__spec_free(&spec);
    return res;
}

SummaSpirvResult summa_spirv_compile(const char* const source) {
    if (!source) {
        return (SummaSpirvResult){
            .ok    = false,
            .error = summa_spv__err(SummaSpirvErrInvalidArg, 0u, 0u, "null shader source"),
        };
    }
    return summa_spirv_compile_len(source, strlen(source));
}

void summa_spirv_free(SummaSpirvResult* const res) {
    if (!res) {
        return;
    }
    free(res->words);
    res->words      = nullptr;
    res->word_count = 0u;
    res->ok         = false;
}

SummaSpirvTextResult summa_spirv_compile_msl_len(const char* const source, const size_t len) {
    SpvSexp         root = {};
    SpvShaderSpec   spec = {};
    SummaSpirvError err  = {};
    if (!summa_spv__parse_source(source, len, &root, &spec, &err)) {
        return (SummaSpirvTextResult){.ok = false, .error = err};
    }
    /* Validate SPIR-V typing first so MSL emission shares identical strictness */
    SummaSpirvResult spv = summa_spv__emit_module(&spec);
    if (!spv.ok) {
        summa_spv__sexp_free(&root);
        summa_spv__spec_free(&spec);
        return (SummaSpirvTextResult){.ok = false, .error = spv.error};
    }
    summa_spirv_free(&spv);
    SummaSpirvTextResult res = summa_spv__emit_msl(&spec);
    summa_spv__sexp_free(&root);
    summa_spv__spec_free(&spec);
    return res;
}

SummaSpirvTextResult summa_spirv_compile_msl(const char* const source) {
    if (!source) {
        return (SummaSpirvTextResult){
            .ok    = false,
            .error = summa_spv__err(SummaSpirvErrInvalidArg, 0u, 0u, "null shader source"),
        };
    }
    return summa_spirv_compile_msl_len(source, strlen(source));
}

void summa_spirv_text_free(SummaSpirvTextResult* const res) {
    if (!res) {
        return;
    }
    free(res->source);
    res->source = nullptr;
    res->len    = 0u;
    res->ok     = false;
}

bool summa_spirv_validate(const uint32_t* const words, const size_t word_count, SummaSpirvError* const out_err) {
    if (!words || word_count < 5u) {
        if (out_err) {
            *out_err = summa_spv__err(SummaSpirvErrInvalidFormat, 0u, 0u, "SPIR-V binary too short");
        }
        return false;
    }
    if (words[0] != SUMMA_SPV_MAGIC) {
        if (out_err) {
            *out_err = summa_spv__err(SummaSpirvErrInvalidFormat, 0u, 0u, "bad SPIR-V magic");
        }
        return false;
    }
    if (words[1] < 0x00010000u || words[3] == 0u || words[4] != 0u) {
        if (out_err) {
            *out_err = summa_spv__err(SummaSpirvErrInvalidFormat, 0u, 0u, "invalid SPIR-V header");
        }
        return false;
    }
    const uint32_t bound    = words[3];
    size_t         pos      = 5u;
    bool           seen_cap = false;
    bool           seen_mem = false;
    bool           seen_ep  = false;
    bool           in_func  = false;
    while (pos < word_count) {
        const uint32_t hdr = words[pos];
        const uint16_t wc  = (uint16_t)(hdr >> 16);
        const uint16_t op  = (uint16_t)(hdr & 0xFFFFu);
        if (wc == 0u || pos + wc > word_count) {
            if (out_err) {
                *out_err = summa_spv__err(SummaSpirvErrInvalidFormat, pos, 0u, "truncated SPIR-V instruction");
            }
            return false;
        }
        if (op == SUMMA_SPV_OP_CAPABILITY) {
            seen_cap = true;
        } else if (op == SUMMA_SPV_OP_MEMORY_MODEL) {
            seen_mem = true;
        } else if (op == SUMMA_SPV_OP_ENTRY_POINT) {
            seen_ep = true;
        } else if (op == SUMMA_SPV_OP_FUNCTION) {
            if (in_func) {
                if (out_err) {
                    *out_err = summa_spv__err(SummaSpirvErrInvalidFormat, pos, 0u, "nested OpFunction");
                }
                return false;
            }
            in_func = true;
            if (wc < 5u || words[pos + 2u] == 0u || words[pos + 2u] >= bound) {
                if (out_err) {
                    *out_err = summa_spv__err(SummaSpirvErrInvalidFormat, pos, 0u, "invalid OpFunction");
                }
                return false;
            }
        } else if (op == SUMMA_SPV_OP_FUNCTION_END) {
            if (!in_func) {
                if (out_err) {
                    *out_err = summa_spv__err(SummaSpirvErrInvalidFormat, pos, 0u, "stray OpFunctionEnd");
                }
                return false;
            }
            in_func = false;
        }
        pos += wc;
    }
    if (!seen_cap || !seen_mem || !seen_ep || in_func) {
        if (out_err) {
            *out_err = summa_spv__err(SummaSpirvErrInvalidFormat, pos, 0u, "incomplete SPIR-V module sections");
        }
        return false;
    }
    return true;
}

#endif /* SUMMA_SPIRV_IMPLEMENTATION_ONCE */
#endif /* SUMMA_SPIRV_IMPLEMENTATION */
