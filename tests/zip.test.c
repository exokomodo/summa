#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#define SUMMA_DEFLATE_IMPLEMENTATION
#define SUMMA_ZIP_IMPLEMENTATION
#include <summa/zip/zip.h>
#include <summa/zip/zip.h> /* verify include guard */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t* ZipTestBytePtr;

static void close_zip_reader(SummaZipReader r) {
    summa_zip_reader_close(&r);
}

static void close_zip_writer(SummaZipWriter w) {
    summa_zip_writer_close(&w);
}

static void free_zip_bytes(ZipTestBytePtr p) {
    free(p);
}

#define SCOPED_READER(var) SUMMA_TEST_SCOPED_VALUE(SummaZipReader, var, (SummaZipReader){}, close_zip_reader)
#define SCOPED_WRITER(var) SUMMA_TEST_SCOPED_VALUE(SummaZipWriter, var, (SummaZipWriter){}, close_zip_writer)
#define SCOPED_BYTES(var, init) SUMMA_TEST_SCOPED_VALUE(ZipTestBytePtr, var, init, free_zip_bytes)

static uint32_t xorshift32(uint32_t* s) {
    uint32_t x = *s;
    x ^= x << 13u;
    x ^= x >> 17u;
    x ^= x << 5u;
    *s = x;
    return x;
}

void test_zip_safe_paths(void) {
    SUMMA_TEST_ASSERT(summa_zip_is_safe_path("project.dron"));
    SUMMA_TEST_ASSERT(summa_zip_is_safe_path("assets/sub/foo..bar.dron"));
    SUMMA_TEST_ASSERT(summa_zip_is_safe_path("dir/"));
    SUMMA_TEST_ASSERT(summa_zip_is_safe_path("utf8/\xC3\xA9toile.txt"));

    SUMMA_TEST_ASSERT(!summa_zip_is_safe_path(nullptr));
    SUMMA_TEST_ASSERT(!summa_zip_is_safe_path(""));
    SUMMA_TEST_ASSERT(!summa_zip_is_safe_path("/etc/passwd"));
    SUMMA_TEST_ASSERT(!summa_zip_is_safe_path("\\windows\\sys"));
    SUMMA_TEST_ASSERT(!summa_zip_is_safe_path("a\\b"));
    SUMMA_TEST_ASSERT(!summa_zip_is_safe_path("C:foo.txt"));
    SUMMA_TEST_ASSERT(!summa_zip_is_safe_path("C:/foo.txt"));
    SUMMA_TEST_ASSERT(!summa_zip_is_safe_path(".."));
    SUMMA_TEST_ASSERT(!summa_zip_is_safe_path("../escape.txt"));
    SUMMA_TEST_ASSERT(!summa_zip_is_safe_path("a/../b"));
    SUMMA_TEST_ASSERT(!summa_zip_is_safe_path("a/.."));
    SUMMA_TEST_ASSERT(!summa_zip_is_safe_path("bad\tname.txt"));
}

