#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <komodo/km_bundle.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

uint32_t km_crc32(const void* data, size_t len) {
    const uint8_t* p   = data;
    uint32_t       crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= p[i];
        for (int b = 0; b < 8; ++b)
            crc = (crc & 1u) ? ((crc >> 1u) ^ 0xEDB88320u) : (crc >> 1u);
    }
    return ~crc;
}

static void km_zip__w16(uint8_t* p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8u) & 0xFFu);
}

static void km_zip__w32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8u) & 0xFFu);
    p[2] = (uint8_t)((v >> 16u) & 0xFFu);
    p[3] = (uint8_t)((v >> 24u) & 0xFFu);
}

static uint16_t km_zip__r16(const uint8_t* p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8u);
}

static uint32_t km_zip__r32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8u) | ((uint32_t)p[2] << 16u) | ((uint32_t)p[3] << 24u);
}

static bool km_zip__safe_name(const char* name) {
    if (!name || !*name || name[0] == '/' || name[0] == '\\')
        return false;
    if (strstr(name, "..") != nullptr)
        return false;
    return strlen(name) < 255u;
}

static bool km_zip__mkdirs(const char* path) {
    if (!path || !*path)
        return false;
    char   tmp[1024];
    size_t len = strlen(path);
    if (len >= sizeof(tmp))
        return false;
    memcpy(tmp, path, len + 1u);
    for (size_t i = 1u; i < len; ++i) {
        if (tmp[i] == '/') {
            tmp[i] = '\0';
            if (mkdir(tmp, 0755) != 0 && errno != EEXIST)
                return false;
            tmp[i] = '/';
        }
    }
    if (mkdir(tmp, 0755) != 0 && errno != EEXIST)
        return false;
    return true;
}

bool km_zip_writer_open(KmZipWriter* w, const char* zip_path) {
    if (!w || !zip_path || !*zip_path)
        return false;
    memset(w, 0, sizeof(*w));
    w->fp = fopen(zip_path, "wb");
    return w->fp != nullptr;
}

bool km_zip_writer_add_memory(KmZipWriter* w, const char* entry_name, const void* data, size_t size) {
    if (!w || !w->fp || w->failed || !km_zip__safe_name(entry_name) || size > UINT32_MAX) {
        if (w)
            w->failed = true;
        return false;
    }
    if (w->entry_count == w->entry_cap) {
        size_t          nc = w->entry_cap ? w->entry_cap * 2u : 16u;
        KmZipEntryInfo* ne = realloc(w->entries, nc * sizeof(KmZipEntryInfo));
        if (!ne) {
            w->failed = true;
            return false;
        }
        w->entries   = ne;
        w->entry_cap = nc;
    }

    long off = ftell(w->fp);
    if (off < 0) {
        w->failed = true;
        return false;
    }
    uint16_t nlen = (uint16_t)strlen(entry_name);
    uint32_t crc  = size > 0u ? km_crc32(data, size) : 0u;

    uint8_t lfh[30] = {0};
    km_zip__w32(lfh + 0u, 0x04034B50u); /* Local file header */
    km_zip__w16(lfh + 4u, 20u);         /* version needed */
    km_zip__w16(lfh + 6u, 0u);          /* flags */
    km_zip__w16(lfh + 8u, 0u);          /* method 0 = STORE */
    km_zip__w16(lfh + 10u, 0u);
    km_zip__w16(lfh + 12u, 0u);
    km_zip__w32(lfh + 14u, crc);
    km_zip__w32(lfh + 18u, (uint32_t)size);
    km_zip__w32(lfh + 22u, (uint32_t)size);
    km_zip__w16(lfh + 26u, nlen);
    km_zip__w16(lfh + 28u, 0u);

    if (fwrite(lfh, 1u, 30u, w->fp) != 30u || fwrite(entry_name, 1u, nlen, w->fp) != nlen ||
        (size > 0u && fwrite(data, 1u, size, w->fp) != size)) {
        w->failed = true;
        return false;
    }

    KmZipEntryInfo* e = &w->entries[w->entry_count++];
    memset(e, 0, sizeof(*e));
    snprintf(e->name, sizeof(e->name), "%.255s", entry_name);
    e->crc32               = crc;
    e->size                = (uint32_t)size;
    e->local_header_offset = (uint32_t)off;
    e->data_offset         = (uint32_t)off + 30u + nlen;
    return true;
}

