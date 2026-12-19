#ifndef SUMMA_BLOOM_H
#define SUMMA_BLOOM_H

/*
 * summa/bloom/bloom.h — Probabilistic data structures in pure ISO C23.
 *
 * Includes:
 *   - MurmurHash3 x64 128-bit and 64-bit hashes (alignment-safe)
 *   - Classic Bloom filter (enhanced double hashing, union/intersect, SBF1 codec)
 *   - Counting Bloom filter (saturating 8-bit counters, multiplicity-safe removal)
 *   - HyperLogLog (precision 4..16, linear counting bias correction, SHL1 codec)
 *   - Count-Min Sketch (standard & conservative update, merge)
 *   - Reservoir Sampler (deterministic xoshiro256** Algorithm R)
 *
 * Zero external dependencies. No <math.h> required. C23.
 * Define SUMMA_BLOOM_IMPLEMENTATION in exactly one translation unit before including.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ── Constants ────────────────────────────────────────────────────────────── */

#define SUMMA_BLOOM_MAX_HASHES 64u
#define SUMMA_BLOOM_MAX_BITS (1ULL << 32)
#define SUMMA_BLOOM_HEADER_SIZE 36u
#define SUMMA_BLOOM_HLL_MIN_PREC 4u
#define SUMMA_BLOOM_HLL_MAX_PREC 16u
#define SUMMA_BLOOM_HLL_HDR_SIZE 16u
#define SUMMA_BLOOM_MAX_CMS_DEPTH 64u
#define SUMMA_BLOOM_MAX_CMS_CELLS (1ULL << 26)

/* ── Status ───────────────────────────────────────────────────────────────── */

typedef enum SummaBloomStatus {
    SUMMA_BLOOM_OK = 0,
    SUMMA_BLOOM_ERR_INVALID_ARG,
    SUMMA_BLOOM_ERR_ALLOC,
    SUMMA_BLOOM_ERR_INCOMPATIBLE,
    SUMMA_BLOOM_ERR_CORRUPT,
    SUMMA_BLOOM_ERR_CAPACITY,
} SummaBloomStatus;

const char* summa_bloom_status_str(SummaBloomStatus status);

/* ── Hashing ──────────────────────────────────────────────────────────────── */

void     summa_bloom_hash128(const void* data, size_t len, uint64_t seed, uint64_t* out_h1, uint64_t* out_h2);
uint64_t summa_bloom_hash64(const void* data, size_t len, uint64_t seed);

/* ── Classic Bloom Filter ─────────────────────────────────────────────────── */

typedef struct SummaBloomFilter {
    uint64_t* words;
    size_t    num_words;
    size_t    num_bits;
    uint32_t  num_hashes;
    uint64_t  seed;
    size_t    count;
} SummaBloomFilter;

SummaBloomStatus
summa_bloom_init(SummaBloomFilter* bf, size_t expected_items, double false_positive_rate, uint64_t seed);
SummaBloomStatus summa_bloom_init_raw(SummaBloomFilter* bf, size_t num_bits, uint32_t num_hashes, uint64_t seed);
void             summa_bloom_free(SummaBloomFilter* bf);
void             summa_bloom_clear(SummaBloomFilter* bf);

void summa_bloom_add(SummaBloomFilter* bf, const void* data, size_t len);
void summa_bloom_add_cstr(SummaBloomFilter* bf, const char* s);
bool summa_bloom_contains(const SummaBloomFilter* bf, const void* data, size_t len);
bool summa_bloom_contains_cstr(const SummaBloomFilter* bf, const char* s);

size_t summa_bloom_popcount(const SummaBloomFilter* bf);
double summa_bloom_fill_ratio(const SummaBloomFilter* bf);
double summa_bloom_estimate_count(const SummaBloomFilter* bf);
double summa_bloom_estimate_fpr(const SummaBloomFilter* bf);

SummaBloomStatus summa_bloom_union(SummaBloomFilter* dst, const SummaBloomFilter* src);
SummaBloomStatus summa_bloom_intersect(SummaBloomFilter* dst, const SummaBloomFilter* src);

size_t           summa_bloom_serialized_size(const SummaBloomFilter* bf);
SummaBloomStatus summa_bloom_serialize(const SummaBloomFilter* bf, uint8_t* out, size_t cap, size_t* out_len);
SummaBloomStatus summa_bloom_deserialize(SummaBloomFilter* bf, const uint8_t* data, size_t len);

/* ── Counting Bloom Filter ────────────────────────────────────────────────── */

typedef struct SummaCountingBloom {
    uint8_t* counters;
    size_t   num_counters;
    uint32_t num_hashes;
    uint64_t seed;
    size_t   count;
} SummaCountingBloom;

SummaBloomStatus
summa_cbloom_init(SummaCountingBloom* cbf, size_t expected_items, double false_positive_rate, uint64_t seed);
SummaBloomStatus
summa_cbloom_init_raw(SummaCountingBloom* cbf, size_t num_counters, uint32_t num_hashes, uint64_t seed);
void summa_cbloom_free(SummaCountingBloom* cbf);
void summa_cbloom_clear(SummaCountingBloom* cbf);

void    summa_cbloom_add(SummaCountingBloom* cbf, const void* data, size_t len);
bool    summa_cbloom_remove(SummaCountingBloom* cbf, const void* data, size_t len);
bool    summa_cbloom_contains(const SummaCountingBloom* cbf, const void* data, size_t len);
uint8_t summa_cbloom_min_count(const SummaCountingBloom* cbf, const void* data, size_t len);

/* ── HyperLogLog ──────────────────────────────────────────────────────────── */

typedef struct SummaHyperLogLog {
    uint8_t* registers;
    size_t   num_registers;
    uint8_t  precision;
    uint64_t seed;
} SummaHyperLogLog;

SummaBloomStatus summa_hll_init(SummaHyperLogLog* hll, uint8_t precision, uint64_t seed);
void             summa_hll_free(SummaHyperLogLog* hll);
void             summa_hll_clear(SummaHyperLogLog* hll);

void   summa_hll_add(SummaHyperLogLog* hll, const void* data, size_t len);
void   summa_hll_add_cstr(SummaHyperLogLog* hll, const char* s);
double summa_hll_count(const SummaHyperLogLog* hll);

SummaBloomStatus summa_hll_merge(SummaHyperLogLog* dst, const SummaHyperLogLog* src);

size_t           summa_hll_serialized_size(const SummaHyperLogLog* hll);
SummaBloomStatus summa_hll_serialize(const SummaHyperLogLog* hll, uint8_t* out, size_t cap, size_t* out_len);
SummaBloomStatus summa_hll_deserialize(SummaHyperLogLog* hll, const uint8_t* data, size_t len);

/* ── Count-Min Sketch ─────────────────────────────────────────────────────── */

