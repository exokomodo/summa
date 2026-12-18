#ifndef SUMMA_ZIP_H
#define SUMMA_ZIP_H

/*
 * summa/zip/zip.h — Zero-dependency C23 PKZIP archive reader/writer (STORE + DEFLATE)
 * Single-file STB-style C23 library built on summa/deflate/deflate.h.
 *
 * Define SUMMA_ZIP_IMPLEMENTATION in exactly one translation unit before
 * including this header. That translation unit (or another linked TU) must
 * also compile SUMMA_DEFLATE_IMPLEMENTATION.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <summa/deflate/deflate.h>

/* ── Constants ────────────────────────────────────────────────────────────── */

#define SUMMA_ZIP_DEFAULT_MAX_ENTRY_BYTES SUMMA_DEFLATE_DEFAULT_MAX_OUTPUT

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef enum {
    SUMMA_ZIP_OK = 0,
    SUMMA_ZIP_ERR_INVALID_ARG,
    SUMMA_ZIP_ERR_NOMEM,
    SUMMA_ZIP_ERR_IO,
    SUMMA_ZIP_ERR_CORRUPT,
    SUMMA_ZIP_ERR_UNSUPPORTED_METHOD,
    SUMMA_ZIP_ERR_UNSUPPORTED_FEATURE,
    SUMMA_ZIP_ERR_NOT_FOUND,
    SUMMA_ZIP_ERR_CHECKSUM,
    SUMMA_ZIP_ERR_OUTPUT_LIMIT,
    SUMMA_ZIP_ERR_UNSAFE_PATH,
} SummaZipError;

typedef enum {
    SUMMA_ZIP_METHOD_STORE   = 0,
    SUMMA_ZIP_METHOD_DEFLATE = 8,
} SummaZipMethod;

typedef struct {
    char*    name;
    uint16_t method;
    uint16_t flags;
    uint32_t crc32;
    uint32_t compressed_size;
    uint32_t uncompressed_size;
    uint32_t local_header_offset;
    uint32_t data_offset;
    bool     is_dir;
} SummaZipEntryInfo;

typedef struct {
    const uint8_t*     mem;
    size_t             mem_len;
    FILE*              fp;
    uint64_t           archive_len;
    SummaZipEntryInfo* entries;
    size_t             entry_count;
} SummaZipReader;

typedef struct {
    FILE*              fp;
    uint8_t*           buf;
    size_t             buf_len;
    size_t             buf_cap;
    SummaZipEntryInfo* entries;
    size_t             entry_count;
    size_t             entry_cap;
    uint64_t           write_pos;
    bool               is_memory;
    bool               closed;
    bool               failed;
} SummaZipWriter;

/* ── API ──────────────────────────────────────────────────────────────────── */

const char* summa_zip_error_str(SummaZipError err);
bool        summa_zip_is_safe_path(const char* name);

SummaZipError summa_zip_reader_open_memory(SummaZipReader* r, const uint8_t* data, size_t len);
SummaZipError summa_zip_reader_open_file(SummaZipReader* r, const char* path);
void          summa_zip_reader_close(SummaZipReader* r);

size_t                   summa_zip_reader_count(const SummaZipReader* r);
const SummaZipEntryInfo* summa_zip_reader_entry(const SummaZipReader* r, size_t index);
const SummaZipEntryInfo* summa_zip_reader_find(const SummaZipReader* r, const char* name);

SummaZipError summa_zip_reader_extract(
    const SummaZipReader* r, size_t index, size_t max_output_bytes, uint8_t** out_data, size_t* out_size);
SummaZipError summa_zip_reader_extract_by_name(
    const SummaZipReader* r, const char* name, size_t max_output_bytes, uint8_t** out_data, size_t* out_size);

SummaZipError summa_zip_writer_open_memory(SummaZipWriter* w);
SummaZipError summa_zip_writer_open_file(SummaZipWriter* w, const char* path);
SummaZipError
summa_zip_writer_add_memory(SummaZipWriter* w, const char* name, const void* data, size_t size, int level);
SummaZipError summa_zip_writer_add_file(SummaZipWriter* w, const char* entry_name, const char* src_path, int level);
SummaZipError summa_zip_writer_finish_memory(SummaZipWriter* w, uint8_t** out_data, size_t* out_size);
SummaZipError summa_zip_writer_close(SummaZipWriter* w);

#endif /* SUMMA_ZIP_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_ZIP_IMPLEMENTATION
#ifndef SUMMA_ZIP_IMPLEMENTATION_ONCE
#define SUMMA_ZIP_IMPLEMENTATION_ONCE

