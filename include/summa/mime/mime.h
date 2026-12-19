#ifndef SUMMA_MIME_H
#define SUMMA_MIME_H

/*
 * summa/mime/mime.h — MIME registry, sniffer, header parser, QP/RFC 2047 codec, and multipart codec.
 *
 * Includes:
 *   - Extension <-> media type registry (~70 common web/dev/media/archive/font types)
 *   - Magic-byte and UTF-8/text content sniffing
 *   - RFC 2045/9110 media type and Content-Disposition parser/formatter (with RFC 5987 filename*)
 *   - Self-contained Quoted-Printable (standard & Q-mode) and RFC 2047 encoded-word codec
 *   - Binary-safe multipart/form-data & multipart/mixed parser and builder
 *
 * Zero external dependencies. No <math.h> required. C23.
 * Define SUMMA_MIME_IMPLEMENTATION in exactly one translation unit before including.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SUMMA_MIME_MAX_PARTS 4096u
#define SUMMA_MIME_MAX_BOUNDARY 70u

/* ── Status & Buffer ──────────────────────────────────────────────────────── */

typedef enum SummaMimeStatus {
    SUMMA_MIME_OK = 0,
    SUMMA_MIME_ERR_INVALID_ARG,
    SUMMA_MIME_ERR_ALLOC,
    SUMMA_MIME_ERR_SYNTAX,
    SUMMA_MIME_ERR_BOUNDARY,
    SUMMA_MIME_ERR_ENCODING,
    SUMMA_MIME_ERR_LIMIT,
} SummaMimeStatus;

const char* summa_mime_status_str(SummaMimeStatus status);

typedef struct SummaMimeBuffer {
    uint8_t* data;
    size_t   len;
    size_t   cap;
} SummaMimeBuffer;

void summa_mime_buffer_free(SummaMimeBuffer* buf);

/* ── Registry & Sniffing ──────────────────────────────────────────────────── */

const char* summa_mime_from_extension(const char* ext_or_path);
const char* summa_mime_extension_for_type(const char* media_type);
const char* summa_mime_sniff(const uint8_t* data, size_t len);

/* ── Media Type & Content-Disposition ─────────────────────────────────────── */

typedef struct SummaMimeParam {
    char*  name;
    size_t name_len;
    char*  value;
    size_t value_len;
} SummaMimeParam;

typedef struct SummaMimeMediaType {
    char*           type;
    char*           subtype;
    SummaMimeParam* params;
    size_t          param_count;
    size_t          param_cap;
} SummaMimeMediaType;

typedef struct SummaMimeDisposition {
    char*           disposition;
    SummaMimeParam* params;
    size_t          param_count;
    size_t          param_cap;
} SummaMimeDisposition;

SummaMimeStatus summa_mime_parse_media_type(const char* input, size_t len, SummaMimeMediaType* out);
void            summa_mime_media_type_free(SummaMimeMediaType* mt);
const char*     summa_mime_media_type_param(const SummaMimeMediaType* mt, const char* name);
SummaMimeStatus summa_mime_format_media_type(const SummaMimeMediaType* mt, SummaMimeBuffer* out);

SummaMimeStatus summa_mime_parse_disposition(const char* input, size_t len, SummaMimeDisposition* out);
void            summa_mime_disposition_free(SummaMimeDisposition* disp);
const char*     summa_mime_disposition_param(const SummaMimeDisposition* disp, const char* name);
const char*     summa_mime_disposition_filename(const SummaMimeDisposition* disp);

/* ── Quoted-Printable & RFC 2047 Encoded Words ────────────────────────────── */

SummaMimeStatus summa_mime_qp_encode(const uint8_t* data, size_t len, bool header_q_mode, SummaMimeBuffer* out);
SummaMimeStatus summa_mime_qp_decode(const uint8_t* data, size_t len, bool header_q_mode, SummaMimeBuffer* out);
SummaMimeStatus summa_mime_encode_word(const char* text, size_t len, bool use_base64, SummaMimeBuffer* out);
SummaMimeStatus summa_mime_decode_words(const char* header, size_t len, SummaMimeBuffer* out);

/* ── Multipart Parser & Builder ───────────────────────────────────────────── */

typedef struct SummaMimeHeader {
    char* name;
    char* value;
} SummaMimeHeader;

typedef struct SummaMimePart {
    SummaMimeHeader* headers;
    size_t           header_count;
    size_t           header_cap;
    char*            name;
    char*            filename;
    char*            content_type;
    uint8_t*         body;
    size_t           body_len;
} SummaMimePart;

typedef struct SummaMimeMultipart {
    SummaMimePart* parts;
    size_t         count;
    size_t         cap;
} SummaMimeMultipart;

void summa_mime_multipart_init(SummaMimeMultipart* mp);
void summa_mime_multipart_free(SummaMimeMultipart* mp);
SummaMimeStatus
summa_mime_multipart_parse(const uint8_t* body, size_t body_len, const char* boundary, SummaMimeMultipart* out);
const SummaMimePart* summa_mime_multipart_find(const SummaMimeMultipart* mp, const char* name);
const char*          summa_mime_part_header(const SummaMimePart* part, const char* name);
SummaMimeStatus
summa_mime_multipart_add_field(SummaMimeMultipart* mp, const char* name, const char* value, size_t value_len);
SummaMimeStatus summa_mime_multipart_add_file(SummaMimeMultipart* mp,
                                              const char*         name,
                                              const char*         filename,
                                              const char*         content_type,
                                              const uint8_t*      data,
                                              size_t              len);
SummaMimeStatus summa_mime_multipart_add_header(SummaMimePart* part, const char* name, const char* value);
SummaMimeStatus summa_mime_multipart_write(const SummaMimeMultipart* mp, const char* boundary, SummaMimeBuffer* out);

#endif /* SUMMA_MIME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_MIME_IMPLEMENTATION
#ifndef SUMMA_MIME_IMPLEMENTATION_ONCE
#define SUMMA_MIME_IMPLEMENTATION_ONCE

#include <stdlib.h>
#include <string.h>

/* ── Internal Helpers ─────────────────────────────────────────────────────── */

const char* summa_mime_status_str(SummaMimeStatus status) {
    switch (status) {
    case SUMMA_MIME_OK:
        return "ok";
    case SUMMA_MIME_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_MIME_ERR_ALLOC:
        return "out of memory";
    case SUMMA_MIME_ERR_SYNTAX:
        return "syntax error";
    case SUMMA_MIME_ERR_BOUNDARY:
        return "invalid or missing multipart boundary";
    case SUMMA_MIME_ERR_ENCODING:
        return "invalid encoding";
    case SUMMA_MIME_ERR_LIMIT:
        return "limit exceeded";
    }
    return "unknown error";
}

static unsigned char summa_mime__lower(unsigned char c) {
    return (c >= 'A' && c <= 'Z') ? (unsigned char)(c + ('a' - 'A')) : c;
}

static bool summa_mime__is_ws(char c) {
    return c == ' ' || c == '\t';
}

static bool summa_mime__is_tchar(unsigned char c) {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
        return true;
    }
    switch (c) {
    case '!':
    case '#':
    case '$':
    case '%':
    case '&':
    case '\'':
    case '*':
    case '+':
    case '-':
    case '.':
    case '^':
    case '_':
    case '`':
    case '|':
    case '~':
        return true;
    default:
        return false;
    }
}

static bool summa_mime__ci_eq_n(const char* a, size_t alen, const char* b, size_t blen) {
    if (alen != blen) {
        return false;
    }
    for (size_t i = 0u; i < alen; ++i) {
        if (summa_mime__lower((unsigned char)a[i]) != summa_mime__lower((unsigned char)b[i])) {
            return false;
        }
    }
    return true;
}

static bool summa_mime__ci_prefix(const uint8_t* data, size_t len, const char* prefix) {
    size_t plen = strlen(prefix);
    if (len < plen) {
        return false;
    }
    for (size_t i = 0u; i < plen; ++i) {
        if (summa_mime__lower(data[i]) != summa_mime__lower((unsigned char)prefix[i])) {
            return false;
        }
    }
    return true;
}

static int summa_mime__hex_val(unsigned char c) {
    if (c >= '0' && c <= '9') {
        return (int)(c - '0');
    }
    if (c >= 'a' && c <= 'f') {
        return 10 + (int)(c - 'a');
    }
    if (c >= 'A' && c <= 'F') {
        return 10 + (int)(c - 'A');
    }
    return -1;
}