typedef struct SummaCountMinSketch {
    uint64_t* table;
    size_t    width;
    size_t    depth;
    uint64_t  seed;
    uint64_t  total_count;
} SummaCountMinSketch;

SummaBloomStatus summa_cms_init(SummaCountMinSketch* cms, double epsilon, double delta, uint64_t seed);
SummaBloomStatus summa_cms_init_raw(SummaCountMinSketch* cms, size_t width, size_t depth, uint64_t seed);
void             summa_cms_free(SummaCountMinSketch* cms);
void             summa_cms_clear(SummaCountMinSketch* cms);

void     summa_cms_add(SummaCountMinSketch* cms, const void* data, size_t len, uint64_t count);
void     summa_cms_add_conservative(SummaCountMinSketch* cms, const void* data, size_t len, uint64_t count);
uint64_t summa_cms_query(const SummaCountMinSketch* cms, const void* data, size_t len);

SummaBloomStatus summa_cms_merge(SummaCountMinSketch* dst, const SummaCountMinSketch* src);

/* ── Reservoir Sampler ────────────────────────────────────────────────────── */

typedef struct SummaReservoir {
    uint64_t* items;
    size_t    capacity;
    size_t    count;
    uint64_t  seen;
    uint64_t  rng[4];
} SummaReservoir;

SummaBloomStatus summa_reservoir_init(SummaReservoir* r, size_t capacity, uint64_t seed);
void             summa_reservoir_free(SummaReservoir* r);
void             summa_reservoir_reset(SummaReservoir* r, uint64_t seed);
bool             summa_reservoir_offer(SummaReservoir* r, uint64_t item);
size_t           summa_reservoir_size(const SummaReservoir* r);
uint64_t         summa_reservoir_seen(const SummaReservoir* r);

#endif /* SUMMA_BLOOM_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_BLOOM_IMPLEMENTATION
#ifndef SUMMA_BLOOM_IMPLEMENTATION_ONCE
#define SUMMA_BLOOM_IMPLEMENTATION_ONCE

#include <limits.h>
#include <stdlib.h>
#include <string.h>

static constexpr double SUMMA_BLOOM__LN2   = 0.693147180559945309417232121458176568;
static constexpr double SUMMA_BLOOM__EULER = 2.718281828459045235360287471352662498;
static constexpr double SUMMA_BLOOM__SQRT2 = 1.414213562373095048801688724209698079;
static constexpr double SUMMA_BLOOM__INV_S = 0.707106781186547524400844362104849039;

/* ── Pure C23 Bit & Math Helpers ──────────────────────────────────────────── */

static uint64_t summa_bloom__rotl64(uint64_t x, unsigned r) {
    return (x << r) | (x >> (64u - r));
}

static uint64_t summa_bloom__mix64(uint64_t k) {
    k ^= k >> 33u;
    k *= 0xff51afd7ed558ccdULL;
    k ^= k >> 33u;
    k *= 0xc4ceb9fe1a85ec53ULL;
    k ^= k >> 33u;
    return k;
}

static unsigned summa_bloom__clz64(uint64_t x) {
    if (x == 0u) {
        return 64u;
    }
    unsigned n = 0u;
    if ((x & 0xffffffff00000000ULL) == 0u) {
        n += 32u;
        x <<= 32u;
    }
    if ((x & 0xffff000000000000ULL) == 0u) {
        n += 16u;
        x <<= 16u;
    }
    if ((x & 0xff00000000000000ULL) == 0u) {
        n += 8u;
        x <<= 8u;
    }
    if ((x & 0xf000000000000000ULL) == 0u) {
        n += 4u;
        x <<= 4u;
    }
    if ((x & 0xc000000000000000ULL) == 0u) {
        n += 2u;
        x <<= 2u;
    }
    if ((x & 0x8000000000000000ULL) == 0u) {
        n += 1u;
    }
    return n;
}

static unsigned summa_bloom__popcount64(uint64_t x) {
    x -= (x >> 1u) & 0x5555555555555555ULL;
    x = (x & 0x3333333333333333ULL) + ((x >> 2u) & 0x3333333333333333ULL);
    x = (x + (x >> 4u)) & 0x0f0f0f0f0f0f0f0fULL;
    return (unsigned)((x * 0x0101010101010101ULL) >> 56u);
}

static double summa_bloom__ln(double x) {
    if (!(x > 0.0)) {
        return 0.0;
    }
    int64_t k = 0;
    while (x > 4294967296.0) {
        x *= (1.0 / 4294967296.0);
        k += 32;
    }
    while (x < (1.0 / 4294967296.0)) {
        x *= 4294967296.0;
        k -= 32;
    }
    while (x > SUMMA_BLOOM__SQRT2) {
        x *= 0.5;
        k += 1;
    }
    while (x < SUMMA_BLOOM__INV_S) {
        x *= 2.0;
        k -= 1;
    }
    double t    = (x - 1.0) / (x + 1.0);
    double t2   = t * t;
    double term = t;
    double sum  = term;
    for (int i = 1; i <= 10; ++i) {
        term *= t2;
        sum += term / (double)(2 * i + 1);
    }
    return 2.0 * sum + (double)k * SUMMA_BLOOM__LN2;
}

static double summa_bloom__exp(double x) {
    if (x > 700.0) {
        x = 700.0;
    } else if (x < -700.0) {
        x = -700.0;
    }
    int64_t k    = (int64_t)(x / SUMMA_BLOOM__LN2 + (x >= 0.0 ? 0.5 : -0.5));
    double  r    = x - (double)k * SUMMA_BLOOM__LN2;
    double  term = 1.0;
    double  poly = 1.0;
    for (int i = 1; i <= 12; ++i) {
        term *= r / (double)i;
        poly += term;
    }
    double   scale = 1.0;
    double   base  = (k >= 0) ? 2.0 : 0.5;
    uint64_t uk    = (k >= 0) ? (uint64_t)k : (uint64_t)(-k);
    while (uk > 0u) {
        if ((uk & 1u) != 0u) {
            scale *= base;
        }
        uk >>= 1u;
        if (uk > 0u) {
            base *= base;
        }
    }
    return poly * scale;
}

static double summa_bloom__pow_u(double base, size_t exp) {
    double result = 1.0;
    double b      = base;
    while (exp > 0u) {
        if ((exp & 1u) != 0u) {
            result *= b;
        }
        exp >>= 1u;
        if (exp > 0u) {
            b *= b;
        }
    }
    return result;
}

static double summa_bloom__inv_pow2(uint8_t r) {
    if (r > 64u) {
        return 0.0;
    }
    double   result = 1.0;
    double   base   = 0.5;
    unsigned exp    = r;
    while (exp > 0u) {
        if ((exp & 1u) != 0u) {
            result *= base;
        }
        exp >>= 1u;
        if (exp > 0u) {
            base *= base;
        }
    }
    return result;
}