#include <limits.h>
#include <stdlib.h>
#include <string.h>

static uint16_t summa_zip__r16(const uint8_t* p) {
    return (uint16_t)p[0] | (uint16_t)((uint16_t)p[1] << 8u);
}

static uint32_t summa_zip__r32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8u) | ((uint32_t)p[2] << 16u) | ((uint32_t)p[3] << 24u);
}

static void summa_zip__w16(uint8_t* p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8u) & 0xFFu);
}

static void summa_zip__w32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8u) & 0xFFu);
    p[2] = (uint8_t)((v >> 16u) & 0xFFu);
    p[3] = (uint8_t)((v >> 24u) & 0xFFu);
}

const char* summa_zip_error_str(SummaZipError err) {
    switch (err) {
    case SUMMA_ZIP_OK:
        return "ok";
    case SUMMA_ZIP_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_ZIP_ERR_NOMEM:
        return "out of memory";
    case SUMMA_ZIP_ERR_IO:
        return "i/o error";
    case SUMMA_ZIP_ERR_CORRUPT:
        return "corrupt zip archive";
    case SUMMA_ZIP_ERR_UNSUPPORTED_METHOD:
        return "unsupported compression method";
    case SUMMA_ZIP_ERR_UNSUPPORTED_FEATURE:
        return "unsupported zip feature";
    case SUMMA_ZIP_ERR_NOT_FOUND:
        return "entry not found";
    case SUMMA_ZIP_ERR_CHECKSUM:
        return "crc-32 mismatch";
    case SUMMA_ZIP_ERR_OUTPUT_LIMIT:
        return "entry size exceeds output limit";
    case SUMMA_ZIP_ERR_UNSAFE_PATH:
        return "unsafe archive entry path";
    }
    return "unknown error";
}

bool summa_zip_is_safe_path(const char* name) {
    if (!name || name[0] == '\0') {
        return false;
    }
    size_t len = strlen(name);
    if (len >= 4096u) {
        return false;
    }
    if (name[0] == '/' || name[0] == '\\') {
        return false;
    }
    if (((name[0] >= 'A' && name[0] <= 'Z') || (name[0] >= 'a' && name[0] <= 'z')) && name[1] == ':') {
        return false;
    }
    size_t seg_start = 0u;
    for (size_t i = 0u; i <= len; i++) {
        char c = name[i];
        if (c == '\\') {
            return false;
        }
        if (c != '\0' && (unsigned char)c < 0x20u) {
            return false;
        }
        if (c == '/' || c == '\0') {
            size_t seg_len = i - seg_start;
            if (seg_len == 2u && name[seg_start] == '.' && name[seg_start + 1u] == '.') {
                return false;
            }
            seg_start = i + 1u;
        }
    }
    return true;
}

static bool summa_zip__has_non_ascii(const char* s, size_t len) {
    for (size_t i = 0u; i < len; i++) {
        if ((unsigned char)s[i] >= 0x80u) {
            return true;
        }
    }
    return false;
}

/* ── Zip Reader ───────────────────────────────────────────────────────────── */

static bool summa_zip__reader_read_at(const SummaZipReader* r, uint64_t off, uint8_t* dst, size_t n) {
    if (off > r->archive_len || (uint64_t)n > r->archive_len - off) {
        return false;
    }
    if (n == 0u) {
        return true;
    }
    if (r->mem) {
        memcpy(dst, r->mem + off, n);
        return true;
    }
    if (!r->fp || off > (uint64_t)LONG_MAX) {
        return false;
    }
    if (fseek(r->fp, (long)off, SEEK_SET) != 0) {
        return false;
    }
    return fread(dst, 1u, n, r->fp) == n;
}

static void summa_zip__free_entries(SummaZipEntryInfo* entries, size_t count) {
    if (!entries) {
        return;
    }
    for (size_t i = 0u; i < count; i++) {
        free(entries[i].name);
    }
    free(entries);
}

void summa_zip_reader_close(SummaZipReader* r) {
    if (!r) {
        return;
    }
    if (r->fp) {
        fclose(r->fp);
    }
    summa_zip__free_entries(r->entries, r->entry_count);
    *r = (SummaZipReader){};
}

