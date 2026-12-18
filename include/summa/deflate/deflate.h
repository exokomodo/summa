#ifndef SUMMA_DEFLATE_H
#define SUMMA_DEFLATE_H

/*
 * summa/deflate/deflate.h — RFC 1951 DEFLATE, RFC 1950 zlib, RFC 1952 gzip, CRC-32, and Adler-32
 * Single-file STB-style C23 library. No external dependencies.
 *
 * Define SUMMA_DEFLATE_IMPLEMENTATION in exactly one translation unit before
 * including this header.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ── Constants ────────────────────────────────────────────────────────────── */

#define SUMMA_DEFLATE_DEFAULT_MAX_OUTPUT (64u * 1024u * 1024u)
#define SUMMA_DEFLATE_ADLER32_INIT UINT32_C(1)

#define SUMMA_DEFLATE_LEVEL_DEFAULT (-1)
#define SUMMA_DEFLATE_LEVEL_NONE 0
#define SUMMA_DEFLATE_LEVEL_FAST 1
#define SUMMA_DEFLATE_LEVEL_BALANCED 6
#define SUMMA_DEFLATE_LEVEL_BEST 9

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef enum {
    SUMMA_DEFLATE_OK = 0,
    SUMMA_DEFLATE_ERR_INVALID_ARG,
    SUMMA_DEFLATE_ERR_NOMEM,
    SUMMA_DEFLATE_ERR_CORRUPT,
    SUMMA_DEFLATE_ERR_TRUNCATED,
    SUMMA_DEFLATE_ERR_CHECKSUM,
    SUMMA_DEFLATE_ERR_OUTPUT_LIMIT,
    SUMMA_DEFLATE_ERR_TRAILING_DATA,
} SummaDeflateError;

typedef struct {
    int level; /* -1 => default (6), 0 => stored, 1..9 => compressed */
} SummaDeflateCompressOptions;

typedef struct {
    size_t max_output_bytes; /* 0 => SUMMA_DEFLATE_DEFAULT_MAX_OUTPUT */
    bool   reject_trailing;  /* true => fail if unconsumed bytes remain after stream end */
} SummaDeflateDecompressOptions;

typedef struct {
    uint32_t    mtime;
    uint8_t     os;
    const char* filename;
    const char* comment;
    bool        include_hcrc;
} SummaGzipHeader;

typedef struct {
    uint8_t*          data;
    size_t            len;
    size_t            cap;
    size_t            bytes_consumed;
    SummaDeflateError error;
} SummaDeflateResult;

/* ── API ──────────────────────────────────────────────────────────────────── */

const char* summa_deflate_error_str(SummaDeflateError err);

uint32_t summa_deflate_crc32(uint32_t init, const uint8_t* data, size_t len);
uint32_t summa_deflate_adler32(uint32_t init, const uint8_t* data, size_t len);

SummaDeflateCompressOptions   summa_deflate_compress_options_default(void);
SummaDeflateDecompressOptions summa_deflate_decompress_options_default(void);
void                          summa_deflate_result_free(SummaDeflateResult* res);

SummaDeflateResult summa_deflate_compress(const uint8_t* src, size_t src_len, const SummaDeflateCompressOptions* opts);
SummaDeflateResult
summa_deflate_decompress(const uint8_t* src, size_t src_len, const SummaDeflateDecompressOptions* opts);

SummaDeflateResult summa_zlib_compress(const uint8_t* src, size_t src_len, const SummaDeflateCompressOptions* opts);
SummaDeflateResult
summa_zlib_decompress(const uint8_t* src, size_t src_len, const SummaDeflateDecompressOptions* opts);

SummaDeflateResult summa_gzip_compress(const uint8_t* src, size_t src_len, const SummaDeflateCompressOptions* opts);
SummaDeflateResult summa_gzip_compress_ex(const uint8_t*                     src,
                                          size_t                             src_len,
                                          const SummaDeflateCompressOptions* opts,
                                          const SummaGzipHeader*             hdr);
SummaDeflateResult
summa_gzip_decompress(const uint8_t* src, size_t src_len, const SummaDeflateDecompressOptions* opts);

#endif /* SUMMA_DEFLATE_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_DEFLATE_IMPLEMENTATION
#ifndef SUMMA_DEFLATE_IMPLEMENTATION_ONCE
#define SUMMA_DEFLATE_IMPLEMENTATION_ONCE

#include <stdlib.h>
#include <string.h>

/* ── Checksum Tables & Helpers ────────────────────────────────────────────── */

static const uint32_t SUMMA_DEFLATE__CRC32_TABLE[256] = {
    0x00000000u, 0x77073096u, 0xEE0E612Cu, 0x990951BAu, 0x076DC419u, 0x706AF48Fu, 0xE963A535u, 0x9E6495A3u,
    0x0EDB8832u, 0x79DCB8A4u, 0xE0D5E91Eu, 0x97D2D988u, 0x09B64C2Bu, 0x7EB17CBDu, 0xE7B82D07u, 0x90BF1D91u,
    0x1DB71064u, 0x6AB020F2u, 0xF3B97148u, 0x84BE41DEu, 0x1ADAD47Du, 0x6DDDE4EBu, 0xF4D4B551u, 0x83D385C7u,
    0x136C9856u, 0x646BA8C0u, 0xFD62F97Au, 0x8A65C9ECu, 0x14015C4Fu, 0x63066CD9u, 0xFA0F3D63u, 0x8D080DF5u,
    0x3B6E20C8u, 0x4C69105Eu, 0xD56041E4u, 0xA2677172u, 0x3C03E4D1u, 0x4B04D447u, 0xD20D85FDu, 0xA50AB56Bu,
    0x35B5A8FAu, 0x42B2986Cu, 0xDBBBC9D6u, 0xACBCF940u, 0x32D86CE3u, 0x45DF5C75u, 0xDCD60DCFu, 0xABD13D59u,
    0x26D930ACu, 0x51DE003Au, 0xC8D75180u, 0xBFD06116u, 0x21B4F4B5u, 0x56B3C423u, 0xCFBA9599u, 0xB8BDA50Fu,
    0x2802B89Eu, 0x5F058808u, 0xC60CD9B2u, 0xB10BE924u, 0x2F6F7C87u, 0x58684C11u, 0xC1611DABu, 0xB6662D3Du,
    0x76DC4190u, 0x01DB7106u, 0x98D220BCu, 0xEFD5102Au, 0x71B18589u, 0x06B6B51Fu, 0x9FBFE4A5u, 0xE8B8D433u,
    0x7807C9A2u, 0x0F00F934u, 0x9609A88Eu, 0xE10E9818u, 0x7F6A0DBBu, 0x086D3D2Du, 0x91646C97u, 0xE6635C01u,
    0x6B6B51F4u, 0x1C6C6162u, 0x856530D8u, 0xF262004Eu, 0x6C0695EDu, 0x1B01A57Bu, 0x8208F4C1u, 0xF50FC457u,
    0x65B0D9C6u, 0x12B7E950u, 0x8BBEB8EAu, 0xFCB9887Cu, 0x62DD1DDFu, 0x15DA2D49u, 0x8CD37CF3u, 0xFBD44C65u,
    0x4DB26158u, 0x3AB551CEu, 0xA3BC0074u, 0xD4BB30E2u, 0x4ADFA541u, 0x3DD895D7u, 0xA4D1C46Du, 0xD3D6F4FBu,
    0x4369E96Au, 0x346ED9FCu, 0xAD678846u, 0xDA60B8D0u, 0x44042D73u, 0x33031DE5u, 0xAA0A4C5Fu, 0xDD0D7CC9u,
    0x5005713Cu, 0x270241AAu, 0xBE0B1010u, 0xC90C2086u, 0x5768B525u, 0x206F85B3u, 0xB966D409u, 0xCE61E49Fu,
    0x5EDEF90Eu, 0x29D9C998u, 0xB0D09822u, 0xC7D7A8B4u, 0x59B33D17u, 0x2EB40D81u, 0xB7BD5C3Bu, 0xC0BA6CADu,
    0xEDB88320u, 0x9ABFB3B6u, 0x03B6E20Cu, 0x74B1D29Au, 0xEAD54739u, 0x9DD277AFu, 0x04DB2615u, 0x73DC1683u,
    0xE3630B12u, 0x94643B84u, 0x0D6D6A3Eu, 0x7A6A5AA8u, 0xE40ECF0Bu, 0x9309FF9Du, 0x0A00AE27u, 0x7D079EB1u,
    0xF00F9344u, 0x8708A3D2u, 0x1E01F268u, 0x6906C2FEu, 0xF762575Du, 0x806567CBu, 0x196C3671u, 0x6E6B06E7u,
    0xFED41B76u, 0x89D32BE0u, 0x10DA7A5Au, 0x67DD4ACCu, 0xF9B9DF6Fu, 0x8EBEEFF9u, 0x17B7BE43u, 0x60B08ED5u,
    0xD6D6A3E8u, 0xA1D1937Eu, 0x38D8C2C4u, 0x4FDFF252u, 0xD1BB67F1u, 0xA6BC5767u, 0x3FB506DDu, 0x48B2364Bu,
    0xD80D2BDAu, 0xAF0A1B4Cu, 0x36034AF6u, 0x41047A60u, 0xDF60EFC3u, 0xA867DF55u, 0x316E8EEFu, 0x4669BE79u,
    0xCB61B38Cu, 0xBC66831Au, 0x256FD2A0u, 0x5268E236u, 0xCC0C7795u, 0xBB0B4703u, 0x220216B9u, 0x5505262Fu,
    0xC5BA3BBEu, 0xB2BD0B28u, 0x2BB45A92u, 0x5CB36A04u, 0xC2D7FFA7u, 0xB5D0CF31u, 0x2CD99E8Bu, 0x5BDEAE1Du,
    0x9B64C2B0u, 0xEC63F226u, 0x756AA39Cu, 0x026D930Au, 0x9C0906A9u, 0xEB0E363Fu, 0x72076785u, 0x05005713u,
    0x95BF4A82u, 0xE2B87A14u, 0x7BB12BAEu, 0x0CB61B38u, 0x92D28E9Bu, 0xE5D5BE0Du, 0x7CDCEFB7u, 0x0BDBDF21u,
    0x86D3D2D4u, 0xF1D4E242u, 0x68DDB3F8u, 0x1FDA836Eu, 0x81BE16CDu, 0xF6B9265Bu, 0x6FB077E1u, 0x18B74777u,
    0x88085AE6u, 0xFF0F6A70u, 0x66063BCAu, 0x11010B5Cu, 0x8F659EFFu, 0xF862AE69u, 0x616BFFD3u, 0x166CCF45u,
    0xA00AE278u, 0xD70DD2EEu, 0x4E048354u, 0x3903B3C2u, 0xA7672661u, 0xD06016F7u, 0x4969474Du, 0x3E6E77DBu,
    0xAED16A4Au, 0xD9D65ADCu, 0x40DF0B66u, 0x37D83BF0u, 0xA9BCAE53u, 0xDEBB9EC5u, 0x47B2CF7Fu, 0x30B5FFE9u,
    0xBDBDF21Cu, 0xCABAC28Au, 0x53B39330u, 0x24B4A3A6u, 0xBAD03605u, 0xCDD70693u, 0x54DE5729u, 0x23D967BFu,
    0xB3667A2Eu, 0xC4614AB8u, 0x5D681B02u, 0x2A6F2B94u, 0xB40BBE37u, 0xC30C8EA1u, 0x5A05DF1Bu, 0x2D02EF8Du,
};