static uint64_t summa_bloom__sat_add_u64(uint64_t a, uint64_t b) {
    return (UINT64_MAX - a < b) ? UINT64_MAX : (a + b);
}

static uint32_t summa_bloom__rd_u32_le(const uint8_t* p) {
    return ((uint32_t)p[0]) | ((uint32_t)p[1] << 8u) | ((uint32_t)p[2] << 16u) | ((uint32_t)p[3] << 24u);
}

static void summa_bloom__wr_u32_le(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8u) & 0xffu);
    p[2] = (uint8_t)((v >> 16u) & 0xffu);
    p[3] = (uint8_t)((v >> 24u) & 0xffu);
}

static uint64_t summa_bloom__rd_u64_le(const uint8_t* p) {
    uint64_t lo = (uint64_t)summa_bloom__rd_u32_le(p);
    uint64_t hi = (uint64_t)summa_bloom__rd_u32_le(p + 4u);
    return lo | (hi << 32u);
}

static void summa_bloom__wr_u64_le(uint8_t* p, uint64_t v) {
    summa_bloom__wr_u32_le(p, (uint32_t)(v & 0xffffffffULL));
    summa_bloom__wr_u32_le(p + 4u, (uint32_t)(v >> 32u));
}

static bool summa_bloom__compute_params(size_t expected_items, double fpr, size_t* out_bits, uint32_t* out_hashes) {
    if (expected_items == 0u || !(fpr > 0.0) || !(fpr < 1.0)) {
        return false;
    }
    double n   = (double)expected_items;
    double m_f = -n * summa_bloom__ln(fpr) / (SUMMA_BLOOM__LN2 * SUMMA_BLOOM__LN2);
    size_t m   = 64u;
    if (m_f >= (double)SUMMA_BLOOM_MAX_BITS) {
        m = (size_t)SUMMA_BLOOM_MAX_BITS;
    } else if (m_f > 64.0) {
        uint64_t mi = (uint64_t)m_f;
        m           = (m_f > (double)mi) ? (size_t)(mi + 1u) : (size_t)mi;
    }
    double   k_f = ((double)m / n) * SUMMA_BLOOM__LN2;
    uint32_t k   = 1u;
    if (k_f >= (double)SUMMA_BLOOM_MAX_HASHES) {
        k = SUMMA_BLOOM_MAX_HASHES;
    } else if (k_f > 0.5) {
        k = (uint32_t)(k_f + 0.5);
        if (k < 1u) {
            k = 1u;
        }
    }
    *out_bits   = m;
    *out_hashes = k;
    return true;
}

static size_t summa_bloom__probe_index(uint64_t h1, uint64_t h2, uint32_t i, size_t mod) {
    uint64_t ii   = (uint64_t)i;
    uint64_t step = (ii * ii * ii - ii) / 6ULL;
    uint64_t g    = h1 + ii * (h2 | 1ULL) + step;
    return (size_t)(g % (uint64_t)mod);
}

/* ── Status Strings ───────────────────────────────────────────────────────── */

const char* summa_bloom_status_str(SummaBloomStatus status) {
    switch (status) {
    case SUMMA_BLOOM_OK:
        return "ok";
    case SUMMA_BLOOM_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_BLOOM_ERR_ALLOC:
        return "out of memory";
    case SUMMA_BLOOM_ERR_INCOMPATIBLE:
        return "incompatible parameters";
    case SUMMA_BLOOM_ERR_CORRUPT:
        return "corrupt serialized data";
    case SUMMA_BLOOM_ERR_CAPACITY:
        return "buffer capacity too small";
    }
    return "unknown error";
}

/* ── MurmurHash3 x64 128-bit ──────────────────────────────────────────────── */

void summa_bloom_hash128(const void* data, size_t len, uint64_t seed, uint64_t* out_h1, uint64_t* out_h2) {
    static constexpr uint64_t C1 = 0x87c37b91114253d5ULL;
    static constexpr uint64_t C2 = 0x4cf5ad432745937fULL;

    const uint8_t* bytes   = (const uint8_t*)data;
    const size_t   nblocks = (bytes && len > 0u) ? (len / 16u) : 0u;

    uint64_t h1 = seed;
    uint64_t h2 = seed;

    for (size_t i = 0u; i < nblocks; ++i) {
        uint64_t k1 = summa_bloom__rd_u64_le(bytes + i * 16u);
        uint64_t k2 = summa_bloom__rd_u64_le(bytes + i * 16u + 8u);

        k1 *= C1;
        k1 = summa_bloom__rotl64(k1, 31u);
        k1 *= C2;
        h1 ^= k1;
        h1 = summa_bloom__rotl64(h1, 27u);
        h1 += h2;
        h1 = h1 * 5ULL + 0x52dce729ULL;

        k2 *= C2;
        k2 = summa_bloom__rotl64(k2, 33u);
        k2 *= C1;
        h2 ^= k2;
        h2 = summa_bloom__rotl64(h2, 31u);
        h2 += h1;
        h2 = h2 * 5ULL + 0x38495ab5ULL;
    }

    if (bytes && len > 0u) {
        const uint8_t* tail = bytes + nblocks * 16u;
        uint64_t       k1   = 0u;
        uint64_t       k2   = 0u;
        switch (len & 15u) {
        case 15:
            k2 ^= ((uint64_t)tail[14]) << 48u;
            [[fallthrough]];
        case 14:
            k2 ^= ((uint64_t)tail[13]) << 40u;
            [[fallthrough]];
        case 13:
            k2 ^= ((uint64_t)tail[12]) << 32u;
            [[fallthrough]];
        case 12:
            k2 ^= ((uint64_t)tail[11]) << 24u;
            [[fallthrough]];
        case 11:
            k2 ^= ((uint64_t)tail[10]) << 16u;
            [[fallthrough]];
        case 10:
            k2 ^= ((uint64_t)tail[9]) << 8u;
            [[fallthrough]];
        case 9:
            k2 ^= (uint64_t)tail[8];
            k2 *= C2;
            k2 = summa_bloom__rotl64(k2, 33u);
            k2 *= C1;
            h2 ^= k2;
            [[fallthrough]];
        case 8:
            k1 ^= ((uint64_t)tail[7]) << 56u;
            [[fallthrough]];
        case 7:
            k1 ^= ((uint64_t)tail[6]) << 48u;
            [[fallthrough]];
        case 6:
            k1 ^= ((uint64_t)tail[5]) << 40u;
            [[fallthrough]];
        case 5:
            k1 ^= ((uint64_t)tail[4]) << 32u;
            [[fallthrough]];
        case 4:
            k1 ^= ((uint64_t)tail[3]) << 24u;
            [[fallthrough]];
        case 3:
            k1 ^= ((uint64_t)tail[2]) << 16u;
            [[fallthrough]];
        case 2:
            k1 ^= ((uint64_t)tail[1]) << 8u;
            [[fallthrough]];
        case 1:
            k1 ^= (uint64_t)tail[0];
            k1 *= C1;
            k1 = summa_bloom__rotl64(k1, 31u);
            k1 *= C2;
            h1 ^= k1;
            break;
        default:
            break;
        }
    }

    h1 ^= (uint64_t)len;
    h2 ^= (uint64_t)len;
    h1 += h2;
    h2 += h1;
    h1 = summa_bloom__mix64(h1);
    h2 = summa_bloom__mix64(h2);
    h1 += h2;
    h2 += h1;

    if (out_h1) {
        *out_h1 = h1;
    }
    if (out_h2) {
        *out_h2 = h2;
    }
}