void test_zip_memory_store_and_deflate(void) {
    const char* row  = "^Entity {:id #ref/item-01 :kind :drone :hp 100 :tags [:fly :net]}\n";
    size_t      rlen = strlen(row);
    size_t      dlen = rlen * 64u;
    SCOPED_BYTES(dron_big, malloc(dlen))
    SCOPED_BYTES(rand_buf, malloc(4096u)) {
        SUMMA_TEST_ASSERT_NOT_NULL(dron_big);
        SUMMA_TEST_ASSERT_NOT_NULL(rand_buf);
        for (size_t i = 0u; i < 64u; i++) {
            memcpy(dron_big + i * rlen, row, rlen);
        }
        uint32_t rng = UINT32_C(0xCAFEBABE);
        for (size_t i = 0u; i < 4096u; i++) {
            rand_buf[i] = (uint8_t)(xorshift32(&rng) >> 16u);
        }

        SCOPED_BYTES(archive, nullptr) {
            size_t archive_len = 0u;
            SCOPED_WRITER(w) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_OK, summa_zip_writer_open_memory(&w));
                SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_OK, summa_zip_writer_add_memory(&w, "empty.txt", "", 0u, 6));
                SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_OK,
                                     summa_zip_writer_add_memory(&w, "forced_store.dron", dron_big, dlen, 0));
                SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_OK,
                                     summa_zip_writer_add_memory(&w, "scene/world.dron", dron_big, dlen, -1));
                SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_OK, summa_zip_writer_add_memory(&w, "noise.bin", rand_buf, 4096u, 9));
                SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_OK,
                                     summa_zip_writer_add_memory(&w, "notes/\xC3\xA9.txt", "tiny", 4u, 6));
                SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_OK, summa_zip_writer_finish_memory(&w, &archive, &archive_len));
            }
            SUMMA_TEST_ASSERT_NOT_NULL(archive);
            SUMMA_TEST_ASSERT(archive_len > 22u);

            SCOPED_READER(r) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_OK, summa_zip_reader_open_memory(&r, archive, archive_len));
                SUMMA_TEST_ASSERT_EQ(5u, summa_zip_reader_count(&r));

                const SummaZipEntryInfo* e_empty = summa_zip_reader_find(&r, "empty.txt");
                const SummaZipEntryInfo* e_store = summa_zip_reader_find(&r, "forced_store.dron");
                const SummaZipEntryInfo* e_dron  = summa_zip_reader_find(&r, "scene/world.dron");
                const SummaZipEntryInfo* e_noise = summa_zip_reader_find(&r, "noise.bin");
                const SummaZipEntryInfo* e_utf8  = summa_zip_reader_find(&r, "notes/\xC3\xA9.txt");

                SUMMA_TEST_ASSERT_NOT_NULL(e_empty);
                SUMMA_TEST_ASSERT_NOT_NULL(e_store);
                SUMMA_TEST_ASSERT_NOT_NULL(e_dron);
                SUMMA_TEST_ASSERT_NOT_NULL(e_noise);
                SUMMA_TEST_ASSERT_NOT_NULL(e_utf8);

                SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_METHOD_STORE, e_empty->method);
                SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_METHOD_STORE, e_store->method);
                SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_METHOD_DEFLATE, e_dron->method);
                SUMMA_TEST_ASSERT(e_dron->compressed_size < e_dron->uncompressed_size / 3u);
                SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_METHOD_STORE, e_noise->method);
                SUMMA_TEST_ASSERT((e_utf8->flags & 0x0800u) != 0u);

                SCOPED_BYTES(ext_dron, nullptr) {
                    size_t ext_len = 0u;
                    SUMMA_TEST_ASSERT_EQ(
                        SUMMA_ZIP_OK,
                        summa_zip_reader_extract_by_name(&r, "scene/world.dron", 0u, &ext_dron, &ext_len));
                    SUMMA_TEST_ASSERT_EQ(dlen, ext_len);
                    SUMMA_TEST_ASSERT_EQ(0, memcmp(dron_big, ext_dron, dlen));
                }
                SCOPED_BYTES(ext_noise, nullptr) {
                    size_t ext_len = 0u;
                    SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_OK,
                                         summa_zip_reader_extract_by_name(&r, "noise.bin", 0u, &ext_noise, &ext_len));
                    SUMMA_TEST_ASSERT_EQ(4096u, ext_len);
                    SUMMA_TEST_ASSERT_EQ(0, memcmp(rand_buf, ext_noise, 4096u));
                }
                SCOPED_BYTES(ext_utf8, nullptr) {
                    size_t ext_len = 0u;
                    SUMMA_TEST_ASSERT_EQ(
                        SUMMA_ZIP_OK,
                        summa_zip_reader_extract_by_name(&r, "notes/\xC3\xA9.txt", 0u, &ext_utf8, &ext_len));
                    SUMMA_TEST_ASSERT_EQ(4u, ext_len);
                    SUMMA_TEST_ASSERT_EQ_STR("tiny", (const char*)ext_utf8);
                }
            }
        }
    }
}