static char* summa_mime__dup_n(const char* s, size_t len, bool lowercase) {
    char* copy = (char*)malloc(len + 1u);
    if (!copy) {
        return nullptr;
    }
    for (size_t i = 0u; i < len; ++i) {
        copy[i] = lowercase ? (char)summa_mime__lower((unsigned char)s[i]) : s[i];
    }
    copy[len] = '\0';
    return copy;
}

static bool summa_mime__has_crlf_or_nul(const char* s, size_t len) {
    for (size_t i = 0u; i < len; ++i) {
        if (s[i] == '\r' || s[i] == '\n' || s[i] == '\0') {
            return true;
        }
    }
    return false;
}

static bool summa_mime__buf_reserve(SummaMimeBuffer* buf, size_t extra) {
    if (extra > SIZE_MAX - buf->len - 1u) {
        return false;
    }
    size_t needed = buf->len + extra + 1u;
    if (needed <= buf->cap) {
        return true;
    }
    size_t new_cap = buf->cap == 0u ? 64u : buf->cap;
    while (new_cap < needed) {
        if (new_cap > SIZE_MAX / 2u) {
            new_cap = needed;
            break;
        }
        new_cap *= 2u;
    }
    uint8_t* grown = (uint8_t*)realloc(buf->data, new_cap);
    if (!grown) {
        return false;
    }
    buf->data = grown;
    buf->cap  = new_cap;
    return true;
}

static bool summa_mime__buf_push_b(SummaMimeBuffer* buf, uint8_t b) {
    if (!summa_mime__buf_reserve(buf, 1u)) {
        return false;
    }
    buf->data[buf->len++] = b;
    buf->data[buf->len]   = 0u;
    return true;
}

static bool summa_mime__buf_push_n(SummaMimeBuffer* buf, const void* data, size_t len) {
    if (!summa_mime__buf_reserve(buf, len)) {
        return false;
    }
    if (len > 0u && data) {
        memcpy(buf->data + buf->len, data, len);
        buf->len += len;
    }
    buf->data[buf->len] = 0u;
    return true;
}

void summa_mime_buffer_free(SummaMimeBuffer* buf) {
    if (!buf) {
        return;
    }
    free(buf->data);
    *buf = (SummaMimeBuffer){0};
}

/* ── Internal Base64 (for RFC 2047 B-encoding) ────────────────────────────── */

static void summa_mime__b64_encode(const uint8_t* src, size_t len, SummaMimeBuffer* out) {
    static const char TBL[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (size_t i = 0u; i < len; i += 3u) {
        uint32_t v = ((uint32_t)src[i]) << 16u;
        if (i + 1u < len) {
            v |= ((uint32_t)src[i + 1u]) << 8u;
        }
        if (i + 2u < len) {
            v |= (uint32_t)src[i + 2u];
        }
        char quad[4];
        quad[0] = TBL[(v >> 18u) & 63u];
        quad[1] = TBL[(v >> 12u) & 63u];
        quad[2] = (i + 1u < len) ? TBL[(v >> 6u) & 63u] : '=';
        quad[3] = (i + 2u < len) ? TBL[v & 63u] : '=';
        (void)summa_mime__buf_push_n(out, quad, 4u);
    }
}

static int summa_mime__b64_val(unsigned char c) {
    if (c >= 'A' && c <= 'Z') {
        return (int)(c - 'A');
    }
    if (c >= 'a' && c <= 'z') {
        return 26 + (int)(c - 'a');
    }
    if (c >= '0' && c <= '9') {
        return 52 + (int)(c - '0');
    }
    if (c == '+') {
        return 62;
    }
    if (c == '/') {
        return 63;
    }
    return -1;
}

static SummaMimeStatus summa_mime__b64_decode(const char* src, size_t len, SummaMimeBuffer* out) {
    if (len % 4u != 0u) {
        return SUMMA_MIME_ERR_ENCODING;
    }
    for (size_t i = 0u; i < len; i += 4u) {
        int c0 = summa_mime__b64_val((unsigned char)src[i]);
        int c1 = summa_mime__b64_val((unsigned char)src[i + 1u]);
        if (c0 < 0 || c1 < 0) {
            return SUMMA_MIME_ERR_ENCODING;
        }
        bool pad2 = (src[i + 2u] == '=');
        bool pad3 = (src[i + 3u] == '=');
        if (pad2 && !pad3) {
            return SUMMA_MIME_ERR_ENCODING;
        }
        if ((pad2 || pad3) && i + 4u != len) {
            return SUMMA_MIME_ERR_ENCODING;
        }
        int c2 = pad2 ? 0 : summa_mime__b64_val((unsigned char)src[i + 2u]);
        int c3 = pad3 ? 0 : summa_mime__b64_val((unsigned char)src[i + 3u]);
        if (c2 < 0 || c3 < 0) {
            return SUMMA_MIME_ERR_ENCODING;
        }
        uint32_t v = ((uint32_t)c0 << 18u) | ((uint32_t)c1 << 12u) | ((uint32_t)c2 << 6u) | (uint32_t)c3;
        if (!summa_mime__buf_push_b(out, (uint8_t)((v >> 16u) & 0xffu))) {
            return SUMMA_MIME_ERR_ALLOC;
        }
        if (!pad2 && !summa_mime__buf_push_b(out, (uint8_t)((v >> 8u) & 0xffu))) {
            return SUMMA_MIME_ERR_ALLOC;
        }
        if (!pad3 && !summa_mime__buf_push_b(out, (uint8_t)(v & 0xffu))) {
            return SUMMA_MIME_ERR_ALLOC;
        }
    }
    return SUMMA_MIME_OK;
}

/* ── Registry & Magic-Byte Sniffing ───────────────────────────────────────── */

typedef struct SummaMimeEntry {
    const char* ext;
    const char* type;
} SummaMimeEntry;

static const SummaMimeEntry SUMMA_MIME__REGISTRY[] = {
    {"html", "text/html"},
    {"htm", "text/html"},
    {"css", "text/css"},
    {"js", "text/javascript"},
    {"mjs", "text/javascript"},
    {"json", "application/json"},
    {"xml", "application/xml"},
    {"txt", "text/plain"},
    {"md", "text/markdown"},
    {"csv", "text/csv"},
    {"tsv", "text/tab-separated-values"},
    {"yaml", "application/yaml"},
    {"yml", "application/yaml"},
    {"toml", "application/toml"},
    {"ini", "text/plain"},
    {"c", "text/x-c"},
    {"h", "text/x-c"},
    {"cpp", "text/x-c++"},
    {"py", "text/x-python"},
    {"rs", "text/x-rust"},
    {"go", "text/x-go"},
    {"scm", "text/x-scheme"},
    {"sld", "text/x-scheme"},
    {"sh", "application/x-sh"},
    {"sql", "application/sql"},
    {"png", "image/png"},
    {"jpg", "image/jpeg"},
    {"jpeg", "image/jpeg"},
    {"gif", "image/gif"},
    {"webp", "image/webp"},
    {"svg", "image/svg+xml"},
    {"ico", "image/x-icon"},
    {"bmp", "image/bmp"},
    {"tif", "image/tiff"},
    {"tiff", "image/tiff"},
    {"avif", "image/avif"},
    {"qoi", "image/x-qoi"},
    {"tga", "image/x-tga"},
    {"mp3", "audio/mpeg"},
    {"wav", "audio/wav"},
    {"ogg", "audio/ogg"},
    {"flac", "audio/flac"},
    {"m4a", "audio/mp4"},
    {"aac", "audio/aac"},
    {"opus", "audio/opus"},
    {"mp4", "video/mp4"},
    {"webm", "video/webm"},
    {"mov", "video/quicktime"},
    {"avi", "video/x-msvideo"},
    {"mkv", "video/x-matroska"},
    {"pdf", "application/pdf"},
    {"zip", "application/zip"},
    {"gz", "application/gzip"},
    {"tar", "application/x-tar"},
    {"bz2", "application/x-bzip2"},
    {"xz", "application/x-xz"},
    {"zst", "application/zstd"},
    {"7z", "application/x-7z-compressed"},
    {"wasm", "application/wasm"},
    {"ttf", "font/ttf"},
    {"otf", "font/otf"},
    {"woff", "font/woff"},
    {"woff2", "font/woff2"},
    {"cbor", "application/cbor"},
    {"bin", "application/octet-stream"},
    {"exe", "application/octet-stream"},
    {"gltf", "model/gltf+json"},
    {"glb", "model/gltf-binary"},
    {"obj", "model/obj"},
    {"rtf", "application/rtf"},
};

const char* summa_mime_from_extension(const char* ext_or_path) {
    if (!ext_or_path || ext_or_path[0] == '\0') {
        return "application/octet-stream";
    }
    const char* base = ext_or_path;
    for (const char* p = ext_or_path; *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') {
            base = p + 1;
        }
    }
    const char* dot = strrchr(base, '.');
    const char* ext = nullptr;
    if (dot) {
        ext = dot + 1;
    } else if (base == ext_or_path) {
        ext = ext_or_path;
    } else {
        return "application/octet-stream";
    }
    size_t ext_len = strlen(ext);
    if (ext_len == 0u) {
        return "application/octet-stream";
    }
    for (size_t i = 0u; i < sizeof(SUMMA_MIME__REGISTRY) / sizeof(SUMMA_MIME__REGISTRY[0]); ++i) {
        if (summa_mime__ci_eq_n(ext, ext_len, SUMMA_MIME__REGISTRY[i].ext, strlen(SUMMA_MIME__REGISTRY[i].ext))) {
            return SUMMA_MIME__REGISTRY[i].type;
        }
    }
    return "application/octet-stream";
}

