#ifndef SUMMA_QRCODE_H
#define SUMMA_QRCODE_H

/*
 * summa/qrcode/qrcode.h — ISO/IEC 18004 QR Code encoder (Versions 1–40,
 * ECC L/M/Q/H, Numeric/Alphanumeric/Byte modes, GF(256) Reed-Solomon,
 * BCH format & version info, 8 masks + 4-rule penalty) and SVG / UTF-8 /
 * PBM / ASCII renderers.
 *
 * Zero external dependencies. No <math.h> required. C23.
 * Define SUMMA_QRCODE_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ── Constants & Types ────────────────────────────────────────────────────── */

#define SUMMA_QR_VERSION_MIN 1
#define SUMMA_QR_VERSION_MAX 40
#define SUMMA_QR_MAX_SIZE 177

typedef enum {
    SUMMA_QR_ECC_LOW      = 0,
    SUMMA_QR_ECC_MEDIUM   = 1,
    SUMMA_QR_ECC_QUARTILE = 2,
    SUMMA_QR_ECC_HIGH     = 3,
} SummaQrEcc;

typedef enum {
    SUMMA_QR_MODE_AUTO = 0,
    SUMMA_QR_MODE_NUMERIC,
    SUMMA_QR_MODE_ALPHANUMERIC,
    SUMMA_QR_MODE_BYTE,
} SummaQrMode;

typedef enum {
    SUMMA_QR_OK = 0,
    SUMMA_QR_ERR_INVALID_ARG,
    SUMMA_QR_ERR_OOM,
    SUMMA_QR_ERR_DATA_TOO_LONG,
    SUMMA_QR_ERR_INVALID_MODE_CHAR,
} SummaQrError;

typedef struct {
    SummaQrEcc  ecc;
    int         min_version;
    int         max_version;
    int         mask; /* -1 for auto best mask, or 0..7 */
    bool        boost_ecc;
    SummaQrMode mode;
} SummaQrOptions;

typedef struct {
    int         version;
    int         size;
    int         mask;
    SummaQrEcc  ecc;
    SummaQrMode mode;
    uint8_t*    modules; /* row-major size*size: 0 = light, 1 = dark */
} SummaQrCode;

typedef struct {
    char*  data;
    size_t len;
    size_t cap;
} SummaQrBuffer;

/* ── API ──────────────────────────────────────────────────────────────────── */

const char*    summa_qr_error_str(SummaQrError err);
SummaQrOptions summa_qr_options_default(void);

void summa_qr_free(SummaQrCode* qr);
void summa_qr_buffer_free(SummaQrBuffer* buf);

SummaQrError summa_qr_encode(const uint8_t* data, size_t len, const SummaQrOptions* opts, SummaQrCode* out);
SummaQrError summa_qr_encode_text(const char* text, size_t len, SummaQrEcc ecc, SummaQrCode* out);

bool summa_qr_get_module(const SummaQrCode* qr, int x, int y);

SummaQrError summa_qr_to_svg(const SummaQrCode* qr, int quiet_zone, SummaQrBuffer* out);
SummaQrError summa_qr_to_utf8(const SummaQrCode* qr, int quiet_zone, bool invert, SummaQrBuffer* out);
SummaQrError summa_qr_to_pbm(const SummaQrCode* qr, int quiet_zone, int scale, SummaQrBuffer* out);
SummaQrError summa_qr_to_ascii(const SummaQrCode* qr, int quiet_zone, SummaQrBuffer* out);

#endif /* SUMMA_QRCODE_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_QRCODE_IMPLEMENTATION
#ifndef SUMMA_QRCODE_IMPLEMENTATION_ONCE
#define SUMMA_QRCODE_IMPLEMENTATION_ONCE

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ── ISO/IEC 18004 Tables (Versions 1..40) ────────────────────────────────── */

static const int8_t SUMMA_QR_ECC_CW_PER_BLOCK[4][41] = {
    {-1, 7,  10, 15, 20, 26, 18, 20, 24, 30, 18, 20, 24, 26, 30, 22, 24, 28, 30, 28, 28,
     28, 28, 30, 30, 26, 28, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30},
    {-1, 10, 16, 26, 18, 24, 16, 18, 22, 22, 26, 30, 22, 22, 24, 24, 28, 28, 26, 26, 26,
     26, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28},
    {-1, 13, 22, 18, 26, 18, 24, 18, 22, 20, 24, 28, 26, 24, 20, 30, 24, 28, 28, 26, 30,
     28, 30, 30, 30, 30, 28, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30},
    {-1, 17, 28, 22, 16, 22, 28, 26, 26, 24, 28, 24, 28, 22, 24, 24, 30, 28, 28, 26, 28,
     30, 24, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30},
};