uint64_t summa_bloom_hash64(const void* data, size_t len, uint64_t seed) {
    uint64_t h1 = 0u;
    summa_bloom_hash128(data, len, seed, &h1, nullptr);
    return h1;
}

/* ── Classic Bloom Filter ─────────────────────────────────────────────────── */

SummaBloomStatus summa_bloom_init_raw(SummaBloomFilter* bf, size_t num_bits, uint32_t num_hashes, uint64_t seed) {
    if (!bf || num_bits == 0u || num_bits > (size_t)SUMMA_BLOOM_MAX_BITS || num_hashes == 0u ||
        num_hashes > SUMMA_BLOOM_MAX_HASHES) {
        return SUMMA_BLOOM_ERR_INVALID_ARG;
    }
    size_t    num_words = (num_bits + 63u) / 64u;
    uint64_t* words     = (uint64_t*)calloc(num_words, sizeof(uint64_t));
    if (!words) {
        return SUMMA_BLOOM_ERR_ALLOC;
    }
    bf->words      = words;
    bf->num_words  = num_words;
    bf->num_bits   = num_bits;
    bf->num_hashes = num_hashes;
    bf->seed       = seed;
    bf->count      = 0u;
    return SUMMA_BLOOM_OK;
}

SummaBloomStatus
summa_bloom_init(SummaBloomFilter* bf, size_t expected_items, double false_positive_rate, uint64_t seed) {
    if (!bf) {
        return SUMMA_BLOOM_ERR_INVALID_ARG;
    }
    size_t   m = 0u;
    uint32_t k = 0u;
    if (!summa_bloom__compute_params(expected_items, false_positive_rate, &m, &k)) {
        return SUMMA_BLOOM_ERR_INVALID_ARG;
    }
    return summa_bloom_init_raw(bf, m, k, seed);
}

void summa_bloom_free(SummaBloomFilter* bf) {
    if (!bf) {
        return;
    }
    free(bf->words);
    *bf = (SummaBloomFilter){0};
}

void summa_bloom_clear(SummaBloomFilter* bf) {
    if (!bf || !bf->words) {
        return;
    }
    memset(bf->words, 0, bf->num_words * sizeof(uint64_t));
    bf->count = 0u;
}

void summa_bloom_add(SummaBloomFilter* bf, const void* data, size_t len) {
    if (!bf || !bf->words || bf->num_bits == 0u) {
        return;
    }
    uint64_t h1 = 0u;
    uint64_t h2 = 0u;
    summa_bloom_hash128(data, len, bf->seed, &h1, &h2);
    for (uint32_t i = 0u; i < bf->num_hashes; ++i) {
        size_t bit = summa_bloom__probe_index(h1, h2, i, bf->num_bits);
        bf->words[bit >> 6u] |= 1ULL << (bit & 63u);
    }
    bf->count += 1u;
}

void summa_bloom_add_cstr(SummaBloomFilter* bf, const char* s) {
    if (!s) {
        return;
    }
    summa_bloom_add(bf, s, strlen(s));
}

bool summa_bloom_contains(const SummaBloomFilter* bf, const void* data, size_t len) {
    if (!bf || !bf->words || bf->num_bits == 0u) {
        return false;
    }
    uint64_t h1 = 0u;
    uint64_t h2 = 0u;
    summa_bloom_hash128(data, len, bf->seed, &h1, &h2);
    for (uint32_t i = 0u; i < bf->num_hashes; ++i) {
        size_t bit = summa_bloom__probe_index(h1, h2, i, bf->num_bits);
        if ((bf->words[bit >> 6u] & (1ULL << (bit & 63u))) == 0u) {
            return false;
        }
    }
    return true;
}

bool summa_bloom_contains_cstr(const SummaBloomFilter* bf, const char* s) {
    if (!s) {
        return false;
    }
    return summa_bloom_contains(bf, s, strlen(s));
}

size_t summa_bloom_popcount(const SummaBloomFilter* bf) {
    if (!bf || !bf->words) {
        return 0u;
    }
    size_t total = 0u;
    for (size_t i = 0u; i < bf->num_words; ++i) {
        total += summa_bloom__popcount64(bf->words[i]);
    }
    return total;
}

double summa_bloom_fill_ratio(const SummaBloomFilter* bf) {
    if (!bf || !bf->words || bf->num_bits == 0u) {
        return 0.0;
    }
    return (double)summa_bloom_popcount(bf) / (double)bf->num_bits;
}

double summa_bloom_estimate_count(const SummaBloomFilter* bf) {
    if (!bf || !bf->words || bf->num_bits == 0u || bf->num_hashes == 0u) {
        return 0.0;
    }
    size_t pop = summa_bloom_popcount(bf);
    if (pop == 0u) {
        return 0.0;
    }
    if (pop >= bf->num_bits) {
        return (double)bf->num_bits;
    }
    double m = (double)bf->num_bits;
    double k = (double)bf->num_hashes;
    return -(m / k) * summa_bloom__ln(1.0 - (double)pop / m);
}

double summa_bloom_estimate_fpr(const SummaBloomFilter* bf) {
    if (!bf || !bf->words || bf->num_bits == 0u || bf->num_hashes == 0u || bf->count == 0u) {
        return 0.0;
    }
    double expo = -((double)bf->num_hashes * (double)bf->count) / (double)bf->num_bits;
    double p    = 1.0 - summa_bloom__exp(expo);
    return summa_bloom__pow_u(p, (size_t)bf->num_hashes);
}

SummaBloomStatus summa_bloom_union(SummaBloomFilter* dst, const SummaBloomFilter* src) {
    if (!dst || !src || !dst->words || !src->words) {
        return SUMMA_BLOOM_ERR_INVALID_ARG;
    }
    if (dst->num_bits != src->num_bits || dst->num_hashes != src->num_hashes || dst->seed != src->seed) {
        return SUMMA_BLOOM_ERR_INCOMPATIBLE;
    }
    for (size_t i = 0u; i < dst->num_words; ++i) {
        dst->words[i] |= src->words[i];
    }
    double est = summa_bloom_estimate_count(dst);
    dst->count = (est > 0.0) ? (size_t)(est + 0.5) : 0u;
    return SUMMA_BLOOM_OK;
}

