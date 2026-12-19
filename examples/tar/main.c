#define SUMMA_DEFLATE_IMPLEMENTATION
#define SUMMA_TAR_IMPLEMENTATION
#include <summa/tar/tar.h>

#include <stdio.h>
#include <string.h>

int main(void) {
    SummaTarArchive ar;
    summa_tar_archive_init(&ar);

    static const char README[] = "summa/tar example archive\n";
    char              long_path[220];
    memset(long_path, 'd', 120u);
    long_path[120u] = '/';
    memset(long_path + 121u, 'f', 90u);
    long_path[211u] = '\0';

    if (summa_tar_archive_add_dir(&ar, "demo/", 0755u, 1700000000) != SUMMA_TAR_OK ||
        summa_tar_archive_add_file(&ar, "demo/README.txt", README, sizeof(README) - 1u, 0644u, 1700000001) !=
            SUMMA_TAR_OK ||
        summa_tar_archive_add_symlink(&ar, "demo/latest", "README.txt", 1700000002) != SUMMA_TAR_OK ||
        summa_tar_archive_add_file(&ar, long_path, "PAX", 3u, 0644u, 1700000003) != SUMMA_TAR_OK) {
        summa_tar_archive_free(&ar);
        return 1;
    }

    SummaTarBuffer tgz = {0};
    SummaTarError  err = summa_tar_gz_encode(&ar, nullptr, &tgz);
    summa_tar_archive_free(&ar);
    if (err != SUMMA_TAR_OK) {
        fprintf(stderr, "encode error: %s\n", summa_tar_error_str(err));
        return 1;
    }

    SummaTarArchive decoded;
    summa_tar_archive_init(&decoded);
    err = summa_tar_gz_decode(tgz.data, tgz.len, nullptr, &decoded);
    printf("Encoded .tar.gz: %zu bytes\n", tgz.len);
    summa_tar_buffer_free(&tgz);
    if (err != SUMMA_TAR_OK) {
        fprintf(stderr, "decode error: %s\n", summa_tar_error_str(err));
        return 1;
    }

    for (size_t i = 0u; i < summa_tar_archive_count(&decoded); ++i) {
        const SummaTarEntry* e = summa_tar_archive_at(&decoded, i);
        printf("  [%c] mode=%04o size=%zu name=%s%s%s\n",
               (char)e->type,
               e->mode,
               e->size,
               e->name,
               e->linkname ? " -> " : "",
               e->linkname ? e->linkname : "");
    }
    summa_tar_archive_free(&decoded);
    return 0;
}