static const uint16_t SUMMA_DEFLATE__LEN_BASE[29] = {
    3u,  4u,  5u,  6u,  7u,  8u,  9u,  10u, 11u,  13u,  15u,  17u,  19u,  23u,  27u,
    31u, 35u, 43u, 51u, 59u, 67u, 83u, 99u, 115u, 131u, 163u, 195u, 227u, 258u,
};

static const uint8_t SUMMA_DEFLATE__LEN_EXTRA[29] = {
    0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 1u, 1u, 1u, 1u, 2u, 2u, 2u, 2u, 3u, 3u, 3u, 3u, 4u, 4u, 4u, 4u, 5u, 5u, 5u, 5u, 0u,
};

static const uint16_t SUMMA_DEFLATE__DIST_BASE[30] = {
    1u,   2u,   3u,   4u,   5u,   7u,    9u,    13u,   17u,   25u,   33u,   49u,   65u,    97u,    129u,
    193u, 257u, 385u, 513u, 769u, 1025u, 1537u, 2049u, 3073u, 4097u, 6145u, 8193u, 12289u, 16385u, 24577u,
};

static const uint8_t SUMMA_DEFLATE__DIST_EXTRA[30] = {
    0u, 0u, 0u, 0u, 1u, 1u, 2u, 2u,  3u,  3u,  4u,  4u,  5u,  5u,  6u,
    6u, 7u, 7u, 8u, 8u, 9u, 9u, 10u, 10u, 11u, 11u, 12u, 12u, 13u, 13u,
};

static const uint8_t SUMMA_DEFLATE__CL_ORDER[19] = {
    16u, 17u, 18u, 0u, 8u, 7u, 9u, 6u, 10u, 5u, 11u, 4u, 12u, 3u, 13u, 2u, 14u, 1u, 15u,
};

const char* summa_deflate_error_str(SummaDeflateError err) {
    switch (err) {
    case SUMMA_DEFLATE_OK:
        return "ok";
    case SUMMA_DEFLATE_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_DEFLATE_ERR_NOMEM:
        return "out of memory";
    case SUMMA_DEFLATE_ERR_CORRUPT:
        return "corrupt stream";
    case SUMMA_DEFLATE_ERR_TRUNCATED:
        return "truncated input";
    case SUMMA_DEFLATE_ERR_CHECKSUM:
        return "checksum mismatch";
    case SUMMA_DEFLATE_ERR_OUTPUT_LIMIT:
        return "output size exceeds limit";
    case SUMMA_DEFLATE_ERR_TRAILING_DATA:
        return "unexpected trailing data";
    }
    return "unknown error";
}

uint32_t summa_deflate_crc32(uint32_t init, const uint8_t* data, size_t len) {
    if (!data || len == 0u) {
        return init;
    }
    uint32_t crc = ~init;
    for (size_t i = 0u; i < len; i++) {
        crc = SUMMA_DEFLATE__CRC32_TABLE[(crc ^ data[i]) & 0xFFu] ^ (crc >> 8u);
    }
    return ~crc;
}

uint32_t summa_deflate_adler32(uint32_t init, const uint8_t* data, size_t len) {
    if (!data && len == 0u && init == 0u) {
        return SUMMA_DEFLATE_ADLER32_INIT;
    }
    if (!data || len == 0u) {
        return init;
    }
    const uint32_t base = UINT32_C(65521);
    uint32_t       s1   = init & 0xFFFFu;
    uint32_t       s2   = (init >> 16u) & 0xFFFFu;
    size_t         pos  = 0u;
    while (pos < len) {
        size_t chunk = len - pos;
        if (chunk > 5552u) {
            chunk = 5552u;
        }
        for (size_t i = 0u; i < chunk; i++) {
            s1 += data[pos + i];
            s2 += s1;
        }
        s1 %= base;
        s2 %= base;
        pos += chunk;
    }
    return (s2 << 16u) | s1;
}

SummaDeflateCompressOptions summa_deflate_compress_options_default(void) {
    return (SummaDeflateCompressOptions){.level = SUMMA_DEFLATE_LEVEL_BALANCED};
}

SummaDeflateDecompressOptions summa_deflate_decompress_options_default(void) {
    return (SummaDeflateDecompressOptions){
        .max_output_bytes = SUMMA_DEFLATE_DEFAULT_MAX_OUTPUT,
        .reject_trailing  = false,
    };
}

void summa_deflate_result_free(SummaDeflateResult* res) {
    if (!res) {
        return;
    }
    free(res->data);
    *res = (SummaDeflateResult){};
}

/* ── Output Buffer Helpers ────────────────────────────────────────────────── */

typedef struct {
    uint8_t*          data;
    size_t            len;
    size_t            cap;
    size_t            max_bytes;
    SummaDeflateError err;
} SummaDeflate__Buf;

static void summa_deflate__buf_dispose(SummaDeflate__Buf* b) {
    free(b->data);
    b->data = nullptr;
    b->len  = 0u;
    b->cap  = 0u;
}

static bool summa_deflate__buf_ensure(SummaDeflate__Buf* b, size_t extra) {
    if (extra > b->max_bytes || b->len > b->max_bytes - extra) {
        b->err = SUMMA_DEFLATE_ERR_OUTPUT_LIMIT;
        return false;
    }
    size_t need = b->len + extra;
    if (need + 1u <= b->cap) {
        return true;
    }
    size_t new_cap = b->cap ? b->cap : 256u;
    while (new_cap < need + 1u) {
        if (new_cap > (SIZE_MAX - 1u) / 2u) {
            new_cap = need + 1u;
            break;
        }
        new_cap *= 2u;
    }
    if (new_cap > b->max_bytes + 1u && b->max_bytes < SIZE_MAX) {
        new_cap = b->max_bytes + 1u;
    }
    uint8_t* nb = realloc(b->data, new_cap);
    if (!nb) {
        b->err = SUMMA_DEFLATE_ERR_NOMEM;
        return false;
    }
    b->data = nb;
    b->cap  = new_cap;
    return true;
}

static bool summa_deflate__buf_append(SummaDeflate__Buf* b, const uint8_t* src, size_t len) {
    if (!summa_deflate__buf_ensure(b, len)) {
        return false;
    }
    if (len > 0u) {
        memcpy(b->data + b->len, src, len);
        b->len += len;
    }
    b->data[b->len] = '\0';
    return true;
}

static bool summa_deflate__buf_push_byte(SummaDeflate__Buf* b, uint8_t v) {
    if (!summa_deflate__buf_ensure(b, 1u)) {
        return false;
    }
    b->data[b->len++] = v;
    b->data[b->len]   = '\0';
    return true;
}

static bool summa_deflate__buf_copy_match(SummaDeflate__Buf* b, size_t dist, size_t match_len) {
    if (!summa_deflate__buf_ensure(b, match_len)) {
        return false;
    }
    size_t dst_off = b->len;
    size_t src_off = dst_off - dist;
    if (dist >= match_len) {
        memcpy(b->data + dst_off, b->data + src_off, match_len);
    } else {
        for (size_t i = 0u; i < match_len; i++) {
            b->data[dst_off + i] = b->data[src_off + i];
        }
    }
    b->len += match_len;
    b->data[b->len] = '\0';
    return true;
}

static SummaDeflateResult summa_deflate__finish_err(SummaDeflate__Buf* b, SummaDeflateError err, size_t consumed) {
    summa_deflate__buf_dispose(b);
    return (SummaDeflateResult){
        .data           = nullptr,
        .len            = 0u,
        .cap            = 0u,
        .bytes_consumed = consumed,
        .error          = err,
    };
}

static SummaDeflateResult summa_deflate__finish_ok(SummaDeflate__Buf* b, size_t consumed) {
    if (!summa_deflate__buf_ensure(b, 0u)) {
        SummaDeflateError err = b->err ? b->err : SUMMA_DEFLATE_ERR_NOMEM;
        summa_deflate__buf_dispose(b);
        return (SummaDeflateResult){.error = err, .bytes_consumed = consumed};
    }
    b->data[b->len] = '\0';
    return (SummaDeflateResult){
        .data           = b->data,
        .len            = b->len,
        .cap            = b->cap,
        .bytes_consumed = consumed,
        .error          = SUMMA_DEFLATE_OK,
    };
}

static uint16_t summa_deflate__r16le(const uint8_t* p) {
    return (uint16_t)p[0] | (uint16_t)((uint16_t)p[1] << 8u);
}

static uint32_t summa_deflate__r32le(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8u) | ((uint32_t)p[2] << 16u) | ((uint32_t)p[3] << 24u);
}

static uint32_t summa_deflate__r32be(const uint8_t* p) {
    return ((uint32_t)p[0] << 24u) | ((uint32_t)p[1] << 16u) | ((uint32_t)p[2] << 8u) | (uint32_t)p[3];
}

static void summa_deflate__w16le(uint8_t* p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8u) & 0xFFu);
}

static void summa_deflate__w32le(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8u) & 0xFFu);
    p[2] = (uint8_t)((v >> 16u) & 0xFFu);
    p[3] = (uint8_t)((v >> 24u) & 0xFFu);
}

static void summa_deflate__w32be(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)((v >> 24u) & 0xFFu);
    p[1] = (uint8_t)((v >> 16u) & 0xFFu);
    p[2] = (uint8_t)((v >> 8u) & 0xFFu);
    p[3] = (uint8_t)(v & 0xFFu);
}

