#ifndef SUMMA_BIGINT_H
#define SUMMA_BIGINT_H

/*
 * summa/bigint/bigint.h — arbitrary-precision signed integers (base 2^32 limbs)
 * No external dependencies. C23.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ── Types ─── */

typedef struct {
    uint32_t* limbs;
    size_t    length;
    size_t    capacity;
    bool      negative; /* invariant: length == 0 => negative == false */
} SummaBigInt_t;

typedef SummaBigInt_t* SummaBigInt;

/* ── API ───── */

void summa_bigint_init(SummaBigInt a);
void summa_bigint_init_i64(SummaBigInt a, int64_t val);
void summa_bigint_init_u64(SummaBigInt a, uint64_t val);
bool summa_bigint_init_copy(SummaBigInt dest, const SummaBigInt_t* src);
void summa_bigint_dispose(SummaBigInt a);
void summa_bigint_move(SummaBigInt dest, SummaBigInt src);

SummaBigInt summa_bigint_make(void);
SummaBigInt summa_bigint_make_i64(int64_t val);
SummaBigInt summa_bigint_make_u64(uint64_t val);
SummaBigInt summa_bigint_make_copy(const SummaBigInt_t* src);
void        summa_bigint_free(SummaBigInt a);

bool summa_bigint_set_i64(SummaBigInt a, int64_t val);
bool summa_bigint_set_u64(SummaBigInt a, uint64_t val);
bool summa_bigint_set_copy(SummaBigInt dest, const SummaBigInt_t* src);
void summa_bigint_negate(SummaBigInt a);
void summa_bigint_abs(SummaBigInt a);

bool   summa_bigint_is_zero(const SummaBigInt_t* a);
bool   summa_bigint_is_negative(const SummaBigInt_t* a);
bool   summa_bigint_is_positive(const SummaBigInt_t* a);
bool   summa_bigint_is_one(const SummaBigInt_t* a);
bool   summa_bigint_is_odd(const SummaBigInt_t* a);
bool   summa_bigint_is_even(const SummaBigInt_t* a);
bool   summa_bigint_fits_i64(const SummaBigInt_t* a);
bool   summa_bigint_to_i64(const SummaBigInt_t* a, int64_t* out);
bool   summa_bigint_fits_u64(const SummaBigInt_t* a);
bool   summa_bigint_to_u64(const SummaBigInt_t* a, uint64_t* out);
size_t summa_bigint_bit_length(const SummaBigInt_t* a);
bool   summa_bigint_get_bit(const SummaBigInt_t* a, size_t bit_idx);
int    summa_bigint_cmp_abs(const SummaBigInt_t* a, const SummaBigInt_t* b);
int    summa_bigint_cmp(const SummaBigInt_t* a, const SummaBigInt_t* b);
int    summa_bigint_cmp_i64(const SummaBigInt_t* a, int64_t b);

/* All arithmetic operations safely support aliasing between `out` and inputs. */
bool summa_bigint_add(SummaBigInt out, const SummaBigInt_t* a, const SummaBigInt_t* b);
bool summa_bigint_sub(SummaBigInt out, const SummaBigInt_t* a, const SummaBigInt_t* b);
bool summa_bigint_mul(SummaBigInt out, const SummaBigInt_t* a, const SummaBigInt_t* b);
bool summa_bigint_mul_u32(SummaBigInt out, const SummaBigInt_t* a, uint32_t m);
bool summa_bigint_add_u32(SummaBigInt out, const SummaBigInt_t* a, uint32_t k);
bool summa_bigint_shl(SummaBigInt out, const SummaBigInt_t* a, size_t bits);
bool summa_bigint_shr(SummaBigInt out, const SummaBigInt_t* a, size_t bits);
bool summa_bigint_divmod(SummaBigInt out_q, SummaBigInt out_r, const SummaBigInt_t* a, const SummaBigInt_t* b);
bool summa_bigint_gcd(SummaBigInt out, const SummaBigInt_t* a, const SummaBigInt_t* b);
bool summa_bigint_lcm(SummaBigInt out, const SummaBigInt_t* a, const SummaBigInt_t* b);
bool summa_bigint_pow_u64(SummaBigInt out, const SummaBigInt_t* base, uint64_t exp);
bool summa_bigint_isqrt(SummaBigInt out_root, SummaBigInt out_rem, const SummaBigInt_t* n);

double summa_bigint_to_double(const SummaBigInt_t* a);
bool   summa_bigint_from_double_exact(double d, SummaBigInt out_num, SummaBigInt out_den);
double summa_bigint_div_to_double(const SummaBigInt_t* num, const SummaBigInt_t* den);
int    summa_bigint_rational_cmp_double(const SummaBigInt_t* num, const SummaBigInt_t* den, double d);

bool  summa_bigint_from_string(SummaBigInt out, const char* str, size_t len, int radix);
char* summa_bigint_to_string(const SummaBigInt_t* a, int radix);

#endif /* SUMMA_BIGINT_H */

/* ── Implementation ── */
#ifdef SUMMA_BIGINT_IMPLEMENTATION
#ifndef SUMMA_BIGINT_IMPLEMENTATION_ONCE
#define SUMMA_BIGINT_IMPLEMENTATION_ONCE

#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static void summa_bigint_trim(SummaBigInt a) {
    while (a->length > 0u && a->limbs[a->length - 1u] == 0u) {
        a->length--;
    }
    if (a->length == 0u) {
        a->negative = false;
    }
}

#define SUMMA_BIGINT_MAX_LIMBS ((size_t)PTRDIFF_MAX / sizeof(uint32_t))

static bool summa_bigint_reserve(SummaBigInt a, size_t min_cap) {
    if (min_cap > SUMMA_BIGINT_MAX_LIMBS) {
        return false;
    }
    if (min_cap <= a->capacity) {
        return true;
    }
    size_t cap = a->capacity > 0u ? a->capacity : 4u;
    while (cap < min_cap) {
        if (cap > SUMMA_BIGINT_MAX_LIMBS / 2u) {
            cap = min_cap;
            break;
        }
        cap *= 2u;
    }
    uint32_t* next = realloc(a->limbs, cap * sizeof(uint32_t));
    if (next == nullptr) {
        return false;
    }
    a->limbs    = next;
    a->capacity = cap;
    return true;
}