const char* summa_mime_extension_for_type(const char* media_type) {
    if (!media_type) {
        return nullptr;
    }
    while (*media_type && summa_mime__is_ws(*media_type)) {
        media_type += 1;
    }
    size_t len = 0u;
    while (media_type[len] && media_type[len] != ';' && !summa_mime__is_ws(media_type[len])) {
        len += 1u;
    }
    if (len == 0u) {
        return nullptr;
    }
    for (size_t i = 0u; i < sizeof(SUMMA_MIME__REGISTRY) / sizeof(SUMMA_MIME__REGISTRY[0]); ++i) {
        if (summa_mime__ci_eq_n(media_type, len, SUMMA_MIME__REGISTRY[i].type, strlen(SUMMA_MIME__REGISTRY[i].type))) {
            return SUMMA_MIME__REGISTRY[i].ext;
        }
    }
    return nullptr;
}

static bool summa_mime__is_valid_text_utf8(const uint8_t* data, size_t len) {
    size_t i = 0u;
    while (i < len) {
        uint8_t b = data[i];
        if (b < 0x80u) {
            if (b == 0u || (b < 0x20u && b != '\t' && b != '\n' && b != '\r' && b != '\f')) {
                return false;
            }
            i += 1u;
        } else if ((b & 0xe0u) == 0xc0u) {
            if (i + 1u >= len || (data[i + 1u] & 0xc0u) != 0x80u || b < 0xc2u) {
                return false;
            }
            i += 2u;
        } else if ((b & 0xf0u) == 0xe0u) {
            if (i + 2u >= len || (data[i + 1u] & 0xc0u) != 0x80u || (data[i + 2u] & 0xc0u) != 0x80u) {
                return false;
            }
            i += 3u;
        } else if ((b & 0xf8u) == 0xf0u) {
            if (i + 3u >= len || (data[i + 1u] & 0xc0u) != 0x80u || (data[i + 2u] & 0xc0u) != 0x80u ||
                (data[i + 3u] & 0xc0u) != 0x80u || b > 0xf4u) {
                return false;
            }
            i += 4u;
        } else {
            return false;
        }
    }
    return true;
}

const char* summa_mime_sniff(const uint8_t* data, size_t len) {
    if (!data || len == 0u) {
        return "application/octet-stream";
    }
    static const uint8_t PNG_SIG[8] = {0x89u, 'P', 'N', 'G', 0x0du, 0x0au, 0x1au, 0x0au};
    if (len >= 8u && memcmp(data, PNG_SIG, 8u) == 0) {
        return "image/png";
    }
    if (len >= 3u && data[0] == 0xffu && data[1] == 0xd8u && data[2] == 0xffu) {
        return "image/jpeg";
    }
    if (len >= 6u && (memcmp(data, "GIF87a", 6u) == 0 || memcmp(data, "GIF89a", 6u) == 0)) {
        return "image/gif";
    }
    if (len >= 12u && memcmp(data, "RIFF", 4u) == 0 && memcmp(data + 8u, "WEBP", 4u) == 0) {
        return "image/webp";
    }
    if (len >= 12u && memcmp(data, "RIFF", 4u) == 0 && memcmp(data + 8u, "WAVE", 4u) == 0) {
        return "audio/wav";
    }
    if (len >= 4u && memcmp(data, "qoif", 4u) == 0) {
        return "image/x-qoi";
    }
    if (len >= 5u && memcmp(data, "%PDF-", 5u) == 0) {
        return "application/pdf";
    }
    if (len >= 4u && data[0] == 'P' && data[1] == 'K' && data[2] == 0x03u && data[3] == 0x04u) {
        return "application/zip";
    }
    if (len >= 2u && data[0] == 0x1fu && data[1] == 0x8bu) {
        return "application/gzip";
    }
    if (len >= 4u && data[0] == 0x00u && data[1] == 'a' && data[2] == 's' && data[3] == 'm') {
        return "application/wasm";
    }
    if (len >= 4u && memcmp(data, "OggS", 4u) == 0) {
        return "audio/ogg";
    }
    if (len >= 4u && memcmp(data, "fLaC", 4u) == 0) {
        return "audio/flac";
    }
    if (len >= 3u && memcmp(data, "ID3", 3u) == 0) {
        return "audio/mpeg";
    }
    if (len >= 4u && data[0] == 0x00u && data[1] == 0x01u && data[2] == 0x00u && data[3] == 0x00u) {
        return "font/ttf";
    }
    if (len >= 4u && memcmp(data, "OTTO", 4u) == 0) {
        return "font/otf";
    }
    if (len >= 4u && memcmp(data, "wOFF", 4u) == 0) {
        return "font/woff";
    }
    if (len >= 4u && memcmp(data, "wOF2", 4u) == 0) {
        return "font/woff2";
    }
    if (len >= 2u && data[0] == 'B' && data[1] == 'M') {
        return "image/bmp";
    }

    size_t start = 0u;
    if (len >= 3u && data[0] == 0xefu && data[1] == 0xbbu && data[2] == 0xbfu) {
        start = 3u;
    }
    while (start < len && (data[start] == ' ' || data[start] == '\t' || data[start] == '\r' || data[start] == '\n')) {
        start += 1u;
    }
    const uint8_t* t    = data + start;
    size_t         tlen = len - start;
    if (summa_mime__ci_prefix(t, tlen, "<!doctype html") || summa_mime__ci_prefix(t, tlen, "<html")) {
        return "text/html; charset=utf-8";
    }
    if (summa_mime__ci_prefix(t, tlen, "<svg")) {
        return "image/svg+xml";
    }
    if (summa_mime__ci_prefix(t, tlen, "<?xml")) {
        size_t scan = tlen < 512u ? tlen : 512u;
        for (size_t i = 0u; i + 4u <= scan; ++i) {
            if (summa_mime__ci_prefix(t + i, scan - i, "<svg")) {
                return "image/svg+xml";
            }
        }
        return "application/xml";
    }
    if (!summa_mime__is_valid_text_utf8(data, len)) {
        return "application/octet-stream";
    }
    if (tlen > 0u && (t[0] == '{' || t[0] == '[')) {
        return "application/json";
    }
    return "text/plain; charset=utf-8";
}

/* ── Media Type & Disposition Parsing ─────────────────────────────────────── */

static void summa_mime__free_params(SummaMimeParam* params, size_t count) {
    for (size_t i = 0u; i < count; ++i) {
        free(params[i].name);
        free(params[i].value);
    }
    free(params);
}

static SummaMimeStatus summa_mime__add_param(SummaMimeParam** params,
                                             size_t*          count,
                                             size_t*          cap,
                                             const char*      name,
                                             size_t           name_len,
                                             const char*      val,
                                             size_t           val_len) {
    if (*count == *cap) {
        size_t          new_cap = *cap == 0u ? 4u : *cap * 2u;
        SummaMimeParam* grown   = (SummaMimeParam*)realloc(*params, new_cap * sizeof(SummaMimeParam));
        if (!grown) {
            return SUMMA_MIME_ERR_ALLOC;
        }
        *params = grown;
        *cap    = new_cap;
    }
    char* nc = summa_mime__dup_n(name, name_len, true);
    char* vc = summa_mime__dup_n(val, val_len, false);
    if (!nc || !vc) {
        free(nc);
        free(vc);
        return SUMMA_MIME_ERR_ALLOC;
    }
    (*params)[(*count)++] = (SummaMimeParam){
        .name      = nc,
        .name_len  = name_len,
        .value     = vc,
        .value_len = val_len,
    };
    return SUMMA_MIME_OK;
}