SummaBloomStatus summa_bloom_intersect(SummaBloomFilter* dst, const SummaBloomFilter* src) {
    if (!dst || !src || !dst->words || !src->words) {
        return SUMMA_BLOOM_ERR_INVALID_ARG;
    }
    if (dst->num_bits != src->num_bits || dst->num_hashes != src->num_hashes || dst->seed != src->seed) {
        return SUMMA_BLOOM_ERR_INCOMPATIBLE;
    }
    for (size_t i = 0u; i < dst->num_words; ++i) {
        dst->words[i] &= src->words[i];
    }
    double est = summa_bloom_estimate_count(dst);
    dst->count = (est > 0.0) ? (size_t)(est + 0.5) : 0u;
    return SUMMA_BLOOM_OK;
}

size_t summa_bloom_serialized_size(const SummaBloomFilter* bf) {
    if (!bf || !bf->words) {
        return 0u;
    }
    return SUMMA_BLOOM_HEADER_SIZE + bf->num_words * 8u;
}

SummaBloomStatus summa_bloom_serialize(const SummaBloomFilter* bf, uint8_t* out, size_t cap, size_t* out_len) {
    if (!bf || !bf->words || !out) {
        return SUMMA_BLOOM_ERR_INVALID_ARG;
    }
    size_t needed = summa_bloom_serialized_size(bf);
    if (cap < needed) {
        return SUMMA_BLOOM_ERR_CAPACITY;
    }
    out[0] = 'S';
    out[1] = 'B';
    out[2] = 'F';
    out[3] = '1';
    summa_bloom__wr_u64_le(out + 4u, (uint64_t)bf->num_bits);
    summa_bloom__wr_u32_le(out + 12u, bf->num_hashes);
    summa_bloom__wr_u32_le(out + 16u, 0u);
    summa_bloom__wr_u64_le(out + 20u, bf->seed);
    summa_bloom__wr_u64_le(out + 28u, (uint64_t)bf->count);
    for (size_t i = 0u; i < bf->num_words; ++i) {
        summa_bloom__wr_u64_le(out + SUMMA_BLOOM_HEADER_SIZE + i * 8u, bf->words[i]);
    }
    if (out_len) {
        *out_len = needed;
    }
    return SUMMA_BLOOM_OK;
}

SummaBloomStatus summa_bloom_deserialize(SummaBloomFilter* bf, const uint8_t* data, size_t len) {
    if (!bf) {
        return SUMMA_BLOOM_ERR_INVALID_ARG;
    }
    *bf = (SummaBloomFilter){0};
    if (!data || len < SUMMA_BLOOM_HEADER_SIZE) {
        return SUMMA_BLOOM_ERR_CORRUPT;
    }
    if (data[0] != 'S' || data[1] != 'B' || data[2] != 'F' || data[3] != '1') {
        return SUMMA_BLOOM_ERR_CORRUPT;
    }
    uint64_t num_bits   = summa_bloom__rd_u64_le(data + 4u);
    uint32_t num_hashes = summa_bloom__rd_u32_le(data + 12u);
    uint32_t reserved   = summa_bloom__rd_u32_le(data + 16u);
    uint64_t seed       = summa_bloom__rd_u64_le(data + 20u);
    uint64_t count      = summa_bloom__rd_u64_le(data + 28u);

    if (num_bits == 0u || num_bits > SUMMA_BLOOM_MAX_BITS || num_hashes == 0u || num_hashes > SUMMA_BLOOM_MAX_HASHES ||
        reserved != 0u) {
        return SUMMA_BLOOM_ERR_CORRUPT;
    }
    size_t num_words = (size_t)((num_bits + 63u) / 64u);
    if (num_words > (SIZE_MAX - SUMMA_BLOOM_HEADER_SIZE) / 8u) {
        return SUMMA_BLOOM_ERR_CORRUPT;
    }
    if (len != SUMMA_BLOOM_HEADER_SIZE + num_words * 8u) {
        return SUMMA_BLOOM_ERR_CORRUPT;
    }
    uint64_t* words = (uint64_t*)malloc(num_words * sizeof(uint64_t));
    if (!words) {
        return SUMMA_BLOOM_ERR_ALLOC;
    }
    for (size_t i = 0u; i < num_words; ++i) {
        words[i] = summa_bloom__rd_u64_le(data + SUMMA_BLOOM_HEADER_SIZE + i * 8u);
    }
    size_t rem = (size_t)(num_bits & 63u);
    if (rem != 0u) {
        uint64_t valid_mask = (1ULL << rem) - 1ULL;
        if ((words[num_words - 1u] & ~valid_mask) != 0u) {
            free(words);
            return SUMMA_BLOOM_ERR_CORRUPT;
        }
    }
    bf->words      = words;
    bf->num_words  = num_words;
    bf->num_bits   = (size_t)num_bits;
    bf->num_hashes = num_hashes;
    bf->seed       = seed;
    bf->count      = (size_t)count;
    return SUMMA_BLOOM_OK;
}

/* ── Counting Bloom Filter ────────────────────────────────────────────────── */

SummaBloomStatus
summa_cbloom_init_raw(SummaCountingBloom* cbf, size_t num_counters, uint32_t num_hashes, uint64_t seed) {
    if (!cbf || num_counters == 0u || num_counters > (size_t)SUMMA_BLOOM_MAX_BITS || num_hashes == 0u ||
        num_hashes > SUMMA_BLOOM_MAX_HASHES) {
        return SUMMA_BLOOM_ERR_INVALID_ARG;
    }
    uint8_t* counters = (uint8_t*)calloc(num_counters, sizeof(uint8_t));
    if (!counters) {
        return SUMMA_BLOOM_ERR_ALLOC;
    }
    cbf->counters     = counters;
    cbf->num_counters = num_counters;
    cbf->num_hashes   = num_hashes;
    cbf->seed         = seed;
    cbf->count        = 0u;
    return SUMMA_BLOOM_OK;
}

SummaBloomStatus
summa_cbloom_init(SummaCountingBloom* cbf, size_t expected_items, double false_positive_rate, uint64_t seed) {
    if (!cbf) {
        return SUMMA_BLOOM_ERR_INVALID_ARG;
    }
    size_t   m = 0u;
    uint32_t k = 0u;
    if (!summa_bloom__compute_params(expected_items, false_positive_rate, &m, &k)) {
        return SUMMA_BLOOM_ERR_INVALID_ARG;
    }
    return summa_cbloom_init_raw(cbf, m, k, seed);
}