/* ── RFC 1951 Bit Reader & Canonical Huffman Decoder ──────────────────────── */

typedef struct {
    const uint8_t* src;
    size_t         len;
    size_t         pos;
    uint64_t       bitbuf;
    unsigned       bitcnt;
} SummaDeflate__BitReader;

static void summa_deflate__br_fill(SummaDeflate__BitReader* br) {
    while (br->bitcnt <= 56u && br->pos < br->len) {
        br->bitbuf |= (uint64_t)br->src[br->pos++] << br->bitcnt;
        br->bitcnt += 8u;
    }
}

static bool summa_deflate__br_read_bits(SummaDeflate__BitReader* br, unsigned n, uint32_t* out) {
    if (n == 0u) {
        *out = 0u;
        return true;
    }
    summa_deflate__br_fill(br);
    if (br->bitcnt < n) {
        return false;
    }
    *out = (uint32_t)(br->bitbuf & ((UINT64_C(1) << n) - 1u));
    br->bitbuf >>= n;
    br->bitcnt -= n;
    return true;
}

static void summa_deflate__br_align_and_rewind(SummaDeflate__BitReader* br) {
    unsigned discard = br->bitcnt & 7u;
    if (discard != 0u) {
        br->bitbuf >>= discard;
        br->bitcnt -= discard;
    }
    br->pos -= (size_t)(br->bitcnt >> 3u);
    br->bitbuf = 0u;
    br->bitcnt = 0u;
}

static size_t summa_deflate__br_consumed(const SummaDeflate__BitReader* br) {
    return br->pos - (size_t)(br->bitcnt >> 3u);
}

#define SUMMA_DEFLATE__FAST_BITS 9u
#define SUMMA_DEFLATE__FAST_SIZE (1u << SUMMA_DEFLATE__FAST_BITS)
#define SUMMA_DEFLATE__MAX_BITS 15u

typedef struct {
    bool     empty;
    unsigned max_bits;
    int32_t  count[SUMMA_DEFLATE__MAX_BITS + 1u];
    int32_t  first_code[SUMMA_DEFLATE__MAX_BITS + 1u];
    int32_t  first_sym[SUMMA_DEFLATE__MAX_BITS + 1u];
    uint16_t syms[288];
    uint32_t fast[SUMMA_DEFLATE__FAST_SIZE];
} SummaDeflate__DecTable;

static uint32_t summa_deflate__reverse_bits(uint32_t code, unsigned bits) {
    uint32_t rev = 0u;
    for (unsigned i = 0u; i < bits; i++) {
        rev = (rev << 1u) | (code & 1u);
        code >>= 1u;
    }
    return rev;
}

static bool summa_deflate__dec_table_build(
    SummaDeflate__DecTable* tbl, const uint8_t* lens, size_t num_syms, unsigned max_bits, bool allow_empty) {
    memset(tbl, 0, sizeof(*tbl));
    tbl->max_bits = max_bits;

    uint32_t total = 0u;
    for (size_t i = 0u; i < num_syms; i++) {
        uint8_t l = lens[i];
        if (l > max_bits) {
            return false;
        }
        if (l > 0u) {
            tbl->count[l]++;
            total++;
        }
    }

    if (total == 0u) {
        tbl->empty = true;
        return allow_empty;
    }

    int32_t left = 1;
    for (unsigned len = 1u; len <= max_bits; len++) {
        left <<= 1;
        left -= tbl->count[len];
        if (left < 0) {
            return false;
        }
    }
    if (left > 0 && !(total == 1u && tbl->count[1] == 1)) {
        return false;
    }

    int32_t next_code[SUMMA_DEFLATE__MAX_BITS + 1u] = {0};
    int32_t code                                    = 0;
    int32_t sym_off                                 = 0;
    for (unsigned len = 1u; len <= max_bits; len++) {
        code                 = (code + tbl->count[len - 1u]) << 1;
        tbl->first_code[len] = code;
        tbl->first_sym[len]  = sym_off;
        next_code[len]       = code;
        sym_off += tbl->count[len];
    }

    int32_t cur_off[SUMMA_DEFLATE__MAX_BITS + 1u];
    memcpy(cur_off, tbl->first_sym, sizeof(cur_off));

    for (size_t s = 0u; s < num_syms; s++) {
        uint8_t len = lens[s];
        if (len == 0u) {
            continue;
        }
        int32_t idx    = cur_off[len]++;
        tbl->syms[idx] = (uint16_t)s;

        if (len <= SUMMA_DEFLATE__FAST_BITS) {
            uint32_t c    = (uint32_t)next_code[len]++;
            uint32_t rc   = summa_deflate__reverse_bits(c, len);
            uint32_t step = UINT32_C(1) << len;
            uint32_t ent  = ((uint32_t)len << 16u) | (uint32_t)s | UINT32_C(0x80000000);
            for (uint32_t slot = rc; slot < SUMMA_DEFLATE__FAST_SIZE; slot += step) {
                tbl->fast[slot] = ent;
            }
        }
    }
    return true;
}

static SummaDeflateError
summa_deflate__dec_sym(SummaDeflate__BitReader* br, const SummaDeflate__DecTable* tbl, uint16_t* out_sym) {
    if (tbl->empty) {
        return SUMMA_DEFLATE_ERR_CORRUPT;
    }
    summa_deflate__br_fill(br);
    if (br->bitcnt == 0u) {
        return SUMMA_DEFLATE_ERR_TRUNCATED;
    }
    uint32_t ent = tbl->fast[br->bitbuf & (SUMMA_DEFLATE__FAST_SIZE - 1u)];
    if (ent != 0u) {
        unsigned clen = (ent >> 16u) & 15u;
        if (br->bitcnt >= clen) {
            br->bitbuf >>= clen;
            br->bitcnt -= clen;
            *out_sym = (uint16_t)(ent & 0xFFFFu);
            return SUMMA_DEFLATE_OK;
        }
    }

    int32_t c = 0;
    for (unsigned len = 1u; len <= tbl->max_bits; len++) {
        if (br->bitcnt == 0u) {
            summa_deflate__br_fill(br);
            if (br->bitcnt == 0u) {
                return SUMMA_DEFLATE_ERR_TRUNCATED;
            }
        }
        c = (c << 1) | (int32_t)(br->bitbuf & 1u);
        br->bitbuf >>= 1u;
        br->bitcnt--;
        int32_t cnt = tbl->count[len];
        if (cnt > 0 && c >= tbl->first_code[len] && c - tbl->first_code[len] < cnt) {
            *out_sym = tbl->syms[tbl->first_sym[len] + (c - tbl->first_code[len])];
            return SUMMA_DEFLATE_OK;
        }
    }
    return SUMMA_DEFLATE_ERR_CORRUPT;
}

typedef struct {
    SummaDeflate__DecTable lit;
    SummaDeflate__DecTable dist;
    SummaDeflate__DecTable cl;
} SummaDeflate__DecWorkspace;

static bool summa_deflate__build_fixed_tables(SummaDeflate__DecTable* lit, SummaDeflate__DecTable* dist) {
    uint8_t lit_lens[288];
    for (size_t i = 0u; i <= 143u; i++) {
        lit_lens[i] = 8u;
    }
    for (size_t i = 144u; i <= 255u; i++) {
        lit_lens[i] = 9u;
    }
    for (size_t i = 256u; i <= 279u; i++) {
        lit_lens[i] = 7u;
    }
    for (size_t i = 280u; i <= 287u; i++) {
        lit_lens[i] = 8u;
    }
    uint8_t dist_lens[32];
    for (size_t i = 0u; i < 32u; i++) {
        dist_lens[i] = 5u;
    }
    return summa_deflate__dec_table_build(lit, lit_lens, 288u, 15u, false) &&
           summa_deflate__dec_table_build(dist, dist_lens, 32u, 15u, false);
}

static SummaDeflateError summa_deflate__read_dynamic_tables(SummaDeflate__BitReader*    br,
                                                            SummaDeflate__DecWorkspace* ws) {
    uint32_t hlit_raw  = 0u;
    uint32_t hdist_raw = 0u;
    uint32_t hclen_raw = 0u;
    if (!summa_deflate__br_read_bits(br, 5u, &hlit_raw) || !summa_deflate__br_read_bits(br, 5u, &hdist_raw) ||
        !summa_deflate__br_read_bits(br, 4u, &hclen_raw)) {
        return SUMMA_DEFLATE_ERR_TRUNCATED;
    }
    size_t hlit  = (size_t)hlit_raw + 257u;
    size_t hdist = (size_t)hdist_raw + 1u;
    size_t hclen = (size_t)hclen_raw + 4u;
    if (hlit > 286u || hdist > 30u || hclen > 19u) {
        return SUMMA_DEFLATE_ERR_CORRUPT;
    }

    uint8_t cl_lens[19] = {0};
    for (size_t i = 0u; i < hclen; i++) {
        uint32_t v = 0u;
        if (!summa_deflate__br_read_bits(br, 3u, &v)) {
            return SUMMA_DEFLATE_ERR_TRUNCATED;
        }
        cl_lens[SUMMA_DEFLATE__CL_ORDER[i]] = (uint8_t)v;
    }
    if (!summa_deflate__dec_table_build(&ws->cl, cl_lens, 19u, 7u, false)) {
        return SUMMA_DEFLATE_ERR_CORRUPT;
    }

    uint8_t lengths[286u + 30u];
    memset(lengths, 0, sizeof(lengths));
    size_t ncodes = hlit + hdist;
    size_t i      = 0u;
    while (i < ncodes) {
        uint16_t          sym = 0u;
        SummaDeflateError err = summa_deflate__dec_sym(br, &ws->cl, &sym);
        if (err != SUMMA_DEFLATE_OK) {
            return err;
        }
        if (sym < 16u) {
            lengths[i++] = (uint8_t)sym;
        } else {
            uint8_t  val = 0u;
            size_t   rep = 0u;
            uint32_t ex  = 0u;
            if (sym == 16u) {
                if (i == 0u) {
                    return SUMMA_DEFLATE_ERR_CORRUPT;
                }
                if (!summa_deflate__br_read_bits(br, 2u, &ex)) {
                    return SUMMA_DEFLATE_ERR_TRUNCATED;
                }
                val = lengths[i - 1u];
                rep = (size_t)ex + 3u;
            } else if (sym == 17u) {
                if (!summa_deflate__br_read_bits(br, 3u, &ex)) {
                    return SUMMA_DEFLATE_ERR_TRUNCATED;
                }
                rep = (size_t)ex + 3u;
            } else if (sym == 18u) {
                if (!summa_deflate__br_read_bits(br, 7u, &ex)) {
                    return SUMMA_DEFLATE_ERR_TRUNCATED;
                }
                rep = (size_t)ex + 11u;
            } else {
                return SUMMA_DEFLATE_ERR_CORRUPT;
            }
            if (i + rep > ncodes) {
                return SUMMA_DEFLATE_ERR_CORRUPT;
            }
            for (size_t r = 0u; r < rep; r++) {
                lengths[i++] = val;
            }
        }
    }

    if (lengths[256] == 0u) {
        return SUMMA_DEFLATE_ERR_CORRUPT;
    }
    if (!summa_deflate__dec_table_build(&ws->lit, lengths, hlit, 15u, false) ||
        !summa_deflate__dec_table_build(&ws->dist, lengths + hlit, hdist, 15u, true)) {
        return SUMMA_DEFLATE_ERR_CORRUPT;
    }
    return SUMMA_DEFLATE_OK;
}