static const int8_t SUMMA_QR_NUM_ECC_BLOCKS[4][41] = {
    {-1, 1, 1, 1,  1,  1,  2,  2,  2,  2,  4,  4,  4,  4,  4,  6,  6,  6,  6,  7, 8,
     8,  9, 9, 10, 12, 12, 12, 13, 14, 15, 16, 17, 18, 19, 19, 20, 21, 22, 24, 25},
    {-1, 1,  1,  1,  2,  2,  4,  4,  4,  5,  5,  5,  8,  9,  9,  10, 10, 11, 13, 14, 16,
     17, 17, 18, 20, 21, 23, 25, 26, 28, 29, 31, 33, 35, 37, 38, 40, 43, 45, 47, 49},
    {-1, 1,  1,  2,  2,  4,  4,  6,  6,  8,  8,  8,  10, 12, 16, 12, 17, 16, 18, 21, 20,
     23, 23, 25, 27, 29, 34, 34, 35, 38, 40, 43, 45, 48, 51, 53, 56, 59, 62, 65, 68},
    {-1, 1,  1,  2,  4,  4,  4,  5,  6,  8,  8,  11, 11, 16, 16, 18, 16, 19, 21, 25, 25,
     25, 34, 30, 32, 35, 37, 40, 42, 45, 48, 51, 54, 57, 60, 63, 66, 70, 74, 77, 81},
};