bool km_zip_writer_add_file(KmZipWriter* w, const char* entry_name, const char* src_path) {
    if (!w || !src_path)
        return false;
    FILE* f = fopen(src_path, "rb");
    if (!f)
        return false;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz < 0 || sz > 64L * 1024L * 1024L) {
        fclose(f);
        return false;
    }
    uint8_t* buf = sz > 0 ? malloc((size_t)sz) : nullptr;
    if (sz > 0 && !buf) {
        fclose(f);
        return false;
    }
    size_t n = sz > 0 ? fread(buf, 1u, (size_t)sz, f) : 0u;
    fclose(f);
    bool ok = (long)n == sz && km_zip_writer_add_memory(w, entry_name, buf, n);
    free(buf);
    return ok;
}

bool km_zip_writer_close(KmZipWriter* w) {
    if (!w)
        return false;
    bool ok = w->fp != nullptr && !w->failed;
    if (w->fp) {
        if (ok) {
            long cd_off = ftell(w->fp);
            for (size_t i = 0; i < w->entry_count && ok; ++i) {
                const KmZipEntryInfo* e       = &w->entries[i];
                uint16_t              nlen    = (uint16_t)strlen(e->name);
                uint8_t               cdh[46] = {0};
                km_zip__w32(cdh + 0u, 0x02014B50u);
                km_zip__w16(cdh + 4u, 20u);
                km_zip__w16(cdh + 6u, 20u);
                km_zip__w16(cdh + 8u, 0u);
                km_zip__w16(cdh + 10u, 0u);
                km_zip__w32(cdh + 16u, e->crc32);
                km_zip__w32(cdh + 20u, e->size);
                km_zip__w32(cdh + 24u, e->size);
                km_zip__w16(cdh + 28u, nlen);
                km_zip__w32(cdh + 42u, e->local_header_offset);
                if (fwrite(cdh, 1u, 46u, w->fp) != 46u || fwrite(e->name, 1u, nlen, w->fp) != nlen)
                    ok = false;
            }
            long    cd_end   = ftell(w->fp);
            uint8_t eocd[22] = {0};
            km_zip__w32(eocd + 0u, 0x06054B50u);
            km_zip__w16(eocd + 8u, (uint16_t)w->entry_count);
            km_zip__w16(eocd + 10u, (uint16_t)w->entry_count);
            km_zip__w32(eocd + 12u, (uint32_t)(cd_end - cd_off));
            km_zip__w32(eocd + 16u, (uint32_t)cd_off);
            if (fwrite(eocd, 1u, 22u, w->fp) != 22u)
                ok = false;
        }
        fclose(w->fp);
    }
    free(w->entries);
    memset(w, 0, sizeof(*w));
    return ok;
}

bool km_zip_list_entries(const char* zip_path, KmZipEntryInfo** out_entries, size_t* out_count) {
    if (!zip_path || !out_entries || !out_count)
        return false;
    *out_entries = nullptr;
    *out_count   = 0u;
    FILE* f      = fopen(zip_path, "rb");
    if (!f)
        return false;
    fseek(f, 0, SEEK_END);
    long fsz = ftell(f);
    if (fsz < 22) {
        fclose(f);
        return false;
    }
    long     scan_start = fsz > 65558 ? fsz - 65558 : 0;
    size_t   scan_len   = (size_t)(fsz - scan_start);
    uint8_t* tail       = malloc(scan_len);
    if (!tail) {
        fclose(f);
        return false;
    }
    fseek(f, scan_start, SEEK_SET);
    if (fread(tail, 1u, scan_len, f) != scan_len) {
        free(tail);
        fclose(f);
        return false;
    }
    long eocd_rel = -1;
    for (long i = (long)scan_len - 22; i >= 0; --i) {
        if (km_zip__r32(tail + i) == 0x06054B50u) {
            eocd_rel = i;
            break;
        }
    }
    if (eocd_rel < 0) {
        free(tail);
        fclose(f);
        return false;
    }
    uint16_t count  = km_zip__r16(tail + eocd_rel + 10u);
    uint32_t cd_off = km_zip__r32(tail + eocd_rel + 16u);
    free(tail);

    if (count == 0u) {
        fclose(f);
        return true;
    }
    KmZipEntryInfo* arr = calloc(count, sizeof(KmZipEntryInfo));
    if (!arr) {
        fclose(f);
        return false;
    }
    fseek(f, (long)cd_off, SEEK_SET);
    for (uint16_t i = 0; i < count; ++i) {
        uint8_t cdh[46];
        if (fread(cdh, 1u, 46u, f) != 46u || km_zip__r32(cdh) != 0x02014B50u) {
            free(arr);
            fclose(f);
            return false;
        }
        uint16_t meth = km_zip__r16(cdh + 10u);
        uint32_t crc  = km_zip__r32(cdh + 16u);
        uint32_t sz   = km_zip__r32(cdh + 24u);
        uint16_t nlen = km_zip__r16(cdh + 28u);
        uint16_t elen = km_zip__r16(cdh + 30u);
        uint16_t clen = km_zip__r16(cdh + 32u);
        uint32_t loff = km_zip__r32(cdh + 42u);
        if (meth != 0u || nlen >= 255u) {
            free(arr);
            fclose(f);
            return false;
        }
        if (fread(arr[i].name, 1u, nlen, f) != nlen) {
            free(arr);
            fclose(f);
            return false;
        }
        arr[i].name[nlen]          = '\0';
        arr[i].crc32               = crc;
        arr[i].size                = sz;
        arr[i].local_header_offset = loff;
        fseek(f, (long)(elen + clen), SEEK_CUR);
    }
    for (uint16_t i = 0; i < count; ++i) {
        uint8_t lfh[30];
        fseek(f, (long)arr[i].local_header_offset, SEEK_SET);
        if (fread(lfh, 1u, 30u, f) != 30u || km_zip__r32(lfh) != 0x04034B50u) {
            free(arr);
            fclose(f);
            return false;
        }
        uint16_t ln        = km_zip__r16(lfh + 26u);
        uint16_t le        = km_zip__r16(lfh + 28u);
        arr[i].data_offset = arr[i].local_header_offset + 30u + ln + le;
    }
    fclose(f);
    *out_entries = arr;
    *out_count   = count;
    return true;
}