static SummaDeflateError summa_deflate__inflate_stream(
    const uint8_t* src, size_t src_len, SummaDeflate__Buf* out, size_t base_out_off, size_t* out_consumed) {
    if (!src) {
        return src_len == 0u ? SUMMA_DEFLATE_ERR_TRUNCATED : SUMMA_DEFLATE_ERR_INVALID_ARG;
    }
    if (src_len == 0u) {
        return SUMMA_DEFLATE_ERR_TRUNCATED;
    }

    SummaDeflate__DecWorkspace* ws = malloc(sizeof(*ws));
    if (!ws) {
        return SUMMA_DEFLATE_ERR_NOMEM;
    }

    SummaDeflate__BitReader br = {
        .src = src,
        .len = src_len,
    };
    SummaDeflateError err   = SUMMA_DEFLATE_OK;
    bool              final = false;

    do {
        uint32_t bfinal = 0u;
        uint32_t btype  = 0u;
        if (!summa_deflate__br_read_bits(&br, 1u, &bfinal) || !summa_deflate__br_read_bits(&br, 2u, &btype)) {
            err = SUMMA_DEFLATE_ERR_TRUNCATED;
            break;
        }
        final = (bfinal != 0u);

        if (btype == 0u) {
            summa_deflate__br_align_and_rewind(&br);
            if (br.pos + 4u > br.len) {
                err = SUMMA_DEFLATE_ERR_TRUNCATED;
                break;
            }
            uint16_t blen = summa_deflate__r16le(br.src + br.pos);
            uint16_t nlen = summa_deflate__r16le(br.src + br.pos + 2u);
            br.pos += 4u;
            if ((uint16_t)(blen ^ 0xFFFFu) != nlen) {
                err = SUMMA_DEFLATE_ERR_CORRUPT;
                break;
            }
            if ((size_t)blen > br.len - br.pos) {
                err = SUMMA_DEFLATE_ERR_TRUNCATED;
                break;
            }
            if (!summa_deflate__buf_append(out, br.src + br.pos, blen)) {
                err = out->err ? out->err : SUMMA_DEFLATE_ERR_NOMEM;
                break;
            }
            br.pos += blen;
        } else if (btype == 1u || btype == 2u) {
            if (btype == 1u) {
                if (!summa_deflate__build_fixed_tables(&ws->lit, &ws->dist)) {
                    err = SUMMA_DEFLATE_ERR_CORRUPT;
                    break;
                }
            } else {
                err = summa_deflate__read_dynamic_tables(&br, ws);
                if (err != SUMMA_DEFLATE_OK) {
                    break;
                }
            }

            for (;;) {
                uint16_t sym = 0u;
                err          = summa_deflate__dec_sym(&br, &ws->lit, &sym);
                if (err != SUMMA_DEFLATE_OK) {
                    break;
                }
                if (sym < 256u) {
                    if (!summa_deflate__buf_push_byte(out, (uint8_t)sym)) {
                        err = out->err ? out->err : SUMMA_DEFLATE_ERR_NOMEM;
                        break;
                    }
                } else if (sym == 256u) {
                    break;
                } else if (sym <= 285u) {
                    size_t   lidx     = (size_t)sym - 257u;
                    uint32_t lextra   = 0u;
                    uint8_t  lex_bits = SUMMA_DEFLATE__LEN_EXTRA[lidx];
                    if (!summa_deflate__br_read_bits(&br, lex_bits, &lextra)) {
                        err = SUMMA_DEFLATE_ERR_TRUNCATED;
                        break;
                    }
                    size_t match_len = (size_t)SUMMA_DEFLATE__LEN_BASE[lidx] + (size_t)lextra;

                    uint16_t dsym = 0u;
                    err           = summa_deflate__dec_sym(&br, &ws->dist, &dsym);
                    if (err != SUMMA_DEFLATE_OK) {
                        break;
                    }
                    if (dsym >= 30u) {
                        err = SUMMA_DEFLATE_ERR_CORRUPT;
                        break;
                    }
                    uint32_t dextra   = 0u;
                    uint8_t  dex_bits = SUMMA_DEFLATE__DIST_EXTRA[dsym];
                    if (!summa_deflate__br_read_bits(&br, dex_bits, &dextra)) {
                        err = SUMMA_DEFLATE_ERR_TRUNCATED;
                        break;
                    }
                    size_t dist = (size_t)SUMMA_DEFLATE__DIST_BASE[dsym] + (size_t)dextra;
                    if (dist == 0u || dist > (out->len - base_out_off)) {
                        err = SUMMA_DEFLATE_ERR_CORRUPT;
                        break;
                    }
                    if (!summa_deflate__buf_copy_match(out, dist, match_len)) {
                        err = out->err ? out->err : SUMMA_DEFLATE_ERR_NOMEM;
                        break;
                    }
                } else {
                    err = SUMMA_DEFLATE_ERR_CORRUPT;
                    break;
                }
            }
            if (err != SUMMA_DEFLATE_OK) {
                break;
            }
        } else {
            err = SUMMA_DEFLATE_ERR_CORRUPT;
            break;
        }
    } while (!final);

    *out_consumed = summa_deflate__br_consumed(&br);
    free(ws);
    return err;
}

/* ── RFC 1951 Bit Writer & Length-Limited Canonical Huffman Builder ───────── */

typedef struct {
    SummaDeflate__Buf* buf;
    uint64_t           bitbuf;
    unsigned           bitcnt;
    bool               oom;
} SummaDeflate__BitWriter;

static void summa_deflate__bw_put(SummaDeflate__BitWriter* bw, uint32_t bits, unsigned n) {
    if (bw->oom || n == 0u) {
        return;
    }
    bw->bitbuf |= ((uint64_t)bits & ((UINT64_C(1) << n) - 1u)) << bw->bitcnt;
    bw->bitcnt += n;
    while (bw->bitcnt >= 8u) {
        if (!summa_deflate__buf_push_byte(bw->buf, (uint8_t)(bw->bitbuf & 0xFFu))) {
            bw->oom = true;
            return;
        }
        bw->bitbuf >>= 8u;
        bw->bitcnt -= 8u;
    }
}

static void summa_deflate__bw_flush_byte(SummaDeflate__BitWriter* bw) {
    if (bw->oom) {
        return;
    }
    if (bw->bitcnt > 0u) {
        if (!summa_deflate__buf_push_byte(bw->buf, (uint8_t)(bw->bitbuf & 0xFFu))) {
            bw->oom = true;
            return;
        }
        bw->bitbuf = 0u;
        bw->bitcnt = 0u;
    }
}

typedef struct {
    uint64_t weight;
    uint16_t sym;
    uint16_t depth;
    int16_t  parent;
} SummaDeflate__HuffNode;

typedef struct {
    uint32_t heap[286];
    size_t   len;
} SummaDeflate__MinHeap;

static bool summa_deflate__node_less(const SummaDeflate__HuffNode* nodes, uint32_t a, uint32_t b) {
    if (nodes[a].weight != nodes[b].weight) {
        return nodes[a].weight < nodes[b].weight;
    }
    return nodes[a].depth < nodes[b].depth;
}

static void summa_deflate__heap_push(SummaDeflate__MinHeap* h, const SummaDeflate__HuffNode* nodes, uint32_t idx) {
    size_t i = h->len++;
    while (i > 0u) {
        size_t p = (i - 1u) >> 1u;
        if (!summa_deflate__node_less(nodes, idx, h->heap[p])) {
            break;
        }
        h->heap[i] = h->heap[p];
        i          = p;
    }
    h->heap[i] = idx;
}

static uint32_t summa_deflate__heap_pop(SummaDeflate__MinHeap* h, const SummaDeflate__HuffNode* nodes) {
    uint32_t top  = h->heap[0];
    uint32_t last = h->heap[--h->len];
    size_t   i    = 0u;
    for (;;) {
        size_t l = 2u * i + 1u;
        size_t r = l + 1u;
        if (l >= h->len) {
            break;
        }
        size_t best = l;
        if (r < h->len && summa_deflate__node_less(nodes, h->heap[r], h->heap[l])) {
            best = r;
        }
        if (!summa_deflate__node_less(nodes, h->heap[best], last)) {
            break;
        }
        h->heap[i] = h->heap[best];
        i          = best;
    }
    if (h->len > 0u) {
        h->heap[i] = last;
    }
    return top;
}

