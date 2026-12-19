#ifndef SUMMA_BLOOM_SCHEME_H
#define SUMMA_BLOOM_SCHEME_H

/*
 * summa/bloom/bloom_scheme.h — (summa bloom) R7RS Scheme bindings.
 *
 * Exposes:
 *   make-bloom, bloom-add!, bloom-contains?, bloom-estimate-count,
 *   bloom-fill-ratio, bloom-union!, bloom-intersect!,
 *   bloom->bytevector, bytevector->bloom, bloom-free!,
 *   make-counting-bloom, counting-bloom-add!, counting-bloom-remove!,
 *   counting-bloom-contains?, counting-bloom-free!,
 *   make-hll, hll-add!, hll-count, hll-merge!,
 *   hll->bytevector, bytevector->hll, hll-free!,
 *   make-cms, cms-add!, cms-query, cms-merge!, cms-free!
 *
 * Zero external dependencies. C23.
 * Define SUMMA_BLOOM_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_BLOOM_SCHEME_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
#include <summa/bloom/bloom.h>

bool summa_bloom_scheme_register(SummaSchemeEnvironment env);
void summa_bloom_scheme_close_all(void);

#endif /* SUMMA_BLOOM_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_BLOOM_SCHEME_IMPLEMENTATION
#ifndef SUMMA_BLOOM_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_BLOOM_SCHEME_IMPLEMENTATION_ONCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SUMMA_BLOOM_SCM__MAX_HANDLES 64u

typedef enum SummaBloomScmKind {
    SUMMA_BLOOM_SCM_NONE = 0,
    SUMMA_BLOOM_SCM_BLOOM,
    SUMMA_BLOOM_SCM_CBLOOM,
    SUMMA_BLOOM_SCM_HLL,
    SUMMA_BLOOM_SCM_CMS,
} SummaBloomScmKind;

typedef struct SummaBloomScmHandle {
    SummaBloomScmKind kind;
    void*             ptr;
} SummaBloomScmHandle;

static SummaBloomScmHandle g_summa_bloom_scm_handles[SUMMA_BLOOM_SCM__MAX_HANDLES] = {0};

static int summa_bloom_scm__alloc_handle(SummaBloomScmKind kind, void* ptr) {
    for (size_t i = 0u; i < SUMMA_BLOOM_SCM__MAX_HANDLES; ++i) {
        if (g_summa_bloom_scm_handles[i].kind == SUMMA_BLOOM_SCM_NONE) {
            g_summa_bloom_scm_handles[i].kind = kind;
            g_summa_bloom_scm_handles[i].ptr  = ptr;
            return (int)(i + 1u);
        }
    }
    return -1;
}

static void summa_bloom_scm__free_slot(size_t idx) {
    SummaBloomScmHandle* h = &g_summa_bloom_scm_handles[idx];
    if (!h->ptr) {
        h->kind = SUMMA_BLOOM_SCM_NONE;
        return;
    }
    switch (h->kind) {
    case SUMMA_BLOOM_SCM_BLOOM:
        summa_bloom_free((SummaBloomFilter*)h->ptr);
        break;
    case SUMMA_BLOOM_SCM_CBLOOM:
        summa_cbloom_free((SummaCountingBloom*)h->ptr);
        break;
    case SUMMA_BLOOM_SCM_HLL:
        summa_hll_free((SummaHyperLogLog*)h->ptr);
        break;
    case SUMMA_BLOOM_SCM_CMS:
        summa_cms_free((SummaCountMinSketch*)h->ptr);
        break;
    case SUMMA_BLOOM_SCM_NONE:
        break;
    }
    free(h->ptr);
    h->ptr  = nullptr;
    h->kind = SUMMA_BLOOM_SCM_NONE;
}

void summa_bloom_scheme_close_all(void) {
    for (size_t i = 0u; i < SUMMA_BLOOM_SCM__MAX_HANDLES; ++i) {
        if (g_summa_bloom_scm_handles[i].kind != SUMMA_BLOOM_SCM_NONE) {
            summa_bloom_scm__free_slot(i);
        }
    }
}

static void* summa_bloom_scm__get_handle(const SummaSchemeValue* v, SummaBloomScmKind expected, size_t* out_idx) {
    if (!v || v->type != SummaSchemeIntegerType) {
        return nullptr;
    }
    int64_t h = v->value.integer.value;
    if (h < 1 || h > (int64_t)SUMMA_BLOOM_SCM__MAX_HANDLES) {
        return nullptr;
    }
    size_t idx = (size_t)(h - 1);
    if (g_summa_bloom_scm_handles[idx].kind != expected || !g_summa_bloom_scm_handles[idx].ptr) {
        return nullptr;
    }
    if (out_idx) {
        *out_idx = idx;
    }
    return g_summa_bloom_scm_handles[idx].ptr;
}

static bool summa_bloom_scm__extract_key(const SummaSchemeValue* v, const void** out_data, size_t* out_len) {
    if (!v || !out_data || !out_len) {
        return false;
    }
    if (v->type == SummaSchemeStringType && v->value.string.value) {
        *out_data = v->value.string.value->value ? v->value.string.value->value : "";
        *out_len  = v->value.string.value->length;
        return true;
    }
    if (v->type == SummaSchemeBytevectorType && v->value.bytevector.value) {
        *out_data = v->value.bytevector.value->data;
        *out_len  = v->value.bytevector.value->length;
        return true;
    }
    return false;
}

static bool summa_bloom_scm__extract_double(const SummaSchemeValue* v, double* out) {
    if (!v || !out) {
        return false;
    }
    if (v->type == SummaSchemeFloatingType) {
        *out = v->value.floating.value;
        return true;
    }
    if (v->type == SummaSchemeIntegerType) {
        *out = (double)v->value.integer.value;
        return true;
    }
    return false;
}

static SummaSchemeError summa_bloom_scm__status_err(const char* fn, SummaBloomStatus st) {
    char msg[256];
    snprintf(msg, sizeof(msg), "%s - %s", fn, summa_bloom_status_str(st));
    return summa_make_error(msg);
}

/* ── Classic Bloom Bindings ───────────────────────────────────────────────── */