static const char SUMMA_QR_ALNUM_CHARSET[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ $%*+-./:";

/* ── Defaults, Errors & Buffers ───────────────────────────────────────────── */

const char* summa_qr_error_str(SummaQrError err) {
    switch (err) {
    case SUMMA_QR_OK:
        return "ok";
    case SUMMA_QR_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_QR_ERR_OOM:
        return "out of memory";
    case SUMMA_QR_ERR_DATA_TOO_LONG:
        return "data too long for selected QR version/ECC";
    case SUMMA_QR_ERR_INVALID_MODE_CHAR:
        return "input contains character invalid for requested QR mode";
    }
    return "unknown error";
}

SummaQrOptions summa_qr_options_default(void) {
    return (SummaQrOptions){
        .ecc         = SUMMA_QR_ECC_MEDIUM,
        .min_version = SUMMA_QR_VERSION_MIN,
        .max_version = SUMMA_QR_VERSION_MAX,
        .mask        = -1,
        .boost_ecc   = true,
        .mode        = SUMMA_QR_MODE_AUTO,
    };
}

void summa_qr_free(SummaQrCode* qr) {
    if (!qr) {
        return;
    }
    free(qr->modules);
    *qr = (SummaQrCode){0};
}

void summa_qr_buffer_free(SummaQrBuffer* buf) {
    if (!buf) {
        return;
    }
    free(buf->data);
    *buf = (SummaQrBuffer){0};
}

static bool summa_qr__buf_reserve(SummaQrBuffer* b, size_t extra) {
    if (extra > SIZE_MAX - b->len - 1u) {
        return false;
    }
    size_t need = b->len + extra + 1u;
    if (need <= b->cap) {
        return true;
    }
    size_t ncap = b->cap ? b->cap : 128u;
    while (ncap < need) {
        if (ncap > SIZE_MAX / 2u) {
            ncap = need;
            break;
        }
        ncap *= 2u;
    }
    char* p = (char*)realloc(b->data, ncap);
    if (!p) {
        return false;
    }
    b->data = p;
    b->cap  = ncap;
    return true;
}

static bool summa_qr__buf_append(SummaQrBuffer* b, const char* s, size_t n) {
    if (!summa_qr__buf_reserve(b, n)) {
        return false;
    }
    if (n > 0u) {
        memcpy(b->data + b->len, s, n);
        b->len += n;
    }
    b->data[b->len] = '\0';
    return true;
}

static bool summa_qr__buf_append_cstr(SummaQrBuffer* b, const char* s) {
    return summa_qr__buf_append(b, s, strlen(s));
}

static bool summa_qr__buf_append_ch(SummaQrBuffer* b, char c) {
    return summa_qr__buf_append(b, &c, 1u);
}

/* ── Spec Helpers ─────────────────────────────────────────────────────────── */

static int summa_qr__raw_data_modules(int version) {
    int result = (16 * version + 128) * version + 64;
    if (version >= 2) {
        int num_align = version / 7 + 2;
        result -= (25 * num_align - 10) * num_align - 55;
        if (version >= 7) {
            result -= 36;
        }
    }
    return result;
}

static int summa_qr__data_codewords(int version, SummaQrEcc ecl) {
    return summa_qr__raw_data_modules(version) / 8 -
           (int)SUMMA_QR_ECC_CW_PER_BLOCK[ecl][version] * (int)SUMMA_QR_NUM_ECC_BLOCKS[ecl][version];
}

static int summa_qr__align_positions(int version, int out[7]) {
    if (version == 1) {
        return 0;
    }
    int num_align      = version / 7 + 2;
    int size           = version * 4 + 17;
    int step           = (version == 32) ? 26 : (version * 4 + num_align * 2 + 1) / (num_align * 2 - 2) * 2;
    out[0]             = 6;
    out[num_align - 1] = size - 7;
    for (int i = num_align - 2; i >= 1; --i) {
        out[i] = out[i + 1] - step;
    }
    return num_align;
}

static int summa_qr__alnum_index(uint8_t c) {
    if (c == '\0') {
        return -1;
    }
    const char* p = strchr(SUMMA_QR_ALNUM_CHARSET, (int)c);
    return p ? (int)(p - SUMMA_QR_ALNUM_CHARSET) : -1;
}

static bool summa_qr__is_numeric_data(const uint8_t* data, size_t len) {
    for (size_t i = 0u; i < len; ++i) {
        if (data[i] < '0' || data[i] > '9') {
            return false;
        }
    }
    return true;
}

static bool summa_qr__is_alnum_data(const uint8_t* data, size_t len) {
    for (size_t i = 0u; i < len; ++i) {
        if (summa_qr__alnum_index(data[i]) < 0) {
            return false;
        }
    }
    return true;
}

static int summa_qr__char_count_bits(SummaQrMode mode, int version) {
    int idx = (version <= 9) ? 0 : (version <= 26 ? 1 : 2);
    switch (mode) {
    case SUMMA_QR_MODE_NUMERIC: {
        static const int BITS[3] = {10, 12, 14};
        return BITS[idx];
    }
    case SUMMA_QR_MODE_ALPHANUMERIC: {
        static const int BITS[3] = {9, 11, 13};
        return BITS[idx];
    }
    case SUMMA_QR_MODE_BYTE:
    case SUMMA_QR_MODE_AUTO: {
        static const int BITS[3] = {8, 16, 16};
        return BITS[idx];
    }
    }
    return 8;
}

static size_t summa_qr__payload_bit_len(SummaQrMode mode, size_t len) {
    if (mode == SUMMA_QR_MODE_NUMERIC) {
        size_t full = len / 3u;
        size_t rem  = len % 3u;
        return full * 10u + (rem == 2u ? 7u : (rem == 1u ? 4u : 0u));
    }
    if (mode == SUMMA_QR_MODE_ALPHANUMERIC) {
        size_t full = len / 2u;
        size_t rem  = len % 2u;
        return full * 11u + (rem == 1u ? 6u : 0u);
    }
    return len * 8u;
}

static size_t summa_qr__total_bits_needed(SummaQrMode mode, size_t len, int version) {
    return 4u + (size_t)summa_qr__char_count_bits(mode, version) + summa_qr__payload_bit_len(mode, len);
}

/* ── Bit Writer ───────────────────────────────────────────────────────────── */

typedef struct {
    uint8_t* data;
    size_t   bit_len;
    size_t   cap_bytes;
} SummaQrBitBuf;

static void summa_qr__bits_append(SummaQrBitBuf* bb, uint32_t val, int nbits) {
    for (int i = nbits - 1; i >= 0; --i) {
        if ((val >> i) & 1u) {
            bb->data[bb->bit_len >> 3] |= (uint8_t)(1u << (7u - (bb->bit_len & 7u)));
        }
        bb->bit_len++;
    }
}

/* ── GF(256) Reed-Solomon (primitive poly 0x11D) ──────────────────────────── */

static uint8_t summa_qr__gf_mul(uint8_t x, uint8_t y) {
    uint8_t z = 0u;
    for (int i = 7; i >= 0; --i) {
        z = (uint8_t)((z << 1) ^ ((z >> 7) * 0x11Du));
        z ^= (uint8_t)(((y >> i) & 1u) * x);
    }
    return z;
}

static void summa_qr__rs_compute_divisor(int degree, uint8_t* result) {
    memset(result, 0, (size_t)degree);
    result[degree - 1] = 1u;
    uint8_t root       = 1u;
    for (int i = 0; i < degree; ++i) {
        for (int j = 0; j < degree; ++j) {
            result[j] = summa_qr__gf_mul(result[j], root);
            if (j + 1 < degree) {
                result[j] ^= result[j + 1];
            }
        }
        root = summa_qr__gf_mul(root, 0x02u);
    }
}

static void
summa_qr__rs_compute_remainder(const uint8_t* data, size_t data_len, const uint8_t* gen, int degree, uint8_t* result) {
    memset(result, 0, (size_t)degree);
    for (size_t i = 0u; i < data_len; ++i) {
        uint8_t factor = (uint8_t)(data[i] ^ result[0]);
        memmove(result, result + 1, (size_t)(degree - 1));
        result[degree - 1] = 0u;
        for (int j = 0; j < degree; ++j) {
            result[j] ^= summa_qr__gf_mul(gen[j], factor);
        }
    }
}

/* ── Matrix Drawing, Masking & Penalty ────────────────────────────────────── */

static void summa_qr__set_func(uint8_t* mods, uint8_t* is_func, int size, int x, int y, bool dark) {
    if (x < 0 || x >= size || y < 0 || y >= size) {
        return;
    }
    int idx      = y * size + x;
    mods[idx]    = dark ? 1u : 0u;
    is_func[idx] = 1u;
}

static void summa_qr__draw_finder(uint8_t* mods, uint8_t* is_func, int size, int cx, int cy) {
    for (int dy = -4; dy <= 4; ++dy) {
        for (int dx = -4; dx <= 4; ++dx) {
            int dist = (dx < 0 ? -dx : dx);
            int dy_a = (dy < 0 ? -dy : dy);
            if (dy_a > dist) {
                dist = dy_a;
            }
            bool dark = (dist != 2 && dist != 4);
            summa_qr__set_func(mods, is_func, size, cx + dx, cy + dy, dark);
        }
    }
}

static void summa_qr__draw_alignment(uint8_t* mods, uint8_t* is_func, int size, int cx, int cy) {
    for (int dy = -2; dy <= 2; ++dy) {
        for (int dx = -2; dx <= 2; ++dx) {
            int dist = (dx < 0 ? -dx : dx);
            int dy_a = (dy < 0 ? -dy : dy);
            if (dy_a > dist) {
                dist = dy_a;
            }
            summa_qr__set_func(mods, is_func, size, cx + dx, cy + dy, dist != 1);
        }
    }
}

static void summa_qr__draw_format_bits(uint8_t* mods, uint8_t* is_func, int size, SummaQrEcc ecl, int mask) {
    static const uint32_t ECC_FMT[4] = {1u, 0u, 3u, 2u}; /* L, M, Q, H */
    uint32_t              data       = (ECC_FMT[ecl] << 3) | (uint32_t)mask;
    uint32_t              rem        = data;
    for (int i = 0; i < 10; ++i) {
        rem = (rem << 1) ^ ((rem >> 9) * 0x537u);
    }
    uint32_t bits = ((data << 10) | rem) ^ 0x5412u;

    for (int i = 0; i <= 5; ++i) {
        summa_qr__set_func(mods, is_func, size, 8, i, ((bits >> i) & 1u) != 0u);
    }
    summa_qr__set_func(mods, is_func, size, 8, 7, ((bits >> 6) & 1u) != 0u);
    summa_qr__set_func(mods, is_func, size, 8, 8, ((bits >> 7) & 1u) != 0u);
    summa_qr__set_func(mods, is_func, size, 7, 8, ((bits >> 8) & 1u) != 0u);
    for (int i = 9; i < 15; ++i) {
        summa_qr__set_func(mods, is_func, size, 14 - i, 8, ((bits >> i) & 1u) != 0u);
    }
    for (int i = 0; i < 8; ++i) {
        summa_qr__set_func(mods, is_func, size, size - 1 - i, 8, ((bits >> i) & 1u) != 0u);
    }
    for (int i = 8; i < 15; ++i) {
        summa_qr__set_func(mods, is_func, size, 8, size - 15 + i, ((bits >> i) & 1u) != 0u);
    }
    summa_qr__set_func(mods, is_func, size, 8, size - 8, true);
}

static void summa_qr__draw_function_patterns(uint8_t* mods, uint8_t* is_func, int version, int size) {
    for (int i = 0; i < size; ++i) {
        summa_qr__set_func(mods, is_func, size, 6, i, (i % 2) == 0);
        summa_qr__set_func(mods, is_func, size, i, 6, (i % 2) == 0);
    }
    summa_qr__draw_finder(mods, is_func, size, 3, 3);
    summa_qr__draw_finder(mods, is_func, size, size - 4, 3);
    summa_qr__draw_finder(mods, is_func, size, 3, size - 4);

    int pos[7];
    int npos = summa_qr__align_positions(version, pos);
    for (int i = 0; i < npos; ++i) {
        for (int j = 0; j < npos; ++j) {
            if ((i == 0 && j == 0) || (i == 0 && j == npos - 1) || (i == npos - 1 && j == 0)) {
                continue;
            }
            summa_qr__draw_alignment(mods, is_func, size, pos[i], pos[j]);
        }
    }

    summa_qr__draw_format_bits(mods, is_func, size, SUMMA_QR_ECC_LOW, 0);

    if (version >= 7) {
        uint32_t rem = (uint32_t)version;
        for (int i = 0; i < 12; ++i) {
            rem = (rem << 1) ^ ((rem >> 11) * 0x1F25u);
        }
        uint32_t bits = ((uint32_t)version << 12) | rem;
        for (int i = 0; i < 18; ++i) {
            bool dark = ((bits >> i) & 1u) != 0u;
            int  a    = size - 11 + (i % 3);
            int  b    = i / 3;
            summa_qr__set_func(mods, is_func, size, a, b, dark);
            summa_qr__set_func(mods, is_func, size, b, a, dark);
        }
    }
}

static void
summa_qr__draw_codewords(uint8_t* mods, const uint8_t* is_func, int size, const uint8_t* data, size_t len) {
    size_t bit = 0u;
    for (int right = size - 1; right >= 1; right -= 2) {
        if (right == 6) {
            right = 5;
        }
        for (int vert = 0; vert < size; ++vert) {
            for (int j = 0; j < 2; ++j) {
                int  x      = right - j;
                bool upward = (((right + 1) & 2) == 0);
                int  y      = upward ? (size - 1 - vert) : vert;
                int  idx    = y * size + x;
                if (!is_func[idx] && bit < len * 8u) {
                    mods[idx] = (uint8_t)((data[bit >> 3] >> (7u - (bit & 7u))) & 1u);
                    ++bit;
                }
            }
        }
    }
}

static bool summa_qr__mask_bit(int mask, int x, int y) {
    switch (mask) {
    case 0:
        return ((x + y) % 2) == 0;
    case 1:
        return (y % 2) == 0;
    case 2:
        return (x % 3) == 0;
    case 3:
        return ((x + y) % 3) == 0;
    case 4:
        return ((x / 3 + y / 2) % 2) == 0;
    case 5:
        return ((x * y) % 2 + (x * y) % 3) == 0;
    case 6:
        return (((x * y) % 2 + (x * y) % 3) % 2) == 0;
    case 7:
        return (((x + y) % 2 + (x * y) % 3) % 2) == 0;
    }
    return false;
}

static void summa_qr__apply_mask(uint8_t* mods, const uint8_t* is_func, int size, int mask) {
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            int idx = y * size + x;
            if (!is_func[idx] && summa_qr__mask_bit(mask, x, y)) {
                mods[idx] ^= 1u;
            }
        }
    }
}