void summa_cbloom_free(SummaCountingBloom* cbf) {
    if (!cbf) {
        return;
    }
    free(cbf->counters);
    *cbf = (SummaCountingBloom){0};
}

void summa_cbloom_clear(SummaCountingBloom* cbf) {
    if (!cbf || !cbf->counters) {
        return;
    }
    memset(cbf->counters, 0, cbf->num_counters);
    cbf->count = 0u;
}

void summa_cbloom_add(SummaCountingBloom* cbf, const void* data, size_t len) {
    if (!cbf || !cbf->counters || cbf->num_counters == 0u) {
        return;
    }
    uint64_t h1 = 0u;
    uint64_t h2 = 0u;
    summa_bloom_hash128(data, len, cbf->seed, &h1, &h2);
    for (uint32_t i = 0u; i < cbf->num_hashes; ++i) {
        size_t idx = summa_bloom__probe_index(h1, h2, i, cbf->num_counters);
        if (cbf->counters[idx] < UINT8_MAX) {
            cbf->counters[idx] += 1u;
        }
    }
    cbf->count += 1u;
}

bool summa_cbloom_remove(SummaCountingBloom* cbf, const void* data, size_t len) {
    if (!cbf || !cbf->counters || cbf->num_counters == 0u || cbf->num_hashes == 0u ||
        cbf->num_hashes > SUMMA_BLOOM_MAX_HASHES) {
        return false;
    }
    uint64_t h1 = 0u;
    uint64_t h2 = 0u;
    summa_bloom_hash128(data, len, cbf->seed, &h1, &h2);

    size_t idxs[SUMMA_BLOOM_MAX_HASHES];
    for (uint32_t i = 0u; i < cbf->num_hashes; ++i) {
        idxs[i] = summa_bloom__probe_index(h1, h2, i, cbf->num_counters);
    }
    for (uint32_t i = 0u; i < cbf->num_hashes; ++i) {
        size_t mult = 0u;
        for (uint32_t j = 0u; j < cbf->num_hashes; ++j) {
            if (idxs[j] == idxs[i]) {
                mult += 1u;
            }
        }
        if ((size_t)cbf->counters[idxs[i]] < mult) {
            return false;
        }
    }
    for (uint32_t i = 0u; i < cbf->num_hashes; ++i) {
        if (cbf->counters[idxs[i]] < UINT8_MAX) {
            cbf->counters[idxs[i]] -= 1u;
        }
    }
    if (cbf->count > 0u) {
        cbf->count -= 1u;
    }
    return true;
}

bool summa_cbloom_contains(const SummaCountingBloom* cbf, const void* data, size_t len) {
    return summa_cbloom_min_count(cbf, data, len) > 0u;
}

uint8_t summa_cbloom_min_count(const SummaCountingBloom* cbf, const void* data, size_t len) {
    if (!cbf || !cbf->counters || cbf->num_counters == 0u || cbf->num_hashes == 0u) {
        return 0u;
    }
    uint64_t h1 = 0u;
    uint64_t h2 = 0u;
    summa_bloom_hash128(data, len, cbf->seed, &h1, &h2);
    uint8_t min_c = UINT8_MAX;
    for (uint32_t i = 0u; i < cbf->num_hashes; ++i) {
        size_t idx = summa_bloom__probe_index(h1, h2, i, cbf->num_counters);
        if (cbf->counters[idx] < min_c) {
            min_c = cbf->counters[idx];
        }
    }
    return min_c;
}

/* ── HyperLogLog ──────────────────────────────────────────────────────────── */

SummaBloomStatus summa_hll_init(SummaHyperLogLog* hll, uint8_t precision, uint64_t seed) {
    if (!hll || precision < SUMMA_BLOOM_HLL_MIN_PREC || precision > SUMMA_BLOOM_HLL_MAX_PREC) {
        return SUMMA_BLOOM_ERR_INVALID_ARG;
    }
    size_t   m    = (size_t)1u << precision;
    uint8_t* regs = (uint8_t*)calloc(m, sizeof(uint8_t));
    if (!regs) {
        return SUMMA_BLOOM_ERR_ALLOC;
    }
    hll->registers     = regs;
    hll->num_registers = m;
    hll->precision     = precision;
    hll->seed          = seed;
    return SUMMA_BLOOM_OK;
}

void summa_hll_free(SummaHyperLogLog* hll) {
    if (!hll) {
        return;
    }
    free(hll->registers);
    *hll = (SummaHyperLogLog){0};
}

void summa_hll_clear(SummaHyperLogLog* hll) {
    if (!hll || !hll->registers) {
        return;
    }
    memset(hll->registers, 0, hll->num_registers);
}

void summa_hll_add(SummaHyperLogLog* hll, const void* data, size_t len) {
    if (!hll || !hll->registers || hll->precision < SUMMA_BLOOM_HLL_MIN_PREC ||
        hll->precision > SUMMA_BLOOM_HLL_MAX_PREC) {
        return;
    }
    uint64_t h1  = summa_bloom_hash64(data, len, hll->seed);
    unsigned p   = hll->precision;
    size_t   idx = (size_t)(h1 >> (64u - p));
    uint64_t w   = h1 << p;
    uint8_t  rho = (w == 0u) ? (uint8_t)(65u - p) : (uint8_t)(summa_bloom__clz64(w) + 1u);
    if (rho > hll->registers[idx]) {
        hll->registers[idx] = rho;
    }
}

void summa_hll_add_cstr(SummaHyperLogLog* hll, const char* s) {
    if (!s) {
        return;
    }
    summa_hll_add(hll, s, strlen(s));
}

double summa_hll_count(const SummaHyperLogLog* hll) {
    if (!hll || !hll->registers || hll->num_registers == 0u) {
        return 0.0;
    }
    size_t m = hll->num_registers;
    double alpha;
    if (m == 16u) {
        alpha = 0.673;
    } else if (m == 32u) {
        alpha = 0.697;
    } else if (m == 64u) {
        alpha = 0.709;
    } else {
        alpha = 0.7213 / (1.0 + 1.079 / (double)m);
    }

    double inv_sum = 0.0;
    size_t zeros   = 0u;
    for (size_t i = 0u; i < m; ++i) {
        uint8_t r = hll->registers[i];
        inv_sum += summa_bloom__inv_pow2(r);
        if (r == 0u) {
            zeros += 1u;
        }
    }
    double est = alpha * (double)m * (double)m / inv_sum;
    if (est <= 2.5 * (double)m && zeros > 0u) {
        return (double)m * summa_bloom__ln((double)m / (double)zeros);
    }
    return est;
}