static void
summa_deflate__build_code_lengths(const uint32_t* freqs, size_t num_syms, unsigned max_bits, uint8_t* out_lens) {
    memset(out_lens, 0, num_syms);

    uint16_t active[286];
    size_t   n_active = 0u;
    for (size_t i = 0u; i < num_syms; i++) {
        if (freqs[i] > 0u) {
            active[n_active++] = (uint16_t)i;
        }
    }
    if (n_active == 0u) {
        return;
    }
    if (n_active == 1u) {
        out_lens[active[0]] = 1u;
        return;
    }

    SummaDeflate__HuffNode nodes[572];
    SummaDeflate__MinHeap  heap = {.len = 0u};

    for (size_t i = 0u; i < n_active; i++) {
        uint16_t s = active[i];
        nodes[i]   = (SummaDeflate__HuffNode){
            .weight = freqs[s],
            .sym    = s,
            .depth  = 0u,
            .parent = -1,
        };
        summa_deflate__heap_push(&heap, nodes, (uint32_t)i);
    }

    size_t next_node = n_active;
    while (heap.len > 1u) {
        uint32_t a    = summa_deflate__heap_pop(&heap, nodes);
        uint32_t b    = summa_deflate__heap_pop(&heap, nodes);
        uint32_t p    = (uint32_t)next_node++;
        uint16_t maxd = nodes[a].depth > nodes[b].depth ? nodes[a].depth : nodes[b].depth;
        nodes[p]      = (SummaDeflate__HuffNode){
            .weight = nodes[a].weight + nodes[b].weight,
            .sym    = 0u,
            .depth  = (uint16_t)(maxd + 1u),
            .parent = -1,
        };
        nodes[a].parent = (int16_t)p;
        nodes[b].parent = (int16_t)p;
        summa_deflate__heap_push(&heap, nodes, p);
    }

    uint16_t raw_depths[572] = {0};
    for (int32_t i = (int32_t)next_node - 2; i >= 0; i--) {
        raw_depths[i] = (uint16_t)(raw_depths[nodes[i].parent] + 1u);
    }

    uint8_t lens[286];
    int64_t target = INT64_C(1) << max_bits;
    int64_t sum    = 0;
    for (size_t i = 0u; i < n_active; i++) {
        uint16_t d = raw_depths[i];
        if (d > max_bits) {
            d = (uint16_t)max_bits;
        }
        lens[i] = (uint8_t)d;
        sum += INT64_C(1) << (max_bits - d);
    }

    /* Enforce Kraft equality sum == 2^max_bits without exceeding max_bits. */
    while (sum > target) {
        size_t   best_i   = n_active;
        uint8_t  best_len = 0u;
        uint32_t best_f   = UINT32_MAX;
        for (size_t i = 0u; i < n_active; i++) {
            if (lens[i] < max_bits) {
                uint32_t f = freqs[active[i]];
                if (lens[i] > best_len || (lens[i] == best_len && f < best_f)) {
                    best_len = lens[i];
                    best_f   = f;
                    best_i   = i;
                }
            }
        }
        if (best_i == n_active) {
            break;
        }
        lens[best_i]++;
        sum -= INT64_C(1) << (max_bits - lens[best_i]);
    }

    while (sum < target) {
        int64_t  gap      = target - sum;
        size_t   best_i   = n_active;
        int64_t  best_add = -1;
        uint32_t best_f   = 0u;
        for (size_t i = 0u; i < n_active; i++) {
            if (lens[i] > 1u) {
                int64_t add = INT64_C(1) << (max_bits - lens[i]);
                if (add <= gap) {
                    uint32_t f = freqs[active[i]];
                    if (add > best_add || (add == best_add && f > best_f)) {
                        best_add = add;
                        best_f   = f;
                        best_i   = i;
                    }
                }
            }
        }
        if (best_i == n_active) {
            break;
        }
        sum += best_add;
        lens[best_i]--;
    }

    for (size_t i = 0u; i < n_active; i++) {
        out_lens[active[i]] = lens[i];
    }
}

static void
summa_deflate__assign_rev_codes(const uint8_t* lens, size_t num_syms, unsigned max_bits, uint16_t* out_codes) {
    uint16_t bl_count[SUMMA_DEFLATE__MAX_BITS + 1u]  = {0};
    uint32_t next_code[SUMMA_DEFLATE__MAX_BITS + 1u] = {0};

    for (size_t i = 0u; i < num_syms; i++) {
        if (lens[i] > 0u) {
            bl_count[lens[i]]++;
        }
    }
    uint32_t code = 0u;
    for (unsigned bits = 1u; bits <= max_bits; bits++) {
        code            = (code + bl_count[bits - 1u]) << 1u;
        next_code[bits] = code;
    }
    for (size_t s = 0u; s < num_syms; s++) {
        uint8_t l = lens[s];
        if (l == 0u) {
            out_codes[s] = 0u;
            continue;
        }
        uint32_t c   = next_code[l]++;
        out_codes[s] = (uint16_t)summa_deflate__reverse_bits(c, l);
    }
}

static unsigned summa_deflate__len_code(uint16_t len, uint32_t* out_extra, unsigned* out_ebits) {
    if (len == 258u) {
        *out_extra = 0u;
        *out_ebits = 0u;
        return 285u;
    }
    for (unsigned idx = 0u; idx < 28u; idx++) {
        uint16_t base = SUMMA_DEFLATE__LEN_BASE[idx];
        uint8_t  eb   = SUMMA_DEFLATE__LEN_EXTRA[idx];
        uint16_t top  = (uint16_t)(base + (1u << eb));
        if (len >= base && len < top) {
            *out_extra = (uint32_t)(len - base);
            *out_ebits = eb;
            return 257u + idx;
        }
    }
    *out_extra = 0u;
    *out_ebits = 0u;
    return 285u;
}

static unsigned summa_deflate__dist_code(uint16_t dist, uint32_t* out_extra, unsigned* out_ebits) {
    size_t lo = 0u;
    size_t hi = 29u;
    while (lo < hi) {
        size_t mid = (lo + hi + 1u) >> 1u;
        if (SUMMA_DEFLATE__DIST_BASE[mid] <= dist) {
            lo = mid;
        } else {
            hi = mid - 1u;
        }
    }
    *out_extra = (uint32_t)(dist - SUMMA_DEFLATE__DIST_BASE[lo]);
    *out_ebits = SUMMA_DEFLATE__DIST_EXTRA[lo];
    return (unsigned)lo;
}

static void summa_deflate__fixed_lit_code(uint16_t sym, uint16_t* out_rev, unsigned* out_bits) {
    uint32_t raw;
    unsigned bits;
    if (sym <= 143u) {
        raw  = 0x30u + sym;
        bits = 8u;
    } else if (sym <= 255u) {
        raw  = 0x190u + (sym - 144u);
        bits = 9u;
    } else if (sym <= 279u) {
        raw  = sym - 256u;
        bits = 7u;
    } else {
        raw  = 0xC0u + (sym - 280u);
        bits = 8u;
    }
    *out_rev  = (uint16_t)summa_deflate__reverse_bits(raw, bits);
    *out_bits = bits;
}

#define SUMMA_DEFLATE__BLOCK_MAX_TOKENS 16384u
#define SUMMA_DEFLATE__BLOCK_MAX_SRC 65535u
#define SUMMA_DEFLATE__WINDOW 32768u
#define SUMMA_DEFLATE__HASH_SIZE 32768u

typedef struct {
    uint16_t val;  /* literal byte (dist == 0) or match len - 3 (dist > 0) */
    uint16_t dist; /* 0 => literal, 1..32768 => match distance */
} SummaDeflate__Token;

typedef struct {
    uint8_t sym;
    uint8_t extra;
} SummaDeflate__ClItem;

typedef struct {
    uint16_t max_chain;
    uint16_t good_len;
    uint16_t nice_len;
    bool     lazy;
} SummaDeflate__LevelCfg;

static SummaDeflate__LevelCfg summa_deflate__level_cfg(int level) {
    static const SummaDeflate__LevelCfg CFGS[9] = {
        {4u, 4u, 16u, false},      /* level 1 */
        {8u, 4u, 32u, false},      /* level 2 */
        {16u, 6u, 64u, false},     /* level 3 */
        {16u, 8u, 64u, true},      /* level 4 */
        {32u, 16u, 128u, true},    /* level 5 */
        {128u, 32u, 128u, true},   /* level 6 */
        {256u, 32u, 258u, true},   /* level 7 */
        {512u, 64u, 258u, true},   /* level 8 */
        {2048u, 258u, 258u, true}, /* level 9 */
    };
    if (level < 1) {
        level = 1;
    } else if (level > 9) {
        level = 9;
    }
    return CFGS[level - 1];
}

typedef struct {
    int32_t             head[SUMMA_DEFLATE__HASH_SIZE];
    int32_t             prev[SUMMA_DEFLATE__WINDOW];
    SummaDeflate__Token tokens[SUMMA_DEFLATE__BLOCK_MAX_TOKENS];
} SummaDeflate__CompWorkspace;

static uint32_t summa_deflate__hash3(const uint8_t* p) {
    return (((uint32_t)p[0] << 10u) ^ ((uint32_t)p[1] << 5u) ^ (uint32_t)p[2]) & (SUMMA_DEFLATE__HASH_SIZE - 1u);
}

static void summa_deflate__insert_hash(SummaDeflate__CompWorkspace* ws, const uint8_t* src, size_t pos) {
    uint32_t h                                   = summa_deflate__hash3(src + pos);
    ws->prev[pos & (SUMMA_DEFLATE__WINDOW - 1u)] = ws->head[h];
    ws->head[h]                                  = (int32_t)pos;
}

static size_t summa_deflate__find_match(const SummaDeflate__CompWorkspace* ws,
                                        const uint8_t*                     src,
                                        size_t                             src_len,
                                        size_t                             pos,
                                        uint16_t                           max_chain,
                                        uint16_t                           nice_len,
                                        size_t*                            out_dist) {
    size_t max_len = src_len - pos;
    if (max_len > 258u) {
        max_len = 258u;
    }
    if (max_len < 3u) {
        return 0u;
    }

    size_t         limit  = pos > SUMMA_DEFLATE__WINDOW ? pos - SUMMA_DEFLATE__WINDOW : 0u;
    int32_t        cur    = ws->head[summa_deflate__hash3(src + pos)];
    size_t         best_l = 2u;
    size_t         best_d = 0u;
    uint16_t       chain  = max_chain;
    const uint8_t* target = src + pos;

    while (cur >= (int32_t)limit && chain > 0u) {
        size_t mpos = (size_t)cur;
        if (mpos < pos) {
            const uint8_t* cand = src + mpos;
            if (cand[best_l] == target[best_l] && cand[0] == target[0] && cand[1] == target[1] &&
                cand[2] == target[2]) {
                size_t l = 3u;
                while (l < max_len && cand[l] == target[l]) {
                    l++;
                }
                if (l > best_l) {
                    best_l = l;
                    best_d = pos - mpos;
                    if (best_l >= nice_len || best_l == max_len) {
                        break;
                    }
                }
            }
        }
        cur = ws->prev[mpos & (SUMMA_DEFLATE__WINDOW - 1u)];
        chain--;
    }

    if (best_l >= 3u) {
        *out_dist = best_d;
        return best_l;
    }
    return 0u;
}