static unsigned summa_bigint_clz32(uint32_t x) {
    unsigned n = 0u;
    if (x == 0u) {
        return 32u;
    }
    if ((x & UINT32_C(0xFFFF0000)) == 0u) {
        n += 16u;
        x <<= 16;
    }
    if ((x & UINT32_C(0xFF000000)) == 0u) {
        n += 8u;
        x <<= 8;
    }
    if ((x & UINT32_C(0xF0000000)) == 0u) {
        n += 4u;
        x <<= 4;
    }
    if ((x & UINT32_C(0xC0000000)) == 0u) {
        n += 2u;
        x <<= 2;
    }
    if ((x & UINT32_C(0x80000000)) == 0u) {
        n += 1u;
    }
    return n;
}

static unsigned summa_bigint_ctz64(uint64_t x) {
    if (x == 0ULL) {
        return 64u;
    }
    const uint32_t lo = (uint32_t)(x & UINT64_C(0xFFFFFFFF));
    if (lo != 0u) {
        return 31u - summa_bigint_clz32(lo & (~lo + 1u));
    }
    const uint32_t hi = (uint32_t)(x >> 32);
    return 63u - summa_bigint_clz32(hi & (~hi + 1u));
}

void summa_bigint_init(SummaBigInt a) {
    *a = (SummaBigInt_t){};
}

void summa_bigint_init_i64(SummaBigInt a, int64_t val) {
    *a = (SummaBigInt_t){};
    summa_bigint_set_i64(a, val);
}

void summa_bigint_init_u64(SummaBigInt a, uint64_t val) {
    *a = (SummaBigInt_t){};
    summa_bigint_set_u64(a, val);
}

bool summa_bigint_init_copy(SummaBigInt dest, const SummaBigInt_t* src) {
    *dest = (SummaBigInt_t){};
    return summa_bigint_set_copy(dest, src);
}

void summa_bigint_dispose(SummaBigInt a) {
    if (a == nullptr) {
        return;
    }
    free(a->limbs);
    *a = (SummaBigInt_t){};
}

void summa_bigint_move(SummaBigInt dest, SummaBigInt src) {
    if (dest == src) {
        return;
    }
    free(dest->limbs);
    *dest = *src;
    *src  = (SummaBigInt_t){};
}

SummaBigInt summa_bigint_make(void) {
    SummaBigInt a = malloc(sizeof(SummaBigInt_t));
    if (a != nullptr) {
        summa_bigint_init(a);
    }
    return a;
}

SummaBigInt summa_bigint_make_i64(int64_t val) {
    SummaBigInt a = summa_bigint_make();
    if (a != nullptr && !summa_bigint_set_i64(a, val)) {
        summa_bigint_free(a);
        return nullptr;
    }
    return a;
}

SummaBigInt summa_bigint_make_u64(uint64_t val) {
    SummaBigInt a = summa_bigint_make();
    if (a != nullptr && !summa_bigint_set_u64(a, val)) {
        summa_bigint_free(a);
        return nullptr;
    }
    return a;
}

SummaBigInt summa_bigint_make_copy(const SummaBigInt_t* src) {
    SummaBigInt a = summa_bigint_make();
    if (a != nullptr && !summa_bigint_set_copy(a, src)) {
        summa_bigint_free(a);
        return nullptr;
    }
    return a;
}

void summa_bigint_free(SummaBigInt a) {
    if (a == nullptr) {
        return;
    }
    summa_bigint_dispose(a);
    free(a);
}

bool summa_bigint_set_u64(SummaBigInt a, uint64_t val) {
    if (val == 0ULL) {
        a->length   = 0u;
        a->negative = false;
        return true;
    }
    const size_t need = (val >> 32) != 0ULL ? 2u : 1u;
    if (!summa_bigint_reserve(a, need)) {
        return false;
    }
    a->limbs[0] = (uint32_t)(val & UINT64_C(0xFFFFFFFF));
    if (need == 2u) {
        a->limbs[1] = (uint32_t)(val >> 32);
    }
    a->length   = need;
    a->negative = false;
    return true;
}

bool summa_bigint_set_i64(SummaBigInt a, int64_t val) {
    if (val >= 0) {
        return summa_bigint_set_u64(a, (uint64_t)val);
    }
    const uint64_t mag = val == INT64_MIN ? ((uint64_t)INT64_MAX + 1ULL) : (uint64_t)(-val);
    if (!summa_bigint_set_u64(a, mag)) {
        return false;
    }
    a->negative = true;
    return true;
}

bool summa_bigint_set_copy(SummaBigInt dest, const SummaBigInt_t* src) {
    if (dest == src) {
        return true;
    }
    if (src == nullptr || src->length == 0u) {
        dest->length   = 0u;
        dest->negative = false;
        return true;
    }
    if (src->length > SUMMA_BIGINT_MAX_LIMBS || !summa_bigint_reserve(dest, src->length)) {
        return false;
    }
    memcpy(dest->limbs, src->limbs, src->length * sizeof(uint32_t));
    dest->length   = src->length;
    dest->negative = src->negative;
    return true;
}

void summa_bigint_negate(SummaBigInt a) {
    if (a->length > 0u) {
        a->negative = !a->negative;
    }
}

void summa_bigint_abs(SummaBigInt a) {
    a->negative = false;
}

bool summa_bigint_is_zero(const SummaBigInt_t* a) {
    return a == nullptr || a->length == 0u;
}

bool summa_bigint_is_negative(const SummaBigInt_t* a) {
    return a != nullptr && a->length > 0u && a->negative;
}

bool summa_bigint_is_positive(const SummaBigInt_t* a) {
    return a != nullptr && a->length > 0u && !a->negative;
}

bool summa_bigint_is_one(const SummaBigInt_t* a) {
    return a != nullptr && !a->negative && a->length == 1u && a->limbs[0] == 1u;
}

bool summa_bigint_is_odd(const SummaBigInt_t* a) {
    return a != nullptr && a->length > 0u && (a->limbs[0] & 1u) != 0u;
}

bool summa_bigint_is_even(const SummaBigInt_t* a) {
    return !summa_bigint_is_odd(a);
}

bool summa_bigint_fits_u64(const SummaBigInt_t* a) {
    return a != nullptr && !a->negative && a->length <= 2u;
}