static SummaZipError summa_zip__reader_parse_directory(SummaZipReader* r) {
    if (r->archive_len < 22u) {
        return SUMMA_ZIP_ERR_CORRUPT;
    }
    uint64_t scan_start = r->archive_len > 65557u ? r->archive_len - 65557u : 0u;
    size_t   scan_len   = (size_t)(r->archive_len - scan_start);
    uint8_t* tail       = malloc(scan_len);
    if (!tail) {
        return SUMMA_ZIP_ERR_NOMEM;
    }
    if (!summa_zip__reader_read_at(r, scan_start, tail, scan_len)) {
        free(tail);
        return SUMMA_ZIP_ERR_IO;
    }

    size_t eocd_rel = SIZE_MAX;
    size_t search_i = scan_len - 22u;
    for (;;) {
        if (summa_zip__r32(tail + search_i) == 0x06054B50u) {
            uint16_t clen = summa_zip__r16(tail + search_i + 20u);
            if (search_i + 22u + (size_t)clen == scan_len) {
                eocd_rel = search_i;
                break;
            }
        }
        if (search_i == 0u) {
            break;
        }
        search_i--;
    }
    if (eocd_rel == SIZE_MAX) {
        free(tail);
        return SUMMA_ZIP_ERR_CORRUPT;
    }

    uint16_t disk_num      = summa_zip__r16(tail + eocd_rel + 4u);
    uint16_t cd_disk       = summa_zip__r16(tail + eocd_rel + 6u);
    uint16_t entries_disk  = summa_zip__r16(tail + eocd_rel + 8u);
    uint16_t entries_total = summa_zip__r16(tail + eocd_rel + 10u);
    uint32_t cd_size       = summa_zip__r32(tail + eocd_rel + 12u);
    uint32_t cd_off        = summa_zip__r32(tail + eocd_rel + 16u);
    free(tail);

    uint64_t eocd_abs = scan_start + eocd_rel;
    if (disk_num != 0u || cd_disk != 0u || entries_disk != entries_total) {
        return SUMMA_ZIP_ERR_UNSUPPORTED_FEATURE;
    }
    if (entries_total == 0xFFFFu || cd_size == 0xFFFFFFFFu || cd_off == 0xFFFFFFFFu) {
        return SUMMA_ZIP_ERR_UNSUPPORTED_FEATURE;
    }
    if ((uint64_t)cd_off > eocd_abs || (uint64_t)cd_size > eocd_abs - (uint64_t)cd_off) {
        return SUMMA_ZIP_ERR_CORRUPT;
    }
    if (entries_total == 0u) {
        return cd_size == 0u ? SUMMA_ZIP_OK : SUMMA_ZIP_ERR_CORRUPT;
    }
    if (cd_size < (uint32_t)entries_total * 46u) {
        return SUMMA_ZIP_ERR_CORRUPT;
    }

    uint8_t* cd_buf = malloc(cd_size);
    if (!cd_buf) {
        return SUMMA_ZIP_ERR_NOMEM;
    }
    if (!summa_zip__reader_read_at(r, cd_off, cd_buf, cd_size)) {
        free(cd_buf);
        return SUMMA_ZIP_ERR_IO;
    }

    SummaZipEntryInfo* arr = calloc(entries_total, sizeof(SummaZipEntryInfo));
    if (!arr) {
        free(cd_buf);
        return SUMMA_ZIP_ERR_NOMEM;
    }
    r->entries     = arr;
    r->entry_count = 0u;

    size_t        cd_pos = 0u;
    SummaZipError err    = SUMMA_ZIP_OK;
    for (uint16_t i = 0u; i < entries_total; i++) {
        if (cd_size - cd_pos < 46u || summa_zip__r32(cd_buf + cd_pos) != 0x02014B50u) {
            err = SUMMA_ZIP_ERR_CORRUPT;
            break;
        }
        const uint8_t* cdh       = cd_buf + cd_pos;
        uint16_t       flags     = summa_zip__r16(cdh + 8u);
        uint16_t       method    = summa_zip__r16(cdh + 10u);
        uint32_t       crc       = summa_zip__r32(cdh + 16u);
        uint32_t       comp_sz   = summa_zip__r32(cdh + 20u);
        uint32_t       uncomp_sz = summa_zip__r32(cdh + 24u);
        uint16_t       nlen      = summa_zip__r16(cdh + 28u);
        uint16_t       elen      = summa_zip__r16(cdh + 30u);
        uint16_t       clen      = summa_zip__r16(cdh + 32u);
        uint32_t       lfh_off   = summa_zip__r32(cdh + 42u);
        cd_pos += 46u;

        if (comp_sz == 0xFFFFFFFFu || uncomp_sz == 0xFFFFFFFFu || lfh_off == 0xFFFFFFFFu) {
            err = SUMMA_ZIP_ERR_UNSUPPORTED_FEATURE;
            break;
        }
        if (nlen == 0u || (uint32_t)nlen + (uint32_t)elen + (uint32_t)clen > cd_size - cd_pos) {
            err = SUMMA_ZIP_ERR_CORRUPT;
            break;
        }
        const uint8_t* name_ptr = cd_buf + cd_pos;
        if (memchr(name_ptr, '\0', nlen) != nullptr) {
            err = SUMMA_ZIP_ERR_CORRUPT;
            break;
        }
        cd_pos += (size_t)nlen + (size_t)elen + (size_t)clen;

        if ((uint64_t)lfh_off + 30u > (uint64_t)cd_off) {
            err = SUMMA_ZIP_ERR_CORRUPT;
            break;
        }
        uint8_t lfh[30];
        if (!summa_zip__reader_read_at(r, lfh_off, lfh, sizeof(lfh))) {
            err = SUMMA_ZIP_ERR_IO;
            break;
        }
        if (summa_zip__r32(lfh) != 0x04034B50u) {
            err = SUMMA_ZIP_ERR_CORRUPT;
            break;
        }
        uint16_t lfh_nlen = summa_zip__r16(lfh + 26u);
        uint16_t lfh_elen = summa_zip__r16(lfh + 28u);
        uint64_t data_off = (uint64_t)lfh_off + 30u + (uint64_t)lfh_nlen + (uint64_t)lfh_elen;
        if (data_off > (uint64_t)cd_off || (uint64_t)comp_sz > (uint64_t)cd_off - data_off) {
            err = SUMMA_ZIP_ERR_CORRUPT;
            break;
        }

        char* name_copy = malloc((size_t)nlen + 1u);
        if (!name_copy) {
            err = SUMMA_ZIP_ERR_NOMEM;
            break;
        }
        memcpy(name_copy, name_ptr, nlen);
        name_copy[nlen] = '\0';

        SummaZipEntryInfo* e   = &arr[r->entry_count++];
        e->name                = name_copy;
        e->method              = method;
        e->flags               = flags;
        e->crc32               = crc;
        e->compressed_size     = comp_sz;
        e->uncompressed_size   = uncomp_sz;
        e->local_header_offset = lfh_off;
        e->data_offset         = (uint32_t)data_off;
        e->is_dir              = (name_copy[nlen - 1u] == '/');
    }

    free(cd_buf);
    if (err == SUMMA_ZIP_OK && cd_pos != cd_size) {
        err = SUMMA_ZIP_ERR_CORRUPT;
    }
    return err;
}