void test_zip_file_roundtrip_and_golden(void) {
    /* 1. Python-generated ZIP_DEFLATED golden vector */
    const uint8_t py_zip[] = {
        0x50u, 0x4Bu, 0x03u, 0x04u, 0x14u, 0x00u, 0x00u, 0x00u, 0x08u, 0x00u, 0x2Du, 0x90u, 0x91u, 0x5Du, 0xD8u, 0xD3u,
        0xAFu, 0xD7u, 0x18u, 0x00u, 0x00u, 0x00u, 0x72u, 0x00u, 0x00u, 0x00u, 0x0Du, 0x00u, 0x00u, 0x00u, 0x73u, 0x75u,
        0x62u, 0x2Fu, 0x64u, 0x61u, 0x74u, 0x61u, 0x2Eu, 0x6Au, 0x73u, 0x6Fu, 0x6Eu, 0xABu, 0x56u, 0xCAu, 0xCFu, 0x56u,
        0xB2u, 0x2Au, 0x29u, 0x2Au, 0x4Du, 0xD5u, 0x51u, 0xCAu, 0x53u, 0xB2u, 0x32u, 0x31u, 0xAAu, 0xE5u, 0xAAu, 0xA6u,
        0xADu, 0x10u, 0x00u, 0x50u, 0x4Bu, 0x03u, 0x04u, 0x14u, 0x00u, 0x00u, 0x00u, 0x08u, 0x00u, 0x2Du, 0x90u, 0x91u,
        0x5Du, 0xD7u, 0xFBu, 0x18u, 0x3Bu, 0x17u, 0x00u, 0x00u, 0x00u, 0x15u, 0x00u, 0x00u, 0x00u, 0x09u, 0x00u, 0x00u,
        0x00u, 0x68u, 0x65u, 0x6Cu, 0x6Cu, 0x6Fu, 0x2Eu, 0x74u, 0x78u, 0x74u, 0xF3u, 0x48u, 0xCDu, 0xC9u, 0xC9u, 0x57u,
        0x08u, 0xA8u, 0x2Cu, 0xC9u, 0xC8u, 0xCFu, 0x53u, 0xA8u, 0xCAu, 0x2Cu, 0x48u, 0xCBu, 0xCCu, 0x49u, 0x55u, 0x04u,
        0x00u, 0x50u, 0x4Bu, 0x01u, 0x02u, 0x14u, 0x03u, 0x14u, 0x00u, 0x00u, 0x00u, 0x08u, 0x00u, 0x2Du, 0x90u, 0x91u,
        0x5Du, 0xD8u, 0xD3u, 0xAFu, 0xD7u, 0x18u, 0x00u, 0x00u, 0x00u, 0x72u, 0x00u, 0x00u, 0x00u, 0x0Du, 0x00u, 0x00u,
        0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x80u, 0x01u, 0x00u, 0x00u, 0x00u, 0x00u, 0x73u,
        0x75u, 0x62u, 0x2Fu, 0x64u, 0x61u, 0x74u, 0x61u, 0x2Eu, 0x6Au, 0x73u, 0x6Fu, 0x6Eu, 0x50u, 0x4Bu, 0x01u, 0x02u,
        0x14u, 0x03u, 0x14u, 0x00u, 0x00u, 0x00u, 0x08u, 0x00u, 0x2Du, 0x90u, 0x91u, 0x5Du, 0xD7u, 0xFBu, 0x18u, 0x3Bu,
        0x17u, 0x00u, 0x00u, 0x00u, 0x15u, 0x00u, 0x00u, 0x00u, 0x09u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
        0x00u, 0x00u, 0x00u, 0x00u, 0x80u, 0x01u, 0x43u, 0x00u, 0x00u, 0x00u, 0x68u, 0x65u, 0x6Cu, 0x6Cu, 0x6Fu, 0x2Eu,
        0x74u, 0x78u, 0x74u, 0x50u, 0x4Bu, 0x05u, 0x06u, 0x00u, 0x00u, 0x00u, 0x00u, 0x02u, 0x00u, 0x02u, 0x00u, 0x72u,
        0x00u, 0x00u, 0x00u, 0x81u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    };
    SCOPED_READER(r_py) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_OK, summa_zip_reader_open_memory(&r_py, py_zip, sizeof(py_zip)));
        SUMMA_TEST_ASSERT_EQ(2u, summa_zip_reader_count(&r_py));
        SCOPED_BYTES(b1, nullptr) {
            size_t l1 = 0u;
            SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_OK, summa_zip_reader_extract_by_name(&r_py, "hello.txt", 0u, &b1, &l1));
            SUMMA_TEST_ASSERT_EQ_STR("Hello Python zipfile!", (const char*)b1);
        }
        SCOPED_BYTES(b2, nullptr) {
            size_t l2 = 0u;
            SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_OK, summa_zip_reader_extract_by_name(&r_py, "sub/data.json", 0u, &b2, &l2));
            SUMMA_TEST_ASSERT_EQ(114u, l2);
        }
    }

    /* 2. Data-descriptor bit-3 ZIP */
    const uint8_t dd_zip[] = {
        0x50u, 0x4Bu, 0x03u, 0x04u, 0x14u, 0x00u, 0x08u, 0x00u, 0x08u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
        0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x08u, 0x00u, 0x00u, 0x00u,
        0x64u, 0x65u, 0x73u, 0x63u, 0x2Eu, 0x74u, 0x78u, 0x74u, 0x73u, 0x49u, 0x2Cu, 0x49u, 0x54u, 0x48u, 0x49u,
        0x2Du, 0x4Eu, 0x2Eu, 0xCAu, 0x2Cu, 0x28u, 0xC9u, 0x2Fu, 0x52u, 0x28u, 0x49u, 0x2Du, 0x2Eu, 0x51u, 0x28u,
        0x48u, 0xACu, 0xCCu, 0xC9u, 0x4Fu, 0x4Cu, 0x51u, 0x54u, 0x70u, 0xC1u, 0x27u, 0x0Bu, 0x00u, 0x50u, 0x4Bu,
        0x07u, 0x08u, 0xB9u, 0x78u, 0xB2u, 0x21u, 0x23u, 0x00u, 0x00u, 0x00u, 0x3Bu, 0x00u, 0x00u, 0x00u, 0x50u,
        0x4Bu, 0x01u, 0x02u, 0x14u, 0x00u, 0x14u, 0x00u, 0x08u, 0x00u, 0x08u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
        0xB9u, 0x78u, 0xB2u, 0x21u, 0x23u, 0x00u, 0x00u, 0x00u, 0x3Bu, 0x00u, 0x00u, 0x00u, 0x08u, 0x00u, 0x00u,
        0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
        0x64u, 0x65u, 0x73u, 0x63u, 0x2Eu, 0x74u, 0x78u, 0x74u, 0x50u, 0x4Bu, 0x05u, 0x06u, 0x00u, 0x00u, 0x00u,
        0x00u, 0x01u, 0x00u, 0x01u, 0x00u, 0x36u, 0x00u, 0x00u, 0x00u, 0x59u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    };
    SCOPED_READER(r_dd) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_OK, summa_zip_reader_open_memory(&r_dd, dd_zip, sizeof(dd_zip)));
        SCOPED_BYTES(out, nullptr) {
            size_t len = 0u;
            SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_OK, summa_zip_reader_extract_by_name(&r_dd, "desc.txt", 0u, &out, &len));
            SUMMA_TEST_ASSERT_EQ_STR("Data descriptor test payload! Data descriptor test payload!", (const char*)out);
        }
    }

    /* 3. File-backed writer + add_file + file-backed reader */
    char zip_path[128], src_path[128];
    snprintf(zip_path, sizeof(zip_path), "/tmp/summa_zip_test_%p.zip", (const void*)&zip_path);
    snprintf(src_path, sizeof(src_path), "/tmp/summa_zip_src_%p.dron", (const void*)&src_path);

    FILE* sf = fopen(src_path, "wb");
    SUMMA_TEST_ASSERT_NOT_NULL(sf);
    if (sf) {
        for (int i = 0; i < 40; i++) {
            fprintf(sf, "^Node {:idx %d :label \"repeat\"}\n", i);
        }
        fclose(sf);
    }

    SCOPED_WRITER(fw) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_OK, summa_zip_writer_open_file(&fw, zip_path));
        SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_OK, summa_zip_writer_add_file(&fw, "assets/nodes.dron", src_path, 6));
        SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_OK, summa_zip_writer_add_memory(&fw, "empty_f.bin", "", 0u, 0));
        SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_OK, summa_zip_writer_close(&fw));
    }

    SCOPED_READER(fr) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_OK, summa_zip_reader_open_file(&fr, zip_path));
        SUMMA_TEST_ASSERT_EQ(2u, summa_zip_reader_count(&fr));
        const SummaZipEntryInfo* e = summa_zip_reader_find(&fr, "assets/nodes.dron");
        SUMMA_TEST_ASSERT_NOT_NULL(e);
        SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_METHOD_DEFLATE, e->method);
        SCOPED_BYTES(ext, nullptr) {
            size_t ext_len = 0u;
            SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_OK,
                                 summa_zip_reader_extract_by_name(&fr, "assets/nodes.dron", 0u, &ext, &ext_len));
            SUMMA_TEST_ASSERT_EQ(e->uncompressed_size, (uint32_t)ext_len);
            SUMMA_TEST_ASSERT(strstr((const char*)ext, "^Node {:idx 39") != nullptr);
        }
    }

    remove(zip_path);
    remove(src_path);
}