bool summa_bigint_to_u64(const SummaBigInt_t* a, uint64_t* out) {
    if (!summa_bigint_fits_u64(a)) {
        return false;
    }
    uint64_t v = 0ULL;
    if (a->length >= 1u) {
        v = (uint64_t)a->limbs[0];
    }
    if (a->length == 2u) {
        v |= ((uint64_t)a->limbs[1] << 32);
    }
    if (out != nullptr) {
        *out = v;
    }
    return true;
}

bool summa_bigint_fits_i64(const SummaBigInt_t* a) {
    return summa_bigint_to_i64(a, nullptr);
}

bool summa_bigint_to_i64(const SummaBigInt_t* a, int64_t* out) {
    if (a == nullptr || a->length > 2u) {
        return false;
    }
    if (a->length == 0u) {
        if (out != nullptr) {
            *out = 0;
        }
        return true;
    }
    uint64_t mag = (uint64_t)a->limbs[0];
    if (a->length == 2u) {
        mag |= ((uint64_t)a->limbs[1] << 32);
    }
    if (!a->negative) {
        if (mag > (uint64_t)INT64_MAX) {
            return false;
        }
        if (out != nullptr) {
            *out = (int64_t)mag;
        }
        return true;
    }
    const uint64_t min_mag = (uint64_t)INT64_MAX + 1ULL;
    if (mag > min_mag) {
        return false;
    }
    if (out != nullptr) {
        *out = (mag == min_mag) ? INT64_MIN : -(int64_t)mag;
    }
    return true;
}

size_t summa_bigint_bit_length(const SummaBigInt_t* a) {
    if (a == nullptr || a->length == 0u) {
        return 0u;
    }
    const size_t   top = a->length - 1u;
    const unsigned lz  = summa_bigint_clz32(a->limbs[top]);
    return top * 32u + (32u - lz);
}

bool summa_bigint_get_bit(const SummaBigInt_t* a, size_t bit_idx) {
    if (a == nullptr) {
        return false;
    }
    const size_t limb = bit_idx / 32u;
    if (limb >= a->length) {
        return false;
    }
    return ((a->limbs[limb] >> (bit_idx % 32u)) & 1u) != 0u;
}

int summa_bigint_cmp_abs(const SummaBigInt_t* a, const SummaBigInt_t* b) {
    const size_t al = (a != nullptr) ? a->length : 0u;
    const size_t bl = (b != nullptr) ? b->length : 0u;
    if (al != bl) {
        return al < bl ? -1 : 1;
    }
    for (size_t i = al; i > 0u; i--) {
        const uint32_t av = a->limbs[i - 1u];
        const uint32_t bv = b->limbs[i - 1u];
        if (av != bv) {
            return av < bv ? -1 : 1;
        }
    }
    return 0;
}

int summa_bigint_cmp(const SummaBigInt_t* a, const SummaBigInt_t* b) {
    const bool az = summa_bigint_is_zero(a);
    const bool bz = summa_bigint_is_zero(b);
    if (az && bz) {
        return 0;
    }
    const bool aneg = !az && a->negative;
    const bool bneg = !bz && b->negative;
    if (aneg != bneg) {
        return aneg ? -1 : 1;
    }
    const int c = summa_bigint_cmp_abs(a, b);
    return aneg ? -c : c;
}

int summa_bigint_cmp_i64(const SummaBigInt_t* a, int64_t b) {
    SummaBigInt_t tmp = {};
    summa_bigint_init_i64(&tmp, b);
    const int c = summa_bigint_cmp(a, &tmp);
    summa_bigint_dispose(&tmp);
    return c;
}

static bool summa_bigint_add_mag(SummaBigInt res, const SummaBigInt_t* a, const SummaBigInt_t* b) {
    const size_t max_len = a->length > b->length ? a->length : b->length;
    if (!summa_bigint_reserve(res, max_len + 1u)) {
        return false;
    }
    uint64_t carry = 0ULL;
    for (size_t i = 0u; i < max_len; i++) {
        const uint64_t av  = i < a->length ? (uint64_t)a->limbs[i] : 0ULL;
        const uint64_t bv  = i < b->length ? (uint64_t)b->limbs[i] : 0ULL;
        const uint64_t sum = av + bv + carry;
        res->limbs[i]      = (uint32_t)(sum & UINT64_C(0xFFFFFFFF));
        carry              = sum >> 32;
    }
    res->length = max_len;
    if (carry != 0ULL) {
        res->limbs[res->length++] = (uint32_t)carry;
    }
    summa_bigint_trim(res);
    return true;
}

/* Precondition: |a| >= |b|. */
static bool summa_bigint_sub_mag(SummaBigInt res, const SummaBigInt_t* a, const SummaBigInt_t* b) {
    if (!summa_bigint_reserve(res, a->length)) {
        return false;
    }
    uint64_t borrow = 0ULL;
    for (size_t i = 0u; i < a->length; i++) {
        const uint64_t av = (uint64_t)a->limbs[i];
        const uint64_t bv = (i < b->length ? (uint64_t)b->limbs[i] : 0ULL) + borrow;
        if (av >= bv) {
            res->limbs[i] = (uint32_t)(av - bv);
            borrow        = 0ULL;
        } else {
            res->limbs[i] = (uint32_t)((UINT64_C(1) << 32) + av - bv);
            borrow        = 1ULL;
        }
    }
    res->length = a->length;
    summa_bigint_trim(res);
    return true;
}

bool summa_bigint_add(SummaBigInt out, const SummaBigInt_t* a, const SummaBigInt_t* b) {
    if (summa_bigint_is_zero(a)) {
        return summa_bigint_set_copy(out, b);
    }
    if (summa_bigint_is_zero(b)) {
        return summa_bigint_set_copy(out, a);
    }
    SummaBigInt_t res = {};
    bool          ok  = false;
    if (a->negative == b->negative) {
        ok           = summa_bigint_add_mag(&res, a, b);
        res.negative = ok && res.length > 0u && a->negative;
    } else {
        const int cmp = summa_bigint_cmp_abs(a, b);
        if (cmp == 0) {
            summa_bigint_move(out, &res);
            return true;
        }
        if (cmp > 0) {
            ok           = summa_bigint_sub_mag(&res, a, b);
            res.negative = ok && res.length > 0u && a->negative;
        } else {
            ok           = summa_bigint_sub_mag(&res, b, a);
            res.negative = ok && res.length > 0u && b->negative;
        }
    }
    if (!ok) {
        summa_bigint_dispose(&res);
        return false;
    }
    summa_bigint_move(out, &res);
    return true;
}

