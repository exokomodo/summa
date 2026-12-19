#ifndef SUMMA_TAR_H
#define SUMMA_TAR_H

/*
 * summa/tar/tar.h — Zero-dependency C23 POSIX ustar/PAX .tar & .tar.gz archive codec
 * Single-file STB-style C23 library built on summa/deflate/deflate.h.
 *
 * Define SUMMA_TAR_IMPLEMENTATION in exactly one translation unit before
 * including this header. That translation unit (or another linked TU) must
 * also compile SUMMA_DEFLATE_IMPLEMENTATION.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <summa/deflate/deflate.h>

/* ── Constants ────────────────────────────────────────────────────────────── */

#define SUMMA_TAR_BLOCK_SIZE 512u
#define SUMMA_TAR_DEFAULT_MAX_ENTRIES 65536u
#define SUMMA_TAR_DEFAULT_MAX_ENTRY_BYTES (64u * 1024u * 1024u)
#define SUMMA_TAR_DEFAULT_MAX_TOTAL_BYTES (256u * 1024u * 1024u)

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef enum {
    SUMMA_TAR_OK = 0,
    SUMMA_TAR_ERR_INVALID_ARG,
    SUMMA_TAR_ERR_NOMEM,
    SUMMA_TAR_ERR_TRUNCATED,
    SUMMA_TAR_ERR_CHECKSUM,
    SUMMA_TAR_ERR_CORRUPT,
    SUMMA_TAR_ERR_PAX,
    SUMMA_TAR_ERR_UNSAFE_PATH,
    SUMMA_TAR_ERR_LIMIT,
    SUMMA_TAR_ERR_GZIP,
    SUMMA_TAR_ERR_ABORTED,
} SummaTarError;

typedef enum {
    SUMMA_TAR_TYPE_FILE     = '0',
    SUMMA_TAR_TYPE_HARDLINK = '1',
    SUMMA_TAR_TYPE_SYMLINK  = '2',
    SUMMA_TAR_TYPE_CHARDEV  = '3',
    SUMMA_TAR_TYPE_BLOCKDEV = '4',
    SUMMA_TAR_TYPE_DIR      = '5',
    SUMMA_TAR_TYPE_FIFO     = '6',
} SummaTarEntryType;

typedef struct {
    char*             name;
    char*             linkname;
    char*             uname;
    char*             gname;
    SummaTarEntryType type;
    uint32_t          mode;
    uint64_t          uid;
    uint64_t          gid;
    int64_t           mtime;
    uint32_t          devmajor;
    uint32_t          devminor;
    uint8_t*          data;
    size_t            size;
} SummaTarEntry;

typedef struct {
    SummaTarEntry* entries;
    size_t         count;
    size_t         cap;
} SummaTarArchive;

typedef struct {
    size_t max_entries;
    size_t max_entry_bytes;
    size_t max_total_bytes;
    bool   reject_unsafe_paths;
    bool   strict_eof;
} SummaTarDecodeOptions;

typedef struct {
    bool force_pax;
    int  gzip_level;
} SummaTarEncodeOptions;

typedef struct {
    uint8_t* data;
    size_t   len;
    size_t   cap;
} SummaTarBuffer;

typedef bool (*SummaTarStreamCallback)(const SummaTarEntry* entry, const uint8_t* data, size_t size, void* user_ctx);

/* ── API ──────────────────────────────────────────────────────────────────── */

const char*           summa_tar_error_str(SummaTarError err);
SummaTarDecodeOptions summa_tar_decode_options_default(void);
SummaTarEncodeOptions summa_tar_encode_options_default(void);
bool                  summa_tar_path_is_safe(const char* path);

void summa_tar_buffer_free(SummaTarBuffer* buf);
void summa_tar_entry_free(SummaTarEntry* entry);
void summa_tar_archive_init(SummaTarArchive* ar);
void summa_tar_archive_free(SummaTarArchive* ar);

SummaTarError summa_tar_archive_add_file(
    SummaTarArchive* ar, const char* name, const void* data, size_t size, uint32_t mode, int64_t mtime);
SummaTarError summa_tar_archive_add_dir(SummaTarArchive* ar, const char* name, uint32_t mode, int64_t mtime);
SummaTarError summa_tar_archive_add_symlink(SummaTarArchive* ar, const char* name, const char* target, int64_t mtime);
SummaTarError summa_tar_archive_add_entry(SummaTarArchive* ar, const SummaTarEntry* entry);

size_t               summa_tar_archive_count(const SummaTarArchive* ar);
const SummaTarEntry* summa_tar_archive_at(const SummaTarArchive* ar, size_t index);
const SummaTarEntry* summa_tar_archive_find(const SummaTarArchive* ar, const char* name);

SummaTarError summa_tar_encode(const SummaTarArchive* ar, const SummaTarEncodeOptions* opts, SummaTarBuffer* out);
SummaTarError
summa_tar_decode(const uint8_t* data, size_t len, const SummaTarDecodeOptions* opts, SummaTarArchive* out);
SummaTarError summa_tar_read_stream(
    const uint8_t* data, size_t len, const SummaTarDecodeOptions* opts, SummaTarStreamCallback cb, void* user_ctx);

SummaTarError summa_tar_gz_encode(const SummaTarArchive* ar, const SummaTarEncodeOptions* opts, SummaTarBuffer* out);
SummaTarError
summa_tar_gz_decode(const uint8_t* data, size_t len, const SummaTarDecodeOptions* opts, SummaTarArchive* out);
SummaTarError summa_tar_gz_read_stream(
    const uint8_t* data, size_t len, const SummaTarDecodeOptions* opts, SummaTarStreamCallback cb, void* user_ctx);

#endif /* SUMMA_TAR_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_TAR_IMPLEMENTATION
#ifndef SUMMA_TAR_IMPLEMENTATION_ONCE
#define SUMMA_TAR_IMPLEMENTATION_ONCE

#include <ctype.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

/* ── USTAR Layout Offsets ─────────────────────────────────────────────────── */

#define SUMMA_TAR__OFF_NAME 0u
#define SUMMA_TAR__LEN_NAME 100u
#define SUMMA_TAR__OFF_MODE 100u
#define SUMMA_TAR__LEN_MODE 8u
#define SUMMA_TAR__OFF_UID 108u
#define SUMMA_TAR__LEN_UID 8u
#define SUMMA_TAR__OFF_GID 116u
#define SUMMA_TAR__LEN_GID 8u
#define SUMMA_TAR__OFF_SIZE 124u
#define SUMMA_TAR__LEN_SIZE 12u
#define SUMMA_TAR__OFF_MTIME 136u
#define SUMMA_TAR__LEN_MTIME 12u
#define SUMMA_TAR__OFF_CHKSUM 148u
#define SUMMA_TAR__LEN_CHKSUM 8u
#define SUMMA_TAR__OFF_TYPEFLAG 156u
#define SUMMA_TAR__OFF_LINKNAME 157u
#define SUMMA_TAR__LEN_LINKNAME 100u
#define SUMMA_TAR__OFF_MAGIC 257u
#define SUMMA_TAR__LEN_MAGIC 6u
#define SUMMA_TAR__OFF_VERSION 263u
#define SUMMA_TAR__LEN_VERSION 2u
#define SUMMA_TAR__OFF_UNAME 265u
#define SUMMA_TAR__LEN_UNAME 32u
#define SUMMA_TAR__OFF_GNAME 297u
#define SUMMA_TAR__LEN_GNAME 32u
#define SUMMA_TAR__OFF_DEVMAJOR 329u
#define SUMMA_TAR__LEN_DEVMAJOR 8u
#define SUMMA_TAR__OFF_DEVMINOR 337u
#define SUMMA_TAR__LEN_DEVMINOR 8u
#define SUMMA_TAR__OFF_PREFIX 345u
#define SUMMA_TAR__LEN_PREFIX 155u

#define SUMMA_TAR__MAX_OCTAL_8 UINT64_C(07777777)
#define SUMMA_TAR__MAX_OCTAL_12 UINT64_C(077777777777)

/* ── Small Memory / String Helpers ────────────────────────────────────────── */