static size_t
summa_deflate__encode_cl_rle(const uint8_t* lens, size_t count, SummaDeflate__ClItem* items, uint32_t cl_freqs[19]) {
    size_t n = 0u;
    size_t i = 0u;
    while (i < count) {
        uint8_t val = lens[i];
        size_t  run = 1u;
        while (i + run < count && lens[i + run] == val) {
            run++;
        }
        if (val == 0u) {
            size_t rem = run;
            while (rem > 0u) {
                if (rem >= 11u) {
                    size_t c   = rem > 138u ? 138u : rem;
                    items[n++] = (SummaDeflate__ClItem){.sym = 18u, .extra = (uint8_t)(c - 11u)};
                    cl_freqs[18]++;
                    rem -= c;
                } else if (rem >= 3u) {
                    size_t c   = rem > 10u ? 10u : rem;
                    items[n++] = (SummaDeflate__ClItem){.sym = 17u, .extra = (uint8_t)(c - 3u)};
                    cl_freqs[17]++;
                    rem -= c;
                } else {
                    items[n++] = (SummaDeflate__ClItem){.sym = 0u, .extra = 0u};
                    cl_freqs[0]++;
                    rem--;
                }
            }
        } else {
            items[n++] = (SummaDeflate__ClItem){.sym = val, .extra = 0u};
            cl_freqs[val]++;
            size_t rem = run - 1u;
            while (rem > 0u) {
                if (rem >= 3u) {
                    size_t c   = rem > 6u ? 6u : rem;
                    items[n++] = (SummaDeflate__ClItem){.sym = 16u, .extra = (uint8_t)(c - 3u)};
                    cl_freqs[16]++;
                    rem -= c;
                } else {
                    items[n++] = (SummaDeflate__ClItem){.sym = val, .extra = 0u};
                    cl_freqs[val]++;
                    rem--;
                }
            }
        }
        i += run;
    }
    return n;
}

static void summa_deflate__emit_block(SummaDeflate__BitWriter*   bw,
                                      const uint8_t*             block_src,
                                      size_t                     block_src_len,
                                      const SummaDeflate__Token* tokens,
                                      size_t                     tok_len,
                                      bool                       is_final) {
    uint32_t lit_freqs[286]  = {0};
    uint32_t dist_freqs[30]  = {0};
    uint64_t extra_bits_cost = 0u;
    uint64_t fixed_bits      = 3u + 7u; /* BFINAL+BTYPE + EOB (7 bits) */

    lit_freqs[256] = 1u;
    for (size_t i = 0u; i < tok_len; i++) {
        SummaDeflate__Token t = tokens[i];
        if (t.dist == 0u) {
            lit_freqs[t.val]++;
            fixed_bits += (t.val <= 143u) ? 8u : 9u;
        } else {
            uint16_t mlen = (uint16_t)(t.val + 3u);
            uint32_t ex   = 0u;
            unsigned eb   = 0u;
            unsigned lc   = summa_deflate__len_code(mlen, &ex, &eb);
            lit_freqs[lc]++;
            extra_bits_cost += eb;
            fixed_bits += (lc <= 279u ? 7u : 8u) + eb;

            unsigned dc = summa_deflate__dist_code(t.dist, &ex, &eb);
            dist_freqs[dc]++;
            extra_bits_cost += eb;
            fixed_bits += 5u + eb;
        }
    }

    uint8_t lit_lens[286];
    uint8_t dist_lens[30];
    summa_deflate__build_code_lengths(lit_freqs, 286u, 15u, lit_lens);
    summa_deflate__build_code_lengths(dist_freqs, 30u, 15u, dist_lens);

    bool has_dist = false;
    for (size_t i = 0u; i < 30u; i++) {
        if (dist_lens[i] > 0u) {
            has_dist = true;
            break;
        }
    }
    if (!has_dist) {
        dist_lens[0] = 1u;
    }

    size_t hlit = 286u;
    while (hlit > 257u && lit_lens[hlit - 1u] == 0u) {
        hlit--;
    }
    size_t hdist = 30u;
    while (hdist > 1u && dist_lens[hdist - 1u] == 0u) {
        hdist--;
    }

    uint8_t              combined[286u + 30u];
    SummaDeflate__ClItem cl_items[286u + 30u];
    uint32_t             cl_freqs[19] = {0};
    memcpy(combined, lit_lens, hlit);
    memcpy(combined + hlit, dist_lens, hdist);
    size_t cl_item_count = summa_deflate__encode_cl_rle(combined, hlit + hdist, cl_items, cl_freqs);

    uint8_t cl_lens[19];
    summa_deflate__build_code_lengths(cl_freqs, 19u, 7u, cl_lens);

    size_t hclen = 19u;
    while (hclen > 4u && cl_lens[SUMMA_DEFLATE__CL_ORDER[hclen - 1u]] == 0u) {
        hclen--;
    }

    uint64_t dyn_bits = 3u + 5u + 5u + 4u + 3u * (uint64_t)hclen + extra_bits_cost;
    for (size_t i = 0u; i < 19u; i++) {
        dyn_bits += (uint64_t)cl_freqs[i] * (uint64_t)cl_lens[i];
    }
    dyn_bits += (uint64_t)cl_freqs[16] * 2u + (uint64_t)cl_freqs[17] * 3u + (uint64_t)cl_freqs[18] * 7u;
    for (size_t i = 0u; i < 286u; i++) {
        dyn_bits += (uint64_t)lit_freqs[i] * (uint64_t)lit_lens[i];
    }
    for (size_t i = 0u; i < 30u; i++) {
        dyn_bits += (uint64_t)dist_freqs[i] * (uint64_t)dist_lens[i];
    }

    unsigned pad_bits    = (8u - ((bw->bitcnt + 3u) & 7u)) & 7u;
    uint64_t stored_bits = 3u + (uint64_t)pad_bits + 32u + 8u * (uint64_t)block_src_len;

    uint32_t fin_bit = is_final ? 1u : 0u;

    if (stored_bits <= dyn_bits && stored_bits <= fixed_bits && block_src_len <= 65535u) {
        summa_deflate__bw_put(bw, fin_bit, 1u);
        summa_deflate__bw_put(bw, 0u, 2u);
        summa_deflate__bw_flush_byte(bw);
        if (bw->oom) {
            return;
        }
        uint8_t hdr[4];
        summa_deflate__w16le(hdr, (uint16_t)block_src_len);
        summa_deflate__w16le(hdr + 2u, (uint16_t)(~block_src_len));
        if (!summa_deflate__buf_append(bw->buf, hdr, 4u) ||
            (block_src_len > 0u && !summa_deflate__buf_append(bw->buf, block_src, block_src_len))) {
            bw->oom = true;
        }
        return;
    }

    if (fixed_bits <= dyn_bits) {
        summa_deflate__bw_put(bw, fin_bit, 1u);
        summa_deflate__bw_put(bw, 1u, 2u);
        for (size_t i = 0u; i < tok_len && !bw->oom; i++) {
            SummaDeflate__Token t = tokens[i];
            if (t.dist == 0u) {
                uint16_t rev  = 0u;
                unsigned bits = 0u;
                summa_deflate__fixed_lit_code(t.val, &rev, &bits);
                summa_deflate__bw_put(bw, rev, bits);
            } else {
                uint32_t ex  = 0u;
                unsigned eb  = 0u;
                unsigned lc  = summa_deflate__len_code((uint16_t)(t.val + 3u), &ex, &eb);
                uint16_t rev = 0u;
                unsigned lb  = 0u;
                summa_deflate__fixed_lit_code((uint16_t)lc, &rev, &lb);
                summa_deflate__bw_put(bw, rev, lb);
                summa_deflate__bw_put(bw, ex, eb);

                unsigned dc   = summa_deflate__dist_code(t.dist, &ex, &eb);
                uint16_t drev = (uint16_t)summa_deflate__reverse_bits(dc, 5u);
                summa_deflate__bw_put(bw, drev, 5u);
                summa_deflate__bw_put(bw, ex, eb);
            }
        }
        uint16_t eob_rev  = 0u;
        unsigned eob_bits = 0u;
        summa_deflate__fixed_lit_code(256u, &eob_rev, &eob_bits);
        summa_deflate__bw_put(bw, eob_rev, eob_bits);
        return;
    }

    uint16_t lit_codes[286];
    uint16_t dist_codes[30];
    uint16_t cl_codes[19];
    summa_deflate__assign_rev_codes(lit_lens, 286u, 15u, lit_codes);
    summa_deflate__assign_rev_codes(dist_lens, 30u, 15u, dist_codes);
    summa_deflate__assign_rev_codes(cl_lens, 19u, 7u, cl_codes);

    summa_deflate__bw_put(bw, fin_bit, 1u);
    summa_deflate__bw_put(bw, 2u, 2u);
    summa_deflate__bw_put(bw, (uint32_t)(hlit - 257u), 5u);
    summa_deflate__bw_put(bw, (uint32_t)(hdist - 1u), 5u);
    summa_deflate__bw_put(bw, (uint32_t)(hclen - 4u), 4u);

    for (size_t i = 0u; i < hclen; i++) {
        summa_deflate__bw_put(bw, cl_lens[SUMMA_DEFLATE__CL_ORDER[i]], 3u);
    }
    for (size_t i = 0u; i < cl_item_count && !bw->oom; i++) {
        uint8_t s = cl_items[i].sym;
        summa_deflate__bw_put(bw, cl_codes[s], cl_lens[s]);
        if (s == 16u) {
            summa_deflate__bw_put(bw, cl_items[i].extra, 2u);
        } else if (s == 17u) {
            summa_deflate__bw_put(bw, cl_items[i].extra, 3u);
        } else if (s == 18u) {
            summa_deflate__bw_put(bw, cl_items[i].extra, 7u);
        }
    }
    for (size_t i = 0u; i < tok_len && !bw->oom; i++) {
        SummaDeflate__Token t = tokens[i];
        if (t.dist == 0u) {
            summa_deflate__bw_put(bw, lit_codes[t.val], lit_lens[t.val]);
        } else {
            uint32_t ex = 0u;
            unsigned eb = 0u;
            unsigned lc = summa_deflate__len_code((uint16_t)(t.val + 3u), &ex, &eb);
            summa_deflate__bw_put(bw, lit_codes[lc], lit_lens[lc]);
            summa_deflate__bw_put(bw, ex, eb);

            unsigned dc = summa_deflate__dist_code(t.dist, &ex, &eb);
            summa_deflate__bw_put(bw, dist_codes[dc], dist_lens[dc]);
            summa_deflate__bw_put(bw, ex, eb);
        }
    }
    summa_deflate__bw_put(bw, lit_codes[256], lit_lens[256]);
}