bool summa_bigint_sub(SummaBigInt out, const SummaBigInt_t* a, const SummaBigInt_t* b) {
    if (summa_bigint_is_zero(b)) {
        return summa_bigint_set_copy(out, a);
    }
    SummaBigInt_t neg_b = {
        .limbs    = b->limbs,
        .length   = b->length,
        .capacity = b->capacity,
        .negative = !b->negative,
    };
    return summa_bigint_add(out, a, &neg_b);
}

bool summa_bigint_mul(SummaBigInt out, const SummaBigInt_t* a, const SummaBigInt_t* b) {
    if (summa_bigint_is_zero(a) || summa_bigint_is_zero(b)) {
        return summa_bigint_set_u64(out, 0ULL);
    }
    if (a->length > SUMMA_BIGINT_MAX_LIMBS || b->length > SUMMA_BIGINT_MAX_LIMBS - a->length) {
        return false;
    }
    SummaBigInt_t res = {};
    if (!summa_bigint_reserve(&res, a->length + b->length)) {
        return false;
    }
    memset(res.limbs, 0, (a->length + b->length) * sizeof(uint32_t));
    for (size_t i = 0u; i < a->length; i++) {
        uint64_t       carry = 0ULL;
        const uint64_t av    = (uint64_t)a->limbs[i];
        for (size_t j = 0u; j < b->length; j++) {
            const uint64_t cur = (uint64_t)res.limbs[i + j] + av * (uint64_t)b->limbs[j] + carry;
            res.limbs[i + j]   = (uint32_t)(cur & UINT64_C(0xFFFFFFFF));
            carry              = cur >> 32;
        }
        res.limbs[i + b->length] = (uint32_t)carry;
    }
    res.length   = a->length + b->length;
    res.negative = (a->negative != b->negative);
    summa_bigint_trim(&res);
    summa_bigint_move(out, &res);
    return true;
}

bool summa_bigint_mul_u32(SummaBigInt out, const SummaBigInt_t* a, uint32_t m) {
    if (summa_bigint_is_zero(a) || m == 0u) {
        return summa_bigint_set_u64(out, 0ULL);
    }
    SummaBigInt_t res = {};
    if (!summa_bigint_reserve(&res, a->length + 1u)) {
        return false;
    }
    uint64_t carry = 0ULL;
    for (size_t i = 0u; i < a->length; i++) {
        const uint64_t cur = (uint64_t)a->limbs[i] * (uint64_t)m + carry;
        res.limbs[i]       = (uint32_t)(cur & UINT64_C(0xFFFFFFFF));
        carry              = cur >> 32;
    }
    res.length = a->length;
    if (carry != 0ULL) {
        res.limbs[res.length++] = (uint32_t)carry;
    }
    res.negative = a->negative;
    summa_bigint_trim(&res);
    summa_bigint_move(out, &res);
    return true;
}

bool summa_bigint_add_u32(SummaBigInt out, const SummaBigInt_t* a, uint32_t k) {
    SummaBigInt_t rhs = {};
    summa_bigint_init_u64(&rhs, (uint64_t)k);
    const bool ok = summa_bigint_add(out, a, &rhs);
    summa_bigint_dispose(&rhs);
    return ok;
}

bool summa_bigint_shl(SummaBigInt out, const SummaBigInt_t* a, size_t bits) {
    if (summa_bigint_is_zero(a)) {
        return summa_bigint_set_u64(out, 0ULL);
    }
    if (bits == 0u) {
        return summa_bigint_set_copy(out, a);
    }
    const size_t   word_shift = bits / 32u;
    const unsigned bit_shift  = (unsigned)(bits % 32u);
    const size_t   extra      = bit_shift > 0u ? 1u : 0u;
    if (a->length > SUMMA_BIGINT_MAX_LIMBS || word_shift > SUMMA_BIGINT_MAX_LIMBS - a->length ||
        extra > SUMMA_BIGINT_MAX_LIMBS - a->length - word_shift) {
        return false;
    }

    SummaBigInt_t res = {};
    if (!summa_bigint_reserve(&res, a->length + word_shift + extra)) {
        return false;
    }
    if (word_shift > 0u) {
        memset(res.limbs, 0, word_shift * sizeof(uint32_t));
    }
    if (bit_shift == 0u) {
        memcpy(res.limbs + word_shift, a->limbs, a->length * sizeof(uint32_t));
        res.length = a->length + word_shift;
    } else {
        uint32_t carry = 0u;
        for (size_t i = 0u; i < a->length; i++) {
            const uint32_t v          = a->limbs[i];
            res.limbs[word_shift + i] = (v << bit_shift) | carry;
            carry                     = v >> (32u - bit_shift);
        }
        res.limbs[word_shift + a->length] = carry;
        res.length                        = a->length + word_shift + 1u;
    }
    res.negative = a->negative;
    summa_bigint_trim(&res);
    summa_bigint_move(out, &res);
    return true;
}

bool summa_bigint_shr(SummaBigInt out, const SummaBigInt_t* a, size_t bits) {
    if (summa_bigint_is_zero(a)) {
        return summa_bigint_set_u64(out, 0ULL);
    }
    if (bits == 0u) {
        return summa_bigint_set_copy(out, a);
    }
    const size_t   word_shift = bits / 32u;
    const unsigned bit_shift  = (unsigned)(bits % 32u);
    if (word_shift >= a->length) {
        return summa_bigint_set_u64(out, 0ULL);
    }
    const size_t  new_len = a->length - word_shift;
    SummaBigInt_t res     = {};
    if (new_len > SUMMA_BIGINT_MAX_LIMBS || !summa_bigint_reserve(&res, new_len)) {
        return false;
    }
    if (bit_shift == 0u) {
        memcpy(res.limbs, a->limbs + word_shift, new_len * sizeof(uint32_t));
    } else {
        for (size_t i = 0u; i < new_len; i++) {
            const uint32_t lo = a->limbs[word_shift + i] >> bit_shift;
            const uint32_t hi =
                (word_shift + i + 1u < a->length) ? (a->limbs[word_shift + i + 1u] << (32u - bit_shift)) : 0u;
            res.limbs[i] = lo | hi;
        }
    }
    res.length   = new_len;
    res.negative = a->negative;
    summa_bigint_trim(&res);
    summa_bigint_move(out, &res);
    return true;
}