static SummaSchemeError summa_bloom_scm_make([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (!args || (args->length != 2u && args->length != 3u) || args->value[0].type != SummaSchemeIntegerType ||
        args->value[0].value.integer.value <= 0) {
        return summa_make_error("make-bloom - expects (expected-items fpr [seed])");
    }
    double fpr = 0.0;
    if (!summa_bloom_scm__extract_double(&args->value[1], &fpr)) {
        return summa_make_error("make-bloom - fpr must be a number");
    }
    uint64_t seed = 0u;
    if (args->length == 3u) {
        if (args->value[2].type != SummaSchemeIntegerType) {
            return summa_make_error("make-bloom - seed must be an integer");
        }
        seed = (uint64_t)args->value[2].value.integer.value;
    }
    SummaBloomFilter* bf = (SummaBloomFilter*)calloc(1u, sizeof(SummaBloomFilter));
    if (!bf) {
        return summa_make_error("make-bloom - out of memory");
    }
    SummaBloomStatus st = summa_bloom_init(bf, (size_t)args->value[0].value.integer.value, fpr, seed);
    if (st != SUMMA_BLOOM_OK) {
        free(bf);
        return summa_bloom_scm__status_err("make-bloom", st);
    }
    int handle = summa_bloom_scm__alloc_handle(SUMMA_BLOOM_SCM_BLOOM, bf);
    if (handle < 0) {
        summa_bloom_free(bf);
        free(bf);
        return summa_make_error("make-bloom - handle table full");
    }
    *out = summa_make_scheme_integer(handle);
    return summa_success();
}

static SummaSchemeError summa_bloom_scm_add([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || args->length != 2u) {
        return summa_make_error("bloom-add! - expects (handle key)");
    }
    SummaBloomFilter* bf =
        (SummaBloomFilter*)summa_bloom_scm__get_handle(&args->value[0], SUMMA_BLOOM_SCM_BLOOM, nullptr);
    const void* data = nullptr;
    size_t      len  = 0u;
    if (!bf) {
        return summa_make_error("bloom-add! - invalid bloom handle");
    }
    if (!summa_bloom_scm__extract_key(&args->value[1], &data, &len)) {
        return summa_make_error("bloom-add! - key must be a string or bytevector");
    }
    summa_bloom_add(bf, data, len);
    *out = summa_make_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError summa_bloom_scm_contains([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    if (!args || args->length != 2u) {
        return summa_make_error("bloom-contains? - expects (handle key)");
    }
    SummaBloomFilter* bf =
        (SummaBloomFilter*)summa_bloom_scm__get_handle(&args->value[0], SUMMA_BLOOM_SCM_BLOOM, nullptr);
    const void* data = nullptr;
    size_t      len  = 0u;
    if (!bf) {
        return summa_make_error("bloom-contains? - invalid bloom handle");
    }
    if (!summa_bloom_scm__extract_key(&args->value[1], &data, &len)) {
        return summa_make_error("bloom-contains? - key must be a string or bytevector");
    }
    *out = summa_make_scheme_boolean(summa_bloom_contains(bf, data, len));
    return summa_success();
}

static SummaSchemeError summa_bloom_scm_estimate_count([[maybe_unused]] const SummaSchemeEnvironment env,
                                                       const SummaList                               args,
                                                       [[maybe_unused]] void*                        userdata,
                                                       SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("bloom-estimate-count - expects (handle)");
    }
    SummaBloomFilter* bf =
        (SummaBloomFilter*)summa_bloom_scm__get_handle(&args->value[0], SUMMA_BLOOM_SCM_BLOOM, nullptr);
    if (!bf) {
        return summa_make_error("bloom-estimate-count - invalid bloom handle");
    }
    *out = summa_make_scheme_floating(summa_bloom_estimate_count(bf));
    return summa_success();
}

static SummaSchemeError summa_bloom_scm_fill_ratio([[maybe_unused]] const SummaSchemeEnvironment env,
                                                   const SummaList                               args,
                                                   [[maybe_unused]] void*                        userdata,
                                                   SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("bloom-fill-ratio - expects (handle)");
    }
    SummaBloomFilter* bf =
        (SummaBloomFilter*)summa_bloom_scm__get_handle(&args->value[0], SUMMA_BLOOM_SCM_BLOOM, nullptr);
    if (!bf) {
        return summa_make_error("bloom-fill-ratio - invalid bloom handle");
    }
    *out = summa_make_scheme_floating(summa_bloom_fill_ratio(bf));
    return summa_success();
}

static SummaSchemeError summa_bloom_scm_union([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    if (!args || args->length != 2u) {
        return summa_make_error("bloom-union! - expects (dst src)");
    }
    SummaBloomFilter* dst =
        (SummaBloomFilter*)summa_bloom_scm__get_handle(&args->value[0], SUMMA_BLOOM_SCM_BLOOM, nullptr);
    SummaBloomFilter* src =
        (SummaBloomFilter*)summa_bloom_scm__get_handle(&args->value[1], SUMMA_BLOOM_SCM_BLOOM, nullptr);
    if (!dst || !src) {
        return summa_make_error("bloom-union! - invalid bloom handle");
    }
    SummaBloomStatus st = summa_bloom_union(dst, src);
    if (st != SUMMA_BLOOM_OK) {
        return summa_bloom_scm__status_err("bloom-union!", st);
    }
    *out = summa_make_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError summa_bloom_scm_intersect([[maybe_unused]] const SummaSchemeEnvironment env,
                                                  const SummaList                               args,
                                                  [[maybe_unused]] void*                        userdata,
                                                  SummaSchemeValue*                             out) {
    if (!args || args->length != 2u) {
        return summa_make_error("bloom-intersect! - expects (dst src)");
    }
    SummaBloomFilter* dst =
        (SummaBloomFilter*)summa_bloom_scm__get_handle(&args->value[0], SUMMA_BLOOM_SCM_BLOOM, nullptr);
    SummaBloomFilter* src =
        (SummaBloomFilter*)summa_bloom_scm__get_handle(&args->value[1], SUMMA_BLOOM_SCM_BLOOM, nullptr);
    if (!dst || !src) {
        return summa_make_error("bloom-intersect! - invalid bloom handle");
    }
    SummaBloomStatus st = summa_bloom_intersect(dst, src);
    if (st != SUMMA_BLOOM_OK) {
        return summa_bloom_scm__status_err("bloom-intersect!", st);
    }
    *out = summa_make_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError summa_bloom_scm_to_bv([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("bloom->bytevector - expects (handle)");
    }
    SummaBloomFilter* bf =
        (SummaBloomFilter*)summa_bloom_scm__get_handle(&args->value[0], SUMMA_BLOOM_SCM_BLOOM, nullptr);
    if (!bf) {
        return summa_make_error("bloom->bytevector - invalid bloom handle");
    }
    size_t   size = summa_bloom_serialized_size(bf);
    uint8_t* buf  = (uint8_t*)malloc(size);
    if (!buf) {
        return summa_make_error("bloom->bytevector - out of memory");
    }
    size_t           written = 0u;
    SummaBloomStatus st      = summa_bloom_serialize(bf, buf, size, &written);
    if (st != SUMMA_BLOOM_OK) {
        free(buf);
        return summa_bloom_scm__status_err("bloom->bytevector", st);
    }
    SummaSchemeBytevectorData bv = summa_scheme_bytevector_make_from_bytes(buf, written);
    free(buf);
    if (!bv) {
        return summa_make_error("bloom->bytevector - out of memory");
    }
    *out = summa_make_scheme_bytevector(bv);
    return summa_success();
}

static SummaSchemeError summa_bloom_scm_from_bv([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                [[maybe_unused]] void*                        userdata,
                                                SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeBytevectorType ||
        !args->value[0].value.bytevector.value) {
        return summa_make_error("bytevector->bloom - expects (bytevector)");
    }
    SummaSchemeBytevectorData bv = args->value[0].value.bytevector.value;
    SummaBloomFilter*         bf = (SummaBloomFilter*)calloc(1u, sizeof(SummaBloomFilter));
    if (!bf) {
        return summa_make_error("bytevector->bloom - out of memory");
    }
    SummaBloomStatus st = summa_bloom_deserialize(bf, bv->data, bv->length);
    if (st != SUMMA_BLOOM_OK) {
        free(bf);
        return summa_bloom_scm__status_err("bytevector->bloom", st);
    }
    int handle = summa_bloom_scm__alloc_handle(SUMMA_BLOOM_SCM_BLOOM, bf);
    if (handle < 0) {
        summa_bloom_free(bf);
        free(bf);
        return summa_make_error("bytevector->bloom - handle table full");
    }
    *out = summa_make_scheme_integer(handle);
    return summa_success();
}

static SummaSchemeError summa_bloom_scm_free([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("bloom-free! - expects (handle)");
    }
    size_t idx = 0u;
    if (!summa_bloom_scm__get_handle(&args->value[0], SUMMA_BLOOM_SCM_BLOOM, &idx)) {
        return summa_make_error("bloom-free! - invalid bloom handle");
    }
    summa_bloom_scm__free_slot(idx);
    *out = summa_make_scheme_unspecified();
    return summa_success();
}

/* ── Counting Bloom Bindings ──────────────────────────────────────────────── */

static SummaSchemeError summa_cbloom_scm_make([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    if (!args || (args->length != 2u && args->length != 3u) || args->value[0].type != SummaSchemeIntegerType ||
        args->value[0].value.integer.value <= 0) {
        return summa_make_error("make-counting-bloom - expects (expected-items fpr [seed])");
    }
    double fpr = 0.0;
    if (!summa_bloom_scm__extract_double(&args->value[1], &fpr)) {
        return summa_make_error("make-counting-bloom - fpr must be a number");
    }
    uint64_t seed = 0u;
    if (args->length == 3u) {
        if (args->value[2].type != SummaSchemeIntegerType) {
            return summa_make_error("make-counting-bloom - seed must be an integer");
        }
        seed = (uint64_t)args->value[2].value.integer.value;
    }
    SummaCountingBloom* cbf = (SummaCountingBloom*)calloc(1u, sizeof(SummaCountingBloom));
    if (!cbf) {
        return summa_make_error("make-counting-bloom - out of memory");
    }
    SummaBloomStatus st = summa_cbloom_init(cbf, (size_t)args->value[0].value.integer.value, fpr, seed);
    if (st != SUMMA_BLOOM_OK) {
        free(cbf);
        return summa_bloom_scm__status_err("make-counting-bloom", st);
    }
    int handle = summa_bloom_scm__alloc_handle(SUMMA_BLOOM_SCM_CBLOOM, cbf);
    if (handle < 0) {
        summa_cbloom_free(cbf);
        free(cbf);
        return summa_make_error("make-counting-bloom - handle table full");
    }
    *out = summa_make_scheme_integer(handle);
    return summa_success();
}

static SummaSchemeError summa_cbloom_scm_add([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (!args || args->length != 2u) {
        return summa_make_error("counting-bloom-add! - expects (handle key)");
    }
    SummaCountingBloom* cbf =
        (SummaCountingBloom*)summa_bloom_scm__get_handle(&args->value[0], SUMMA_BLOOM_SCM_CBLOOM, nullptr);
    const void* data = nullptr;
    size_t      len  = 0u;
    if (!cbf) {
        return summa_make_error("counting-bloom-add! - invalid counting-bloom handle");
    }
    if (!summa_bloom_scm__extract_key(&args->value[1], &data, &len)) {
        return summa_make_error("counting-bloom-add! - key must be a string or bytevector");
    }
    summa_cbloom_add(cbf, data, len);
    *out = summa_make_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError summa_cbloom_scm_remove([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                [[maybe_unused]] void*                        userdata,
                                                SummaSchemeValue*                             out) {
    if (!args || args->length != 2u) {
        return summa_make_error("counting-bloom-remove! - expects (handle key)");
    }
    SummaCountingBloom* cbf =
        (SummaCountingBloom*)summa_bloom_scm__get_handle(&args->value[0], SUMMA_BLOOM_SCM_CBLOOM, nullptr);
    const void* data = nullptr;
    size_t      len  = 0u;
    if (!cbf) {
        return summa_make_error("counting-bloom-remove! - invalid counting-bloom handle");
    }
    if (!summa_bloom_scm__extract_key(&args->value[1], &data, &len)) {
        return summa_make_error("counting-bloom-remove! - key must be a string or bytevector");
    }
    *out = summa_make_scheme_boolean(summa_cbloom_remove(cbf, data, len));
    return summa_success();
}

static SummaSchemeError summa_cbloom_scm_contains([[maybe_unused]] const SummaSchemeEnvironment env,
                                                  const SummaList                               args,
                                                  [[maybe_unused]] void*                        userdata,
                                                  SummaSchemeValue*                             out) {
    if (!args || args->length != 2u) {
        return summa_make_error("counting-bloom-contains? - expects (handle key)");
    }
    SummaCountingBloom* cbf =
        (SummaCountingBloom*)summa_bloom_scm__get_handle(&args->value[0], SUMMA_BLOOM_SCM_CBLOOM, nullptr);
    const void* data = nullptr;
    size_t      len  = 0u;
    if (!cbf) {
        return summa_make_error("counting-bloom-contains? - invalid counting-bloom handle");
    }
    if (!summa_bloom_scm__extract_key(&args->value[1], &data, &len)) {
        return summa_make_error("counting-bloom-contains? - key must be a string or bytevector");
    }
    *out = summa_make_scheme_boolean(summa_cbloom_contains(cbf, data, len));
    return summa_success();
}

static SummaSchemeError summa_cbloom_scm_free([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("counting-bloom-free! - expects (handle)");
    }
    size_t idx = 0u;
    if (!summa_bloom_scm__get_handle(&args->value[0], SUMMA_BLOOM_SCM_CBLOOM, &idx)) {
        return summa_make_error("counting-bloom-free! - invalid counting-bloom handle");
    }
    summa_bloom_scm__free_slot(idx);
    *out = summa_make_scheme_unspecified();
    return summa_success();
}

/* ── HyperLogLog Bindings ─────────────────────────────────────────────────── */

static SummaSchemeError summa_hll_scm_make([[maybe_unused]] const SummaSchemeEnvironment env,
                                           const SummaList                               args,
                                           [[maybe_unused]] void*                        userdata,
                                           SummaSchemeValue*                             out) {
    if (!args || (args->length != 1u && args->length != 2u) || args->value[0].type != SummaSchemeIntegerType ||
        args->value[0].value.integer.value < 0 || args->value[0].value.integer.value > 255) {
        return summa_make_error("make-hll - expects (precision [seed])");
    }
    uint64_t seed = 0u;
    if (args->length == 2u) {
        if (args->value[1].type != SummaSchemeIntegerType) {
            return summa_make_error("make-hll - seed must be an integer");
        }
        seed = (uint64_t)args->value[1].value.integer.value;
    }
    SummaHyperLogLog* hll = (SummaHyperLogLog*)calloc(1u, sizeof(SummaHyperLogLog));
    if (!hll) {
        return summa_make_error("make-hll - out of memory");
    }
    SummaBloomStatus st = summa_hll_init(hll, (uint8_t)args->value[0].value.integer.value, seed);
    if (st != SUMMA_BLOOM_OK) {
        free(hll);
        return summa_bloom_scm__status_err("make-hll", st);
    }
    int handle = summa_bloom_scm__alloc_handle(SUMMA_BLOOM_SCM_HLL, hll);
    if (handle < 0) {
        summa_hll_free(hll);
        free(hll);
        return summa_make_error("make-hll - handle table full");
    }
    *out = summa_make_scheme_integer(handle);
    return summa_success();
}

static SummaSchemeError summa_hll_scm_add([[maybe_unused]] const SummaSchemeEnvironment env,
                                          const SummaList                               args,
                                          [[maybe_unused]] void*                        userdata,
                                          SummaSchemeValue*                             out) {
    if (!args || args->length != 2u) {
        return summa_make_error("hll-add! - expects (handle key)");
    }
    SummaHyperLogLog* hll =
        (SummaHyperLogLog*)summa_bloom_scm__get_handle(&args->value[0], SUMMA_BLOOM_SCM_HLL, nullptr);
    const void* data = nullptr;
    size_t      len  = 0u;
    if (!hll) {
        return summa_make_error("hll-add! - invalid hll handle");
    }
    if (!summa_bloom_scm__extract_key(&args->value[1], &data, &len)) {
        return summa_make_error("hll-add! - key must be a string or bytevector");
    }
    summa_hll_add(hll, data, len);
    *out = summa_make_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError summa_hll_scm_count([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("hll-count - expects (handle)");
    }
    SummaHyperLogLog* hll =
        (SummaHyperLogLog*)summa_bloom_scm__get_handle(&args->value[0], SUMMA_BLOOM_SCM_HLL, nullptr);
    if (!hll) {
        return summa_make_error("hll-count - invalid hll handle");
    }
    *out = summa_make_scheme_floating(summa_hll_count(hll));
    return summa_success();
}

static SummaSchemeError summa_hll_scm_merge([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || args->length != 2u) {
        return summa_make_error("hll-merge! - expects (dst src)");
    }
    SummaHyperLogLog* dst =
        (SummaHyperLogLog*)summa_bloom_scm__get_handle(&args->value[0], SUMMA_BLOOM_SCM_HLL, nullptr);
    SummaHyperLogLog* src =
        (SummaHyperLogLog*)summa_bloom_scm__get_handle(&args->value[1], SUMMA_BLOOM_SCM_HLL, nullptr);
    if (!dst || !src) {
        return summa_make_error("hll-merge! - invalid hll handle");
    }
    SummaBloomStatus st = summa_hll_merge(dst, src);
    if (st != SUMMA_BLOOM_OK) {
        return summa_bloom_scm__status_err("hll-merge!", st);
    }
    *out = summa_make_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError summa_hll_scm_to_bv([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("hll->bytevector - expects (handle)");
    }
    SummaHyperLogLog* hll =
        (SummaHyperLogLog*)summa_bloom_scm__get_handle(&args->value[0], SUMMA_BLOOM_SCM_HLL, nullptr);
    if (!hll) {
        return summa_make_error("hll->bytevector - invalid hll handle");
    }
    size_t   size = summa_hll_serialized_size(hll);
    uint8_t* buf  = (uint8_t*)malloc(size);
    if (!buf) {
        return summa_make_error("hll->bytevector - out of memory");
    }
    size_t           written = 0u;
    SummaBloomStatus st      = summa_hll_serialize(hll, buf, size, &written);
    if (st != SUMMA_BLOOM_OK) {
        free(buf);
        return summa_bloom_scm__status_err("hll->bytevector", st);
    }
    SummaSchemeBytevectorData bv = summa_scheme_bytevector_make_from_bytes(buf, written);
    free(buf);
    if (!bv) {
        return summa_make_error("hll->bytevector - out of memory");
    }
    *out = summa_make_scheme_bytevector(bv);
    return summa_success();
}

static SummaSchemeError summa_hll_scm_from_bv([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeBytevectorType ||
        !args->value[0].value.bytevector.value) {
        return summa_make_error("bytevector->hll - expects (bytevector)");
    }
    SummaSchemeBytevectorData bv  = args->value[0].value.bytevector.value;
    SummaHyperLogLog*         hll = (SummaHyperLogLog*)calloc(1u, sizeof(SummaHyperLogLog));
    if (!hll) {
        return summa_make_error("bytevector->hll - out of memory");
    }
    SummaBloomStatus st = summa_hll_deserialize(hll, bv->data, bv->length);
    if (st != SUMMA_BLOOM_OK) {
        free(hll);
        return summa_bloom_scm__status_err("bytevector->hll", st);
    }
    int handle = summa_bloom_scm__alloc_handle(SUMMA_BLOOM_SCM_HLL, hll);
    if (handle < 0) {
        summa_hll_free(hll);
        free(hll);
        return summa_make_error("bytevector->hll - handle table full");
    }
    *out = summa_make_scheme_integer(handle);
    return summa_success();
}

static SummaSchemeError summa_hll_scm_free([[maybe_unused]] const SummaSchemeEnvironment env,
                                           const SummaList                               args,
                                           [[maybe_unused]] void*                        userdata,
                                           SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("hll-free! - expects (handle)");
    }
    size_t idx = 0u;
    if (!summa_bloom_scm__get_handle(&args->value[0], SUMMA_BLOOM_SCM_HLL, &idx)) {
        return summa_make_error("hll-free! - invalid hll handle");
    }
    summa_bloom_scm__free_slot(idx);
    *out = summa_make_scheme_unspecified();
    return summa_success();
}

/* ── Count-Min Sketch Bindings ────────────────────────────────────────────── */

static SummaSchemeError summa_cms_scm_make([[maybe_unused]] const SummaSchemeEnvironment env,
                                           const SummaList                               args,
                                           [[maybe_unused]] void*                        userdata,
                                           SummaSchemeValue*                             out) {
    if (!args || (args->length != 2u && args->length != 3u)) {
        return summa_make_error("make-cms - expects (epsilon delta [seed])");
    }
    double eps   = 0.0;
    double delta = 0.0;
    if (!summa_bloom_scm__extract_double(&args->value[0], &eps) ||
        !summa_bloom_scm__extract_double(&args->value[1], &delta)) {
        return summa_make_error("make-cms - epsilon and delta must be numbers");
    }
    uint64_t seed = 0u;
    if (args->length == 3u) {
        if (args->value[2].type != SummaSchemeIntegerType) {
            return summa_make_error("make-cms - seed must be an integer");
        }
        seed = (uint64_t)args->value[2].value.integer.value;
    }
    SummaCountMinSketch* cms = (SummaCountMinSketch*)calloc(1u, sizeof(SummaCountMinSketch));
    if (!cms) {
        return summa_make_error("make-cms - out of memory");
    }
    SummaBloomStatus st = summa_cms_init(cms, eps, delta, seed);
    if (st != SUMMA_BLOOM_OK) {
        free(cms);
        return summa_bloom_scm__status_err("make-cms", st);
    }
    int handle = summa_bloom_scm__alloc_handle(SUMMA_BLOOM_SCM_CMS, cms);
    if (handle < 0) {
        summa_cms_free(cms);
        free(cms);
        return summa_make_error("make-cms - handle table full");
    }
    *out = summa_make_scheme_integer(handle);
    return summa_success();
}

static SummaSchemeError summa_cms_scm_add([[maybe_unused]] const SummaSchemeEnvironment env,
                                          const SummaList                               args,
                                          [[maybe_unused]] void*                        userdata,
                                          SummaSchemeValue*                             out) {
    if (!args || (args->length != 2u && args->length != 3u)) {
        return summa_make_error("cms-add! - expects (handle key [count])");
    }
    SummaCountMinSketch* cms =
        (SummaCountMinSketch*)summa_bloom_scm__get_handle(&args->value[0], SUMMA_BLOOM_SCM_CMS, nullptr);
    const void* data = nullptr;
    size_t      len  = 0u;
    if (!cms) {
        return summa_make_error("cms-add! - invalid cms handle");
    }
    if (!summa_bloom_scm__extract_key(&args->value[1], &data, &len)) {
        return summa_make_error("cms-add! - key must be a string or bytevector");
    }
    uint64_t count = 1u;
    if (args->length == 3u) {
        if (args->value[2].type != SummaSchemeIntegerType || args->value[2].value.integer.value < 0) {
            return summa_make_error("cms-add! - count must be a non-negative integer");
        }
        count = (uint64_t)args->value[2].value.integer.value;
    }
    summa_cms_add(cms, data, len, count);
    *out = summa_make_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError summa_cms_scm_query([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || args->length != 2u) {
        return summa_make_error("cms-query - expects (handle key)");
    }
    SummaCountMinSketch* cms =
        (SummaCountMinSketch*)summa_bloom_scm__get_handle(&args->value[0], SUMMA_BLOOM_SCM_CMS, nullptr);
    const void* data = nullptr;
    size_t      len  = 0u;
    if (!cms) {
        return summa_make_error("cms-query - invalid cms handle");
    }
    if (!summa_bloom_scm__extract_key(&args->value[1], &data, &len)) {
        return summa_make_error("cms-query - key must be a string or bytevector");
    }
    uint64_t v = summa_cms_query(cms, data, len);
    if (v <= (uint64_t)INT64_MAX) {
        *out = summa_make_scheme_integer((int64_t)v);
    } else {
        *out = summa_make_scheme_floating((double)v);
    }
    return summa_success();
}

static SummaSchemeError summa_cms_scm_merge([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || args->length != 2u) {
        return summa_make_error("cms-merge! - expects (dst src)");
    }
    SummaCountMinSketch* dst =
        (SummaCountMinSketch*)summa_bloom_scm__get_handle(&args->value[0], SUMMA_BLOOM_SCM_CMS, nullptr);
    SummaCountMinSketch* src =
        (SummaCountMinSketch*)summa_bloom_scm__get_handle(&args->value[1], SUMMA_BLOOM_SCM_CMS, nullptr);
    if (!dst || !src) {
        return summa_make_error("cms-merge! - invalid cms handle");
    }
    SummaBloomStatus st = summa_cms_merge(dst, src);
    if (st != SUMMA_BLOOM_OK) {
        return summa_bloom_scm__status_err("cms-merge!", st);
    }
    *out = summa_make_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError summa_cms_scm_free([[maybe_unused]] const SummaSchemeEnvironment env,
                                           const SummaList                               args,
                                           [[maybe_unused]] void*                        userdata,
                                           SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("cms-free! - expects (handle)");
    }
    size_t idx = 0u;
    if (!summa_bloom_scm__get_handle(&args->value[0], SUMMA_BLOOM_SCM_CMS, &idx)) {
        return summa_make_error("cms-free! - invalid cms handle");
    }
    summa_bloom_scm__free_slot(idx);
    *out = summa_make_scheme_unspecified();
    return summa_success();
}

bool summa_bloom_scheme_register(SummaSchemeEnvironment env) {
    if (!env) {
        return false;
    }
    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"make-bloom", summa_bloom_scm_make},
        {"bloom-add!", summa_bloom_scm_add},
        {"bloom-contains?", summa_bloom_scm_contains},
        {"bloom-estimate-count", summa_bloom_scm_estimate_count},
        {"bloom-fill-ratio", summa_bloom_scm_fill_ratio},
        {"bloom-union!", summa_bloom_scm_union},
        {"bloom-intersect!", summa_bloom_scm_intersect},
        {"bloom->bytevector", summa_bloom_scm_to_bv},
        {"bytevector->bloom", summa_bloom_scm_from_bv},
        {"bloom-free!", summa_bloom_scm_free},
        {"make-counting-bloom", summa_cbloom_scm_make},
        {"counting-bloom-add!", summa_cbloom_scm_add},
        {"counting-bloom-remove!", summa_cbloom_scm_remove},
        {"counting-bloom-contains?", summa_cbloom_scm_contains},
        {"counting-bloom-free!", summa_cbloom_scm_free},
        {"make-hll", summa_hll_scm_make},
        {"hll-add!", summa_hll_scm_add},
        {"hll-count", summa_hll_scm_count},
        {"hll-merge!", summa_hll_scm_merge},
        {"hll->bytevector", summa_hll_scm_to_bv},
        {"bytevector->hll", summa_hll_scm_from_bv},
        {"hll-free!", summa_hll_scm_free},
        {"make-cms", summa_cms_scm_make},
        {"cms-add!", summa_cms_scm_add},
        {"cms-query", summa_cms_scm_query},
        {"cms-merge!", summa_cms_scm_merge},
        {"cms-free!", summa_cms_scm_free},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had) {
            return false;
        }
    }
    return true;
}

#endif /* SUMMA_BLOOM_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_BLOOM_SCHEME_IMPLEMENTATION */