static char* summa_tar__strndup(const char* s, size_t n) {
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

static char* summa_tar__strdup(const char* s) {
    if (!s) {
        return nullptr;
    }
    return summa_tar__strndup(s, strlen(s));
}

static size_t summa_tar__field_strnlen(const uint8_t* field, size_t max_len) {
    size_t n = 0u;
    while (n < max_len && field[n] != 0u) {
        ++n;
    }
    return n;
}

static bool summa_tar__is_ascii(const char* s) {
    if (!s) {
        return true;
    }
    for (const unsigned char* p = (const unsigned char*)s; *p != 0u; ++p) {
        if (*p >= 0x80u) {
            return false;
        }
    }
    return true;
}

static bool summa_tar__buf_reserve(SummaTarBuffer* buf, size_t add) {
    if (add > SIZE_MAX - buf->len) {
        return false;
    }
    size_t needed = buf->len + add;
    if (needed <= buf->cap) {
        return true;
    }
    size_t new_cap = buf->cap == 0u ? 1024u : buf->cap;
    while (new_cap < needed) {
        if (new_cap > SIZE_MAX / 2u) {
            new_cap = needed;
            break;
        }
        new_cap *= 2u;
    }
    uint8_t* next = (uint8_t*)realloc(buf->data, new_cap);
    if (!next) {
        return false;
    }
    buf->data = next;
    buf->cap  = new_cap;
    return true;
}

static bool summa_tar__buf_append(SummaTarBuffer* buf, const void* src, size_t len) {
    if (len == 0u) {
        return true;
    }
    if (!summa_tar__buf_reserve(buf, len)) {
        return false;
    }
    memcpy(buf->data + buf->len, src, len);
    buf->len += len;
    return true;
}

static bool summa_tar__buf_append_zeros(SummaTarBuffer* buf, size_t count) {
    if (count == 0u) {
        return true;
    }
    if (!summa_tar__buf_reserve(buf, count)) {
        return false;
    }
    memset(buf->data + buf->len, 0, count);
    buf->len += count;
    return true;
}

static bool summa_tar__buf_pad_block(SummaTarBuffer* buf) {
    size_t rem = buf->len % SUMMA_TAR_BLOCK_SIZE;
    if (rem == 0u) {
        return true;
    }
    return summa_tar__buf_append_zeros(buf, SUMMA_TAR_BLOCK_SIZE - rem);
}

static bool summa_tar__align_up_512(size_t n, size_t* out) {
    size_t rem = n % SUMMA_TAR_BLOCK_SIZE;
    if (rem == 0u) {
        *out = n;
        return true;
    }
    size_t pad = SUMMA_TAR_BLOCK_SIZE - rem;
    if (n > SIZE_MAX - pad) {
        return false;
    }
    *out = n + pad;
    return true;
}

static bool summa_tar__block_is_zero(const uint8_t* blk) {
    for (size_t i = 0u; i < SUMMA_TAR_BLOCK_SIZE; ++i) {
        if (blk[i] != 0u) {
            return false;
        }
    }
    return true;
}

/* ── Checksum & Numeric Codecs ────────────────────────────────────────────── */

static void summa_tar__compute_checksum(const uint8_t* hdr, uint64_t* out_unsigned, int64_t* out_signed) {
    uint64_t usum = 0u;
    int64_t  ssum = 0;
    for (size_t i = 0u; i < SUMMA_TAR_BLOCK_SIZE; ++i) {
        uint8_t b =
            (i >= SUMMA_TAR__OFF_CHKSUM && i < SUMMA_TAR__OFF_CHKSUM + SUMMA_TAR__LEN_CHKSUM) ? (uint8_t)' ' : hdr[i];
        usum += b;
        ssum += (b < 128u) ? (int64_t)b : ((int64_t)b - 256);
    }
    if (out_unsigned) {
        *out_unsigned = usum;
    }
    if (out_signed) {
        *out_signed = ssum;
    }
}

static void summa_tar__write_octal(uint8_t* dst, size_t width, uint64_t val) {
    size_t digits = width - 1u;
    dst[digits]   = 0u;
    for (size_t i = digits; i > 0u; --i) {
        dst[i - 1u] = (uint8_t)('0' + (val & 7u));
        val >>= 3u;
    }
}

static void summa_tar__write_checksum(uint8_t* hdr) {
    memset(hdr + SUMMA_TAR__OFF_CHKSUM, ' ', SUMMA_TAR__LEN_CHKSUM);
    uint64_t sum = 0u;
    summa_tar__compute_checksum(hdr, &sum, nullptr);
    uint8_t* dst = hdr + SUMMA_TAR__OFF_CHKSUM;
    for (size_t i = 6u; i > 0u; --i) {
        dst[i - 1u] = (uint8_t)('0' + (sum & 7u));
        sum >>= 3u;
    }
    dst[6] = 0u;
    dst[7] = (uint8_t)' ';
}

static bool summa_tar__parse_u64(const uint8_t* field, size_t width, uint64_t* out) {
    if (width == 0u) {
        return false;
    }
    if ((field[0] & 0x80u) != 0u) {
        /* GNU base-256 unsigned encoding */
        if ((field[0] & 0x40u) != 0u) {
            return false;
        }
        uint64_t val = (uint64_t)(field[0] & 0x3Fu);
        for (size_t i = 1u; i < width; ++i) {
            if (val > (UINT64_MAX >> 8u)) {
                return false;
            }
            val = (val << 8u) | (uint64_t)field[i];
        }
        *out = val;
        return true;
    }

    size_t i = 0u;
    while (i < width && (field[i] == (uint8_t)' ' || field[i] == 0u)) {
        ++i;
    }
    if (i == width) {
        *out = 0u;
        return true;
    }

    uint64_t val = 0u;
    bool     saw = false;
    while (i < width && field[i] >= (uint8_t)'0' && field[i] <= (uint8_t)'7') {
        saw = true;
        if (val > (UINT64_MAX >> 3u)) {
            return false;
        }
        val = (val << 3u) | (uint64_t)(field[i] - (uint8_t)'0');
        ++i;
    }
    if (!saw) {
        return false;
    }
    while (i < width) {
        if (field[i] != (uint8_t)' ' && field[i] != 0u) {
            return false;
        }
        ++i;
    }
    *out = val;
    return true;
}

static bool summa_tar__parse_i64(const uint8_t* field, size_t width, int64_t* out) {
    if (width == 0u) {
        return false;
    }
    if ((field[0] & 0x80u) != 0u) {
        /* GNU base-256 signed two's complement encoding */
        bool    neg      = (field[0] & 0x40u) != 0u;
        uint8_t fill     = neg ? 0xFFu : 0x00u;
        size_t  head_end = width > 8u ? (width - 8u) : 0u;

        for (size_t i = 0u; i < head_end; ++i) {
            uint8_t b = (i == 0u) ? (neg ? (uint8_t)(field[0] | 0xC0u) : (uint8_t)(field[0] & 0x3Fu)) : field[i];
            if (b != fill) {
                return false;
            }
        }
        if (width > 8u && ((field[head_end] & 0x80u) != (neg ? 0x80u : 0x00u))) {
            return false;
        }

        uint64_t raw = 0u;
        for (size_t k = 0u; k < 8u; ++k) {
            uint8_t b = 0u;
            if (width >= 8u) {
                size_t idx = (width - 8u) + k;
                b = (idx == 0u) ? (neg ? (uint8_t)(field[0] | 0xC0u) : (uint8_t)(field[0] & 0x3Fu)) : field[idx];
            } else {
                size_t pad = 8u - width;
                if (k < pad) {
                    b = fill;
                } else {
                    size_t idx = k - pad;
                    b = (idx == 0u) ? (neg ? (uint8_t)(field[0] | 0xC0u) : (uint8_t)(field[0] & 0x3Fu)) : field[idx];
                }
            }
            raw = (raw << 8u) | (uint64_t)b;
        }

        if (!neg) {
            if (raw > (uint64_t)INT64_MAX) {
                return false;
            }
            *out = (int64_t)raw;
            return true;
        }
        uint64_t mag = (~raw) + 1u;
        if (mag == 0u || mag > (uint64_t)INT64_MAX + 1u) {
            return false;
        }
        if (mag == (uint64_t)INT64_MAX + 1u) {
            *out = INT64_MIN;
        } else {
            *out = -(int64_t)mag;
        }
        return true;
    }

    size_t i = 0u;
    while (i < width && (field[i] == (uint8_t)' ' || field[i] == 0u)) {
        ++i;
    }
    if (i == width) {
        *out = 0;
        return true;
    }
    bool neg = false;
    if (field[i] == (uint8_t)'-') {
        neg = true;
        ++i;
    }
    uint64_t limit = neg ? ((uint64_t)INT64_MAX + 1u) : (uint64_t)INT64_MAX;
    uint64_t val   = 0u;
    bool     saw   = false;
    while (i < width && field[i] >= (uint8_t)'0' && field[i] <= (uint8_t)'7') {
        saw           = true;
        uint64_t dig  = (uint64_t)(field[i] - (uint8_t)'0');
        uint64_t next = (val << 3u) | dig;
        if (val > (limit >> 3u) || next > limit) {
            return false;
        }
        val = next;
        ++i;
    }
    if (!saw) {
        return false;
    }
    while (i < width) {
        if (field[i] != (uint8_t)' ' && field[i] != 0u) {
            return false;
        }
        ++i;
    }
    if (neg) {
        *out = (val == (uint64_t)INT64_MAX + 1u) ? INT64_MIN : -(int64_t)val;
    } else {
        *out = (int64_t)val;
    }
    return true;
}

static bool summa_tar__parse_dec_u64(const char* s, size_t len, uint64_t* out) {
    if (len == 0u) {
        return false;
    }
    uint64_t val = 0u;
    for (size_t i = 0u; i < len; ++i) {
        if (s[i] < '0' || s[i] > '9') {
            return false;
        }
        uint64_t d = (uint64_t)(s[i] - '0');
        if (val > (UINT64_MAX - d) / 10u) {
            return false;
        }
        val = val * 10u + d;
    }
    *out = val;
    return true;
}

static bool summa_tar__parse_pax_mtime(const char* s, size_t len, int64_t* out) {
    if (len == 0u) {
        return false;
    }
    size_t i   = 0u;
    bool   neg = false;
    if (s[i] == '-') {
        neg = true;
        ++i;
    } else if (s[i] == '+') {
        ++i;
    }
    if (i == len || s[i] < '0' || s[i] > '9') {
        return false;
    }
    uint64_t limit = neg ? ((uint64_t)INT64_MAX + 1u) : (uint64_t)INT64_MAX;
    uint64_t val   = 0u;
    while (i < len && s[i] >= '0' && s[i] <= '9') {
        uint64_t d = (uint64_t)(s[i] - '0');
        if (val > (limit - d) / 10u) {
            return false;
        }
        val = val * 10u + d;
        ++i;
    }
    if (i < len) {
        if (s[i] != '.') {
            return false;
        }
        ++i;
        if (i == len) {
            return false;
        }
        while (i < len) {
            if (s[i] < '0' || s[i] > '9') {
                return false;
            }
            ++i;
        }
    }
    if (neg) {
        *out = (val == (uint64_t)INT64_MAX + 1u) ? INT64_MIN : -(int64_t)val;
    } else {
        *out = (int64_t)val;
    }
    return true;
}

static size_t summa_tar__format_u64_dec(char* dst, uint64_t val) {
    char   tmp[32];
    size_t n = 0u;
    if (val == 0u) {
        dst[0] = '0';
        dst[1] = '\0';
        return 1u;
    }
    while (val > 0u) {
        tmp[n++] = (char)('0' + (val % 10u));
        val /= 10u;
    }
    for (size_t i = 0u; i < n; ++i) {
        dst[i] = tmp[n - 1u - i];
    }
    dst[n] = '\0';
    return n;
}

static size_t summa_tar__format_i64_dec(char* dst, int64_t val) {
    if (val >= 0) {
        return summa_tar__format_u64_dec(dst, (uint64_t)val);
    }
    dst[0]       = '-';
    uint64_t mag = (val == INT64_MIN) ? ((uint64_t)INT64_MAX + 1u) : (uint64_t)(-val);
    return 1u + summa_tar__format_u64_dec(dst + 1, mag);
}

/* ── PAX Extended Header Codec ────────────────────────────────────────────── */

typedef struct {
    char*    path;
    char*    linkpath;
    char*    uname;
    char*    gname;
    uint64_t size;
    int64_t  mtime;
    uint64_t uid;
    uint64_t gid;
    bool     has_size;
    bool     has_mtime;
    bool     has_uid;
    bool     has_gid;
} SummaTarPax;

static void summa_tar__pax_free(SummaTarPax* pax) {
    if (!pax) {
        return;
    }
    free(pax->path);
    free(pax->linkpath);
    free(pax->uname);
    free(pax->gname);
    memset(pax, 0, sizeof(*pax));
}

static bool summa_tar__pax_set_str(char** dst, const char* src, size_t len) {
    if (memchr(src, 0, len) != nullptr) {
        return false;
    }
    char* copy = summa_tar__strndup(src, len);
    if (!copy) {
        return false;
    }
    free(*dst);
    *dst = copy;
    return true;
}

static SummaTarError summa_tar__pax_parse(const uint8_t* data, size_t len, SummaTarPax* target) {
    size_t pos = 0u;
    while (pos < len) {
        size_t sp = pos;
        while (sp < len && data[sp] != (uint8_t)' ') {
            if (data[sp] < (uint8_t)'0' || data[sp] > (uint8_t)'9') {
                return SUMMA_TAR_ERR_PAX;
            }
            ++sp;
        }
        if (sp == pos || sp >= len) {
            return SUMMA_TAR_ERR_PAX;
        }
        uint64_t rec_len_u64 = 0u;
        if (!summa_tar__parse_dec_u64((const char*)(data + pos), sp - pos, &rec_len_u64)) {
            return SUMMA_TAR_ERR_PAX;
        }
        if (rec_len_u64 < 5u || rec_len_u64 > (uint64_t)(len - pos)) {
            return SUMMA_TAR_ERR_PAX;
        }
        size_t rec_len = (size_t)rec_len_u64;
        size_t rec_end = pos + rec_len;
        if (sp + 1u >= rec_end || data[rec_end - 1u] != (uint8_t)'\n') {
            return SUMMA_TAR_ERR_PAX;
        }

        const char* kv     = (const char*)(data + sp + 1u);
        size_t      kv_len = (rec_end - 1u) - (sp + 1u);
        const char* eq     = (const char*)memchr(kv, '=', kv_len);
        if (!eq || eq == kv) {
            return SUMMA_TAR_ERR_PAX;
        }
        size_t      key_len = (size_t)(eq - kv);
        const char* val     = eq + 1;
        size_t      val_len = kv_len - key_len - 1u;

        if (key_len == 4u && memcmp(kv, "path", 4u) == 0) {
            if (!summa_tar__pax_set_str(&target->path, val, val_len)) {
                return memchr(val, 0, val_len) ? SUMMA_TAR_ERR_PAX : SUMMA_TAR_ERR_NOMEM;
            }
        } else if (key_len == 8u && memcmp(kv, "linkpath", 8u) == 0) {
            if (!summa_tar__pax_set_str(&target->linkpath, val, val_len)) {
                return memchr(val, 0, val_len) ? SUMMA_TAR_ERR_PAX : SUMMA_TAR_ERR_NOMEM;
            }
        } else if (key_len == 5u && memcmp(kv, "uname", 5u) == 0) {
            if (!summa_tar__pax_set_str(&target->uname, val, val_len)) {
                return memchr(val, 0, val_len) ? SUMMA_TAR_ERR_PAX : SUMMA_TAR_ERR_NOMEM;
            }
        } else if (key_len == 5u && memcmp(kv, "gname", 5u) == 0) {
            if (!summa_tar__pax_set_str(&target->gname, val, val_len)) {
                return memchr(val, 0, val_len) ? SUMMA_TAR_ERR_PAX : SUMMA_TAR_ERR_NOMEM;
            }
        } else if (key_len == 4u && memcmp(kv, "size", 4u) == 0) {
            if (!summa_tar__parse_dec_u64(val, val_len, &target->size)) {
                return SUMMA_TAR_ERR_PAX;
            }
            target->has_size = true;
        } else if (key_len == 5u && memcmp(kv, "mtime", 5u) == 0) {
            if (!summa_tar__parse_pax_mtime(val, val_len, &target->mtime)) {
                return SUMMA_TAR_ERR_PAX;
            }
            target->has_mtime = true;
        } else if (key_len == 3u && memcmp(kv, "uid", 3u) == 0) {
            if (!summa_tar__parse_dec_u64(val, val_len, &target->uid)) {
                return SUMMA_TAR_ERR_PAX;
            }
            target->has_uid = true;
        } else if (key_len == 3u && memcmp(kv, "gid", 3u) == 0) {
            if (!summa_tar__parse_dec_u64(val, val_len, &target->gid)) {
                return SUMMA_TAR_ERR_PAX;
            }
            target->has_gid = true;
        }
        /* Unknown PAX keywords are ignored per POSIX.1-2001. */

        pos = rec_end;
    }
    return SUMMA_TAR_OK;
}

static bool summa_tar__pax_append(SummaTarBuffer* pax, const char* key, const char* val) {
    size_t key_len  = strlen(key);
    size_t val_len  = strlen(val);
    size_t body_len = 1u + key_len + 1u + val_len + 1u; /* ' ' + key + '=' + val + '\n' */

    char   len_buf[32];
    size_t digits = 1u;
    size_t total  = digits + body_len;
    for (int iter = 0; iter < 8; ++iter) {
        size_t next_digits = summa_tar__format_u64_dec(len_buf, (uint64_t)total);
        if (next_digits == digits) {
            break;
        }
        digits = next_digits;
        total  = digits + body_len;
    }
    (void)summa_tar__format_u64_dec(len_buf, (uint64_t)total);

    return summa_tar__buf_append(pax, len_buf, digits) && summa_tar__buf_append(pax, " ", 1u) &&
           summa_tar__buf_append(pax, key, key_len) && summa_tar__buf_append(pax, "=", 1u) &&
           summa_tar__buf_append(pax, val, val_len) && summa_tar__buf_append(pax, "\n", 1u);
}

static bool summa_tar__pax_append_u64(SummaTarBuffer* pax, const char* key, uint64_t val) {
    char num[32];
    (void)summa_tar__format_u64_dec(num, val);
    return summa_tar__pax_append(pax, key, num);
}

static bool summa_tar__pax_append_i64(SummaTarBuffer* pax, const char* key, int64_t val) {
    char num[32];
    (void)summa_tar__format_i64_dec(num, val);
    return summa_tar__pax_append(pax, key, num);
}

static bool summa_tar__split_ustar_name(const char* name, size_t* out_prefix_len, size_t* out_name_off) {
    size_t len = strlen(name);
    if (!summa_tar__is_ascii(name)) {
        return false;
    }
    if (len <= SUMMA_TAR__LEN_NAME) {
        *out_prefix_len = 0u;
        *out_name_off   = 0u;
        return true;
    }
    if (len > SUMMA_TAR__LEN_PREFIX + 1u + SUMMA_TAR__LEN_NAME) {
        return false;
    }
    size_t search_max = len < SUMMA_TAR__LEN_PREFIX ? len : SUMMA_TAR__LEN_PREFIX;
    for (size_t k = search_max; k >= 1u; --k) {
        if (name[k] == '/') {
            size_t suffix_len = len - (k + 1u);
            if (suffix_len >= 1u && suffix_len <= SUMMA_TAR__LEN_NAME) {
                *out_prefix_len = k;
                *out_name_off   = k + 1u;
                return true;
            }
        }
    }
    return false;
}

static void summa_tar__init_ustar_magic(uint8_t* hdr) {
    static const uint8_t MAGIC[6]   = {'u', 's', 't', 'a', 'r', 0u};
    static const uint8_t VERSION[2] = {'0', '0'};
    memcpy(hdr + SUMMA_TAR__OFF_MAGIC, MAGIC, sizeof(MAGIC));
    memcpy(hdr + SUMMA_TAR__OFF_VERSION, VERSION, sizeof(VERSION));
}

static bool
summa_tar__emit_meta_block(SummaTarBuffer* out, char typeflag, const uint8_t* payload, size_t payload_len) {
    if ((uint64_t)payload_len > SUMMA_TAR__MAX_OCTAL_12) {
        return false;
    }
    uint8_t hdr[SUMMA_TAR_BLOCK_SIZE];
    memset(hdr, 0, sizeof(hdr));
    static const char PAX_NAME[] = "PaxHeader/entry";
    memcpy(hdr + SUMMA_TAR__OFF_NAME, PAX_NAME, sizeof(PAX_NAME) - 1u);
    summa_tar__write_octal(hdr + SUMMA_TAR__OFF_MODE, SUMMA_TAR__LEN_MODE, 0644u);
    summa_tar__write_octal(hdr + SUMMA_TAR__OFF_UID, SUMMA_TAR__LEN_UID, 0u);
    summa_tar__write_octal(hdr + SUMMA_TAR__OFF_GID, SUMMA_TAR__LEN_GID, 0u);
    summa_tar__write_octal(hdr + SUMMA_TAR__OFF_SIZE, SUMMA_TAR__LEN_SIZE, (uint64_t)payload_len);
    summa_tar__write_octal(hdr + SUMMA_TAR__OFF_MTIME, SUMMA_TAR__LEN_MTIME, 0u);
    hdr[SUMMA_TAR__OFF_TYPEFLAG] = (uint8_t)typeflag;
    summa_tar__init_ustar_magic(hdr);
    summa_tar__write_checksum(hdr);

    return summa_tar__buf_append(out, hdr, sizeof(hdr)) && summa_tar__buf_append(out, payload, payload_len) &&
           summa_tar__buf_pad_block(out);
}

static bool summa_tar__gnu_copy_str(char** dst, const uint8_t* data, size_t len) {
    while (len > 0u && data[len - 1u] == 0u) {
        --len;
    }
    return summa_tar__pax_set_str(dst, (const char*)data, len);
}

/* ── Public Helpers ───────────────────────────────────────────────────────── */

const char* summa_tar_error_str(SummaTarError err) {
    switch (err) {
    case SUMMA_TAR_OK:
        return "ok";
    case SUMMA_TAR_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_TAR_ERR_NOMEM:
        return "out of memory";
    case SUMMA_TAR_ERR_TRUNCATED:
        return "truncated tar archive";
    case SUMMA_TAR_ERR_CHECKSUM:
        return "tar header checksum mismatch";
    case SUMMA_TAR_ERR_CORRUPT:
        return "corrupt tar archive";
    case SUMMA_TAR_ERR_PAX:
        return "invalid PAX extended header";
    case SUMMA_TAR_ERR_UNSAFE_PATH:
        return "unsafe tar entry path";
    case SUMMA_TAR_ERR_LIMIT:
        return "tar archive exceeds configured limit";
    case SUMMA_TAR_ERR_GZIP:
        return "gzip compression/decompression error";
    case SUMMA_TAR_ERR_ABORTED:
        return "tar stream aborted by callback";
    }
    return "unknown tar error";
}

SummaTarDecodeOptions summa_tar_decode_options_default(void) {
    return (SummaTarDecodeOptions){
        .max_entries         = SUMMA_TAR_DEFAULT_MAX_ENTRIES,
        .max_entry_bytes     = SUMMA_TAR_DEFAULT_MAX_ENTRY_BYTES,
        .max_total_bytes     = SUMMA_TAR_DEFAULT_MAX_TOTAL_BYTES,
        .reject_unsafe_paths = true,
        .strict_eof          = false,
    };
}

SummaTarEncodeOptions summa_tar_encode_options_default(void) {
    return (SummaTarEncodeOptions){
        .force_pax  = false,
        .gzip_level = SUMMA_DEFLATE_LEVEL_DEFAULT,
    };
}

bool summa_tar_path_is_safe(const char* path) {
    if (!path || path[0] == '\0' || path[0] == '/') {
        return false;
    }
    if (isalpha((unsigned char)path[0]) && path[1] == ':') {
        return false;
    }
    const char* p = path;
    while (*p != '\0') {
        if (*p == '\\') {
            return false;
        }
        const char* seg_start = p;
        while (*p != '\0' && *p != '/') {
            if (*p == '\\') {
                return false;
            }
            ++p;
        }
        size_t seg_len = (size_t)(p - seg_start);
        if (seg_len == 2u && seg_start[0] == '.' && seg_start[1] == '.') {
            return false;
        }
        if (*p == '/') {
            ++p;
        }
    }
    return true;
}

void summa_tar_buffer_free(SummaTarBuffer* buf) {
    if (!buf) {
        return;
    }
    free(buf->data);
    buf->data = nullptr;
    buf->len  = 0u;
    buf->cap  = 0u;
}

void summa_tar_entry_free(SummaTarEntry* entry) {
    if (!entry) {
        return;
    }
    free(entry->name);
    free(entry->linkname);
    free(entry->uname);
    free(entry->gname);
    free(entry->data);
    memset(entry, 0, sizeof(*entry));
}

void summa_tar_archive_init(SummaTarArchive* ar) {
    if (!ar) {
        return;
    }
    ar->entries = nullptr;
    ar->count   = 0u;
    ar->cap     = 0u;
}

void summa_tar_archive_free(SummaTarArchive* ar) {
    if (!ar) {
        return;
    }
    for (size_t i = 0u; i < ar->count; ++i) {
        summa_tar_entry_free(&ar->entries[i]);
    }
    free(ar->entries);
    ar->entries = nullptr;
    ar->count   = 0u;
    ar->cap     = 0u;
}

static bool summa_tar__archive_reserve(SummaTarArchive* ar, size_t needed) {
    if (needed <= ar->cap) {
        return true;
    }
    size_t new_cap = ar->cap == 0u ? 8u : ar->cap;
    while (new_cap < needed) {
        if (new_cap > SIZE_MAX / 2u) {
            new_cap = needed;
            break;
        }
        new_cap *= 2u;
    }
    if (new_cap > SIZE_MAX / sizeof(SummaTarEntry)) {
        return false;
    }
    SummaTarEntry* next = (SummaTarEntry*)realloc(ar->entries, new_cap * sizeof(SummaTarEntry));
    if (!next) {
        return false;
    }
    ar->entries = next;
    ar->cap     = new_cap;
    return true;
}

SummaTarError summa_tar_archive_add_entry(SummaTarArchive* ar, const SummaTarEntry* entry) {
    if (!ar || !entry || !entry->name || entry->name[0] == '\0') {
        return SUMMA_TAR_ERR_INVALID_ARG;
    }
    if (entry->size > 0u && !entry->data) {
        return SUMMA_TAR_ERR_INVALID_ARG;
    }
    if (!summa_tar__archive_reserve(ar, ar->count + 1u)) {
        return SUMMA_TAR_ERR_NOMEM;
    }

    SummaTarEntry copy;
    memset(&copy, 0, sizeof(copy));
    copy.type     = entry->type == 0 ? SUMMA_TAR_TYPE_FILE : entry->type;
    copy.mode     = entry->mode;
    copy.uid      = entry->uid;
    copy.gid      = entry->gid;
    copy.mtime    = entry->mtime;
    copy.devmajor = entry->devmajor;
    copy.devminor = entry->devminor;
    copy.size     = entry->size;

    copy.name = summa_tar__strdup(entry->name);
    if (!copy.name) {
        return SUMMA_TAR_ERR_NOMEM;
    }
    if (entry->linkname && entry->linkname[0] != '\0') {
        copy.linkname = summa_tar__strdup(entry->linkname);
        if (!copy.linkname) {
            summa_tar_entry_free(&copy);
            return SUMMA_TAR_ERR_NOMEM;
        }
    }
    if (entry->uname && entry->uname[0] != '\0') {
        copy.uname = summa_tar__strdup(entry->uname);
        if (!copy.uname) {
            summa_tar_entry_free(&copy);
            return SUMMA_TAR_ERR_NOMEM;
        }
    }
    if (entry->gname && entry->gname[0] != '\0') {
        copy.gname = summa_tar__strdup(entry->gname);
        if (!copy.gname) {
            summa_tar_entry_free(&copy);
            return SUMMA_TAR_ERR_NOMEM;
        }
    }
    if (entry->size > 0u) {
        copy.data = (uint8_t*)malloc(entry->size);
        if (!copy.data) {
            summa_tar_entry_free(&copy);
            return SUMMA_TAR_ERR_NOMEM;
        }
        memcpy(copy.data, entry->data, entry->size);
    }

    ar->entries[ar->count++] = copy;
    return SUMMA_TAR_OK;
}

SummaTarError summa_tar_archive_add_file(
    SummaTarArchive* ar, const char* name, const void* data, size_t size, uint32_t mode, int64_t mtime) {
    SummaTarEntry e;
    memset(&e, 0, sizeof(e));
    e.name  = (char*)name;
    e.type  = SUMMA_TAR_TYPE_FILE;
    e.mode  = mode == 0u ? 0644u : mode;
    e.mtime = mtime;
    e.data  = (uint8_t*)data;
    e.size  = size;
    return summa_tar_archive_add_entry(ar, &e);
}

SummaTarError summa_tar_archive_add_dir(SummaTarArchive* ar, const char* name, uint32_t mode, int64_t mtime) {
    SummaTarEntry e;
    memset(&e, 0, sizeof(e));
    e.name  = (char*)name;
    e.type  = SUMMA_TAR_TYPE_DIR;
    e.mode  = mode == 0u ? 0755u : mode;
    e.mtime = mtime;
    return summa_tar_archive_add_entry(ar, &e);
}

SummaTarError summa_tar_archive_add_symlink(SummaTarArchive* ar, const char* name, const char* target, int64_t mtime) {
    if (!target || target[0] == '\0') {
        return SUMMA_TAR_ERR_INVALID_ARG;
    }
    SummaTarEntry e;
    memset(&e, 0, sizeof(e));
    e.name     = (char*)name;
    e.linkname = (char*)target;
    e.type     = SUMMA_TAR_TYPE_SYMLINK;
    e.mode     = 0777u;
    e.mtime    = mtime;
    return summa_tar_archive_add_entry(ar, &e);
}

size_t summa_tar_archive_count(const SummaTarArchive* ar) {
    return ar ? ar->count : 0u;
}

const SummaTarEntry* summa_tar_archive_at(const SummaTarArchive* ar, size_t index) {
    if (!ar || index >= ar->count) {
        return nullptr;
    }
    return &ar->entries[index];
}

const SummaTarEntry* summa_tar_archive_find(const SummaTarArchive* ar, const char* name) {
    if (!ar || !name) {
        return nullptr;
    }
    for (size_t i = 0u; i < ar->count; ++i) {
        if (ar->entries[i].name && strcmp(ar->entries[i].name, name) == 0) {
            return &ar->entries[i];
        }
    }
    return nullptr;
}

/* ── Encoding ─────────────────────────────────────────────────────────────── */

SummaTarError summa_tar_encode(const SummaTarArchive* ar, const SummaTarEncodeOptions* opts, SummaTarBuffer* out) {
    if (!ar || !out) {
        return SUMMA_TAR_ERR_INVALID_ARG;
    }
    SummaTarEncodeOptions eff = opts ? *opts : summa_tar_encode_options_default();
    SummaTarBuffer        buf = {0};
    SummaTarBuffer        pax = {0};

    for (size_t i = 0u; i < ar->count; ++i) {
        const SummaTarEntry* e = &ar->entries[i];
        if (!e->name || e->name[0] == '\0' || (e->size > 0u && !e->data)) {
            summa_tar_buffer_free(&pax);
            summa_tar_buffer_free(&buf);
            return SUMMA_TAR_ERR_INVALID_ARG;
        }
        bool   is_file     = (e->type == SUMMA_TAR_TYPE_FILE);
        size_t payload_len = is_file ? e->size : 0u;

        pax.len           = 0u;
        size_t prefix_len = 0u;
        size_t name_off   = 0u;
        bool   split_ok   = summa_tar__split_ustar_name(e->name, &prefix_len, &name_off);
        bool   need_path  = eff.force_pax || !split_ok;
        bool   need_link  = false;
        bool   need_uname = false;
        bool   need_gname = false;
        bool   need_size  = (uint64_t)payload_len > SUMMA_TAR__MAX_OCTAL_12;
        bool   need_mtime = (e->mtime < 0) || ((uint64_t)e->mtime > SUMMA_TAR__MAX_OCTAL_12);
        bool   need_uid   = e->uid > SUMMA_TAR__MAX_OCTAL_8;
        bool   need_gid   = e->gid > SUMMA_TAR__MAX_OCTAL_8;

        if (e->linkname && e->linkname[0] != '\0') {
            need_link =
                eff.force_pax || strlen(e->linkname) > SUMMA_TAR__LEN_LINKNAME || !summa_tar__is_ascii(e->linkname);
        }
        if (e->uname && e->uname[0] != '\0') {
            need_uname = eff.force_pax || strlen(e->uname) > SUMMA_TAR__LEN_UNAME || !summa_tar__is_ascii(e->uname);
        }
        if (e->gname && e->gname[0] != '\0') {
            need_gname = eff.force_pax || strlen(e->gname) > SUMMA_TAR__LEN_GNAME || !summa_tar__is_ascii(e->gname);
        }

        if (need_path && !summa_tar__pax_append(&pax, "path", e->name)) {
            summa_tar_buffer_free(&pax);
            summa_tar_buffer_free(&buf);
            return SUMMA_TAR_ERR_NOMEM;
        }
        if (need_link && !summa_tar__pax_append(&pax, "linkpath", e->linkname)) {
            summa_tar_buffer_free(&pax);
            summa_tar_buffer_free(&buf);
            return SUMMA_TAR_ERR_NOMEM;
        }
        if (need_uname && !summa_tar__pax_append(&pax, "uname", e->uname)) {
            summa_tar_buffer_free(&pax);
            summa_tar_buffer_free(&buf);
            return SUMMA_TAR_ERR_NOMEM;
        }
        if (need_gname && !summa_tar__pax_append(&pax, "gname", e->gname)) {
            summa_tar_buffer_free(&pax);
            summa_tar_buffer_free(&buf);
            return SUMMA_TAR_ERR_NOMEM;
        }
        if ((need_size || eff.force_pax) && !summa_tar__pax_append_u64(&pax, "size", (uint64_t)payload_len)) {
            summa_tar_buffer_free(&pax);
            summa_tar_buffer_free(&buf);
            return SUMMA_TAR_ERR_NOMEM;
        }
        if ((need_mtime || eff.force_pax) && !summa_tar__pax_append_i64(&pax, "mtime", e->mtime)) {
            summa_tar_buffer_free(&pax);
            summa_tar_buffer_free(&buf);
            return SUMMA_TAR_ERR_NOMEM;
        }
        if (need_uid && !summa_tar__pax_append_u64(&pax, "uid", e->uid)) {
            summa_tar_buffer_free(&pax);
            summa_tar_buffer_free(&buf);
            return SUMMA_TAR_ERR_NOMEM;
        }
        if (need_gid && !summa_tar__pax_append_u64(&pax, "gid", e->gid)) {
            summa_tar_buffer_free(&pax);
            summa_tar_buffer_free(&buf);
            return SUMMA_TAR_ERR_NOMEM;
        }

        if (pax.len > 0u) {
            if (!summa_tar__emit_meta_block(&buf, 'x', pax.data, pax.len)) {
                summa_tar_buffer_free(&pax);
                summa_tar_buffer_free(&buf);
                return SUMMA_TAR_ERR_NOMEM;
            }
        }

        uint8_t hdr[SUMMA_TAR_BLOCK_SIZE];
        memset(hdr, 0, sizeof(hdr));

        if (split_ok) {
            if (prefix_len > 0u) {
                memcpy(hdr + SUMMA_TAR__OFF_PREFIX, e->name, prefix_len);
            }
            size_t tail_len = strlen(e->name + name_off);
            if (tail_len > SUMMA_TAR__LEN_NAME) {
                tail_len = SUMMA_TAR__LEN_NAME;
            }
            memcpy(hdr + SUMMA_TAR__OFF_NAME, e->name + name_off, tail_len);
        } else {
            size_t fallback_len = strlen(e->name);
            if (fallback_len > SUMMA_TAR__LEN_NAME) {
                fallback_len = SUMMA_TAR__LEN_NAME;
            }
            memcpy(hdr + SUMMA_TAR__OFF_NAME, e->name, fallback_len);
        }

        if (e->linkname && e->linkname[0] != '\0') {
            size_t llen = strlen(e->linkname);
            if (llen > SUMMA_TAR__LEN_LINKNAME) {
                llen = SUMMA_TAR__LEN_LINKNAME;
            }
            memcpy(hdr + SUMMA_TAR__OFF_LINKNAME, e->linkname, llen);
        }
        if (e->uname && e->uname[0] != '\0') {
            size_t ulen = strlen(e->uname);
            if (ulen > SUMMA_TAR__LEN_UNAME) {
                ulen = SUMMA_TAR__LEN_UNAME;
            }
            memcpy(hdr + SUMMA_TAR__OFF_UNAME, e->uname, ulen);
        }
        if (e->gname && e->gname[0] != '\0') {
            size_t glen = strlen(e->gname);
            if (glen > SUMMA_TAR__LEN_GNAME) {
                glen = SUMMA_TAR__LEN_GNAME;
            }
            memcpy(hdr + SUMMA_TAR__OFF_GNAME, e->gname, glen);
        }

        summa_tar__write_octal(hdr + SUMMA_TAR__OFF_MODE, SUMMA_TAR__LEN_MODE, (uint64_t)(e->mode & 07777u));
        summa_tar__write_octal(hdr + SUMMA_TAR__OFF_UID, SUMMA_TAR__LEN_UID, need_uid ? 0u : e->uid);
        summa_tar__write_octal(hdr + SUMMA_TAR__OFF_GID, SUMMA_TAR__LEN_GID, need_gid ? 0u : e->gid);
        summa_tar__write_octal(hdr + SUMMA_TAR__OFF_SIZE, SUMMA_TAR__LEN_SIZE, need_size ? 0u : (uint64_t)payload_len);
        summa_tar__write_octal(hdr + SUMMA_TAR__OFF_MTIME, SUMMA_TAR__LEN_MTIME, need_mtime ? 0u : (uint64_t)e->mtime);
        hdr[SUMMA_TAR__OFF_TYPEFLAG] = (uint8_t)e->type;
        summa_tar__init_ustar_magic(hdr);
        if (e->type == SUMMA_TAR_TYPE_CHARDEV || e->type == SUMMA_TAR_TYPE_BLOCKDEV) {
            summa_tar__write_octal(hdr + SUMMA_TAR__OFF_DEVMAJOR, SUMMA_TAR__LEN_DEVMAJOR, (uint64_t)e->devmajor);
            summa_tar__write_octal(hdr + SUMMA_TAR__OFF_DEVMINOR, SUMMA_TAR__LEN_DEVMINOR, (uint64_t)e->devminor);
        }
        summa_tar__write_checksum(hdr);

        if (!summa_tar__buf_append(&buf, hdr, sizeof(hdr)) ||
            (payload_len > 0u && !summa_tar__buf_append(&buf, e->data, payload_len)) ||
            !summa_tar__buf_pad_block(&buf)) {
            summa_tar_buffer_free(&pax);
            summa_tar_buffer_free(&buf);
            return SUMMA_TAR_ERR_NOMEM;
        }
    }

    summa_tar_buffer_free(&pax);

    /* Two all-zero 512-byte EOF blocks per POSIX tar format. */
    if (!summa_tar__buf_append_zeros(&buf, SUMMA_TAR_BLOCK_SIZE * 2u)) {
        summa_tar_buffer_free(&buf);
        return SUMMA_TAR_ERR_NOMEM;
    }

    *out = buf;
    return SUMMA_TAR_OK;
}

/* ── Decoding & Streaming ─────────────────────────────────────────────────── */

SummaTarError summa_tar_read_stream(
    const uint8_t* data, size_t len, const SummaTarDecodeOptions* opts, SummaTarStreamCallback cb, void* user_ctx) {
    if ((!data && len > 0u) || !cb) {
        return SUMMA_TAR_ERR_INVALID_ARG;
    }
    SummaTarDecodeOptions eff = opts ? *opts : summa_tar_decode_options_default();
    if (eff.max_entries == 0u) {
        eff.max_entries = SUMMA_TAR_DEFAULT_MAX_ENTRIES;
    }
    if (eff.max_entry_bytes == 0u) {
        eff.max_entry_bytes = SUMMA_TAR_DEFAULT_MAX_ENTRY_BYTES;
    }
    if (eff.max_total_bytes == 0u) {
        eff.max_total_bytes = SUMMA_TAR_DEFAULT_MAX_TOTAL_BYTES;
    }

    SummaTarPax   global_pax   = {0};
    SummaTarPax   next_pax     = {0};
    char*         gnu_longname = nullptr;
    char*         gnu_longlink = nullptr;
    SummaTarError err          = SUMMA_TAR_OK;

    size_t pos         = 0u;
    size_t entry_count = 0u;
    size_t total_bytes = 0u;
    bool   saw_eof     = false;

    while (pos < len) {
        if (len - pos < SUMMA_TAR_BLOCK_SIZE) {
            err = SUMMA_TAR_ERR_TRUNCATED;
            goto cleanup;
        }
        const uint8_t* hdr = data + pos;
        if (summa_tar__block_is_zero(hdr)) {
            if (eff.strict_eof) {
                if (len - pos < SUMMA_TAR_BLOCK_SIZE * 2u || !summa_tar__block_is_zero(hdr + SUMMA_TAR_BLOCK_SIZE)) {
                    err = SUMMA_TAR_ERR_TRUNCATED;
                    goto cleanup;
                }
            }
            saw_eof = true;
            break;
        }

        uint64_t stored_chk = 0u;
        uint64_t usum       = 0u;
        int64_t  ssum       = 0;
        if (!summa_tar__parse_u64(hdr + SUMMA_TAR__OFF_CHKSUM, SUMMA_TAR__LEN_CHKSUM, &stored_chk)) {
            err = SUMMA_TAR_ERR_CHECKSUM;
            goto cleanup;
        }
        summa_tar__compute_checksum(hdr, &usum, &ssum);
        if (stored_chk != usum && !(ssum >= 0 && stored_chk == (uint64_t)ssum)) {
            err = SUMMA_TAR_ERR_CHECKSUM;
            goto cleanup;
        }

        uint64_t hdr_mode = 0u, hdr_uid = 0u, hdr_gid = 0u, hdr_size = 0u;
        uint64_t hdr_devmaj = 0u, hdr_devmin = 0u;
        int64_t  hdr_mtime = 0;
        if (!summa_tar__parse_u64(hdr + SUMMA_TAR__OFF_MODE, SUMMA_TAR__LEN_MODE, &hdr_mode) ||
            !summa_tar__parse_u64(hdr + SUMMA_TAR__OFF_UID, SUMMA_TAR__LEN_UID, &hdr_uid) ||
            !summa_tar__parse_u64(hdr + SUMMA_TAR__OFF_GID, SUMMA_TAR__LEN_GID, &hdr_gid) ||
            !summa_tar__parse_u64(hdr + SUMMA_TAR__OFF_SIZE, SUMMA_TAR__LEN_SIZE, &hdr_size) ||
            !summa_tar__parse_i64(hdr + SUMMA_TAR__OFF_MTIME, SUMMA_TAR__LEN_MTIME, &hdr_mtime) ||
            !summa_tar__parse_u64(hdr + SUMMA_TAR__OFF_DEVMAJOR, SUMMA_TAR__LEN_DEVMAJOR, &hdr_devmaj) ||
            !summa_tar__parse_u64(hdr + SUMMA_TAR__OFF_DEVMINOR, SUMMA_TAR__LEN_DEVMINOR, &hdr_devmin)) {
            err = SUMMA_TAR_ERR_CORRUPT;
            goto cleanup;
        }

        uint8_t tf = hdr[SUMMA_TAR__OFF_TYPEFLAG];
        pos += SUMMA_TAR_BLOCK_SIZE;

        /* Determine effective size (PAX size overrides header size for regular entries). */
        uint64_t eff_size = hdr_size;
        if (tf != (uint8_t)'x' && tf != (uint8_t)'g' && tf != (uint8_t)'L' && tf != (uint8_t)'K') {
            if (next_pax.has_size) {
                eff_size = next_pax.size;
            } else if (global_pax.has_size) {
                eff_size = global_pax.size;
            }
        }

        if (eff_size > (uint64_t)eff.max_entry_bytes || eff_size > (uint64_t)SIZE_MAX) {
            err = SUMMA_TAR_ERR_LIMIT;
            goto cleanup;
        }
        size_t payload_size = (size_t)eff_size;
        size_t padded_size  = 0u;
        if (!summa_tar__align_up_512(payload_size, &padded_size)) {
            err = SUMMA_TAR_ERR_LIMIT;
            goto cleanup;
        }
        if (padded_size > len - pos) {
            err = SUMMA_TAR_ERR_TRUNCATED;
            goto cleanup;
        }
        const uint8_t* payload = data + pos;
        pos += padded_size;

        if (tf == (uint8_t)'x') {
            err = summa_tar__pax_parse(payload, payload_size, &next_pax);
            if (err != SUMMA_TAR_OK) {
                goto cleanup;
            }
            continue;
        }
        if (tf == (uint8_t)'g') {
            err = summa_tar__pax_parse(payload, payload_size, &global_pax);
            if (err != SUMMA_TAR_OK) {
                goto cleanup;
            }
            continue;
        }
        if (tf == (uint8_t)'L') {
            if (!summa_tar__gnu_copy_str(&gnu_longname, payload, payload_size)) {
                err = SUMMA_TAR_ERR_CORRUPT;
                goto cleanup;
            }
            continue;
        }
        if (tf == (uint8_t)'K') {
            if (!summa_tar__gnu_copy_str(&gnu_longlink, payload, payload_size)) {
                err = SUMMA_TAR_ERR_CORRUPT;
                goto cleanup;
            }
            continue;
        }

        SummaTarEntryType etype;
        switch (tf) {
        case 0u:
        case (uint8_t)'0':
            etype = SUMMA_TAR_TYPE_FILE;
            break;
        case (uint8_t)'1':
            etype = SUMMA_TAR_TYPE_HARDLINK;
            break;
        case (uint8_t)'2':
            etype = SUMMA_TAR_TYPE_SYMLINK;
            break;
        case (uint8_t)'3':
            etype = SUMMA_TAR_TYPE_CHARDEV;
            break;
        case (uint8_t)'4':
            etype = SUMMA_TAR_TYPE_BLOCKDEV;
            break;
        case (uint8_t)'5':
            etype = SUMMA_TAR_TYPE_DIR;
            break;
        case (uint8_t)'6':
            etype = SUMMA_TAR_TYPE_FIFO;
            break;
        default:
            err = SUMMA_TAR_ERR_CORRUPT;
            goto cleanup;
        }

        if (entry_count >= eff.max_entries) {
            err = SUMMA_TAR_ERR_LIMIT;
            goto cleanup;
        }
        if (payload_size > eff.max_total_bytes - total_bytes) {
            err = SUMMA_TAR_ERR_LIMIT;
            goto cleanup;
        }

        SummaTarEntry entry;
        memset(&entry, 0, sizeof(entry));
        entry.type     = etype;
        entry.mode     = (uint32_t)(hdr_mode & 07777u);
        entry.uid      = next_pax.has_uid ? next_pax.uid : (global_pax.has_uid ? global_pax.uid : hdr_uid);
        entry.gid      = next_pax.has_gid ? next_pax.gid : (global_pax.has_gid ? global_pax.gid : hdr_gid);
        entry.mtime    = next_pax.has_mtime ? next_pax.mtime : (global_pax.has_mtime ? global_pax.mtime : hdr_mtime);
        entry.devmajor = (uint32_t)hdr_devmaj;
        entry.devminor = (uint32_t)hdr_devmin;
        entry.size     = (etype == SUMMA_TAR_TYPE_FILE) ? payload_size : 0u;

        /* Resolve name: next_pax > gnu_longname > global_pax > prefix/name */
        if (next_pax.path) {
            entry.name = summa_tar__strdup(next_pax.path);
        } else if (gnu_longname) {
            entry.name = summa_tar__strdup(gnu_longname);
        } else if (global_pax.path) {
            entry.name = summa_tar__strdup(global_pax.path);
        } else {
            size_t plen = summa_tar__field_strnlen(hdr + SUMMA_TAR__OFF_PREFIX, SUMMA_TAR__LEN_PREFIX);
            size_t nlen = summa_tar__field_strnlen(hdr + SUMMA_TAR__OFF_NAME, SUMMA_TAR__LEN_NAME);
            if (plen > 0u) {
                char* joined = (char*)malloc(plen + 1u + nlen + 1u);
                if (joined) {
                    memcpy(joined, hdr + SUMMA_TAR__OFF_PREFIX, plen);
                    joined[plen] = '/';
                    memcpy(joined + plen + 1u, hdr + SUMMA_TAR__OFF_NAME, nlen);
                    joined[plen + 1u + nlen] = '\0';
                }
                entry.name = joined;
            } else {
                entry.name = summa_tar__strndup((const char*)(hdr + SUMMA_TAR__OFF_NAME), nlen);
            }
        }
        if (!entry.name) {
            err = SUMMA_TAR_ERR_NOMEM;
            goto cleanup;
        }

        /* Resolve linkname */
        if (next_pax.linkpath) {
            entry.linkname = summa_tar__strdup(next_pax.linkpath);
        } else if (gnu_longlink) {
            entry.linkname = summa_tar__strdup(gnu_longlink);
        } else if (global_pax.linkpath) {
            entry.linkname = summa_tar__strdup(global_pax.linkpath);
        } else {
            size_t llen = summa_tar__field_strnlen(hdr + SUMMA_TAR__OFF_LINKNAME, SUMMA_TAR__LEN_LINKNAME);
            if (llen > 0u) {
                entry.linkname = summa_tar__strndup((const char*)(hdr + SUMMA_TAR__OFF_LINKNAME), llen);
            }
        }

        /* Resolve uname / gname */
        if (next_pax.uname) {
            entry.uname = summa_tar__strdup(next_pax.uname);
        } else if (global_pax.uname) {
            entry.uname = summa_tar__strdup(global_pax.uname);
        } else {
            size_t ulen = summa_tar__field_strnlen(hdr + SUMMA_TAR__OFF_UNAME, SUMMA_TAR__LEN_UNAME);
            if (ulen > 0u) {
                entry.uname = summa_tar__strndup((const char*)(hdr + SUMMA_TAR__OFF_UNAME), ulen);
            }
        }

        if (next_pax.gname) {
            entry.gname = summa_tar__strdup(next_pax.gname);
        } else if (global_pax.gname) {
            entry.gname = summa_tar__strdup(global_pax.gname);
        } else {
            size_t glen = summa_tar__field_strnlen(hdr + SUMMA_TAR__OFF_GNAME, SUMMA_TAR__LEN_GNAME);
            if (glen > 0u) {
                entry.gname = summa_tar__strndup((const char*)(hdr + SUMMA_TAR__OFF_GNAME), glen);
            }
        }

        /* Consume per-entry metadata before checking/invoking callback. */
        summa_tar__pax_free(&next_pax);
        free(gnu_longname);
        gnu_longname = nullptr;
        free(gnu_longlink);
        gnu_longlink = nullptr;

        if (eff.reject_unsafe_paths && !summa_tar_path_is_safe(entry.name)) {
            summa_tar_entry_free(&entry);
            err = SUMMA_TAR_ERR_UNSAFE_PATH;
            goto cleanup;
        }

        const uint8_t* cb_data = (etype == SUMMA_TAR_TYPE_FILE && payload_size > 0u) ? payload : nullptr;
        size_t         cb_size = (etype == SUMMA_TAR_TYPE_FILE) ? payload_size : 0u;
        bool           keep_go = cb(&entry, cb_data, cb_size, user_ctx);
        summa_tar_entry_free(&entry);

        total_bytes += payload_size;
        ++entry_count;

        if (!keep_go) {
            err = SUMMA_TAR_ERR_ABORTED;
            goto cleanup;
        }
    }

    if (eff.strict_eof && !saw_eof) {
        err = SUMMA_TAR_ERR_TRUNCATED;
    }

cleanup:
    summa_tar__pax_free(&global_pax);
    summa_tar__pax_free(&next_pax);
    free(gnu_longname);
    free(gnu_longlink);
    return err;
}

typedef struct {
    SummaTarArchive* ar;
    SummaTarError    err;
} SummaTarDecodeCtx;

static bool summa_tar__collect_cb(const SummaTarEntry* entry, const uint8_t* data, size_t size, void* user_ctx) {
    SummaTarDecodeCtx* ctx  = (SummaTarDecodeCtx*)user_ctx;
    SummaTarEntry      copy = *entry;
    copy.data               = (uint8_t*)data;
    copy.size               = size;
    ctx->err                = summa_tar_archive_add_entry(ctx->ar, &copy);
    return ctx->err == SUMMA_TAR_OK;
}

SummaTarError
summa_tar_decode(const uint8_t* data, size_t len, const SummaTarDecodeOptions* opts, SummaTarArchive* out) {
    if ((!data && len > 0u) || !out) {
        return SUMMA_TAR_ERR_INVALID_ARG;
    }
    SummaTarArchive ar;
    summa_tar_archive_init(&ar);
    SummaTarDecodeCtx ctx = {.ar = &ar, .err = SUMMA_TAR_OK};

    SummaTarError err = summa_tar_read_stream(data, len, opts, summa_tar__collect_cb, &ctx);
    if (err != SUMMA_TAR_OK) {
        summa_tar_archive_free(&ar);
        return (err == SUMMA_TAR_ERR_ABORTED && ctx.err != SUMMA_TAR_OK) ? ctx.err : err;
    }
    *out = ar;
    return SUMMA_TAR_OK;
}

/* ── Gzip (.tar.gz) Integration ───────────────────────────────────────────── */

SummaTarError summa_tar_gz_encode(const SummaTarArchive* ar, const SummaTarEncodeOptions* opts, SummaTarBuffer* out) {
    if (!ar || !out) {
        return SUMMA_TAR_ERR_INVALID_ARG;
    }
    SummaTarEncodeOptions eff = opts ? *opts : summa_tar_encode_options_default();
    SummaTarBuffer        tar = {0};
    SummaTarError         err = summa_tar_encode(ar, &eff, &tar);
    if (err != SUMMA_TAR_OK) {
        return err;
    }

    SummaDeflateCompressOptions copts = summa_deflate_compress_options_default();
    copts.level                       = eff.gzip_level;
    SummaDeflateResult gz             = summa_gzip_compress(tar.data, tar.len, &copts);
    summa_tar_buffer_free(&tar);

    if (gz.error != SUMMA_DEFLATE_OK) {
        summa_deflate_result_free(&gz);
        return gz.error == SUMMA_DEFLATE_ERR_NOMEM ? SUMMA_TAR_ERR_NOMEM : SUMMA_TAR_ERR_GZIP;
    }

    uint8_t* copy = (uint8_t*)malloc(gz.len > 0u ? gz.len : 1u);
    if (!copy) {
        summa_deflate_result_free(&gz);
        return SUMMA_TAR_ERR_NOMEM;
    }
    if (gz.len > 0u) {
        memcpy(copy, gz.data, gz.len);
    }
    out->data = copy;
    out->len  = gz.len;
    out->cap  = gz.len > 0u ? gz.len : 1u;
    summa_deflate_result_free(&gz);
    return SUMMA_TAR_OK;
}

SummaTarError summa_tar_gz_read_stream(
    const uint8_t* data, size_t len, const SummaTarDecodeOptions* opts, SummaTarStreamCallback cb, void* user_ctx) {
    if ((!data && len > 0u) || !cb) {
        return SUMMA_TAR_ERR_INVALID_ARG;
    }
    SummaTarDecodeOptions         eff   = opts ? *opts : summa_tar_decode_options_default();
    SummaDeflateDecompressOptions dopts = summa_deflate_decompress_options_default();
    dopts.max_output_bytes = eff.max_total_bytes > 0u ? eff.max_total_bytes : SUMMA_TAR_DEFAULT_MAX_TOTAL_BYTES;

    SummaDeflateResult gz = summa_gzip_decompress(data, len, &dopts);
    if (gz.error != SUMMA_DEFLATE_OK) {
        SummaDeflateError ge = gz.error;
        summa_deflate_result_free(&gz);
        if (ge == SUMMA_DEFLATE_ERR_OUTPUT_LIMIT) {
            return SUMMA_TAR_ERR_LIMIT;
        }
        if (ge == SUMMA_DEFLATE_ERR_NOMEM) {
            return SUMMA_TAR_ERR_NOMEM;
        }
        return SUMMA_TAR_ERR_GZIP;
    }

    SummaTarError err = summa_tar_read_stream(gz.data, gz.len, &eff, cb, user_ctx);
    summa_deflate_result_free(&gz);
    return err;
}

SummaTarError
summa_tar_gz_decode(const uint8_t* data, size_t len, const SummaTarDecodeOptions* opts, SummaTarArchive* out) {
    if ((!data && len > 0u) || !out) {
        return SUMMA_TAR_ERR_INVALID_ARG;
    }
    SummaTarArchive ar;
    summa_tar_archive_init(&ar);
    SummaTarDecodeCtx ctx = {.ar = &ar, .err = SUMMA_TAR_OK};

    SummaTarError err = summa_tar_gz_read_stream(data, len, opts, summa_tar__collect_cb, &ctx);
    if (err != SUMMA_TAR_OK) {
        summa_tar_archive_free(&ar);
        return (err == SUMMA_TAR_ERR_ABORTED && ctx.err != SUMMA_TAR_OK) ? ctx.err : err;
    }
    *out = ar;
    return SUMMA_TAR_OK;
}

#endif /* SUMMA_TAR_IMPLEMENTATION_ONCE */
#endif /* SUMMA_TAR_IMPLEMENTATION */