static bool summa_bigint_divmod_u32(SummaBigInt out_q, uint32_t* out_r, const SummaBigInt_t* a, uint32_t d) {
    if (d == 0u) {
        return false;
    }
    if (a->length == 0u) {
        if (out_q != nullptr) {
            summa_bigint_set_u64(out_q, 0ULL);
        }
        if (out_r != nullptr) {
            *out_r = 0u;
        }
        return true;
    }
    SummaBigInt_t q_tmp = {};
    if (out_q != nullptr && !summa_bigint_reserve(&q_tmp, a->length)) {
        return false;
    }
    uint64_t rem = 0ULL;
    for (size_t i = a->length; i > 0u; i--) {
        const uint64_t cur = (rem << 32) | (uint64_t)a->limbs[i - 1u];
        const uint32_t qd  = (uint32_t)(cur / (uint64_t)d);
        rem                = cur % (uint64_t)d;
        if (out_q != nullptr) {
            q_tmp.limbs[i - 1u] = qd;
        }
    }
    if (out_q != nullptr) {
        q_tmp.length   = a->length;
        q_tmp.negative = false;
        summa_bigint_trim(&q_tmp);
        summa_bigint_move(out_q, &q_tmp);
    }
    if (out_r != nullptr) {
        *out_r = (uint32_t)rem;
    }
    return true;
}

bool summa_bigint_divmod(SummaBigInt out_q, SummaBigInt out_r, const SummaBigInt_t* a, const SummaBigInt_t* b) {
    if (summa_bigint_is_zero(b)) {
        return false;
    }
    const bool q_neg = a->negative != b->negative;
    const bool r_neg = a->negative;

    if (summa_bigint_is_zero(a)) {
        if (out_q != nullptr && !summa_bigint_set_u64(out_q, 0ULL)) {
            return false;
        }
        if (out_r != nullptr && !summa_bigint_set_u64(out_r, 0ULL)) {
            return false;
        }
        return true;
    }

    const int abs_cmp = summa_bigint_cmp_abs(a, b);
    if (abs_cmp < 0) {
        SummaBigInt_t r_copy = {};
        if (out_r != nullptr) {
            if (!summa_bigint_set_copy(&r_copy, a)) {
                return false;
            }
            r_copy.negative = r_neg && r_copy.length > 0u;
        }
        if (out_q != nullptr && !summa_bigint_set_u64(out_q, 0ULL)) {
            summa_bigint_dispose(&r_copy);
            return false;
        }
        if (out_r != nullptr) {
            summa_bigint_move(out_r, &r_copy);
        }
        return true;
    }

    if (b->length == 1u) {
        SummaBigInt_t q_tmp = {};
        uint32_t      rem32 = 0u;
        if (!summa_bigint_divmod_u32(out_q != nullptr ? &q_tmp : nullptr, &rem32, a, b->limbs[0])) {
            return false;
        }
        if (out_q != nullptr) {
            q_tmp.negative = q_neg && q_tmp.length > 0u;
            summa_bigint_move(out_q, &q_tmp);
        }
        if (out_r != nullptr) {
            if (!summa_bigint_set_u64(out_r, (uint64_t)rem32)) {
                return false;
            }
            if (rem32 != 0u) {
                out_r->negative = r_neg;
            }
        }
        return true;
    }

    /* Knuth Algorithm D (multi-limb base 2^32 division). */
    const size_t   n     = b->length;
    const size_t   m     = a->length;
    const unsigned shift = summa_bigint_clz32(b->limbs[n - 1u]);

    SummaBigInt_t un = {};
    SummaBigInt_t vn = {};
    SummaBigInt_t q  = {};
    if (!summa_bigint_reserve(&un, m + 1u) || !summa_bigint_shl(&vn, b, shift) ||
        (out_q != nullptr && !summa_bigint_reserve(&q, m - n + 1u))) {
        summa_bigint_dispose(&un);
        summa_bigint_dispose(&vn);
        summa_bigint_dispose(&q);
        return false;
    }
    vn.negative = false;
    if (!summa_bigint_shl(&un, a, shift) || !summa_bigint_reserve(&un, m + 1u)) {
        summa_bigint_dispose(&un);
        summa_bigint_dispose(&vn);
        summa_bigint_dispose(&q);
        return false;
    }
    un.negative = false;
    for (size_t idx = un.length; idx <= m; idx++) {
        un.limbs[idx] = 0u;
    }

    const uint64_t B  = UINT64_C(1) << 32;
    const uint64_t v1 = (uint64_t)vn.limbs[n - 1u];
    const uint64_t v2 = (uint64_t)vn.limbs[n - 2u];

    for (size_t j = m - n + 1u; j-- > 0u;) {
        const uint64_t u2   = ((uint64_t)un.limbs[j + n] << 32) | (uint64_t)un.limbs[j + n - 1u];
        uint64_t       qhat = u2 / v1;
        uint64_t       rhat = u2 % v1;

        for (;;) {
            if (qhat >= B || qhat * v2 > (rhat << 32) + (uint64_t)un.limbs[j + n - 2u]) {
                qhat--;
                rhat += v1;
                if (rhat < B) {
                    continue;
                }
            }
            break;
        }

        uint64_t carry = 0ULL;
        for (size_t i = 0u; i < n; i++) {
            const uint64_t prod = qhat * (uint64_t)vn.limbs[i] + carry;
            const uint32_t sub  = (uint32_t)(prod & UINT64_C(0xFFFFFFFF));
            carry               = prod >> 32;
            if (un.limbs[j + i] < sub) {
                carry++;
            }
            un.limbs[j + i] -= sub;
        }

        if ((uint64_t)un.limbs[j + n] < carry) {
            qhat--;
            uint64_t add_c = 0ULL;
            for (size_t i = 0u; i < n; i++) {
                const uint64_t sum = (uint64_t)un.limbs[j + i] + (uint64_t)vn.limbs[i] + add_c;
                un.limbs[j + i]    = (uint32_t)(sum & UINT64_C(0xFFFFFFFF));
                add_c              = sum >> 32;
            }
            un.limbs[j + n] = (uint32_t)((uint64_t)un.limbs[j + n] + add_c - carry);
        } else {
            un.limbs[j + n] = (uint32_t)((uint64_t)un.limbs[j + n] - carry);
        }

        if (out_q != nullptr) {
            q.limbs[j] = (uint32_t)qhat;
        }
    }

    if (out_q != nullptr) {
        q.length = m - n + 1u;
        summa_bigint_trim(&q);
        q.negative = q_neg && q.length > 0u;
        summa_bigint_move(out_q, &q);
    } else {
        summa_bigint_dispose(&q);
    }

    if (out_r != nullptr) {
        un.length = n;
        summa_bigint_trim(&un);
        if (!summa_bigint_shr(&un, &un, shift)) {
            summa_bigint_dispose(&un);
            summa_bigint_dispose(&vn);
            return false;
        }
        un.negative = r_neg && un.length > 0u;
        summa_bigint_move(out_r, &un);
    } else {
        summa_bigint_dispose(&un);
    }

    summa_bigint_dispose(&vn);
    return true;
}