static void summa_qr__hist_add(int run_len, int hist[7]) {
    if (hist[0] == 0) {
        run_len += hist[6];
    }
    memmove(hist + 1, hist, 6u * sizeof(int));
    hist[0] = run_len;
}

static int summa_qr__finder_penalty_count(const int hist[7], int size) {
    int n = hist[1];
    if (n <= 0 || hist[2] != n || hist[3] != 3 * n || hist[4] != n || hist[5] != n) {
        return 0;
    }
    (void)size;
    int score = 0;
    if (hist[0] >= 4 * n && hist[6] >= n) {
        score += 1;
    }
    if (hist[6] >= 4 * n && hist[0] >= n) {
        score += 1;
    }
    return score;
}

static int summa_qr__finder_terminate_count(bool cur_color, int cur_run, int hist[7], int size) {
    if (cur_color) {
        summa_qr__hist_add(cur_run, hist);
        cur_run = 0;
    }
    cur_run += size;
    summa_qr__hist_add(cur_run, hist);
    return summa_qr__finder_penalty_count(hist, size);
}

static long summa_qr__penalty_score(const uint8_t* mods, int size) {
    long result = 0;

    /* Rules 1 & 3 (rows). */
    for (int y = 0; y < size; ++y) {
        bool color   = false;
        int  run     = 0;
        int  hist[7] = {0};
        for (int x = 0; x < size; ++x) {
            bool m = mods[y * size + x] != 0u;
            if (m == color) {
                ++run;
                if (run == 5) {
                    result += 3;
                } else if (run > 5) {
                    result += 1;
                }
            } else {
                summa_qr__hist_add(run, hist);
                if (!color) {
                    result += 40L * summa_qr__finder_penalty_count(hist, size);
                }
                color = m;
                run   = 1;
            }
        }
        result += 40L * summa_qr__finder_terminate_count(color, run, hist, size);
    }

    /* Rules 1 & 3 (cols). */
    for (int x = 0; x < size; ++x) {
        bool color   = false;
        int  run     = 0;
        int  hist[7] = {0};
        for (int y = 0; y < size; ++y) {
            bool m = mods[y * size + x] != 0u;
            if (m == color) {
                ++run;
                if (run == 5) {
                    result += 3;
                } else if (run > 5) {
                    result += 1;
                }
            } else {
                summa_qr__hist_add(run, hist);
                if (!color) {
                    result += 40L * summa_qr__finder_penalty_count(hist, size);
                }
                color = m;
                run   = 1;
            }
        }
        result += 40L * summa_qr__finder_terminate_count(color, run, hist, size);
    }

    /* Rule 2: 2x2 blocks of identical color. */
    for (int y = 0; y + 1 < size; ++y) {
        for (int x = 0; x + 1 < size; ++x) {
            uint8_t c = mods[y * size + x];
            if (c == mods[y * size + x + 1] && c == mods[(y + 1) * size + x] && c == mods[(y + 1) * size + x + 1]) {
                result += 3;
            }
        }
    }

    /* Rule 4: dark module balance. */
    long dark  = 0;
    long total = (long)size * (long)size;
    for (long i = 0; i < total; ++i) {
        dark += mods[i];
    }
    long diff = 20L * dark - 10L * total;
    if (diff < 0) {
        diff = -diff;
    }
    long k = diff / total;
    result += k * 10L;
    return result;
}