SummaZipError summa_zip_reader_open_memory(SummaZipReader* r, const uint8_t* data, size_t len) {
    if (!r || (!data && len > 0u)) {
        return SUMMA_ZIP_ERR_INVALID_ARG;
    }
    *r = (SummaZipReader){
        .mem         = data,
        .mem_len     = len,
        .archive_len = (uint64_t)len,
    };
    SummaZipError err = summa_zip__reader_parse_directory(r);
    if (err != SUMMA_ZIP_OK) {
        summa_zip_reader_close(r);
    }
    return err;
}

SummaZipError summa_zip_reader_open_file(SummaZipReader* r, const char* path) {
    if (!r || !path || path[0] == '\0') {
        return SUMMA_ZIP_ERR_INVALID_ARG;
    }
    *r      = (SummaZipReader){};
    FILE* f = fopen(path, "rb");
    if (!f) {
        return SUMMA_ZIP_ERR_IO;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return SUMMA_ZIP_ERR_IO;
    }
    long fsz = ftell(f);
    if (fsz < 0) {
        fclose(f);
        return SUMMA_ZIP_ERR_IO;
    }
    r->fp             = f;
    r->archive_len    = (uint64_t)fsz;
    SummaZipError err = summa_zip__reader_parse_directory(r);
    if (err != SUMMA_ZIP_OK) {
        summa_zip_reader_close(r);
    }
    return err;
}

size_t summa_zip_reader_count(const SummaZipReader* r) {
    return r ? r->entry_count : 0u;
}

const SummaZipEntryInfo* summa_zip_reader_entry(const SummaZipReader* r, size_t index) {
    if (!r || index >= r->entry_count) {
        return nullptr;
    }
    return &r->entries[index];
}