SummaBloomStatus summa_hll_merge(SummaHyperLogLog* dst, const SummaHyperLogLog* src) {
    if (!dst || !src || !dst->registers || !src->registers) {
        return SUMMA_BLOOM_ERR_INVALID_ARG;
    }
    if (dst->precision != src->precision || dst->seed != src->seed || dst->num_registers != src->num_registers) {
        return SUMMA_BLOOM_ERR_INCOMPATIBLE;
    }
    for (size_t i = 0u; i < dst->num_registers; ++i) {
        if (src->registers[i] > dst->registers[i]) {
            dst->registers[i] = src->registers[i];
        }
    }
    return SUMMA_BLOOM_OK;
}

size_t summa_hll_serialized_size(const SummaHyperLogLog* hll) {
    if (!hll || !hll->registers) {
        return 0u;
    }
    return SUMMA_BLOOM_HLL_HDR_SIZE + hll->num_registers;
}

SummaBloomStatus summa_hll_serialize(const SummaHyperLogLog* hll, uint8_t* out, size_t cap, size_t* out_len) {
    if (!hll || !hll->registers || !out) {
        return SUMMA_BLOOM_ERR_INVALID_ARG;
    }
    size_t needed = summa_hll_serialized_size(hll);
    if (cap < needed) {
        return SUMMA_BLOOM_ERR_CAPACITY;
    }
    out[0] = 'S';
    out[1] = 'H';
    out[2] = 'L';
    out[3] = '1';
    out[4] = hll->precision;
    out[5] = 0u;
    out[6] = 0u;
    out[7] = 0u;
    summa_bloom__wr_u64_le(out + 8u, hll->seed);
    memcpy(out + SUMMA_BLOOM_HLL_HDR_SIZE, hll->registers, hll->num_registers);
    if (out_len) {
        *out_len = needed;
    }
    return SUMMA_BLOOM_OK;
}

SummaBloomStatus summa_hll_deserialize(SummaHyperLogLog* hll, const uint8_t* data, size_t len) {
    if (!hll) {
        return SUMMA_BLOOM_ERR_INVALID_ARG;
    }
    *hll = (SummaHyperLogLog){0};
    if (!data || len < SUMMA_BLOOM_HLL_HDR_SIZE) {
        return SUMMA_BLOOM_ERR_CORRUPT;
    }
    if (data[0] != 'S' || data[1] != 'H' || data[2] != 'L' || data[3] != '1') {
        return SUMMA_BLOOM_ERR_CORRUPT;
    }
    uint8_t precision = data[4];
    if (precision < SUMMA_BLOOM_HLL_MIN_PREC || precision > SUMMA_BLOOM_HLL_MAX_PREC || data[5] != 0u ||
        data[6] != 0u || data[7] != 0u) {
        return SUMMA_BLOOM_ERR_CORRUPT;
    }
    size_t m = (size_t)1u << precision;
    if (len != SUMMA_BLOOM_HLL_HDR_SIZE + m) {
        return SUMMA_BLOOM_ERR_CORRUPT;
    }
    uint8_t* regs = (uint8_t*)malloc(m);
    if (!regs) {
        return SUMMA_BLOOM_ERR_ALLOC;
    }
    memcpy(regs, data + SUMMA_BLOOM_HLL_HDR_SIZE, m);
    hll->registers     = regs;
    hll->num_registers = m;
    hll->precision     = precision;
    hll->seed          = summa_bloom__rd_u64_le(data + 8u);
    return SUMMA_BLOOM_OK;
}

/* ── Count-Min Sketch ─────────────────────────────────────────────────────── */

static size_t summa_bloom__cms_col(uint64_t h1, uint64_t h2, size_t row, size_t width) {
    uint64_t mixed = summa_bloom__mix64(h1 ^ ((uint64_t)(row + 1u) * 0x9e3779b97f4a7c15ULL) ^ h2);
    return (size_t)(mixed % (uint64_t)width);
}

SummaBloomStatus summa_cms_init_raw(SummaCountMinSketch* cms, size_t width, size_t depth, uint64_t seed) {
    if (!cms || width == 0u || depth == 0u || depth > SUMMA_BLOOM_MAX_CMS_DEPTH) {
        return SUMMA_BLOOM_ERR_INVALID_ARG;
    }
    if (width > SIZE_MAX / depth) {
        return SUMMA_BLOOM_ERR_INVALID_ARG;
    }
    size_t cells = width * depth;
    if (cells > (size_t)SUMMA_BLOOM_MAX_CMS_CELLS) {
        return SUMMA_BLOOM_ERR_INVALID_ARG;
    }
    uint64_t* table = (uint64_t*)calloc(cells, sizeof(uint64_t));
    if (!table) {
        return SUMMA_BLOOM_ERR_ALLOC;
    }
    cms->table       = table;
    cms->width       = width;
    cms->depth       = depth;
    cms->seed        = seed;
    cms->total_count = 0u;
    return SUMMA_BLOOM_OK;
}

SummaBloomStatus summa_cms_init(SummaCountMinSketch* cms, double epsilon, double delta, uint64_t seed) {
    if (!cms || !(epsilon > 0.0) || !(epsilon < 1.0) || !(delta > 0.0) || !(delta < 1.0)) {
        return SUMMA_BLOOM_ERR_INVALID_ARG;
    }
    double w_f = SUMMA_BLOOM__EULER / epsilon;
    if (w_f > (double)SUMMA_BLOOM_MAX_CMS_CELLS) {
        return SUMMA_BLOOM_ERR_INVALID_ARG;
    }
    uint64_t wi    = (uint64_t)w_f;
    size_t   width = (w_f > (double)wi) ? (size_t)(wi + 1u) : (size_t)wi;
    if (width < 1u) {
        width = 1u;
    }
    double d_f   = summa_bloom__ln(1.0 / delta);
    size_t depth = 1u;
    if (d_f >= (double)SUMMA_BLOOM_MAX_CMS_DEPTH) {
        depth = SUMMA_BLOOM_MAX_CMS_DEPTH;
    } else if (d_f > 0.0) {
        uint64_t di = (uint64_t)d_f;
        depth       = (d_f > (double)di) ? (size_t)(di + 1u) : (size_t)di;
        if (depth < 1u) {
            depth = 1u;
        }
    }
    return summa_cms_init_raw(cms, width, depth, seed);
}

void summa_cms_free(SummaCountMinSketch* cms) {
    if (!cms) {
        return;
    }
    free(cms->table);
    *cms = (SummaCountMinSketch){0};
}

void summa_cms_clear(SummaCountMinSketch* cms) {
    if (!cms || !cms->table) {
        return;
    }
    memset(cms->table, 0, cms->width * cms->depth * sizeof(uint64_t));
    cms->total_count = 0u;
}