static SummaDeflateError
summa_deflate__compress_into(const uint8_t* src, size_t src_len, int level, SummaDeflate__Buf* out) {
    if (level == SUMMA_DEFLATE_LEVEL_DEFAULT) {
        level = SUMMA_DEFLATE_LEVEL_BALANCED;
    }
    if (level < 0 || level > 9) {
        return SUMMA_DEFLATE_ERR_INVALID_ARG;
    }

    if (level == 0) {
        size_t pos = 0u;
        do {
            size_t chunk = src_len - pos;
            if (chunk > 65535u) {
                chunk = 65535u;
            }
            bool    fin    = (pos + chunk == src_len);
            uint8_t hdr[5] = {(uint8_t)(fin ? 1u : 0u), 0u, 0u, 0u, 0u};
            summa_deflate__w16le(hdr + 1u, (uint16_t)chunk);
            summa_deflate__w16le(hdr + 3u, (uint16_t)(~chunk));
            if (!summa_deflate__buf_append(out, hdr, 5u) ||
                (chunk > 0u && !summa_deflate__buf_append(out, src + pos, chunk))) {
                return out->err ? out->err : SUMMA_DEFLATE_ERR_NOMEM;
            }
            pos += chunk;
        } while (pos < src_len);
        return SUMMA_DEFLATE_OK;
    }

    SummaDeflate__BitWriter bw = {.buf = out};
    if (src_len == 0u) {
        /* Empty fixed block: BFINAL=1, BTYPE=01, EOB(7 zero bits) -> 0x03 0x00 */
        summa_deflate__bw_put(&bw, 1u, 1u);
        summa_deflate__bw_put(&bw, 1u, 2u);
        summa_deflate__bw_put(&bw, 0u, 7u);
        summa_deflate__bw_flush_byte(&bw);
        return bw.oom ? (out->err ? out->err : SUMMA_DEFLATE_ERR_NOMEM) : SUMMA_DEFLATE_OK;
    }

    SummaDeflate__CompWorkspace* ws = malloc(sizeof(*ws));
    if (!ws) {
        return SUMMA_DEFLATE_ERR_NOMEM;
    }
    for (size_t i = 0u; i < SUMMA_DEFLATE__HASH_SIZE; i++) {
        ws->head[i] = -1;
    }

    SummaDeflate__LevelCfg cfg         = summa_deflate__level_cfg(level);
    size_t                 pos         = 0u;
    size_t                 block_start = 0u;
    size_t                 tok_len     = 0u;

    while (pos < src_len && !bw.oom) {
        size_t match_dist = 0u;
        size_t match_len  = 0u;
        if (pos + 2u < src_len) {
            match_len = summa_deflate__find_match(ws, src, src_len, pos, cfg.max_chain, cfg.nice_len, &match_dist);
            if (pos + 2u < src_len) {
                summa_deflate__insert_hash(ws, src, pos);
            }
        }

        if (match_len >= 3u && cfg.lazy && match_len < cfg.good_len && pos + 3u < src_len) {
            size_t next_dist = 0u;
            size_t next_len =
                summa_deflate__find_match(ws, src, src_len, pos + 1u, cfg.max_chain >> 2u, cfg.nice_len, &next_dist);
            if (next_len > match_len) {
                match_len = 0u;
            }
        }

        size_t advance = match_len >= 3u ? match_len : 1u;
        if (tok_len >= SUMMA_DEFLATE__BLOCK_MAX_TOKENS ||
            (pos - block_start) + advance > SUMMA_DEFLATE__BLOCK_MAX_SRC) {
            summa_deflate__emit_block(&bw, src + block_start, pos - block_start, ws->tokens, tok_len, false);
            block_start = pos;
            tok_len     = 0u;
            if (bw.oom) {
                break;
            }
        }

        if (match_len >= 3u) {
            ws->tokens[tok_len++] = (SummaDeflate__Token){
                .val  = (uint16_t)(match_len - 3u),
                .dist = (uint16_t)match_dist,
            };
            for (size_t k = 1u; k < match_len; k++) {
                if (pos + k + 2u < src_len) {
                    summa_deflate__insert_hash(ws, src, pos + k);
                }
            }
            pos += match_len;
        } else {
            ws->tokens[tok_len++] = (SummaDeflate__Token){.val = src[pos], .dist = 0u};
            pos++;
        }
    }

    if (!bw.oom) {
        summa_deflate__emit_block(&bw, src + block_start, pos - block_start, ws->tokens, tok_len, true);
        summa_deflate__bw_flush_byte(&bw);
    }

    free(ws);
    if (bw.oom) {
        return out->err ? out->err : SUMMA_DEFLATE_ERR_NOMEM;
    }
    return SUMMA_DEFLATE_OK;
}

/* ── Public Raw DEFLATE API ───────────────────────────────────────────────── */

SummaDeflateResult
summa_deflate_compress(const uint8_t* src, size_t src_len, const SummaDeflateCompressOptions* opts) {
    if (!src && src_len > 0u) {
        return (SummaDeflateResult){.error = SUMMA_DEFLATE_ERR_INVALID_ARG};
    }
    int level = opts ? opts->level : SUMMA_DEFLATE_LEVEL_BALANCED;
    if (level == SUMMA_DEFLATE_LEVEL_DEFAULT) {
        level = SUMMA_DEFLATE_LEVEL_BALANCED;
    }
    if (level < 0 || level > 9) {
        return (SummaDeflateResult){.error = SUMMA_DEFLATE_ERR_INVALID_ARG};
    }

    SummaDeflate__Buf out = {.max_bytes = SIZE_MAX - 1u};
    SummaDeflateError err = summa_deflate__compress_into(src, src_len, level, &out);
    if (err != SUMMA_DEFLATE_OK) {
        return summa_deflate__finish_err(&out, err, 0u);
    }
    return summa_deflate__finish_ok(&out, src_len);
}

SummaDeflateResult
summa_deflate_decompress(const uint8_t* src, size_t src_len, const SummaDeflateDecompressOptions* opts) {
    if (!src) {
        return (SummaDeflateResult){
            .error = src_len == 0u ? SUMMA_DEFLATE_ERR_TRUNCATED : SUMMA_DEFLATE_ERR_INVALID_ARG,
        };
    }
    size_t max_out = (opts && opts->max_output_bytes > 0u) ? opts->max_output_bytes : SUMMA_DEFLATE_DEFAULT_MAX_OUTPUT;
    bool   reject_trailing = opts ? opts->reject_trailing : false;

    SummaDeflate__Buf out      = {.max_bytes = max_out};
    size_t            consumed = 0u;
    SummaDeflateError err      = summa_deflate__inflate_stream(src, src_len, &out, 0u, &consumed);
    if (err != SUMMA_DEFLATE_OK) {
        return summa_deflate__finish_err(&out, err, consumed);
    }
    if (reject_trailing && consumed < src_len) {
        return summa_deflate__finish_err(&out, SUMMA_DEFLATE_ERR_TRAILING_DATA, consumed);
    }
    return summa_deflate__finish_ok(&out, consumed);
}

/* ── Public RFC 1950 zlib API ─────────────────────────────────────────────── */

SummaDeflateResult summa_zlib_compress(const uint8_t* src, size_t src_len, const SummaDeflateCompressOptions* opts) {
    if (!src && src_len > 0u) {
        return (SummaDeflateResult){.error = SUMMA_DEFLATE_ERR_INVALID_ARG};
    }
    int level = opts ? opts->level : SUMMA_DEFLATE_LEVEL_BALANCED;
    if (level == SUMMA_DEFLATE_LEVEL_DEFAULT) {
        level = SUMMA_DEFLATE_LEVEL_BALANCED;
    }
    if (level < 0 || level > 9) {
        return (SummaDeflateResult){.error = SUMMA_DEFLATE_ERR_INVALID_ARG};
    }

    uint8_t cmf    = 0x78u; /* CM=8 (DEFLATE), CINFO=7 (32 KiB window) */
    uint8_t flevel = 2u;
    if (level <= 1) {
        flevel = 0u;
    } else if (level <= 5) {
        flevel = 1u;
    } else if (level >= 7) {
        flevel = 3u;
    }
    uint8_t  flg   = (uint8_t)(flevel << 6u);
    uint16_t check = (uint16_t)(((uint16_t)cmf << 8u) | flg);
    flg            = (uint8_t)(flg + (31u - (check % 31u)));
    uint8_t hdr[2] = {cmf, flg};

    SummaDeflate__Buf out = {.max_bytes = SIZE_MAX - 1u};
    if (!summa_deflate__buf_append(&out, hdr, 2u)) {
        return summa_deflate__finish_err(&out, out.err ? out.err : SUMMA_DEFLATE_ERR_NOMEM, 0u);
    }

    SummaDeflateError err = summa_deflate__compress_into(src, src_len, level, &out);
    if (err != SUMMA_DEFLATE_OK) {
        return summa_deflate__finish_err(&out, err, 0u);
    }

    uint32_t adler      = summa_deflate_adler32(SUMMA_DEFLATE_ADLER32_INIT, src, src_len);
    uint8_t  trailer[4] = {0};
    summa_deflate__w32be(trailer, adler);
    if (!summa_deflate__buf_append(&out, trailer, 4u)) {
        return summa_deflate__finish_err(&out, out.err ? out.err : SUMMA_DEFLATE_ERR_NOMEM, 0u);
    }
    return summa_deflate__finish_ok(&out, src_len);
}