/* ── Encoder ──────────────────────────────────────────────────────────────── */

SummaQrError summa_qr_encode(const uint8_t* data, size_t len, const SummaQrOptions* opts, SummaQrCode* out) {
    if (!out || (!data && len > 0u)) {
        return SUMMA_QR_ERR_INVALID_ARG;
    }
    *out = (SummaQrCode){0};

    SummaQrOptions o = opts ? *opts : summa_qr_options_default();
    if (o.min_version < SUMMA_QR_VERSION_MIN) {
        o.min_version = SUMMA_QR_VERSION_MIN;
    }
    if (o.max_version > SUMMA_QR_VERSION_MAX) {
        o.max_version = SUMMA_QR_VERSION_MAX;
    }
    if (o.min_version > o.max_version || o.ecc < SUMMA_QR_ECC_LOW || o.ecc > SUMMA_QR_ECC_HIGH || o.mask < -1 ||
        o.mask > 7) {
        return SUMMA_QR_ERR_INVALID_ARG;
    }

    SummaQrMode mode = o.mode;
    if (mode == SUMMA_QR_MODE_AUTO) {
        if (len > 0u && summa_qr__is_numeric_data(data, len)) {
            mode = SUMMA_QR_MODE_NUMERIC;
        } else if (len > 0u && summa_qr__is_alnum_data(data, len)) {
            mode = SUMMA_QR_MODE_ALPHANUMERIC;
        } else {
            mode = SUMMA_QR_MODE_BYTE;
        }
    } else if (mode == SUMMA_QR_MODE_NUMERIC && !summa_qr__is_numeric_data(data, len)) {
        return SUMMA_QR_ERR_INVALID_MODE_CHAR;
    } else if (mode == SUMMA_QR_MODE_ALPHANUMERIC && !summa_qr__is_alnum_data(data, len)) {
        return SUMMA_QR_ERR_INVALID_MODE_CHAR;
    }

    int version = 0;
    for (int v = o.min_version; v <= o.max_version; ++v) {
        size_t cap_bits = (size_t)summa_qr__data_codewords(v, o.ecc) * 8u;
        if (summa_qr__total_bits_needed(mode, len, v) <= cap_bits) {
            version = v;
            break;
        }
    }
    if (version == 0) {
        return SUMMA_QR_ERR_DATA_TOO_LONG;
    }

    SummaQrEcc ecl = o.ecc;
    if (o.boost_ecc) {
        size_t need_bits = summa_qr__total_bits_needed(mode, len, version);
        for (int e = (int)ecl + 1; e <= (int)SUMMA_QR_ECC_HIGH; ++e) {
            if (need_bits <= (size_t)summa_qr__data_codewords(version, (SummaQrEcc)e) * 8u) {
                ecl = (SummaQrEcc)e;
            }
        }
    }

    int    data_cw = summa_qr__data_codewords(version, ecl);
    int    raw_cw  = summa_qr__raw_data_modules(version) / 8;
    size_t cap_b   = (size_t)data_cw;
    size_t total_b = (size_t)raw_cw;

    uint8_t* data_bytes = (uint8_t*)calloc(cap_b, 1u);
    uint8_t* all_cw     = (uint8_t*)calloc(total_b, 1u);
    if (!data_bytes || !all_cw) {
        free(data_bytes);
        free(all_cw);
        return SUMMA_QR_ERR_OOM;
    }

    SummaQrBitBuf bb  = {.data = data_bytes, .bit_len = 0u, .cap_bytes = cap_b};
    uint32_t mode_ind = (mode == SUMMA_QR_MODE_NUMERIC) ? 0x1u : (mode == SUMMA_QR_MODE_ALPHANUMERIC ? 0x2u : 0x4u);
    summa_qr__bits_append(&bb, mode_ind, 4);
    summa_qr__bits_append(&bb, (uint32_t)len, summa_qr__char_count_bits(mode, version));

    if (mode == SUMMA_QR_MODE_NUMERIC) {
        size_t i = 0u;
        while (i + 3u <= len) {
            uint32_t v = (uint32_t)(data[i] - '0') * 100u + (uint32_t)(data[i + 1u] - '0') * 10u +
                         (uint32_t)(data[i + 2u] - '0');
            summa_qr__bits_append(&bb, v, 10);
            i += 3u;
        }
        if (i + 2u == len) {
            uint32_t v = (uint32_t)(data[i] - '0') * 10u + (uint32_t)(data[i + 1u] - '0');
            summa_qr__bits_append(&bb, v, 7);
        } else if (i + 1u == len) {
            summa_qr__bits_append(&bb, (uint32_t)(data[i] - '0'), 4);
        }
    } else if (mode == SUMMA_QR_MODE_ALPHANUMERIC) {
        size_t i = 0u;
        while (i + 2u <= len) {
            uint32_t v =
                (uint32_t)summa_qr__alnum_index(data[i]) * 45u + (uint32_t)summa_qr__alnum_index(data[i + 1u]);
            summa_qr__bits_append(&bb, v, 11);
            i += 2u;
        }
        if (i + 1u == len) {
            summa_qr__bits_append(&bb, (uint32_t)summa_qr__alnum_index(data[i]), 6);
        }
    } else {
        for (size_t i = 0u; i < len; ++i) {
            summa_qr__bits_append(&bb, data[i], 8);
        }
    }

    size_t cap_bits = cap_b * 8u;
    size_t term     = cap_bits - bb.bit_len;
    if (term > 4u) {
        term = 4u;
    }
    summa_qr__bits_append(&bb, 0u, (int)term);
    if ((bb.bit_len & 7u) != 0u) {
        summa_qr__bits_append(&bb, 0u, (int)(8u - (bb.bit_len & 7u)));
    }
    for (uint8_t pad = 0xECu; bb.bit_len < cap_bits; pad ^= 0xFDu) {
        summa_qr__bits_append(&bb, pad, 8);
    }

    /* Reed-Solomon block splitting & interleaving. */
    int     num_blocks = (int)SUMMA_QR_NUM_ECC_BLOCKS[ecl][version];
    int     block_ecc  = (int)SUMMA_QR_ECC_CW_PER_BLOCK[ecl][version];
    int     num_short  = num_blocks - (raw_cw % num_blocks);
    int     short_len  = raw_cw / num_blocks;
    int     short_dat  = short_len - block_ecc;
    uint8_t gen[32]    = {0};
    uint8_t rem[32]    = {0};
    summa_qr__rs_compute_divisor(block_ecc, gen);

    size_t dat_off = 0u;
    for (int i = 0; i < num_blocks; ++i) {
        int bdat = short_dat + (i < num_short ? 0 : 1);
        summa_qr__rs_compute_remainder(data_bytes + dat_off, (size_t)bdat, gen, block_ecc, rem);
        for (int j = 0, k = i; j < bdat; ++j, k += num_blocks) {
            if (j == short_dat) {
                k -= num_short;
            }
            all_cw[k] = data_bytes[dat_off + (size_t)j];
        }
        for (int j = 0, k = data_cw + i; j < block_ecc; ++j, k += num_blocks) {
            all_cw[k] = rem[j];
        }
        dat_off += (size_t)bdat;
    }
    free(data_bytes);

    int      size    = version * 4 + 17;
    size_t   mcount  = (size_t)size * (size_t)size;
    uint8_t* mods    = (uint8_t*)calloc(mcount, 1u);
    uint8_t* is_func = (uint8_t*)calloc(mcount, 1u);
    if (!mods || !is_func) {
        free(all_cw);
        free(mods);
        free(is_func);
        return SUMMA_QR_ERR_OOM;
    }

    summa_qr__draw_function_patterns(mods, is_func, version, size);
    summa_qr__draw_codewords(mods, is_func, size, all_cw, total_b);
    free(all_cw);

    int best_mask = o.mask;
    if (best_mask == -1) {
        long best_pen = LONG_MAX;
        for (int m = 0; m < 8; ++m) {
            summa_qr__apply_mask(mods, is_func, size, m);
            summa_qr__draw_format_bits(mods, is_func, size, ecl, m);
            long pen = summa_qr__penalty_score(mods, size);
            if (pen < best_pen) {
                best_pen  = pen;
                best_mask = m;
            }
            summa_qr__apply_mask(mods, is_func, size, m); /* XOR back */
        }
    }
    summa_qr__apply_mask(mods, is_func, size, best_mask);
    summa_qr__draw_format_bits(mods, is_func, size, ecl, best_mask);
    free(is_func);

    *out = (SummaQrCode){
        .version = version,
        .size    = size,
        .mask    = best_mask,
        .ecc     = ecl,
        .mode    = mode,
        .modules = mods,
    };
    return SUMMA_QR_OK;
}