const SummaZipEntryInfo* summa_zip_reader_find(const SummaZipReader* r, const char* name) {
    if (!r || !name) {
        return nullptr;
    }
    for (size_t i = 0u; i < r->entry_count; i++) {
        if (strcmp(r->entries[i].name, name) == 0) {
            return &r->entries[i];
        }
    }
    return nullptr;
}

SummaZipError summa_zip_reader_extract(
    const SummaZipReader* r, size_t index, size_t max_output_bytes, uint8_t** out_data, size_t* out_size) {
    if (!r || !out_data || !out_size || index >= r->entry_count) {
        return SUMMA_ZIP_ERR_INVALID_ARG;
    }
    *out_data = nullptr;
    *out_size = 0u;

    const SummaZipEntryInfo* e = &r->entries[index];
    if ((e->flags & 0x0001u) != 0u) {
        return SUMMA_ZIP_ERR_UNSUPPORTED_FEATURE;
    }
    if (e->method != SUMMA_ZIP_METHOD_STORE && e->method != SUMMA_ZIP_METHOD_DEFLATE) {
        return SUMMA_ZIP_ERR_UNSUPPORTED_METHOD;
    }

    size_t max_out = max_output_bytes > 0u ? max_output_bytes : SUMMA_ZIP_DEFAULT_MAX_ENTRY_BYTES;
    if ((size_t)e->uncompressed_size > max_out) {
        return SUMMA_ZIP_ERR_OUTPUT_LIMIT;
    }

    if (e->method == SUMMA_ZIP_METHOD_STORE) {
        if (e->compressed_size != e->uncompressed_size) {
            return SUMMA_ZIP_ERR_CORRUPT;
        }
        uint8_t* buf = malloc((size_t)e->uncompressed_size + 1u);
        if (!buf) {
            return SUMMA_ZIP_ERR_NOMEM;
        }
        if (!summa_zip__reader_read_at(r, e->data_offset, buf, e->uncompressed_size)) {
            free(buf);
            return SUMMA_ZIP_ERR_IO;
        }
        uint32_t actual_crc = summa_deflate_crc32(0u, buf, e->uncompressed_size);
        if (actual_crc != e->crc32) {
            free(buf);
            return SUMMA_ZIP_ERR_CHECKSUM;
        }
        buf[e->uncompressed_size] = '\0';
        *out_data                 = buf;
        *out_size                 = e->uncompressed_size;
        return SUMMA_ZIP_OK;
    }

    if (e->compressed_size == 0u) {
        return SUMMA_ZIP_ERR_CORRUPT;
    }
    const uint8_t* comp_ptr = nullptr;
    uint8_t*       comp_tmp = nullptr;
    if (r->mem) {
        if ((uint64_t)e->data_offset > r->archive_len ||
            (uint64_t)e->compressed_size > r->archive_len - e->data_offset) {
            return SUMMA_ZIP_ERR_CORRUPT;
        }
        comp_ptr = r->mem + e->data_offset;
    } else {
        comp_tmp = malloc(e->compressed_size);
        if (!comp_tmp) {
            return SUMMA_ZIP_ERR_NOMEM;
        }
        if (!summa_zip__reader_read_at(r, e->data_offset, comp_tmp, e->compressed_size)) {
            free(comp_tmp);
            return SUMMA_ZIP_ERR_IO;
        }
        comp_ptr = comp_tmp;
    }

    SummaDeflateDecompressOptions dopts = {
        .max_output_bytes = max_out,
        .reject_trailing  = true,
    };
    SummaDeflateResult dec = summa_deflate_decompress(comp_ptr, e->compressed_size, &dopts);
    free(comp_tmp);

    if (dec.error != SUMMA_DEFLATE_OK) {
        SummaZipError zerr = SUMMA_ZIP_ERR_CORRUPT;
        if (dec.error == SUMMA_DEFLATE_ERR_OUTPUT_LIMIT) {
            zerr = SUMMA_ZIP_ERR_OUTPUT_LIMIT;
        } else if (dec.error == SUMMA_DEFLATE_ERR_NOMEM) {
            zerr = SUMMA_ZIP_ERR_NOMEM;
        }
        summa_deflate_result_free(&dec);
        return zerr;
    }
    if (dec.len != (size_t)e->uncompressed_size) {
        summa_deflate_result_free(&dec);
        return SUMMA_ZIP_ERR_CORRUPT;
    }
    uint32_t actual_crc = summa_deflate_crc32(0u, dec.data, dec.len);
    if (actual_crc != e->crc32) {
        summa_deflate_result_free(&dec);
        return SUMMA_ZIP_ERR_CHECKSUM;
    }
    *out_data = dec.data;
    *out_size = dec.len;
    return SUMMA_ZIP_OK;
}