bool summa_bigint_gcd(SummaBigInt out, const SummaBigInt_t* a, const SummaBigInt_t* b) {
    SummaBigInt_t x = {};
    SummaBigInt_t y = {};
    SummaBigInt_t r = {};
    if (!summa_bigint_set_copy(&x, a) || !summa_bigint_set_copy(&y, b)) {
        summa_bigint_dispose(&x);
        summa_bigint_dispose(&y);
        return false;
    }
    x.negative = false;
    y.negative = false;
    while (!summa_bigint_is_zero(&y)) {
        if (!summa_bigint_divmod(nullptr, &r, &x, &y)) {
            summa_bigint_dispose(&x);
            summa_bigint_dispose(&y);
            summa_bigint_dispose(&r);
            return false;
        }
        summa_bigint_move(&x, &y);
        summa_bigint_move(&y, &r);
    }
    summa_bigint_dispose(&y);
    summa_bigint_dispose(&r);
    summa_bigint_move(out, &x);
    return true;
}

bool summa_bigint_lcm(SummaBigInt out, const SummaBigInt_t* a, const SummaBigInt_t* b) {
    if (summa_bigint_is_zero(a) || summa_bigint_is_zero(b)) {
        return summa_bigint_set_u64(out, 0ULL);
    }
    SummaBigInt_t g = {};
    SummaBigInt_t q = {};
    if (!summa_bigint_gcd(&g, a, b) || !summa_bigint_divmod(&q, nullptr, a, &g) || !summa_bigint_mul(out, &q, b)) {
        summa_bigint_dispose(&g);
        summa_bigint_dispose(&q);
        return false;
    }
    out->negative = false;
    summa_bigint_dispose(&g);
    summa_bigint_dispose(&q);
    return true;
}

bool summa_bigint_pow_u64(SummaBigInt out, const SummaBigInt_t* base, uint64_t exp) {
    SummaBigInt_t res = {};
    SummaBigInt_t b   = {};
    if (!summa_bigint_set_u64(&res, 1ULL) || !summa_bigint_set_copy(&b, base)) {
        summa_bigint_dispose(&res);
        summa_bigint_dispose(&b);
        return false;
    }
    while (exp > 0ULL) {
        if ((exp & 1ULL) != 0ULL) {
            if (!summa_bigint_mul(&res, &res, &b)) {
                summa_bigint_dispose(&res);
                summa_bigint_dispose(&b);
                return false;
            }
        }
        exp >>= 1;
        if (exp > 0ULL) {
            if (!summa_bigint_mul(&b, &b, &b)) {
                summa_bigint_dispose(&res);
                summa_bigint_dispose(&b);
                return false;
            }
        }
    }
    summa_bigint_dispose(&b);
    summa_bigint_move(out, &res);
    return true;
}

bool summa_bigint_isqrt(SummaBigInt out_root, SummaBigInt out_rem, const SummaBigInt_t* n) {
    if (summa_bigint_is_negative(n)) {
        return false;
    }
    if (summa_bigint_is_zero(n)) {
        if (out_root != nullptr && !summa_bigint_set_u64(out_root, 0ULL)) {
            return false;
        }
        if (out_rem != nullptr && !summa_bigint_set_u64(out_rem, 0ULL)) {
            return false;
        }
        return true;
    }

    const size_t  bits  = summa_bigint_bit_length(n);
    const size_t  guess = (bits + 1u) / 2u;
    SummaBigInt_t x     = {};
    SummaBigInt_t q     = {};
    SummaBigInt_t next  = {};
    if (!summa_bigint_set_u64(&x, 1ULL) || !summa_bigint_shl(&x, &x, guess)) {
        summa_bigint_dispose(&x);
        return false;
    }

    for (;;) {
        if (!summa_bigint_divmod(&q, nullptr, n, &x) || !summa_bigint_add(&next, &x, &q) ||
            !summa_bigint_shr(&next, &next, 1u)) {
            summa_bigint_dispose(&x);
            summa_bigint_dispose(&q);
            summa_bigint_dispose(&next);
            return false;
        }
        if (summa_bigint_cmp(&next, &x) >= 0) {
            break;
        }
        summa_bigint_move(&x, &next);
    }

    summa_bigint_dispose(&q);
    summa_bigint_dispose(&next);

    if (out_rem != nullptr) {
        SummaBigInt_t sq = {};
        if (!summa_bigint_mul(&sq, &x, &x) || !summa_bigint_sub(out_rem, n, &sq)) {
            summa_bigint_dispose(&sq);
            summa_bigint_dispose(&x);
            return false;
        }
        summa_bigint_dispose(&sq);
    }
    if (out_root != nullptr) {
        summa_bigint_move(out_root, &x);
    } else {
        summa_bigint_dispose(&x);
    }
    return true;
}

