#ifndef KOMODO_KM_BUNDLE_H
#define KOMODO_KM_BUNDLE_H

/*
 * komodo/km_bundle.h — zero-dependency PKZIP STORE (.zip) archive codec for .dron + asset bundles.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef struct {
    char     name[256];
    uint32_t crc32;
    uint32_t size;
    uint32_t local_header_offset;
    uint32_t data_offset;
} KmZipEntryInfo;

typedef struct {
    FILE*           fp;
    KmZipEntryInfo* entries;
    size_t          entry_count;
    size_t          entry_cap;
    bool            failed;
} KmZipWriter;

uint32_t km_crc32(const void* data, size_t len);

bool km_zip_writer_open(KmZipWriter* w, const char* zip_path);
bool km_zip_writer_add_memory(KmZipWriter* w, const char* entry_name, const void* data, size_t size);
bool km_zip_writer_add_file(KmZipWriter* w, const char* entry_name, const char* src_path);
bool km_zip_writer_close(KmZipWriter* w);

bool km_zip_list_entries(const char* zip_path, KmZipEntryInfo** out_entries, size_t* out_count);
bool km_zip_read_entry(const char* zip_path, const char* entry_name, uint8_t** out_data, size_t* out_size);
bool km_zip_extract_to_dir(const char* zip_path, const char* dst_dir);

#endif /* KOMODO_KM_BUNDLE_H */