SummaZipError summa_zip_reader_extract_by_name(
    const SummaZipReader* r, const char* name, size_t max_output_bytes, uint8_t** out_data, size_t* out_size) {
    if (!r || !name || !out_data || !out_size) {
        return SUMMA_ZIP_ERR_INVALID_ARG;
    }
    *out_data = nullptr;
    *out_size = 0u;
    for (size_t i = 0u; i < r->entry_count; i++) {
        if (strcmp(r->entries[i].name, name) == 0) {
            return summa_zip_reader_extract(r, i, max_output_bytes, out_data, out_size);
        }
    }
    return SUMMA_ZIP_ERR_NOT_FOUND;
}

/* ── Zip Writer ───────────────────────────────────────────────────────────── */

static SummaZipError summa_zip__writer_write(SummaZipWriter* w, const void* src, size_t len) {
    if (len == 0u) {
        return SUMMA_ZIP_OK;
    }
    if (w->is_memory) {
        if (len > SIZE_MAX - w->buf_len) {
            return SUMMA_ZIP_ERR_OUTPUT_LIMIT;
        }
        size_t need = w->buf_len + len;
        if (need > w->buf_cap) {
            size_t new_cap = w->buf_cap ? w->buf_cap : 512u;
            while (new_cap < need) {
                if (new_cap > SIZE_MAX / 2u) {
                    new_cap = need;
                    break;
                }
                new_cap *= 2u;
            }
            uint8_t* nb = realloc(w->buf, new_cap);
            if (!nb) {
                return SUMMA_ZIP_ERR_NOMEM;
            }
            w->buf     = nb;
            w->buf_cap = new_cap;
        }
        memcpy(w->buf + w->buf_len, src, len);
        w->buf_len += len;
        w->write_pos += len;
        return SUMMA_ZIP_OK;
    }
    if (!w->fp || fwrite(src, 1u, len, w->fp) != len) {
        return SUMMA_ZIP_ERR_IO;
    }
    w->write_pos += len;
    return SUMMA_ZIP_OK;
}

SummaZipError summa_zip_writer_open_memory(SummaZipWriter* w) {
    if (!w) {
        return SUMMA_ZIP_ERR_INVALID_ARG;
    }
    *w = (SummaZipWriter){.is_memory = true};
    return SUMMA_ZIP_OK;
}

SummaZipError summa_zip_writer_open_file(SummaZipWriter* w, const char* path) {
    if (!w || !path || path[0] == '\0') {
        return SUMMA_ZIP_ERR_INVALID_ARG;
    }
    *w = (SummaZipWriter){
        .fp        = fopen(path, "wb"),
        .is_memory = false,
    };
    if (!w->fp) {
        w->failed = true;
        return SUMMA_ZIP_ERR_IO;
    }
    return SUMMA_ZIP_OK;
}