SummaQrError summa_qr_encode_text(const char* text, size_t len, SummaQrEcc ecc, SummaQrCode* out) {
    SummaQrOptions o = summa_qr_options_default();
    o.ecc            = ecc;
    return summa_qr_encode((const uint8_t*)text, len, &o, out);
}

bool summa_qr_get_module(const SummaQrCode* qr, int x, int y) {
    if (!qr || !qr->modules || x < 0 || x >= qr->size || y < 0 || y >= qr->size) {
        return false;
    }
    return qr->modules[y * qr->size + x] != 0u;
}

/* ── Renderers ────────────────────────────────────────────────────────────── */

SummaQrError summa_qr_to_svg(const SummaQrCode* qr, int quiet_zone, SummaQrBuffer* out) {
    if (!qr || !qr->modules || !out || quiet_zone < 0) {
        return SUMMA_QR_ERR_INVALID_ARG;
    }
    *out     = (SummaQrBuffer){0};
    int  dim = qr->size + quiet_zone * 2;
    char hdr[256];
    int  hn =
        snprintf(hdr,
                 sizeof(hdr),
                 "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 %d %d\" shape-rendering=\"crispEdges\">\n"
                 "  <rect width=\"100%%\" height=\"100%%\" fill=\"#FFFFFF\"/>\n"
                 "  <path d=\"",
                 dim,
                 dim);
    if (hn <= 0 || !summa_qr__buf_append(out, hdr, (size_t)hn)) {
        summa_qr_buffer_free(out);
        return SUMMA_QR_ERR_OOM;
    }
    bool first = true;
    for (int y = 0; y < qr->size; ++y) {
        for (int x = 0; x < qr->size; ++x) {
            if (summa_qr_get_module(qr, x, y)) {
                char seg[64];
                int  sn =
                    snprintf(seg, sizeof(seg), "%sM%d,%dh1v1h-1z", first ? "" : " ", x + quiet_zone, y + quiet_zone);
                first = false;
                if (sn <= 0 || !summa_qr__buf_append(out, seg, (size_t)sn)) {
                    summa_qr_buffer_free(out);
                    return SUMMA_QR_ERR_OOM;
                }
            }
        }
    }
    if (!summa_qr__buf_append_cstr(out, "\" fill=\"#000000\"/>\n</svg>\n")) {
        summa_qr_buffer_free(out);
        return SUMMA_QR_ERR_OOM;
    }
    return SUMMA_QR_OK;
}