bool km_zip_read_entry(const char* zip_path, const char* entry_name, uint8_t** out_data, size_t* out_size) {
    if (!zip_path || !entry_name || !out_data || !out_size)
        return false;
    *out_data               = nullptr;
    *out_size               = 0u;
    KmZipEntryInfo* entries = nullptr;
    size_t          count   = 0u;
    if (!km_zip_list_entries(zip_path, &entries, &count))
        return false;
    const KmZipEntryInfo* found = nullptr;
    for (size_t i = 0; i < count; ++i) {
        if (strcmp(entries[i].name, entry_name) == 0) {
            found = &entries[i];
            break;
        }
    }
    if (!found) {
        free(entries);
        return false;
    }
    FILE* f = fopen(zip_path, "rb");
    if (!f) {
        free(entries);
        return false;
    }
    uint8_t* buf = malloc(found->size + 1u);
    if (!buf) {
        fclose(f);
        free(entries);
        return false;
    }
    fseek(f, (long)found->data_offset, SEEK_SET);
    size_t n = found->size > 0u ? fread(buf, 1u, found->size, f) : 0u;
    fclose(f);
    if (n != found->size || (found->size > 0u && km_crc32(buf, n) != found->crc32)) {
        free(buf);
        free(entries);
        return false;
    }
    buf[n]    = '\0';
    *out_data = buf;
    *out_size = n;
    free(entries);
    return true;
}

bool km_zip_extract_to_dir(const char* zip_path, const char* dst_dir) {
    if (!zip_path || !dst_dir || !*dst_dir)
        return false;
    if (!km_zip__mkdirs(dst_dir))
        return false;
    KmZipEntryInfo* entries = nullptr;
    size_t          count   = 0u;
    if (!km_zip_list_entries(zip_path, &entries, &count))
        return false;
    bool ok = true;
    for (size_t i = 0; i < count && ok; ++i) {
        if (!km_zip__safe_name(entries[i].name)) {
            ok = false;
            break;
        }
        char full[1024];
        snprintf(full, sizeof(full), "%.700s/%.255s", dst_dir, entries[i].name);
        char* slash = strrchr(full, '/');
        if (slash) {
            *slash = '\0';
            if (!km_zip__mkdirs(full)) {
                ok = false;
                break;
            }
            *slash = '/';
        }
        uint8_t* data = nullptr;
        size_t   sz   = 0u;
        if (!km_zip_read_entry(zip_path, entries[i].name, &data, &sz)) {
            ok = false;
            break;
        }
        FILE* f = fopen(full, "wb");
        if (!f) {
            free(data);
            ok = false;
            break;
        }
        if (sz > 0u && fwrite(data, 1u, sz, f) != sz)
            ok = false;
        fclose(f);
        free(data);
    }
    free(entries);
    return ok;
}