SummaZipError
summa_zip_writer_add_memory(SummaZipWriter* w, const char* name, const void* data, size_t size, int level) {
    if (!w || w->closed || w->failed || (!data && size > 0u)) {
        if (w) {
            w->failed = true;
        }
        return SUMMA_ZIP_ERR_INVALID_ARG;
    }
    if (!summa_zip_is_safe_path(name)) {
        w->failed = true;
        return SUMMA_ZIP_ERR_UNSAFE_PATH;
    }
    size_t nlen = strlen(name);
    if (nlen > UINT16_MAX || size > UINT32_MAX || w->entry_count >= 0xFFFFu) {
        w->failed = true;
        return SUMMA_ZIP_ERR_OUTPUT_LIMIT;
    }

    if (w->entry_count == w->entry_cap) {
        size_t             nc = w->entry_cap ? w->entry_cap * 2u : 16u;
        SummaZipEntryInfo* ne = realloc(w->entries, nc * sizeof(SummaZipEntryInfo));
        if (!ne) {
            w->failed = true;
            return SUMMA_ZIP_ERR_NOMEM;
        }
        w->entries   = ne;
        w->entry_cap = nc;
    }

    uint32_t           crc          = size > 0u ? summa_deflate_crc32(0u, (const uint8_t*)data, size) : 0u;
    uint16_t           method       = SUMMA_ZIP_METHOD_STORE;
    const uint8_t*     payload      = (const uint8_t*)data;
    uint32_t           comp_sz      = (uint32_t)size;
    SummaDeflateResult deflated     = {0};
    bool               has_deflated = false;

    if (level != SUMMA_DEFLATE_LEVEL_NONE && size > 0u) {
        SummaDeflateCompressOptions copts = {.level = level};
        deflated                          = summa_deflate_compress((const uint8_t*)data, size, &copts);
        if (deflated.error != SUMMA_DEFLATE_OK) {
            SummaZipError err =
                deflated.error == SUMMA_DEFLATE_ERR_NOMEM ? SUMMA_ZIP_ERR_NOMEM : SUMMA_ZIP_ERR_INVALID_ARG;
            summa_deflate_result_free(&deflated);
            w->failed = true;
            return err;
        }
        if (deflated.len < size) {
            method       = SUMMA_ZIP_METHOD_DEFLATE;
            payload      = deflated.data;
            comp_sz      = (uint32_t)deflated.len;
            has_deflated = true;
        } else {
            summa_deflate_result_free(&deflated);
        }
    }

    if (w->write_pos > UINT32_MAX || 30u + (uint64_t)nlen + (uint64_t)comp_sz > UINT32_MAX - w->write_pos) {
        if (has_deflated) {
            summa_deflate_result_free(&deflated);
        }
        w->failed = true;
        return SUMMA_ZIP_ERR_OUTPUT_LIMIT;
    }

    char* name_copy = malloc(nlen + 1u);
    if (!name_copy) {
        if (has_deflated) {
            summa_deflate_result_free(&deflated);
        }
        w->failed = true;
        return SUMMA_ZIP_ERR_NOMEM;
    }
    memcpy(name_copy, name, nlen + 1u);

    uint64_t lfh_off = w->write_pos;
    uint16_t flags   = summa_zip__has_non_ascii(name, nlen) ? 0x0800u : 0u;

    uint8_t lfh[30] = {0};
    summa_zip__w32(lfh + 0u, 0x04034B50u);
    summa_zip__w16(lfh + 4u, 20u);
    summa_zip__w16(lfh + 6u, flags);
    summa_zip__w16(lfh + 8u, method);
    summa_zip__w32(lfh + 14u, crc);
    summa_zip__w32(lfh + 18u, comp_sz);
    summa_zip__w32(lfh + 22u, (uint32_t)size);
    summa_zip__w16(lfh + 26u, (uint16_t)nlen);
    summa_zip__w16(lfh + 28u, 0u);

    SummaZipError werr = summa_zip__writer_write(w, lfh, sizeof(lfh));
    if (werr == SUMMA_ZIP_OK) {
        werr = summa_zip__writer_write(w, name, nlen);
    }
    if (werr == SUMMA_ZIP_OK && comp_sz > 0u) {
        werr = summa_zip__writer_write(w, payload, comp_sz);
    }
    if (has_deflated) {
        summa_deflate_result_free(&deflated);
    }
    if (werr != SUMMA_ZIP_OK) {
        free(name_copy);
        w->failed = true;
        return werr;
    }

    w->entries[w->entry_count++] = (SummaZipEntryInfo){
        .name                = name_copy,
        .method              = method,
        .flags               = flags,
        .crc32               = crc,
        .compressed_size     = comp_sz,
        .uncompressed_size   = (uint32_t)size,
        .local_header_offset = (uint32_t)lfh_off,
        .data_offset         = (uint32_t)(lfh_off + 30u + nlen),
        .is_dir              = (name[nlen - 1u] == '/'),
    };
    return SUMMA_ZIP_OK;
}

SummaZipError summa_zip_writer_add_file(SummaZipWriter* w, const char* entry_name, const char* src_path, int level) {
    if (!w || !src_path || src_path[0] == '\0') {
        return SUMMA_ZIP_ERR_INVALID_ARG;
    }
    FILE* f = fopen(src_path, "rb");
    if (!f) {
        return SUMMA_ZIP_ERR_IO;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return SUMMA_ZIP_ERR_IO;
    }
    long sz = ftell(f);
    if (sz < 0) {
        fclose(f);
        return SUMMA_ZIP_ERR_IO;
    }
    if ((uint64_t)sz > UINT32_MAX) {
        fclose(f);
        return SUMMA_ZIP_ERR_OUTPUT_LIMIT;
    }
    if (fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return SUMMA_ZIP_ERR_IO;
    }
    if (sz == 0) {
        fclose(f);
        return summa_zip_writer_add_memory(w, entry_name, "", 0u, level);
    }
    uint8_t* buf = malloc((size_t)sz);
    if (!buf) {
        fclose(f);
        return SUMMA_ZIP_ERR_NOMEM;
    }
    size_t n = fread(buf, 1u, (size_t)sz, f);
    fclose(f);
    if (n != (size_t)sz) {
        free(buf);
        return SUMMA_ZIP_ERR_IO;
    }
    SummaZipError err = summa_zip_writer_add_memory(w, entry_name, buf, n, level);
    free(buf);
    return err;
}