SummaQrError summa_qr_to_utf8(const SummaQrCode* qr, int quiet_zone, bool invert, SummaQrBuffer* out) {
    if (!qr || !qr->modules || !out || quiet_zone < 0) {
        return SUMMA_QR_ERR_INVALID_ARG;
    }
    *out    = (SummaQrBuffer){0};
    int dim = qr->size + quiet_zone * 2;
    for (int y = 0; y < dim; y += 2) {
        for (int x = 0; x < dim; ++x) {
            bool top = summa_qr_get_module(qr, x - quiet_zone, y - quiet_zone);
            bool bot = (y + 1 < dim) ? summa_qr_get_module(qr, x - quiet_zone, y + 1 - quiet_zone) : false;
            if (invert) {
                top = !top;
                bot = !bot;
            }
            const char* glyph = top ? (bot ? "\xE2\x96\x88" : "\xE2\x96\x80") : (bot ? "\xE2\x96\x84" : " ");
            if (!summa_qr__buf_append_cstr(out, glyph)) {
                summa_qr_buffer_free(out);
                return SUMMA_QR_ERR_OOM;
            }
        }
        if (!summa_qr__buf_append_ch(out, '\n')) {
            summa_qr_buffer_free(out);
            return SUMMA_QR_ERR_OOM;
        }
    }
    return SUMMA_QR_OK;
}