static SummaMimeStatus summa_mime__decode_ext_value(const char* raw, size_t len, SummaMimeBuffer* out) {
    const char* q1 = (const char*)memchr(raw, '\'', len);
    if (!q1) {
        return SUMMA_MIME_ERR_ENCODING;
    }
    size_t      rem1 = len - (size_t)(q1 - raw) - 1u;
    const char* q2   = (const char*)memchr(q1 + 1, '\'', rem1);
    if (!q2) {
        return SUMMA_MIME_ERR_ENCODING;
    }
    const char* enc     = q2 + 1;
    size_t      enc_len = len - (size_t)(enc - raw);
    for (size_t i = 0u; i < enc_len; ++i) {
        if (enc[i] == '%') {
            if (i + 2u >= enc_len) {
                return SUMMA_MIME_ERR_ENCODING;
            }
            int h1 = summa_mime__hex_val((unsigned char)enc[i + 1u]);
            int h2 = summa_mime__hex_val((unsigned char)enc[i + 2u]);
            if (h1 < 0 || h2 < 0) {
                return SUMMA_MIME_ERR_ENCODING;
            }
            if (!summa_mime__buf_push_b(out, (uint8_t)((h1 << 4) | h2))) {
                return SUMMA_MIME_ERR_ALLOC;
            }
            i += 2u;
        } else {
            if (!summa_mime__buf_push_b(out, (uint8_t)enc[i])) {
                return SUMMA_MIME_ERR_ALLOC;
            }
        }
    }
    return summa_mime__buf_reserve(out, 0u) ? SUMMA_MIME_OK : SUMMA_MIME_ERR_ALLOC;
}

static SummaMimeStatus summa_mime__parse_params(
    const char* input, size_t len, size_t pos, SummaMimeParam** params, size_t* count, size_t* cap) {
    while (pos < len) {
        while (pos < len && summa_mime__is_ws(input[pos])) {
            pos += 1u;
        }
        if (pos >= len) {
            break;
        }
        if (input[pos] != ';') {
            return SUMMA_MIME_ERR_SYNTAX;
        }
        pos += 1u;
        while (pos < len && summa_mime__is_ws(input[pos])) {
            pos += 1u;
        }
        if (pos >= len) {
            break;
        }
        size_t nstart = pos;
        while (pos < len && summa_mime__is_tchar((unsigned char)input[pos])) {
            pos += 1u;
        }
        size_t nlen = pos - nstart;
        if (nlen == 0u) {
            return SUMMA_MIME_ERR_SYNTAX;
        }
        while (pos < len && summa_mime__is_ws(input[pos])) {
            pos += 1u;
        }
        if (pos >= len || input[pos] != '=') {
            return SUMMA_MIME_ERR_SYNTAX;
        }
        pos += 1u;
        while (pos < len && summa_mime__is_ws(input[pos])) {
            pos += 1u;
        }
        SummaMimeBuffer vbuf   = {0};
        bool            quoted = false;
        if (pos < len && input[pos] == '"') {
            quoted = true;
            pos += 1u;
            bool closed = false;
            while (pos < len) {
                char c = input[pos++];
                if (c == '\\') {
                    if (pos >= len) {
                        summa_mime_buffer_free(&vbuf);
                        return SUMMA_MIME_ERR_SYNTAX;
                    }
                    if (!summa_mime__buf_push_b(&vbuf, (uint8_t)input[pos++])) {
                        summa_mime_buffer_free(&vbuf);
                        return SUMMA_MIME_ERR_ALLOC;
                    }
                } else if (c == '"') {
                    closed = true;
                    break;
                } else {
                    if (!summa_mime__buf_push_b(&vbuf, (uint8_t)c)) {
                        summa_mime_buffer_free(&vbuf);
                        return SUMMA_MIME_ERR_ALLOC;
                    }
                }
            }
            if (!closed) {
                summa_mime_buffer_free(&vbuf);
                return SUMMA_MIME_ERR_SYNTAX;
            }
        } else {
            size_t vstart = pos;
            while (pos < len && input[pos] != ';' && !summa_mime__is_ws(input[pos])) {
                pos += 1u;
            }
            size_t vlen = pos - vstart;
            if (vlen == 0u) {
                return SUMMA_MIME_ERR_SYNTAX;
            }
            if (input[nstart + nlen - 1u] == '*') {
                SummaMimeStatus st = summa_mime__decode_ext_value(input + vstart, vlen, &vbuf);
                if (st != SUMMA_MIME_OK) {
                    summa_mime_buffer_free(&vbuf);
                    return st;
                }
            } else {
                if (!summa_mime__buf_push_n(&vbuf, input + vstart, vlen)) {
                    summa_mime_buffer_free(&vbuf);
                    return SUMMA_MIME_ERR_ALLOC;
                }
            }
        }
        (void)quoted;
        SummaMimeStatus st = summa_mime__add_param(
            params, count, cap, input + nstart, nlen, vbuf.data ? (const char*)vbuf.data : "", vbuf.len);
        summa_mime_buffer_free(&vbuf);
        if (st != SUMMA_MIME_OK) {
            return st;
        }
    }
    return SUMMA_MIME_OK;
}

static const char* summa_mime__find_param(const SummaMimeParam* params, size_t count, const char* name) {
    if (!params || !name) {
        return nullptr;
    }
    size_t nlen = strlen(name);
    for (size_t i = 0u; i < count; ++i) {
        if (summa_mime__ci_eq_n(params[i].name, params[i].name_len, name, nlen)) {
            return params[i].value;
        }
    }
    return nullptr;
}

SummaMimeStatus summa_mime_parse_media_type(const char* input, size_t len, SummaMimeMediaType* out) {
    if (!out || (!input && len > 0u)) {
        return SUMMA_MIME_ERR_INVALID_ARG;
    }
    *out       = (SummaMimeMediaType){0};
    size_t pos = 0u;
    while (pos < len && summa_mime__is_ws(input[pos])) {
        pos += 1u;
    }
    size_t tstart = pos;
    while (pos < len && summa_mime__is_tchar((unsigned char)input[pos])) {
        pos += 1u;
    }
    size_t tlen = pos - tstart;
    if (tlen == 0u || pos >= len || input[pos] != '/') {
        return SUMMA_MIME_ERR_SYNTAX;
    }
    pos += 1u;
    size_t sstart = pos;
    while (pos < len && summa_mime__is_tchar((unsigned char)input[pos])) {
        pos += 1u;
    }
    size_t slen = pos - sstart;
    if (slen == 0u) {
        return SUMMA_MIME_ERR_SYNTAX;
    }
    out->type    = summa_mime__dup_n(input + tstart, tlen, true);
    out->subtype = summa_mime__dup_n(input + sstart, slen, true);
    if (!out->type || !out->subtype) {
        summa_mime_media_type_free(out);
        return SUMMA_MIME_ERR_ALLOC;
    }
    SummaMimeStatus st = summa_mime__parse_params(input, len, pos, &out->params, &out->param_count, &out->param_cap);
    if (st != SUMMA_MIME_OK) {
        summa_mime_media_type_free(out);
        return st;
    }
    return SUMMA_MIME_OK;
}

void summa_mime_media_type_free(SummaMimeMediaType* mt) {
    if (!mt) {
        return;
    }
    free(mt->type);
    free(mt->subtype);
    summa_mime__free_params(mt->params, mt->param_count);
    *mt = (SummaMimeMediaType){0};
}

const char* summa_mime_media_type_param(const SummaMimeMediaType* mt, const char* name) {
    return mt ? summa_mime__find_param(mt->params, mt->param_count, name) : nullptr;
}

static bool summa_mime__needs_param_quote(const char* val, size_t len) {
    if (len == 0u) {
        return true;
    }
    for (size_t i = 0u; i < len; ++i) {
        if (!summa_mime__is_tchar((unsigned char)val[i])) {
            return true;
        }
    }
    return false;
}