double summa_bigint_to_double(const SummaBigInt_t* a) {
    SummaBigInt_t one = {};
    summa_bigint_init_u64(&one, 1ULL);
    const double d = summa_bigint_div_to_double(a, &one);
    summa_bigint_dispose(&one);
    return d;
}

bool summa_bigint_from_double_exact(double d, SummaBigInt out_num, SummaBigInt out_den) {
    if (!isfinite(d)) {
        return false;
    }
    if (d == 0.0) {
        return summa_bigint_set_u64(out_num, 0ULL) && summa_bigint_set_u64(out_den, 1ULL);
    }
    const bool neg  = signbit(d);
    int        exp  = 0;
    uint64_t   mant = (uint64_t)ldexp(frexp(fabs(d), &exp), 53);
    int        sh   = exp - 53;
    if (mant != 0ULL) {
        const unsigned tz = summa_bigint_ctz64(mant);
        mant >>= tz;
        sh += (int)tz;
    }

    SummaBigInt_t num = {};
    SummaBigInt_t den = {};
    bool          ok  = summa_bigint_set_u64(&num, mant) && summa_bigint_set_u64(&den, 1ULL);
    if (ok && sh > 0) {
        ok = summa_bigint_shl(&num, &num, (size_t)sh);
    } else if (ok && sh < 0) {
        ok = summa_bigint_shl(&den, &den, (size_t)(-sh));
    }
    if (!ok) {
        summa_bigint_dispose(&num);
        summa_bigint_dispose(&den);
        return false;
    }
    num.negative = neg;
    summa_bigint_move(out_num, &num);
    summa_bigint_move(out_den, &den);
    return true;
}

double summa_bigint_div_to_double(const SummaBigInt_t* num, const SummaBigInt_t* den) {
    if (summa_bigint_is_zero(den)) {
        if (summa_bigint_is_zero(num)) {
            return NAN;
        }
        return (num->negative != den->negative) ? -INFINITY : INFINITY;
    }
    if (summa_bigint_is_zero(num)) {
        return (num->negative != den->negative) ? -0.0 : 0.0;
    }

    const bool      neg      = (num->negative != den->negative);
    const size_t    nb       = summa_bigint_bit_length(num);
    const size_t    db       = summa_bigint_bit_length(den);
    const ptrdiff_t exp_diff = (ptrdiff_t)nb - (ptrdiff_t)db;
    if (exp_diff > 1025) {
        return neg ? -INFINITY : INFINITY;
    }
    if (exp_diff < -1076) {
        return neg ? -0.0 : 0.0;
    }

    SummaBigInt_t n_abs = {};
    SummaBigInt_t d_abs = {};
    SummaBigInt_t q     = {};
    SummaBigInt_t rem   = {};
    if (!summa_bigint_set_copy(&n_abs, num) || !summa_bigint_set_copy(&d_abs, den)) {
        summa_bigint_dispose(&n_abs);
        summa_bigint_dispose(&d_abs);
        return NAN;
    }
    n_abs.negative = false;
    d_abs.negative = false;

    /* First estimate floor(log2(|num/den|)) accurately using 55-bit scaled division. */
    const int64_t target_shift = (int64_t)55 - (int64_t)exp_diff;
    SummaBigInt_t s_num        = {};
    SummaBigInt_t s_den        = {};
    bool          ok           = true;
    if (target_shift >= 0) {
        ok = summa_bigint_shl(&s_num, &n_abs, (size_t)target_shift) && summa_bigint_set_copy(&s_den, &d_abs);
    } else {
        ok = summa_bigint_set_copy(&s_num, &n_abs) && summa_bigint_shl(&s_den, &d_abs, (size_t)(-target_shift));
    }
    if (!ok || !summa_bigint_divmod(&q, nullptr, &s_num, &s_den)) {
        summa_bigint_dispose(&n_abs);
        summa_bigint_dispose(&d_abs);
        summa_bigint_dispose(&s_num);
        summa_bigint_dispose(&s_den);
        summa_bigint_dispose(&q);
        return NAN;
    }
    const int64_t q_bits = (int64_t)summa_bigint_bit_length(&q);
    const int64_t e2     = (q_bits - 1) - target_shift;
    if (e2 > 1023) {
        summa_bigint_dispose(&n_abs);
        summa_bigint_dispose(&d_abs);
        summa_bigint_dispose(&s_num);
        summa_bigint_dispose(&s_den);
        summa_bigint_dispose(&q);
        return neg ? -INFINITY : INFINITY;
    }
    if (e2 < -1075) {
        summa_bigint_dispose(&n_abs);
        summa_bigint_dispose(&d_abs);
        summa_bigint_dispose(&s_num);
        summa_bigint_dispose(&s_den);
        summa_bigint_dispose(&q);
        return neg ? -0.0 : 0.0;
    }

    /* Second step: round once directly at exact IEEE-754 significand grid (no double rounding). */
    const int64_t scale = (e2 >= -1022) ? (52 - e2) : 1074;
    if (scale >= 0) {
        ok = summa_bigint_shl(&s_num, &n_abs, (size_t)scale) && summa_bigint_set_copy(&s_den, &d_abs);
    } else {
        ok = summa_bigint_set_copy(&s_num, &n_abs) && summa_bigint_shl(&s_den, &d_abs, (size_t)(-scale));
    }

    uint64_t mant = 0ULL;
    if (ok && summa_bigint_divmod(&q, &rem, &s_num, &s_den) && summa_bigint_to_u64(&q, &mant)) {
        SummaBigInt_t twice_rem = {};
        if (summa_bigint_shl(&twice_rem, &rem, 1u)) {
            const int tie_cmp = summa_bigint_cmp_abs(&twice_rem, &s_den);
            if (tie_cmp > 0 || (tie_cmp == 0 && (mant & 1ULL) != 0ULL)) {
                mant++;
            }
        }
        summa_bigint_dispose(&twice_rem);
    }

    const double mag = ldexp((double)mant, (int)(-scale));
    summa_bigint_dispose(&n_abs);
    summa_bigint_dispose(&d_abs);
    summa_bigint_dispose(&s_num);
    summa_bigint_dispose(&s_den);
    summa_bigint_dispose(&q);
    summa_bigint_dispose(&rem);
    return neg ? -mag : mag;
}