SummaQrError summa_qr_to_pbm(const SummaQrCode* qr, int quiet_zone, int scale, SummaQrBuffer* out) {
    if (!qr || !qr->modules || !out || quiet_zone < 0 || scale <= 0) {
        return SUMMA_QR_ERR_INVALID_ARG;
    }
    *out     = (SummaQrBuffer){0};
    int  dim = (qr->size + quiet_zone * 2) * scale;
    char hdr[64];
    int  hn = snprintf(hdr, sizeof(hdr), "P1\n%d %d\n", dim, dim);
    if (hn <= 0 || !summa_qr__buf_append(out, hdr, (size_t)hn)) {
        summa_qr_buffer_free(out);
        return SUMMA_QR_ERR_OOM;
    }
    int total = qr->size + quiet_zone * 2;
    for (int y = 0; y < total; ++y) {
        for (int sy = 0; sy < scale; ++sy) {
            for (int x = 0; x < total; ++x) {
                char c = summa_qr_get_module(qr, x - quiet_zone, y - quiet_zone) ? '1' : '0';
                for (int sx = 0; sx < scale; ++sx) {
                    if (!summa_qr__buf_append_ch(out, c) ||
                        (x + 1 < total || sx + 1 < scale ? !summa_qr__buf_append_ch(out, ' ') : false)) {
                        summa_qr_buffer_free(out);
                        return SUMMA_QR_ERR_OOM;
                    }
                }
            }
            if (!summa_qr__buf_append_ch(out, '\n')) {
                summa_qr_buffer_free(out);
                return SUMMA_QR_ERR_OOM;
            }
        }
    }
    return SUMMA_QR_OK;
}

SummaQrError summa_qr_to_ascii(const SummaQrCode* qr, int quiet_zone, SummaQrBuffer* out) {
    if (!qr || !qr->modules || !out || quiet_zone < 0) {
        return SUMMA_QR_ERR_INVALID_ARG;
    }
    *out    = (SummaQrBuffer){0};
    int dim = qr->size + quiet_zone * 2;
    for (int y = 0; y < dim; ++y) {
        for (int x = 0; x < dim; ++x) {
            const char* cell = summa_qr_get_module(qr, x - quiet_zone, y - quiet_zone) ? "##" : "  ";
            if (!summa_qr__buf_append_cstr(out, cell)) {
                summa_qr_buffer_free(out);
                return SUMMA_QR_ERR_OOM;
            }
        }
        if (!summa_qr__buf_append_ch(out, '\n')) {
            summa_qr_buffer_free(out);
            return SUMMA_QR_ERR_OOM;
        }
    }
    return SUMMA_QR_OK;
}

#endif /* SUMMA_QRCODE_IMPLEMENTATION_ONCE */
#endif /* SUMMA_QRCODE_IMPLEMENTATION */