SummaMimeStatus summa_mime_format_media_type(const SummaMimeMediaType* mt, SummaMimeBuffer* out) {
    if (!mt || !mt->type || !mt->subtype || !out) {
        return SUMMA_MIME_ERR_INVALID_ARG;
    }
    *out = (SummaMimeBuffer){0};
    if (!summa_mime__buf_push_n(out, mt->type, strlen(mt->type)) || !summa_mime__buf_push_b(out, '/') ||
        !summa_mime__buf_push_n(out, mt->subtype, strlen(mt->subtype))) {
        summa_mime_buffer_free(out);
        return SUMMA_MIME_ERR_ALLOC;
    }
    for (size_t i = 0u; i < mt->param_count; ++i) {
        const SummaMimeParam* p = &mt->params[i];
        if (!summa_mime__buf_push_n(out, "; ", 2u) || !summa_mime__buf_push_n(out, p->name, p->name_len) ||
            !summa_mime__buf_push_b(out, '=')) {
            summa_mime_buffer_free(out);
            return SUMMA_MIME_ERR_ALLOC;
        }
        if (summa_mime__needs_param_quote(p->value, p->value_len)) {
            if (!summa_mime__buf_push_b(out, '"')) {
                summa_mime_buffer_free(out);
                return SUMMA_MIME_ERR_ALLOC;
            }
            for (size_t j = 0u; j < p->value_len; ++j) {
                char c = p->value[j];
                if ((c == '"' || c == '\\') && !summa_mime__buf_push_b(out, '\\')) {
                    summa_mime_buffer_free(out);
                    return SUMMA_MIME_ERR_ALLOC;
                }
                if (!summa_mime__buf_push_b(out, (uint8_t)c)) {
                    summa_mime_buffer_free(out);
                    return SUMMA_MIME_ERR_ALLOC;
                }
            }
            if (!summa_mime__buf_push_b(out, '"')) {
                summa_mime_buffer_free(out);
                return SUMMA_MIME_ERR_ALLOC;
            }
        } else if (!summa_mime__buf_push_n(out, p->value, p->value_len)) {
            summa_mime_buffer_free(out);
            return SUMMA_MIME_ERR_ALLOC;
        }
    }
    return SUMMA_MIME_OK;
}

SummaMimeStatus summa_mime_parse_disposition(const char* input, size_t len, SummaMimeDisposition* out) {
    if (!out || (!input && len > 0u)) {
        return SUMMA_MIME_ERR_INVALID_ARG;
    }
    *out       = (SummaMimeDisposition){0};
    size_t pos = 0u;
    while (pos < len && summa_mime__is_ws(input[pos])) {
        pos += 1u;
    }
    size_t dstart = pos;
    while (pos < len && summa_mime__is_tchar((unsigned char)input[pos])) {
        pos += 1u;
    }
    size_t dlen = pos - dstart;
    if (dlen == 0u) {
        return SUMMA_MIME_ERR_SYNTAX;
    }
    out->disposition = summa_mime__dup_n(input + dstart, dlen, true);
    if (!out->disposition) {
        return SUMMA_MIME_ERR_ALLOC;
    }
    SummaMimeStatus st = summa_mime__parse_params(input, len, pos, &out->params, &out->param_count, &out->param_cap);
    if (st != SUMMA_MIME_OK) {
        summa_mime_disposition_free(out);
        return st;
    }
    return SUMMA_MIME_OK;
}

void summa_mime_disposition_free(SummaMimeDisposition* disp) {
    if (!disp) {
        return;
    }
    free(disp->disposition);
    summa_mime__free_params(disp->params, disp->param_count);
    *disp = (SummaMimeDisposition){0};
}

const char* summa_mime_disposition_param(const SummaMimeDisposition* disp, const char* name) {
    return disp ? summa_mime__find_param(disp->params, disp->param_count, name) : nullptr;
}

const char* summa_mime_disposition_filename(const SummaMimeDisposition* disp) {
    if (!disp) {
        return nullptr;
    }
    const char* ext = summa_mime__find_param(disp->params, disp->param_count, "filename*");
    if (ext) {
        return ext;
    }
    return summa_mime__find_param(disp->params, disp->param_count, "filename");
}

/* ── Quoted-Printable & RFC 2047 ──────────────────────────────────────────── */

static bool summa_mime__qp_push_hex(SummaMimeBuffer* out, uint8_t b) {
    static const char HEX[] = "0123456789ABCDEF";
    uint8_t           seq[3];
    seq[0] = '=';
    seq[1] = (uint8_t)HEX[(b >> 4u) & 0x0fu];
    seq[2] = (uint8_t)HEX[b & 0x0fu];
    return summa_mime__buf_push_n(out, seq, 3u);
}

SummaMimeStatus summa_mime_qp_encode(const uint8_t* data, size_t len, bool header_q_mode, SummaMimeBuffer* out) {
    if (!out || (!data && len > 0u)) {
        return SUMMA_MIME_ERR_INVALID_ARG;
    }
    *out = (SummaMimeBuffer){0};
    if (!summa_mime__buf_reserve(out, len)) {
        return SUMMA_MIME_ERR_ALLOC;
    }
    size_t line_len = 0u;
    for (size_t i = 0u; i < len; ++i) {
        uint8_t b = data[i];
        if (header_q_mode) {
            if (b == ' ') {
                if (!summa_mime__buf_push_b(out, '_')) {
                    summa_mime_buffer_free(out);
                    return SUMMA_MIME_ERR_ALLOC;
                }
            } else if (b < 33u || b > 126u || b == '=' || b == '?' || b == '_') {
                if (!summa_mime__qp_push_hex(out, b)) {
                    summa_mime_buffer_free(out);
                    return SUMMA_MIME_ERR_ALLOC;
                }
            } else {
                if (!summa_mime__buf_push_b(out, b)) {
                    summa_mime_buffer_free(out);
                    return SUMMA_MIME_ERR_ALLOC;
                }
            }
            continue;
        }

        if (b == '\r' || b == '\n') {
            if (!summa_mime__buf_push_b(out, b)) {
                summa_mime_buffer_free(out);
                return SUMMA_MIME_ERR_ALLOC;
            }
            line_len = 0u;
            continue;
        }
        bool   at_eol      = (i + 1u == len || data[i + 1u] == '\r' || data[i + 1u] == '\n');
        bool   need_escape = (b == '=' || b > 126u || (b < 32u && b != '\t') || ((b == ' ' || b == '\t') && at_eol));
        size_t chunk       = need_escape ? 3u : 1u;
        if (line_len + chunk > 75u) {
            if (!summa_mime__buf_push_n(out, "=\r\n", 3u)) {
                summa_mime_buffer_free(out);
                return SUMMA_MIME_ERR_ALLOC;
            }
            line_len = 0u;
        }
        bool ok = need_escape ? summa_mime__qp_push_hex(out, b) : summa_mime__buf_push_b(out, b);
        if (!ok) {
            summa_mime_buffer_free(out);
            return SUMMA_MIME_ERR_ALLOC;
        }
        line_len += chunk;
    }
    return SUMMA_MIME_OK;
}

SummaMimeStatus summa_mime_qp_decode(const uint8_t* data, size_t len, bool header_q_mode, SummaMimeBuffer* out) {
    if (!out || (!data && len > 0u)) {
        return SUMMA_MIME_ERR_INVALID_ARG;
    }
    *out = (SummaMimeBuffer){0};
    if (!summa_mime__buf_reserve(out, len)) {
        return SUMMA_MIME_ERR_ALLOC;
    }
    for (size_t i = 0u; i < len; ++i) {
        uint8_t b = data[i];
        if (header_q_mode && b == '_') {
            if (!summa_mime__buf_push_b(out, ' ')) {
                summa_mime_buffer_free(out);
                return SUMMA_MIME_ERR_ALLOC;
            }
            continue;
        }
        if (b == '=') {
            if (i + 1u >= len) {
                summa_mime_buffer_free(out);
                return SUMMA_MIME_ERR_ENCODING;
            }
            if (data[i + 1u] == '\n') {
                i += 1u;
                continue;
            }
            if (data[i + 1u] == '\r' && i + 2u < len && data[i + 2u] == '\n') {
                i += 2u;
                continue;
            }
            if (i + 2u >= len) {
                summa_mime_buffer_free(out);
                return SUMMA_MIME_ERR_ENCODING;
            }
            int h1 = summa_mime__hex_val(data[i + 1u]);
            int h2 = summa_mime__hex_val(data[i + 2u]);
            if (h1 < 0 || h2 < 0) {
                summa_mime_buffer_free(out);
                return SUMMA_MIME_ERR_ENCODING;
            }
            if (!summa_mime__buf_push_b(out, (uint8_t)((h1 << 4) | h2))) {
                summa_mime_buffer_free(out);
                return SUMMA_MIME_ERR_ALLOC;
            }
            i += 2u;
            continue;
        }
        if (!summa_mime__buf_push_b(out, b)) {
            summa_mime_buffer_free(out);
            return SUMMA_MIME_ERR_ALLOC;
        }
    }
    return SUMMA_MIME_OK;
}