void test_zip_errors_and_security(void) {
    /* Unsafe path rejected on write */
    SCOPED_WRITER(w_bad) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_OK, summa_zip_writer_open_memory(&w_bad));
        SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_ERR_UNSAFE_PATH,
                             summa_zip_writer_add_memory(&w_bad, "../evil.txt", "x", 1u, 0));
    }

    /* Truncated / corrupt EOCD */
    const uint8_t tiny[10] = {0x50u, 0x4Bu};
    SCOPED_READER(r_tiny) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_ERR_CORRUPT, summa_zip_reader_open_memory(&r_tiny, tiny, sizeof(tiny)));
    }

    /* Build base 1-entry archive to mutate cleanly */
    SCOPED_BYTES(arch, nullptr) {
        size_t arch_len = 0u;
        SCOPED_WRITER(w) {
            const char* body = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
            SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_OK, summa_zip_writer_open_memory(&w));
            SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_OK, summa_zip_writer_add_memory(&w, "a.txt", body, strlen(body), 6));
            SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_OK, summa_zip_writer_finish_memory(&w, &arch, &arch_len));
        }
        SCOPED_BYTES(mut, malloc(arch_len)) {
            SUMMA_TEST_ASSERT_NOT_NULL(mut);
            size_t cd_off = (size_t)arch[arch_len - 6u] | ((size_t)arch[arch_len - 5u] << 8u);

            /* CRC mismatch */
            memcpy(mut, arch, arch_len);
            mut[cd_off + 16u] ^= 0xFFu;
            SCOPED_READER(r_crc) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_OK, summa_zip_reader_open_memory(&r_crc, mut, arch_len));
                SCOPED_BYTES(out, nullptr) {
                    size_t len = 0u;
                    SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_ERR_CHECKSUM, summa_zip_reader_extract(&r_crc, 0u, 0u, &out, &len));
                }
            }

            /* Missing entry */
            memcpy(mut, arch, arch_len);
            SCOPED_READER(r_nf) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_OK, summa_zip_reader_open_memory(&r_nf, mut, arch_len));
                SCOPED_BYTES(out, nullptr) {
                    size_t len = 0u;
                    SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_ERR_NOT_FOUND,
                                         summa_zip_reader_extract_by_name(&r_nf, "nope.txt", 0u, &out, &len));
                }
                /* Output limit enforcement */
                SCOPED_BYTES(out_lim, nullptr) {
                    size_t len = 0u;
                    SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_ERR_OUTPUT_LIMIT,
                                         summa_zip_reader_extract(&r_nf, 0u, 16u, &out_lim, &len));
                }
            }

            /* Encrypted flag */
            memcpy(mut, arch, arch_len);
            mut[cd_off + 8u] |= 0x01u;
            SCOPED_READER(r_enc) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_OK, summa_zip_reader_open_memory(&r_enc, mut, arch_len));
                SCOPED_BYTES(out, nullptr) {
                    size_t len = 0u;
                    SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_ERR_UNSUPPORTED_FEATURE,
                                         summa_zip_reader_extract(&r_enc, 0u, 0u, &out, &len));
                }
            }

            /* Unsupported method 99 */
            memcpy(mut, arch, arch_len);
            mut[cd_off + 10u] = 99u;
            mut[cd_off + 11u] = 0u;
            SCOPED_READER(r_meth) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_OK, summa_zip_reader_open_memory(&r_meth, mut, arch_len));
                SCOPED_BYTES(out, nullptr) {
                    size_t len = 0u;
                    SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_ERR_UNSUPPORTED_METHOD,
                                         summa_zip_reader_extract(&r_meth, 0u, 0u, &out, &len));
                }
            }

            /* ZIP64 sentinel in EOCD total entries */
            memcpy(mut, arch, arch_len);
            mut[arch_len - 12u] = 0xFFu;
            mut[arch_len - 11u] = 0xFFu;
            SCOPED_READER(r_z64) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_ERR_UNSUPPORTED_FEATURE,
                                     summa_zip_reader_open_memory(&r_z64, mut, arch_len));
            }
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("zip", argc, argv);
    SUMMA_TEST_RUN(test_zip_safe_paths);
    SUMMA_TEST_RUN(test_zip_memory_store_and_deflate);
    SUMMA_TEST_RUN(test_zip_file_roundtrip_and_golden);
    SUMMA_TEST_RUN(test_zip_errors_and_security);
    return summa_test_end();
}