int summa_bigint_rational_cmp_double(const SummaBigInt_t* num, const SummaBigInt_t* den, double d) {
    if (isnan(d)) {
        return -2;
    }
    if (isinf(d)) {
        return d > 0.0 ? -1 : 1;
    }
    SummaBigInt_t dn  = {};
    SummaBigInt_t dd  = {};
    SummaBigInt_t lhs = {};
    SummaBigInt_t rhs = {};
    if (!summa_bigint_from_double_exact(d, &dn, &dd) || !summa_bigint_mul(&lhs, num, &dd) ||
        !summa_bigint_mul(&rhs, &dn, den)) {
        summa_bigint_dispose(&dn);
        summa_bigint_dispose(&dd);
        summa_bigint_dispose(&lhs);
        summa_bigint_dispose(&rhs);
        return -2;
    }
    int c = summa_bigint_cmp(&lhs, &rhs);
    if (summa_bigint_is_negative(den)) {
        c = -c;
    }
    summa_bigint_dispose(&dn);
    summa_bigint_dispose(&dd);
    summa_bigint_dispose(&lhs);
    summa_bigint_dispose(&rhs);
    return c;
}

bool summa_bigint_from_string(SummaBigInt out, const char* str, size_t len, int radix) {
    if (out == nullptr || str == nullptr || len == 0u || radix < 2 || radix > 36) {
        return false;
    }
    size_t pos = 0u;
    bool   neg = false;
    if (str[pos] == '+' || str[pos] == '-') {
        neg = (str[pos] == '-');
        pos++;
    }
    if (pos >= len) {
        return false;
    }

    SummaBigInt_t  res       = {};
    uint32_t       chunk     = 0u;
    uint32_t       chunk_mul = 1u;
    const uint32_t limit     = UINT32_MAX / (uint32_t)radix;

    for (; pos < len; pos++) {
        const char ch = str[pos];
        int        dg = -1;
        if (ch >= '0' && ch <= '9') {
            dg = ch - '0';
        } else if (ch >= 'a' && ch <= 'z') {
            dg = ch - 'a' + 10;
        } else if (ch >= 'A' && ch <= 'Z') {
            dg = ch - 'A' + 10;
        }
        if (dg < 0 || dg >= radix) {
            summa_bigint_dispose(&res);
            return false;
        }
        if (chunk_mul > limit) {
            if (!summa_bigint_mul_u32(&res, &res, chunk_mul) || !summa_bigint_add_u32(&res, &res, chunk)) {
                summa_bigint_dispose(&res);
                return false;
            }
            chunk     = (uint32_t)dg;
            chunk_mul = (uint32_t)radix;
        } else {
            chunk     = chunk * (uint32_t)radix + (uint32_t)dg;
            chunk_mul = chunk_mul * (uint32_t)radix;
        }
    }
    if (chunk_mul > 1u) {
        if (!summa_bigint_mul_u32(&res, &res, chunk_mul) || !summa_bigint_add_u32(&res, &res, chunk)) {
            summa_bigint_dispose(&res);
            return false;
        }
    }
    res.negative = neg && res.length > 0u;
    summa_bigint_move(out, &res);
    return true;
}

char* summa_bigint_to_string(const SummaBigInt_t* a, int radix) {
    if (radix < 2 || radix > 36) {
        return nullptr;
    }
    if (summa_bigint_is_zero(a)) {
        char* zero = malloc(2u);
        if (zero != nullptr) {
            zero[0] = '0';
            zero[1] = '\0';
        }
        return zero;
    }

    const size_t bits = summa_bigint_bit_length(a);
    const size_t est  = bits + 4u;
    char*        rev  = malloc(est);
    if (rev == nullptr) {
        return nullptr;
    }
    size_t rev_len = 0u;

    /* Fast base-2^k extraction for binary/octal/hex. */
    if (radix == 2 || radix == 4 || radix == 8 || radix == 16 || radix == 32) {
        const unsigned step = radix == 2 ? 1u : (radix == 4 ? 2u : (radix == 8 ? 3u : (radix == 16 ? 4u : 5u)));
        for (size_t b = 0u; b < bits; b += step) {
            unsigned dg = 0u;
            for (unsigned k = 0u; k < step && b + k < bits; k++) {
                if (summa_bigint_get_bit(a, b + k)) {
                    dg |= (1u << k);
                }
            }
            rev[rev_len++] = (char)(dg < 10u ? ('0' + dg) : ('a' + (dg - 10u)));
        }
    } else {
        /* Chunked division by the largest power of `radix` <= UINT32_MAX. */
        uint32_t base      = (uint32_t)radix;
        unsigned digits_pc = 1u;
        while (base <= UINT32_MAX / (uint32_t)radix) {
            base *= (uint32_t)radix;
            digits_pc++;
        }

        SummaBigInt_t tmp = {};
        if (!summa_bigint_set_copy(&tmp, a)) {
            free(rev);
            return nullptr;
        }
        tmp.negative = false;

        while (!summa_bigint_is_zero(&tmp)) {
            uint32_t rem = 0u;
            if (!summa_bigint_divmod_u32(&tmp, &rem, &tmp, base)) {
                summa_bigint_dispose(&tmp);
                free(rev);
                return nullptr;
            }
            const bool last = summa_bigint_is_zero(&tmp);
            for (unsigned d = 0u; d < digits_pc; d++) {
                const unsigned dg = (unsigned)(rem % (uint32_t)radix);
                rev[rev_len++]    = (char)(dg < 10u ? ('0' + dg) : ('a' + (dg - 10u)));
                rem /= (uint32_t)radix;
                if (last && rem == 0u) {
                    break;
                }
            }
        }
        summa_bigint_dispose(&tmp);
    }

    const size_t sign_len = a->negative ? 1u : 0u;
    char*        out      = malloc(sign_len + rev_len + 1u);
    if (out == nullptr) {
        free(rev);
        return nullptr;
    }
    size_t pos = 0u;
    if (a->negative) {
        out[pos++] = '-';
    }
    for (size_t i = rev_len; i > 0u; i--) {
        out[pos++] = rev[i - 1u];
    }
    out[pos] = '\0';
    free(rev);
    return out;
}

#endif /* SUMMA_BIGINT_IMPLEMENTATION_ONCE */
#endif /* SUMMA_BIGINT_IMPLEMENTATION */