static SummaZipError summa_zip__writer_finalize(SummaZipWriter* w) {
    if (w->failed) {
        return SUMMA_ZIP_ERR_IO;
    }
    if (w->write_pos > UINT32_MAX) {
        return SUMMA_ZIP_ERR_OUTPUT_LIMIT;
    }
    uint64_t      cd_off = w->write_pos;
    SummaZipError err    = SUMMA_ZIP_OK;
    for (size_t i = 0u; i < w->entry_count && err == SUMMA_ZIP_OK; i++) {
        const SummaZipEntryInfo* e       = &w->entries[i];
        size_t                   nlen    = strlen(e->name);
        uint8_t                  cdh[46] = {0};
        summa_zip__w32(cdh + 0u, 0x02014B50u);
        summa_zip__w16(cdh + 4u, 20u);
        summa_zip__w16(cdh + 6u, 20u);
        summa_zip__w16(cdh + 8u, e->flags);
        summa_zip__w16(cdh + 10u, e->method);
        summa_zip__w32(cdh + 16u, e->crc32);
        summa_zip__w32(cdh + 20u, e->compressed_size);
        summa_zip__w32(cdh + 24u, e->uncompressed_size);
        summa_zip__w16(cdh + 28u, (uint16_t)nlen);
        summa_zip__w32(cdh + 42u, e->local_header_offset);
        err = summa_zip__writer_write(w, cdh, sizeof(cdh));
        if (err == SUMMA_ZIP_OK) {
            err = summa_zip__writer_write(w, e->name, nlen);
        }
    }
    if (err == SUMMA_ZIP_OK) {
        uint64_t cd_end = w->write_pos;
        uint64_t cd_sz  = cd_end - cd_off;
        if (cd_sz > UINT32_MAX) {
            return SUMMA_ZIP_ERR_OUTPUT_LIMIT;
        }
        uint8_t eocd[22] = {0};
        summa_zip__w32(eocd + 0u, 0x06054B50u);
        summa_zip__w16(eocd + 8u, (uint16_t)w->entry_count);
        summa_zip__w16(eocd + 10u, (uint16_t)w->entry_count);
        summa_zip__w32(eocd + 12u, (uint32_t)cd_sz);
        summa_zip__w32(eocd + 16u, (uint32_t)cd_off);
        err = summa_zip__writer_write(w, eocd, sizeof(eocd));
    }
    return err;
}

SummaZipError summa_zip_writer_finish_memory(SummaZipWriter* w, uint8_t** out_data, size_t* out_size) {
    if (!w || !out_data || !out_size || !w->is_memory || w->closed) {
        return SUMMA_ZIP_ERR_INVALID_ARG;
    }
    *out_data         = nullptr;
    *out_size         = 0u;
    SummaZipError err = summa_zip__writer_finalize(w);
    if (err == SUMMA_ZIP_OK) {
        *out_data  = w->buf;
        *out_size  = w->buf_len;
        w->buf     = nullptr;
        w->buf_len = 0u;
        w->buf_cap = 0u;
    } else {
        free(w->buf);
    }
    summa_zip__free_entries(w->entries, w->entry_count);
    *w = (SummaZipWriter){.closed = true};
    return err;
}

SummaZipError summa_zip_writer_close(SummaZipWriter* w) {
    if (!w) {
        return SUMMA_ZIP_ERR_INVALID_ARG;
    }
    if (w->closed) {
        return SUMMA_ZIP_OK;
    }
    SummaZipError err = w->failed ? SUMMA_ZIP_ERR_IO : summa_zip__writer_finalize(w);
    if (w->fp) {
        if (fclose(w->fp) != 0 && err == SUMMA_ZIP_OK) {
            err = SUMMA_ZIP_ERR_IO;
        }
    }
    free(w->buf);
    summa_zip__free_entries(w->entries, w->entry_count);
    *w = (SummaZipWriter){.closed = true};
    return err;
}

#endif /* SUMMA_ZIP_IMPLEMENTATION_ONCE */
#endif /* SUMMA_ZIP_IMPLEMENTATION */