void summa_cms_add(SummaCountMinSketch* cms, const void* data, size_t len, uint64_t count) {
    if (!cms || !cms->table || cms->width == 0u || cms->depth == 0u) {
        return;
    }
    uint64_t h1 = 0u;
    uint64_t h2 = 0u;
    summa_bloom_hash128(data, len, cms->seed, &h1, &h2);
    for (size_t r = 0u; r < cms->depth; ++r) {
        size_t    col  = summa_bloom__cms_col(h1, h2, r, cms->width);
        uint64_t* cell = &cms->table[r * cms->width + col];
        *cell          = summa_bloom__sat_add_u64(*cell, count);
    }
    cms->total_count = summa_bloom__sat_add_u64(cms->total_count, count);
}

void summa_cms_add_conservative(SummaCountMinSketch* cms, const void* data, size_t len, uint64_t count) {
    if (!cms || !cms->table || cms->width == 0u || cms->depth == 0u) {
        return;
    }
    uint64_t h1 = 0u;
    uint64_t h2 = 0u;
    summa_bloom_hash128(data, len, cms->seed, &h1, &h2);
    size_t   cols[SUMMA_BLOOM_MAX_CMS_DEPTH];
    uint64_t min_val = UINT64_MAX;
    for (size_t r = 0u; r < cms->depth; ++r) {
        cols[r]      = summa_bloom__cms_col(h1, h2, r, cms->width);
        uint64_t val = cms->table[r * cms->width + cols[r]];
        if (val < min_val) {
            min_val = val;
        }
    }
    uint64_t target = summa_bloom__sat_add_u64(min_val, count);
    for (size_t r = 0u; r < cms->depth; ++r) {
        uint64_t* cell = &cms->table[r * cms->width + cols[r]];
        if (*cell < target) {
            *cell = target;
        }
    }
    cms->total_count = summa_bloom__sat_add_u64(cms->total_count, count);
}

uint64_t summa_cms_query(const SummaCountMinSketch* cms, const void* data, size_t len) {
    if (!cms || !cms->table || cms->width == 0u || cms->depth == 0u) {
        return 0u;
    }
    uint64_t h1 = 0u;
    uint64_t h2 = 0u;
    summa_bloom_hash128(data, len, cms->seed, &h1, &h2);
    uint64_t min_val = UINT64_MAX;
    for (size_t r = 0u; r < cms->depth; ++r) {
        size_t   col = summa_bloom__cms_col(h1, h2, r, cms->width);
        uint64_t val = cms->table[r * cms->width + col];
        if (val < min_val) {
            min_val = val;
        }
    }
    return min_val;
}

SummaBloomStatus summa_cms_merge(SummaCountMinSketch* dst, const SummaCountMinSketch* src) {
    if (!dst || !src || !dst->table || !src->table) {
        return SUMMA_BLOOM_ERR_INVALID_ARG;
    }
    if (dst->width != src->width || dst->depth != src->depth || dst->seed != src->seed) {
        return SUMMA_BLOOM_ERR_INCOMPATIBLE;
    }
    size_t cells = dst->width * dst->depth;
    for (size_t i = 0u; i < cells; ++i) {
        dst->table[i] = summa_bloom__sat_add_u64(dst->table[i], src->table[i]);
    }
    dst->total_count = summa_bloom__sat_add_u64(dst->total_count, src->total_count);
    return SUMMA_BLOOM_OK;
}

/* ── Reservoir Sampler (xoshiro256** + Algorithm R) ───────────────────────── */

static uint64_t summa_bloom__splitmix64(uint64_t* state) {
    uint64_t z = (*state += 0x9e3779b97f4a7c15ULL);
    z          = (z ^ (z >> 30u)) * 0xbf58476d1ce4e5b9ULL;
    z          = (z ^ (z >> 27u)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31u);
}

static void summa_bloom__rng_seed(uint64_t rng[4], uint64_t seed) {
    uint64_t sm = seed;
    rng[0]      = summa_bloom__splitmix64(&sm);
    rng[1]      = summa_bloom__splitmix64(&sm);
    rng[2]      = summa_bloom__splitmix64(&sm);
    rng[3]      = summa_bloom__splitmix64(&sm);
}

static uint64_t summa_bloom__rng_next(uint64_t rng[4]) {
    uint64_t result = summa_bloom__rotl64(rng[1] * 5ULL, 7u) * 9ULL;
    uint64_t t      = rng[1] << 17u;
    rng[2] ^= rng[0];
    rng[3] ^= rng[1];
    rng[1] ^= rng[2];
    rng[0] ^= rng[3];
    rng[2] ^= t;
    rng[3] = summa_bloom__rotl64(rng[3], 45u);
    return result;
}

static uint64_t summa_bloom__rng_uniform(uint64_t rng[4], uint64_t bound) {
    uint64_t threshold = (0ULL - bound) % bound;
    for (;;) {
        uint64_t r = summa_bloom__rng_next(rng);
        if (r >= threshold) {
            return r % bound;
        }
    }
}

SummaBloomStatus summa_reservoir_init(SummaReservoir* r, size_t capacity, uint64_t seed) {
    if (!r || capacity == 0u) {
        return SUMMA_BLOOM_ERR_INVALID_ARG;
    }
    uint64_t* items = (uint64_t*)calloc(capacity, sizeof(uint64_t));
    if (!items) {
        return SUMMA_BLOOM_ERR_ALLOC;
    }
    r->items    = items;
    r->capacity = capacity;
    r->count    = 0u;
    r->seen     = 0u;
    summa_bloom__rng_seed(r->rng, seed);
    return SUMMA_BLOOM_OK;
}

void summa_reservoir_free(SummaReservoir* r) {
    if (!r) {
        return;
    }
    free(r->items);
    *r = (SummaReservoir){0};
}

void summa_reservoir_reset(SummaReservoir* r, uint64_t seed) {
    if (!r || !r->items) {
        return;
    }
    r->count = 0u;
    r->seen  = 0u;
    summa_bloom__rng_seed(r->rng, seed);
}

bool summa_reservoir_offer(SummaReservoir* r, uint64_t item) {
    if (!r || !r->items || r->capacity == 0u) {
        return false;
    }
    r->seen += 1u;
    if (r->count < r->capacity) {
        r->items[r->count++] = item;
        return true;
    }
    uint64_t j = summa_bloom__rng_uniform(r->rng, r->seen);
    if (j < (uint64_t)r->capacity) {
        r->items[j] = item;
        return true;
    }
    return false;
}

size_t summa_reservoir_size(const SummaReservoir* r) {
    return r ? r->count : 0u;
}

uint64_t summa_reservoir_seen(const SummaReservoir* r) {
    return r ? r->seen : 0u;
}

#endif /* SUMMA_BLOOM_IMPLEMENTATION_ONCE */
#endif /* SUMMA_BLOOM_IMPLEMENTATION */