SummaDeflateResult
summa_zlib_decompress(const uint8_t* src, size_t src_len, const SummaDeflateDecompressOptions* opts) {
    if (!src) {
        return (SummaDeflateResult){
            .error = src_len == 0u ? SUMMA_DEFLATE_ERR_TRUNCATED : SUMMA_DEFLATE_ERR_INVALID_ARG,
        };
    }
    if (src_len < 2u) {
        return (SummaDeflateResult){.error = SUMMA_DEFLATE_ERR_TRUNCATED};
    }
    uint8_t cmf = src[0];
    uint8_t flg = src[1];
    if ((cmf & 0x0Fu) != 8u || (cmf >> 4u) > 7u || (((uint16_t)cmf * 256u + flg) % 31u) != 0u || (flg & 0x20u) != 0u) {
        return (SummaDeflateResult){.error = SUMMA_DEFLATE_ERR_CORRUPT};
    }

    size_t max_out = (opts && opts->max_output_bytes > 0u) ? opts->max_output_bytes : SUMMA_DEFLATE_DEFAULT_MAX_OUTPUT;
    bool   reject_trailing = opts ? opts->reject_trailing : false;

    SummaDeflate__Buf out          = {.max_bytes = max_out};
    size_t            def_consumed = 0u;
    SummaDeflateError err          = summa_deflate__inflate_stream(src + 2u, src_len - 2u, &out, 0u, &def_consumed);
    if (err != SUMMA_DEFLATE_OK) {
        return summa_deflate__finish_err(&out, err, 2u + def_consumed);
    }

    size_t end_pos = 2u + def_consumed;
    if (src_len - end_pos < 4u) {
        return summa_deflate__finish_err(&out, SUMMA_DEFLATE_ERR_TRUNCATED, end_pos);
    }

    uint32_t expected_adler = summa_deflate__r32be(src + end_pos);
    uint32_t actual_adler   = summa_deflate_adler32(SUMMA_DEFLATE_ADLER32_INIT, out.data, out.len);
    end_pos += 4u;
    if (actual_adler != expected_adler) {
        return summa_deflate__finish_err(&out, SUMMA_DEFLATE_ERR_CHECKSUM, end_pos);
    }
    if (reject_trailing && end_pos < src_len) {
        return summa_deflate__finish_err(&out, SUMMA_DEFLATE_ERR_TRAILING_DATA, end_pos);
    }
    return summa_deflate__finish_ok(&out, end_pos);
}

/* ── Public RFC 1952 gzip API ─────────────────────────────────────────────── */

SummaDeflateResult summa_gzip_compress_ex(const uint8_t*                     src,
                                          size_t                             src_len,
                                          const SummaDeflateCompressOptions* opts,
                                          const SummaGzipHeader*             hdr) {
    if (!src && src_len > 0u) {
        return (SummaDeflateResult){.error = SUMMA_DEFLATE_ERR_INVALID_ARG};
    }
    int level = opts ? opts->level : SUMMA_DEFLATE_LEVEL_BALANCED;
    if (level == SUMMA_DEFLATE_LEVEL_DEFAULT) {
        level = SUMMA_DEFLATE_LEVEL_BALANCED;
    }
    if (level < 0 || level > 9) {
        return (SummaDeflateResult){.error = SUMMA_DEFLATE_ERR_INVALID_ARG};
    }

    uint8_t flg = 0u;
    if (hdr) {
        if (hdr->include_hcrc) {
            flg |= 0x02u;
        }
        if (hdr->filename) {
            flg |= 0x08u;
        }
        if (hdr->comment) {
            flg |= 0x10u;
        }
    }
    uint8_t xfl = 0u;
    if (level == 1) {
        xfl = 4u;
    } else if (level >= 7) {
        xfl = 2u;
    }

    uint8_t ghdr[10] = {0x1Fu, 0x8Bu, 0x08u, flg, 0u, 0u, 0u, 0u, xfl, hdr ? hdr->os : 255u};
    summa_deflate__w32le(ghdr + 4u, hdr ? hdr->mtime : 0u);

    SummaDeflate__Buf out = {.max_bytes = SIZE_MAX - 1u};
    if (!summa_deflate__buf_append(&out, ghdr, sizeof(ghdr))) {
        return summa_deflate__finish_err(&out, out.err ? out.err : SUMMA_DEFLATE_ERR_NOMEM, 0u);
    }
    if (hdr && hdr->filename) {
        size_t flen = strlen(hdr->filename) + 1u;
        if (!summa_deflate__buf_append(&out, (const uint8_t*)hdr->filename, flen)) {
            return summa_deflate__finish_err(&out, out.err ? out.err : SUMMA_DEFLATE_ERR_NOMEM, 0u);
        }
    }
    if (hdr && hdr->comment) {
        size_t clen = strlen(hdr->comment) + 1u;
        if (!summa_deflate__buf_append(&out, (const uint8_t*)hdr->comment, clen)) {
            return summa_deflate__finish_err(&out, out.err ? out.err : SUMMA_DEFLATE_ERR_NOMEM, 0u);
        }
    }
    if (hdr && hdr->include_hcrc) {
        uint32_t hcrc     = summa_deflate_crc32(0u, out.data, out.len);
        uint8_t  hcrc2[2] = {0};
        summa_deflate__w16le(hcrc2, (uint16_t)(hcrc & 0xFFFFu));
        if (!summa_deflate__buf_append(&out, hcrc2, 2u)) {
            return summa_deflate__finish_err(&out, out.err ? out.err : SUMMA_DEFLATE_ERR_NOMEM, 0u);
        }
    }

    SummaDeflateError err = summa_deflate__compress_into(src, src_len, level, &out);
    if (err != SUMMA_DEFLATE_OK) {
        return summa_deflate__finish_err(&out, err, 0u);
    }

    uint32_t crc        = summa_deflate_crc32(0u, src, src_len);
    uint8_t  trailer[8] = {0};
    summa_deflate__w32le(trailer, crc);
    summa_deflate__w32le(trailer + 4u, (uint32_t)src_len);
    if (!summa_deflate__buf_append(&out, trailer, 8u)) {
        return summa_deflate__finish_err(&out, out.err ? out.err : SUMMA_DEFLATE_ERR_NOMEM, 0u);
    }
    return summa_deflate__finish_ok(&out, src_len);
}

SummaDeflateResult summa_gzip_compress(const uint8_t* src, size_t src_len, const SummaDeflateCompressOptions* opts) {
    return summa_gzip_compress_ex(src, src_len, opts, nullptr);
}

SummaDeflateResult
summa_gzip_decompress(const uint8_t* src, size_t src_len, const SummaDeflateDecompressOptions* opts) {
    if (!src) {
        return (SummaDeflateResult){
            .error = src_len == 0u ? SUMMA_DEFLATE_ERR_TRUNCATED : SUMMA_DEFLATE_ERR_INVALID_ARG,
        };
    }
    if (src_len == 0u) {
        return (SummaDeflateResult){.error = SUMMA_DEFLATE_ERR_TRUNCATED};
    }

    size_t max_out = (opts && opts->max_output_bytes > 0u) ? opts->max_output_bytes : SUMMA_DEFLATE_DEFAULT_MAX_OUTPUT;
    bool   reject_trailing = opts ? opts->reject_trailing : false;

    SummaDeflate__Buf out = {.max_bytes = max_out};
    size_t            pos = 0u;

    do {
        size_t member_start = pos;
        if (src_len - pos < 10u) {
            SummaDeflateError hdr_err = (src_len - pos >= 2u && (src[pos] != 0x1Fu || src[pos + 1u] != 0x8Bu))
                                            ? SUMMA_DEFLATE_ERR_CORRUPT
                                            : SUMMA_DEFLATE_ERR_TRUNCATED;
            return summa_deflate__finish_err(&out, hdr_err, pos);
        }
        if (src[pos] != 0x1Fu || src[pos + 1u] != 0x8Bu) {
            return summa_deflate__finish_err(&out, SUMMA_DEFLATE_ERR_CORRUPT, pos);
        }
        uint8_t cm  = src[pos + 2u];
        uint8_t flg = src[pos + 3u];
        if (cm != 8u || (flg & 0xE0u) != 0u) {
            return summa_deflate__finish_err(&out, SUMMA_DEFLATE_ERR_CORRUPT, pos);
        }
        pos += 10u;

        if (flg & 0x04u) { /* FEXTRA */
            if (src_len - pos < 2u) {
                return summa_deflate__finish_err(&out, SUMMA_DEFLATE_ERR_TRUNCATED, pos);
            }
            uint16_t xlen = summa_deflate__r16le(src + pos);
            pos += 2u;
            if (src_len - pos < (size_t)xlen) {
                return summa_deflate__finish_err(&out, SUMMA_DEFLATE_ERR_TRUNCATED, pos);
            }
            pos += xlen;
        }
        if (flg & 0x08u) { /* FNAME */
            while (pos < src_len && src[pos] != 0u) {
                pos++;
            }
            if (pos >= src_len) {
                return summa_deflate__finish_err(&out, SUMMA_DEFLATE_ERR_TRUNCATED, pos);
            }
            pos++;
        }
        if (flg & 0x10u) { /* FCOMMENT */
            while (pos < src_len && src[pos] != 0u) {
                pos++;
            }
            if (pos >= src_len) {
                return summa_deflate__finish_err(&out, SUMMA_DEFLATE_ERR_TRUNCATED, pos);
            }
            pos++;
        }
        if (flg & 0x02u) { /* FHCRC */
            if (src_len - pos < 2u) {
                return summa_deflate__finish_err(&out, SUMMA_DEFLATE_ERR_TRUNCATED, pos);
            }
            uint16_t expected_hcrc = summa_deflate__r16le(src + pos);
            uint16_t actual_hcrc =
                (uint16_t)(summa_deflate_crc32(0u, src + member_start, pos - member_start) & 0xFFFFu);
            pos += 2u;
            if (actual_hcrc != expected_hcrc) {
                return summa_deflate__finish_err(&out, SUMMA_DEFLATE_ERR_CHECKSUM, pos);
            }
        }

        size_t            member_out_start = out.len;
        size_t            def_consumed     = 0u;
        SummaDeflateError err =
            summa_deflate__inflate_stream(src + pos, src_len - pos, &out, member_out_start, &def_consumed);
        pos += def_consumed;
        if (err != SUMMA_DEFLATE_OK) {
            return summa_deflate__finish_err(&out, err, pos);
        }

        if (src_len - pos < 8u) {
            return summa_deflate__finish_err(&out, SUMMA_DEFLATE_ERR_TRUNCATED, pos);
        }
        uint32_t expected_crc   = summa_deflate__r32le(src + pos);
        uint32_t expected_isize = summa_deflate__r32le(src + pos + 4u);
        pos += 8u;

        size_t   member_len = out.len - member_out_start;
        uint32_t actual_crc = summa_deflate_crc32(0u, out.data ? (out.data + member_out_start) : nullptr, member_len);
        if (actual_crc != expected_crc || (uint32_t)member_len != expected_isize) {
            return summa_deflate__finish_err(&out, SUMMA_DEFLATE_ERR_CHECKSUM, pos);
        }
    } while (pos + 2u <= src_len && src[pos] == 0x1Fu && src[pos + 1u] == 0x8Bu);

    if (reject_trailing && pos < src_len) {
        return summa_deflate__finish_err(&out, SUMMA_DEFLATE_ERR_TRAILING_DATA, pos);
    }
    return summa_deflate__finish_ok(&out, pos);
}

#endif /* SUMMA_DEFLATE_IMPLEMENTATION_ONCE */
#endif /* SUMMA_DEFLATE_IMPLEMENTATION */
