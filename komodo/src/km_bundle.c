#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <komodo/km_bundle.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/deflate/deflate.h>
#include <sys/stat.h>

uint32_t km_crc32(const void* data, size_t len) {
    return summa_deflate_crc32(0u, (const uint8_t*)data, len);
}

static bool km_zip__safe_entry_name(const char* name) {
    return summa_zip_is_safe_path(name) && strlen(name) < 255u;
}

static bool km_zip__mkdirs(const char* path) {
    if (!path || !*path) {
        return false;
    }
    char   tmp[1024];
    size_t len = strlen(path);
    if (len >= sizeof(tmp)) {
        return false;
    }
    memcpy(tmp, path, len + 1u);
    for (size_t i = 1u; i < len; ++i) {
        if (tmp[i] == '/') {
            tmp[i] = '\0';
            if (mkdir(tmp, 0755) != 0 && errno != EEXIST) {
                return false;
            }
            tmp[i] = '/';
        }
    }
    if (mkdir(tmp, 0755) != 0 && errno != EEXIST) {
        return false;
    }
    return true;
}

bool km_zip_writer_open(KmZipWriter* w, const char* zip_path) {
    if (!w || !zip_path || !*zip_path) {
        return false;
    }
    return summa_zip_writer_open_file(&w->writer, zip_path) == SUMMA_ZIP_OK;
}

bool km_zip_writer_add_memory(KmZipWriter* w, const char* entry_name, const void* data, size_t size) {
    if (!w || !km_zip__safe_entry_name(entry_name)) {
        return false;
    }
    return summa_zip_writer_add_memory(&w->writer, entry_name, data, size, SUMMA_DEFLATE_LEVEL_DEFAULT) ==
           SUMMA_ZIP_OK;
}

bool km_zip_writer_add_file(KmZipWriter* w, const char* entry_name, const char* src_path) {
    if (!w || !km_zip__safe_entry_name(entry_name) || !src_path) {
        return false;
    }
    return summa_zip_writer_add_file(&w->writer, entry_name, src_path, SUMMA_DEFLATE_LEVEL_DEFAULT) == SUMMA_ZIP_OK;
}

bool km_zip_writer_close(KmZipWriter* w) {
    if (!w) {
        return false;
    }
    return summa_zip_writer_close(&w->writer) == SUMMA_ZIP_OK;
}

bool km_zip_list_entries(const char* zip_path, KmZipEntryInfo** out_entries, size_t* out_count) {
    if (!zip_path || !out_entries || !out_count) {
        return false;
    }
    *out_entries     = nullptr;
    *out_count       = 0u;
    SummaZipReader r = {};
    if (summa_zip_reader_open_file(&r, zip_path) != SUMMA_ZIP_OK) {
        return false;
    }
    size_t count = summa_zip_reader_count(&r);
    if (count == 0u) {
        summa_zip_reader_close(&r);
        return true;
    }
    KmZipEntryInfo* arr = calloc(count, sizeof(KmZipEntryInfo));
    if (!arr) {
        summa_zip_reader_close(&r);
        return false;
    }
    for (size_t i = 0u; i < count; ++i) {
        const SummaZipEntryInfo* src = summa_zip_reader_entry(&r, i);
        if (!src || strlen(src->name) >= sizeof(arr[i].name)) {
            free(arr);
            summa_zip_reader_close(&r);
            return false;
        }
        snprintf(arr[i].name, sizeof(arr[i].name), "%.255s", src->name);
        arr[i].crc32               = src->crc32;
        arr[i].size                = src->uncompressed_size;
        arr[i].local_header_offset = src->local_header_offset;
        arr[i].data_offset         = src->data_offset;
        arr[i].compressed_size     = src->compressed_size;
        arr[i].method              = src->method;
    }
    summa_zip_reader_close(&r);
    *out_entries = arr;
    *out_count   = count;
    return true;
}

bool km_zip_read_entry(const char* zip_path, const char* entry_name, uint8_t** out_data, size_t* out_size) {
    if (!zip_path || !entry_name || !out_data || !out_size) {
        return false;
    }
    *out_data        = nullptr;
    *out_size        = 0u;
    SummaZipReader r = {};
    if (summa_zip_reader_open_file(&r, zip_path) != SUMMA_ZIP_OK) {
        return false;
    }
    SummaZipError err =
        summa_zip_reader_extract_by_name(&r, entry_name, SUMMA_ZIP_DEFAULT_MAX_ENTRY_BYTES, out_data, out_size);
    summa_zip_reader_close(&r);
    return err == SUMMA_ZIP_OK;
}

bool km_zip_extract_to_dir(const char* zip_path, const char* dst_dir) {
    if (!zip_path || !dst_dir || !*dst_dir) {
        return false;
    }
    if (!km_zip__mkdirs(dst_dir)) {
        return false;
    }
    SummaZipReader r = {};
    if (summa_zip_reader_open_file(&r, zip_path) != SUMMA_ZIP_OK) {
        return false;
    }
    size_t count = summa_zip_reader_count(&r);
    bool   ok    = true;
    for (size_t i = 0u; i < count && ok; ++i) {
        const SummaZipEntryInfo* e = summa_zip_reader_entry(&r, i);
        if (!e || !km_zip__safe_entry_name(e->name)) {
            ok = false;
            break;
        }
        char full[1024];
        snprintf(full, sizeof(full), "%.700s/%.255s", dst_dir, e->name);
        if (e->is_dir) {
            if (!km_zip__mkdirs(full)) {
                ok = false;
            }
            continue;
        }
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
        if (summa_zip_reader_extract(&r, i, SUMMA_ZIP_DEFAULT_MAX_ENTRY_BYTES, &data, &sz) != SUMMA_ZIP_OK) {
            ok = false;
            break;
        }
        FILE* f = fopen(full, "wb");
        if (!f) {
            free(data);
            ok = false;
            break;
        }
        if (sz > 0u && fwrite(data, 1u, sz, f) != sz) {
            ok = false;
        }
        if (fclose(f) != 0) {
            ok = false;
        }
        free(data);
    }
    summa_zip_reader_close(&r);
    return ok;
}