static size_t summa_mime__utf8_char_len(const uint8_t* p, size_t rem) {
    if (rem == 0u) {
        return 0u;
    }
    uint8_t b = p[0];
    size_t  n = 1u;
    if ((b & 0xe0u) == 0xc0u) {
        n = 2u;
    } else if ((b & 0xf0u) == 0xe0u) {
        n = 3u;
    } else if ((b & 0xf8u) == 0xf0u) {
        n = 4u;
    }
    return n <= rem ? n : rem;
}

static size_t summa_mime__q_encoded_len(const uint8_t* p, size_t n) {
    size_t total = 0u;
    for (size_t i = 0u; i < n; ++i) {
        uint8_t b = p[i];
        total += (b == ' ' || (b >= 33u && b <= 126u && b != '=' && b != '?' && b != '_')) ? 1u : 3u;
    }
    return total;
}

SummaMimeStatus summa_mime_encode_word(const char* text, size_t len, bool use_base64, SummaMimeBuffer* out) {
    if (!out || (!text && len > 0u)) {
        return SUMMA_MIME_ERR_INVALID_ARG;
    }
    *out = (SummaMimeBuffer){0};
    if (!summa_mime__buf_reserve(out, len)) {
        return SUMMA_MIME_ERR_ALLOC;
    }
    bool plain = true;
    for (size_t i = 0u; i < len; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (c < 0x20u || c > 0x7eu || (c == '=' && i + 1u < len && text[i + 1u] == '?')) {
            plain = false;
            break;
        }
    }
    if (plain) {
        if (!summa_mime__buf_push_n(out, text, len)) {
            summa_mime_buffer_free(out);
            return SUMMA_MIME_ERR_ALLOC;
        }
        return SUMMA_MIME_OK;
    }

    const uint8_t* bytes = (const uint8_t*)text;
    size_t         pos   = 0u;
    bool           first = true;
    while (pos < len) {
        size_t chunk_len = 0u;
        size_t enc_len   = 0u;
        while (pos + chunk_len < len) {
            size_t clen = summa_mime__utf8_char_len(bytes + pos + chunk_len, len - pos - chunk_len);
            if (use_base64) {
                if (chunk_len + clen > 45u) {
                    break;
                }
            } else {
                size_t add = summa_mime__q_encoded_len(bytes + pos + chunk_len, clen);
                if (enc_len + add > 63u) {
                    break;
                }
                enc_len += add;
            }
            chunk_len += clen;
        }
        if (chunk_len == 0u) {
            chunk_len = 1u;
        }
        if (!first && !summa_mime__buf_push_b(out, ' ')) {
            summa_mime_buffer_free(out);
            return SUMMA_MIME_ERR_ALLOC;
        }
        first = false;
        if (!summa_mime__buf_push_n(out, use_base64 ? "=?UTF-8?B?" : "=?UTF-8?Q?", 10u)) {
            summa_mime_buffer_free(out);
            return SUMMA_MIME_ERR_ALLOC;
        }
        if (use_base64) {
            summa_mime__b64_encode(bytes + pos, chunk_len, out);
        } else {
            SummaMimeBuffer qbuf = {0};
            SummaMimeStatus st   = summa_mime_qp_encode(bytes + pos, chunk_len, true, &qbuf);
            if (st != SUMMA_MIME_OK) {
                summa_mime_buffer_free(&qbuf);
                summa_mime_buffer_free(out);
                return st;
            }
            bool ok = summa_mime__buf_push_n(out, qbuf.data, qbuf.len);
            summa_mime_buffer_free(&qbuf);
            if (!ok) {
                summa_mime_buffer_free(out);
                return SUMMA_MIME_ERR_ALLOC;
            }
        }
        if (!summa_mime__buf_push_n(out, "?=", 2u)) {
            summa_mime_buffer_free(out);
            return SUMMA_MIME_ERR_ALLOC;
        }
        pos += chunk_len;
    }
    return SUMMA_MIME_OK;
}

SummaMimeStatus summa_mime_decode_words(const char* header, size_t len, SummaMimeBuffer* out) {
    if (!out || (!header && len > 0u)) {
        return SUMMA_MIME_ERR_INVALID_ARG;
    }
    *out = (SummaMimeBuffer){0};
    if (!summa_mime__buf_reserve(out, len)) {
        return SUMMA_MIME_ERR_ALLOC;
    }

    size_t pos              = 0u;
    bool   prev_was_encoded = false;
    size_t ws_start         = 0u;
    size_t ws_len           = 0u;

    while (pos < len) {
        if (summa_mime__is_ws(header[pos]) || header[pos] == '\r' || header[pos] == '\n') {
            if (ws_len == 0u) {
                ws_start = pos;
            }
            ws_len += 1u;
            pos += 1u;
            continue;
        }

        if (pos + 2u <= len && header[pos] == '=' && header[pos + 1u] == '?') {
            const char* q1 = (const char*)memchr(header + pos + 2u, '?', len - pos - 2u);
            if (q1 && (size_t)(q1 - header) + 3u < len && q1[2] == '?') {
                char        enc = (char)summa_mime__lower((unsigned char)q1[1]);
                const char* p   = q1 + 3;
                const char* end = nullptr;
                for (size_t k = (size_t)(p - header); k + 1u < len; ++k) {
                    if (header[k] == '?' && header[k + 1u] == '=') {
                        end = header + k;
                        break;
                    }
                }
                if (end && (enc == 'b' || enc == 'q')) {
                    if (!prev_was_encoded && ws_len > 0u && !summa_mime__buf_push_n(out, header + ws_start, ws_len)) {
                        summa_mime_buffer_free(out);
                        return SUMMA_MIME_ERR_ALLOC;
                    }
                    ws_len = 0u;

                    SummaMimeBuffer decoded = {0};
                    size_t          plen    = (size_t)(end - p);
                    SummaMimeStatus st = (enc == 'b') ? summa_mime__b64_decode(p, plen, &decoded)
                                                      : summa_mime_qp_decode((const uint8_t*)p, plen, true, &decoded);
                    if (st != SUMMA_MIME_OK) {
                        summa_mime_buffer_free(&decoded);
                        summa_mime_buffer_free(out);
                        return st;
                    }
                    bool ok = summa_mime__buf_push_n(out, decoded.data, decoded.len);
                    summa_mime_buffer_free(&decoded);
                    if (!ok) {
                        summa_mime_buffer_free(out);
                        return SUMMA_MIME_ERR_ALLOC;
                    }
                    pos              = (size_t)(end - header) + 2u;
                    prev_was_encoded = true;
                    continue;
                }
            }
        }

        if (ws_len > 0u) {
            if (!summa_mime__buf_push_n(out, header + ws_start, ws_len)) {
                summa_mime_buffer_free(out);
                return SUMMA_MIME_ERR_ALLOC;
            }
            ws_len = 0u;
        }
        if (!summa_mime__buf_push_b(out, (uint8_t)header[pos++])) {
            summa_mime_buffer_free(out);
            return SUMMA_MIME_ERR_ALLOC;
        }
        prev_was_encoded = false;
    }

    if (ws_len > 0u && !summa_mime__buf_push_n(out, header + ws_start, ws_len)) {
        summa_mime_buffer_free(out);
        return SUMMA_MIME_ERR_ALLOC;
    }
    return SUMMA_MIME_OK;
}

/* ── Multipart Parser & Builder ───────────────────────────────────────────── */

static bool summa_mime__valid_boundary(const char* boundary, size_t* out_len) {
    if (!boundary) {
        return false;
    }
    size_t blen = strlen(boundary);
    if (blen == 0u || blen > SUMMA_MIME_MAX_BOUNDARY || summa_mime__has_crlf_or_nul(boundary, blen)) {
        return false;
    }
    if (out_len) {
        *out_len = blen;
    }
    return true;
}

void summa_mime_multipart_init(SummaMimeMultipart* mp) {
    if (!mp) {
        return;
    }
    *mp = (SummaMimeMultipart){0};
}

static void summa_mime__part_free(SummaMimePart* p) {
    for (size_t i = 0u; i < p->header_count; ++i) {
        free(p->headers[i].name);
        free(p->headers[i].value);
    }
    free(p->headers);
    free(p->name);
    free(p->filename);
    free(p->content_type);
    free(p->body);
    *p = (SummaMimePart){0};
}

void summa_mime_multipart_free(SummaMimeMultipart* mp) {
    if (!mp) {
        return;
    }
    for (size_t i = 0u; i < mp->count; ++i) {
        summa_mime__part_free(&mp->parts[i]);
    }
    free(mp->parts);
    *mp = (SummaMimeMultipart){0};
}

