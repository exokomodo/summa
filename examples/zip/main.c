#define SUMMA_DEFLATE_IMPLEMENTATION
#define SUMMA_ZIP_IMPLEMENTATION
#include <summa/zip/zip.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void) {
    const char* manifest = "^StudioProject {:name \"Demo\" :version 1 :assets [\"scene.dron\"]}\n"
                           "^StudioProject {:name \"Demo\" :version 1 :assets [\"scene.dron\"]}\n"
                           "^StudioProject {:name \"Demo\" :version 1 :assets [\"scene.dron\"]}\n";
    const char* tag      = "ok";

    SummaZipWriter w = {};
    if (summa_zip_writer_open_memory(&w) != SUMMA_ZIP_OK ||
        summa_zip_writer_add_memory(&w, "project.dron", manifest, strlen(manifest), -1) != SUMMA_ZIP_OK ||
        summa_zip_writer_add_memory(&w, "tag.txt", tag, strlen(tag), -1) != SUMMA_ZIP_OK) {
        summa_zip_writer_close(&w);
        return 1;
    }

    uint8_t* archive     = nullptr;
    size_t   archive_len = 0u;
    if (summa_zip_writer_finish_memory(&w, &archive, &archive_len) != SUMMA_ZIP_OK) {
        summa_zip_writer_close(&w);
        return 1;
    }

    SummaZipReader r = {};
    if (summa_zip_reader_open_memory(&r, archive, archive_len) != SUMMA_ZIP_OK) {
        free(archive);
        return 1;
    }

    printf("Archive: %zu bytes (%zu entries)\n", archive_len, summa_zip_reader_count(&r));
    for (size_t i = 0u; i < summa_zip_reader_count(&r); i++) {
        const SummaZipEntryInfo* e = summa_zip_reader_entry(&r, i);
        printf("  [%s] %u -> %u bytes (method=%s)\n",
               e->name,
               e->uncompressed_size,
               e->compressed_size,
               e->method == SUMMA_ZIP_METHOD_DEFLATE ? "DEFLATE" : "STORE");
    }

    uint8_t* extracted     = nullptr;
    size_t   extracted_len = 0u;
    bool ok = summa_zip_reader_extract_by_name(&r, "project.dron", 0u, &extracted, &extracted_len) == SUMMA_ZIP_OK &&
              extracted_len == strlen(manifest) && memcmp(extracted, manifest, extracted_len) == 0;
    free(extracted);

    summa_zip_reader_close(&r);
    free(archive);
    return ok ? 0 : 1;
}