static SummaMimeStatus summa_mime__push_part(SummaMimeMultipart* mp, SummaMimePart** out_part) {
    if (mp->count >= SUMMA_MIME_MAX_PARTS) {
        return SUMMA_MIME_ERR_LIMIT;
    }
    if (mp->count == mp->cap) {
        size_t         new_cap = mp->cap == 0u ? 4u : mp->cap * 2u;
        SummaMimePart* grown   = (SummaMimePart*)realloc(mp->parts, new_cap * sizeof(SummaMimePart));
        if (!grown) {
            return SUMMA_MIME_ERR_ALLOC;
        }
        mp->parts = grown;
        mp->cap   = new_cap;
    }
    mp->parts[mp->count] = (SummaMimePart){0};
    *out_part            = &mp->parts[mp->count++];
    return SUMMA_MIME_OK;
}

SummaMimeStatus summa_mime_multipart_add_header(SummaMimePart* part, const char* name, const char* value) {
    if (!part || !name || !value) {
        return SUMMA_MIME_ERR_INVALID_ARG;
    }
    size_t nlen = strlen(name);
    size_t vlen = strlen(value);
    if (nlen == 0u || summa_mime__has_crlf_or_nul(name, nlen) || summa_mime__has_crlf_or_nul(value, vlen)) {
        return SUMMA_MIME_ERR_INVALID_ARG;
    }
    if (part->header_count == part->header_cap) {
        size_t           new_cap = part->header_cap == 0u ? 4u : part->header_cap * 2u;
        SummaMimeHeader* grown   = (SummaMimeHeader*)realloc(part->headers, new_cap * sizeof(SummaMimeHeader));
        if (!grown) {
            return SUMMA_MIME_ERR_ALLOC;
        }
        part->headers    = grown;
        part->header_cap = new_cap;
    }
    char* nc = summa_mime__dup_n(name, nlen, false);
    char* vc = summa_mime__dup_n(value, vlen, false);
    if (!nc || !vc) {
        free(nc);
        free(vc);
        return SUMMA_MIME_ERR_ALLOC;
    }
    part->headers[part->header_count++] = (SummaMimeHeader){.name = nc, .value = vc};
    return SUMMA_MIME_OK;
}

const char* summa_mime_part_header(const SummaMimePart* part, const char* name) {
    if (!part || !name) {
        return nullptr;
    }
    size_t nlen = strlen(name);
    for (size_t i = 0u; i < part->header_count; ++i) {
        if (summa_mime__ci_eq_n(part->headers[i].name, strlen(part->headers[i].name), name, nlen)) {
            return part->headers[i].value;
        }
    }
    return nullptr;
}

const SummaMimePart* summa_mime_multipart_find(const SummaMimeMultipart* mp, const char* name) {
    if (!mp || !name) {
        return nullptr;
    }
    for (size_t i = 0u; i < mp->count; ++i) {
        if (mp->parts[i].name && strcmp(mp->parts[i].name, name) == 0) {
            return &mp->parts[i];
        }
    }
    return nullptr;
}

static bool summa_mime__matches_boundary_at(
    const uint8_t* body, size_t body_len, size_t pos, const char* boundary, size_t blen, bool* out_closing) {
    if (pos + 2u + blen > body_len) {
        return false;
    }
    if (body[pos] != '-' || body[pos + 1u] != '-' || memcmp(body + pos + 2u, boundary, blen) != 0) {
        return false;
    }
    size_t after = pos + 2u + blen;
    if (after + 2u <= body_len && body[after] == '-' && body[after + 1u] == '-') {
        if (out_closing) {
            *out_closing = true;
        }
        return true;
    }
    if (after == body_len || body[after] == '\r' || body[after] == '\n' || body[after] == ' ' || body[after] == '\t') {
        if (out_closing) {
            *out_closing = false;
        }
        return true;
    }
    return false;
}

SummaMimeStatus
summa_mime_multipart_parse(const uint8_t* body, size_t body_len, const char* boundary, SummaMimeMultipart* out) {
    size_t blen = 0u;
    if (!out || (!body && body_len > 0u) || !summa_mime__valid_boundary(boundary, &blen)) {
        return SUMMA_MIME_ERR_INVALID_ARG;
    }
    summa_mime_multipart_init(out);

    /* Find opening boundary at offset 0 or after '\n'. */
    size_t pos     = SIZE_MAX;
    bool   closing = false;
    if (summa_mime__matches_boundary_at(body, body_len, 0u, boundary, blen, &closing)) {
        pos = 0u;
    } else {
        for (size_t i = 0u; i < body_len; ++i) {
            if (body[i] == '\n' && summa_mime__matches_boundary_at(body, body_len, i + 1u, boundary, blen, &closing)) {
                pos = i + 1u;
                break;
            }
        }
    }
    if (pos == SIZE_MAX) {
        return SUMMA_MIME_ERR_BOUNDARY;
    }

    for (;;) {
        if (closing) {
            return SUMMA_MIME_OK;
        }
        pos += 2u + blen;
        while (pos < body_len && (body[pos] == ' ' || body[pos] == '\t')) {
            pos += 1u;
        }
        if (pos < body_len && body[pos] == '\r') {
            pos += 1u;
        }
        if (pos >= body_len || body[pos] != '\n') {
            summa_mime_multipart_free(out);
            return SUMMA_MIME_ERR_BOUNDARY;
        }
        pos += 1u;

        SummaMimePart*  part = nullptr;
        SummaMimeStatus st   = summa_mime__push_part(out, &part);
        if (st != SUMMA_MIME_OK) {
            summa_mime_multipart_free(out);
            return st;
        }

        /* Parse part headers until blank line. */
        while (pos < body_len) {
            size_t line_start = pos;
            while (pos < body_len && body[pos] != '\n' && body[pos] != '\r') {
                pos += 1u;
            }
            size_t line_end = pos;
            if (pos < body_len && body[pos] == '\r') {
                pos += 1u;
            }
            if (pos < body_len && body[pos] == '\n') {
                pos += 1u;
            }
            if (line_end == line_start) {
                break;
            }
            if ((body[line_start] == ' ' || body[line_start] == '\t') && part->header_count > 0u) {
                while (line_start < line_end && (body[line_start] == ' ' || body[line_start] == '\t')) {
                    line_start += 1u;
                }
                SummaMimeHeader* prev  = &part->headers[part->header_count - 1u];
                size_t           old_l = strlen(prev->value);
                size_t           add_l = line_end - line_start;
                char*            grown = (char*)realloc(prev->value, old_l + 1u + add_l + 1u);
                if (!grown) {
                    summa_mime_multipart_free(out);
                    return SUMMA_MIME_ERR_ALLOC;
                }
                grown[old_l] = ' ';
                if (add_l > 0u) {
                    memcpy(grown + old_l + 1u, body + line_start, add_l);
                }
                grown[old_l + 1u + add_l] = '\0';
                prev->value               = grown;
                continue;
            }
            const uint8_t* colon = (const uint8_t*)memchr(body + line_start, ':', line_end - line_start);
            if (!colon) {
                summa_mime_multipart_free(out);
                return SUMMA_MIME_ERR_SYNTAX;
            }
            size_t name_len = (size_t)(colon - (body + line_start));
            size_t vstart   = (size_t)(colon - body) + 1u;
            while (vstart < line_end && (body[vstart] == ' ' || body[vstart] == '\t')) {
                vstart += 1u;
            }
            size_t vend = line_end;
            while (vend > vstart && (body[vend - 1u] == ' ' || body[vend - 1u] == '\t')) {
                vend -= 1u;
            }
            char* hname = summa_mime__dup_n((const char*)(body + line_start), name_len, false);
            char* hval  = summa_mime__dup_n((const char*)(body + vstart), vend - vstart, false);
            if (!hname || !hval) {
                free(hname);
                free(hval);
                summa_mime_multipart_free(out);
                return SUMMA_MIME_ERR_ALLOC;
            }
            st = summa_mime_multipart_add_header(part, hname, hval);
            free(hname);
            free(hval);
            if (st != SUMMA_MIME_OK) {
                summa_mime_multipart_free(out);
                return st;
            }
        }

        /* Extract Content-Disposition metadata & Content-Type. */
        const char* cd = summa_mime_part_header(part, "Content-Disposition");
        if (cd) {
            SummaMimeDisposition disp = {0};
            if (summa_mime_parse_disposition(cd, strlen(cd), &disp) == SUMMA_MIME_OK) {
                const char* pn = summa_mime_disposition_param(&disp, "name");
                const char* pf = summa_mime_disposition_filename(&disp);
                if (pn) {
                    part->name = summa_mime__dup_n(pn, strlen(pn), false);
                }
                if (pf) {
                    part->filename = summa_mime__dup_n(pf, strlen(pf), false);
                }
                summa_mime_disposition_free(&disp);
            }
        }
        const char* ct = summa_mime_part_header(part, "Content-Type");
        if (ct) {
            part->content_type = summa_mime__dup_n(ct, strlen(ct), false);
        }

        /* Scan part body until next newline + "--<boundary>". */
        size_t body_start = pos;
        size_t next_pos   = SIZE_MAX;
        size_t part_end   = pos;
        for (size_t i = body_start; i < body_len; ++i) {
            if (body[i] == '\n' && summa_mime__matches_boundary_at(body, body_len, i + 1u, boundary, blen, &closing)) {
                part_end = (i > body_start && body[i - 1u] == '\r') ? (i - 1u) : i;
                next_pos = i + 1u;
                break;
            }
        }
        if (next_pos == SIZE_MAX) {
            summa_mime_multipart_free(out);
            return SUMMA_MIME_ERR_BOUNDARY;
        }
        part->body_len = part_end - body_start;
        part->body     = (uint8_t*)malloc(part->body_len + 1u);
        if (!part->body) {
            summa_mime_multipart_free(out);
            return SUMMA_MIME_ERR_ALLOC;
        }
        if (part->body_len > 0u) {
            memcpy(part->body, body + body_start, part->body_len);
        }
        part->body[part->body_len] = 0u;
        pos                        = next_pos;
    }
}

SummaMimeStatus
summa_mime_multipart_add_field(SummaMimeMultipart* mp, const char* name, const char* value, size_t value_len) {
    if (!mp || !name || (!value && value_len > 0u) || summa_mime__has_crlf_or_nul(name, strlen(name))) {
        return SUMMA_MIME_ERR_INVALID_ARG;
    }
    SummaMimePart*  part = nullptr;
    SummaMimeStatus st   = summa_mime__push_part(mp, &part);
    if (st != SUMMA_MIME_OK) {
        return st;
    }
    part->name = summa_mime__dup_n(name, strlen(name), false);
    part->body = (uint8_t*)malloc(value_len + 1u);
    if (!part->name || !part->body) {
        summa_mime__part_free(part);
        mp->count -= 1u;
        return SUMMA_MIME_ERR_ALLOC;
    }
    if (value_len > 0u) {
        memcpy(part->body, value, value_len);
    }
    part->body[value_len] = 0u;
    part->body_len        = value_len;
    return SUMMA_MIME_OK;
}

SummaMimeStatus summa_mime_multipart_add_file(SummaMimeMultipart* mp,
                                              const char*         name,
                                              const char*         filename,
                                              const char*         content_type,
                                              const uint8_t*      data,
                                              size_t              len) {
    if (!mp || !name || (!data && len > 0u) || summa_mime__has_crlf_or_nul(name, strlen(name))) {
        return SUMMA_MIME_ERR_INVALID_ARG;
    }
    if (filename && summa_mime__has_crlf_or_nul(filename, strlen(filename))) {
        return SUMMA_MIME_ERR_INVALID_ARG;
    }
    if (content_type && summa_mime__has_crlf_or_nul(content_type, strlen(content_type))) {
        return SUMMA_MIME_ERR_INVALID_ARG;
    }
    SummaMimePart*  part = nullptr;
    SummaMimeStatus st   = summa_mime__push_part(mp, &part);
    if (st != SUMMA_MIME_OK) {
        return st;
    }
    part->name         = summa_mime__dup_n(name, strlen(name), false);
    part->filename     = filename ? summa_mime__dup_n(filename, strlen(filename), false) : nullptr;
    part->content_type = content_type ? summa_mime__dup_n(content_type, strlen(content_type), false) : nullptr;
    part->body         = (uint8_t*)malloc(len + 1u);
    if (!part->name || (filename && !part->filename) || (content_type && !part->content_type) || !part->body) {
        summa_mime__part_free(part);
        mp->count -= 1u;
        return SUMMA_MIME_ERR_ALLOC;
    }
    if (len > 0u) {
        memcpy(part->body, data, len);
    }
    part->body[len] = 0u;
    part->body_len  = len;
    return SUMMA_MIME_OK;
}

static bool summa_mime__push_quoted(SummaMimeBuffer* out, const char* s) {
    if (!summa_mime__buf_push_b(out, '"')) {
        return false;
    }
    for (const char* p = s; *p != '\0'; ++p) {
        if ((*p == '"' || *p == '\\') && !summa_mime__buf_push_b(out, '\\')) {
            return false;
        }
        if (!summa_mime__buf_push_b(out, (uint8_t)*p)) {
            return false;
        }
    }
    return summa_mime__buf_push_b(out, '"');
}

SummaMimeStatus summa_mime_multipart_write(const SummaMimeMultipart* mp, const char* boundary, SummaMimeBuffer* out) {
    size_t blen = 0u;
    if (!mp || !out || !summa_mime__valid_boundary(boundary, &blen)) {
        return SUMMA_MIME_ERR_INVALID_ARG;
    }
    *out = (SummaMimeBuffer){0};
    if (!summa_mime__buf_reserve(out, 64u)) {
        return SUMMA_MIME_ERR_ALLOC;
    }
    for (size_t i = 0u; i < mp->count; ++i) {
        const SummaMimePart* p = &mp->parts[i];
        if ((p->name && summa_mime__has_crlf_or_nul(p->name, strlen(p->name))) ||
            (p->filename && summa_mime__has_crlf_or_nul(p->filename, strlen(p->filename))) ||
            (p->content_type && summa_mime__has_crlf_or_nul(p->content_type, strlen(p->content_type)))) {
            summa_mime_buffer_free(out);
            return SUMMA_MIME_ERR_INVALID_ARG;
        }
        if (!summa_mime__buf_push_n(out, "--", 2u) || !summa_mime__buf_push_n(out, boundary, blen) ||
            !summa_mime__buf_push_n(out, "\r\n", 2u)) {
            summa_mime_buffer_free(out);
            return SUMMA_MIME_ERR_ALLOC;
        }
        if (p->name && !summa_mime_part_header(p, "Content-Disposition")) {
            if (!summa_mime__buf_push_n(out, "Content-Disposition: form-data; name=", 37u) ||
                !summa_mime__push_quoted(out, p->name)) {
                summa_mime_buffer_free(out);
                return SUMMA_MIME_ERR_ALLOC;
            }
            if (p->filename) {
                if (!summa_mime__buf_push_n(out, "; filename=", 11u) || !summa_mime__push_quoted(out, p->filename)) {
                    summa_mime_buffer_free(out);
                    return SUMMA_MIME_ERR_ALLOC;
                }
            }
            if (!summa_mime__buf_push_n(out, "\r\n", 2u)) {
                summa_mime_buffer_free(out);
                return SUMMA_MIME_ERR_ALLOC;
            }
        }
        if (p->content_type && !summa_mime_part_header(p, "Content-Type")) {
            if (!summa_mime__buf_push_n(out, "Content-Type: ", 14u) ||
                !summa_mime__buf_push_n(out, p->content_type, strlen(p->content_type)) ||
                !summa_mime__buf_push_n(out, "\r\n", 2u)) {
                summa_mime_buffer_free(out);
                return SUMMA_MIME_ERR_ALLOC;
            }
        }
        for (size_t h = 0u; h < p->header_count; ++h) {
            if (!summa_mime__buf_push_n(out, p->headers[h].name, strlen(p->headers[h].name)) ||
                !summa_mime__buf_push_n(out, ": ", 2u) ||
                !summa_mime__buf_push_n(out, p->headers[h].value, strlen(p->headers[h].value)) ||
                !summa_mime__buf_push_n(out, "\r\n", 2u)) {
                summa_mime_buffer_free(out);
                return SUMMA_MIME_ERR_ALLOC;
            }
        }
        if (!summa_mime__buf_push_n(out, "\r\n", 2u) || !summa_mime__buf_push_n(out, p->body, p->body_len) ||
            !summa_mime__buf_push_n(out, "\r\n", 2u)) {
            summa_mime_buffer_free(out);
            return SUMMA_MIME_ERR_ALLOC;
        }
    }
    if (!summa_mime__buf_push_n(out, "--", 2u) || !summa_mime__buf_push_n(out, boundary, blen) ||
        !summa_mime__buf_push_n(out, "--\r\n", 4u)) {
        summa_mime_buffer_free(out);
        return SUMMA_MIME_ERR_ALLOC;
    }
    return SUMMA_MIME_OK;
}

#endif /* SUMMA_MIME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_MIME_IMPLEMENTATION */
