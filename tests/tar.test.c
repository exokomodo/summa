#define SUMMA_DEFLATE_IMPLEMENTATION
#define SUMMA_TAR_IMPLEMENTATION
#include <summa/tar/tar.h>
#include <summa/tar/tar.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void destroy_tar_archive(SummaTarArchive ar) {
    summa_tar_archive_free(&ar);
}

static void destroy_tar_buffer(SummaTarBuffer buf) {
    summa_tar_buffer_free(&buf);
}

#define SCOPED_TAR_ARCHIVE(var) \
    SUMMA_TEST_SCOPED_VALUE(SummaTarArchive, var, (SummaTarArchive){0}, destroy_tar_archive)
#define SCOPED_TAR_BUF(var) SUMMA_TEST_SCOPED_VALUE(SummaTarBuffer, var, (SummaTarBuffer){0}, destroy_tar_buffer)

static void write_octal_field(uint8_t* dst, size_t width, uint64_t val) {
    dst[width - 1u] = 0u;
    for (size_t i = width - 1u; i > 0u; --i) {
        dst[i - 1u] = (uint8_t)('0' + (val & 7u));
        val >>= 3u;
    }
}

static void finalize_raw_header(uint8_t hdr[512]) {
    memset(hdr + 148u, ' ', 8u);
    uint64_t sum = 0u;
    for (size_t i = 0u; i < 512u; ++i) {
        sum += hdr[i];
    }
    for (size_t i = 6u; i > 0u; --i) {
        hdr[148u + i - 1u] = (uint8_t)('0' + (sum & 7u));
        sum >>= 3u;
    }
    hdr[154u] = 0u;
    hdr[155u] = (uint8_t)' ';
}

static void append_raw_bytes(SummaTarBuffer* buf, const void* src, size_t n) {
    uint8_t* next = (uint8_t*)realloc(buf->data, buf->len + n);
    SUMMA_TEST_ASSERT(next != nullptr);
    if (!next) {
        return;
    }
    buf->data = next;
    buf->cap  = buf->len + n;
    memcpy(buf->data + buf->len, src, n);
    buf->len += n;
}

static void append_raw_block_padded(SummaTarBuffer* buf, const void* src, size_t n) {
    if (n > 0u) {
        append_raw_bytes(buf, src, n);
    }
    size_t rem = n % 512u;
    if (rem != 0u) {
        uint8_t zeros[512];
        memset(zeros, 0, sizeof(zeros));
        append_raw_bytes(buf, zeros, 512u - rem);
    }
}

static void append_pax_record(SummaTarBuffer* pax, const char* key, const char* val) {
    char   line[512];
    size_t body = 1u + strlen(key) + 1u + strlen(val) + 1u;
    size_t digs = 1u;
    size_t tot  = digs + body;
    char   nb[32];
    for (int i = 0; i < 8; ++i) {
        int n = snprintf(nb, sizeof(nb), "%zu", tot);
        if ((size_t)n == digs) {
            break;
        }
        digs = (size_t)n;
        tot  = digs + body;
    }
    int m = snprintf(line, sizeof(line), "%zu %s=%s\n", tot, key, val);
    SUMMA_TEST_ASSERT(m > 0 && (size_t)m == tot);
    append_raw_bytes(pax, line, (size_t)m);
}

void test_tar_path_safety(void) {
    SUMMA_TEST_ASSERT(summa_tar_path_is_safe("file.txt"));
    SUMMA_TEST_ASSERT(summa_tar_path_is_safe("dir/sub/file.txt"));
    SUMMA_TEST_ASSERT(summa_tar_path_is_safe(".hidden"));
    SUMMA_TEST_ASSERT(summa_tar_path_is_safe("foo..bar/baz"));
    SUMMA_TEST_ASSERT(summa_tar_path_is_safe("a/./b/c"));

    SUMMA_TEST_ASSERT(!summa_tar_path_is_safe(nullptr));
    SUMMA_TEST_ASSERT(!summa_tar_path_is_safe(""));
    SUMMA_TEST_ASSERT(!summa_tar_path_is_safe("/etc/passwd"));
    SUMMA_TEST_ASSERT(!summa_tar_path_is_safe(".."));
    SUMMA_TEST_ASSERT(!summa_tar_path_is_safe("../secret"));
    SUMMA_TEST_ASSERT(!summa_tar_path_is_safe("a/../b"));
    SUMMA_TEST_ASSERT(!summa_tar_path_is_safe("a/.."));
    SUMMA_TEST_ASSERT(!summa_tar_path_is_safe("a\\b.txt"));
    SUMMA_TEST_ASSERT(!summa_tar_path_is_safe("C:foo.txt"));
}

void test_tar_ustar_roundtrip(void) {
    SCOPED_TAR_ARCHIVE(src)
    SCOPED_TAR_BUF(wire)
    SCOPED_TAR_ARCHIVE(dst) {
        summa_tar_archive_init(&src);
        summa_tar_archive_init(&dst);

        static const char    TEXT[] = "hello summa tar!\n";
        static const uint8_t BIN[]  = {0x00, 0x01, 0x7F, 0x80, 0xFE, 0xFF, 0x42};

        SUMMA_TEST_ASSERT(summa_tar_archive_add_dir(&src, "pkg/", 0755u, 1700000001) == SUMMA_TAR_OK);

        SummaTarEntry full;
        memset(&full, 0, sizeof(full));
        full.name  = "pkg/hello.txt";
        full.uname = "alice";
        full.gname = "staff";
        full.type  = SUMMA_TAR_TYPE_FILE;
        full.mode  = 0640u;
        full.uid   = 501u;
        full.gid   = 20u;
        full.mtime = 1700000123;
        full.data  = (uint8_t*)TEXT;
        full.size  = sizeof(TEXT) - 1u;
        SUMMA_TEST_ASSERT(summa_tar_archive_add_entry(&src, &full) == SUMMA_TAR_OK);

        SUMMA_TEST_ASSERT(summa_tar_archive_add_file(&src, "pkg/empty.bin", nullptr, 0u, 0644u, 1700000002) ==
                          SUMMA_TAR_OK);
        SUMMA_TEST_ASSERT(summa_tar_archive_add_file(&src, "pkg/raw.bin", BIN, sizeof(BIN), 0600u, 1700000003) ==
                          SUMMA_TAR_OK);
        SUMMA_TEST_ASSERT(summa_tar_archive_add_symlink(&src, "pkg/link", "hello.txt", 1700000004) == SUMMA_TAR_OK);

        SummaTarEntry hlink;
        memset(&hlink, 0, sizeof(hlink));
        hlink.name     = "pkg/hard.txt";
        hlink.linkname = "pkg/hello.txt";
        hlink.type     = SUMMA_TAR_TYPE_HARDLINK;
        hlink.mode     = 0644u;
        hlink.mtime    = 1700000005;
        SUMMA_TEST_ASSERT(summa_tar_archive_add_entry(&src, &hlink) == SUMMA_TAR_OK);

        /* ~180 char ASCII path that fits in ustar prefix+name split without PAX */
        char split_path[200];
        memset(split_path, 'a', 110u);
        split_path[110u] = '/';
        memset(split_path + 111u, 'b', 70u);
        split_path[181u] = '\0';
        SUMMA_TEST_ASSERT(summa_tar_archive_add_file(&src, split_path, TEXT, sizeof(TEXT) - 1u, 0644u, 1700000006) ==
                          SUMMA_TAR_OK);

        SUMMA_TEST_ASSERT(summa_tar_encode(&src, nullptr, &wire) == SUMMA_TAR_OK);
        SUMMA_TEST_ASSERT(wire.len % 512u == 0u);
        /* Verify no PAX 'x' header was emitted for standard ustar entries */
        for (size_t off = 0u; off + 512u <= wire.len; off += 512u) {
            if (wire.data[off] == 0u) {
                break;
            }
            SUMMA_TEST_ASSERT(wire.data[off + 156u] != (uint8_t)'x');
            uint64_t sz = 0u;
            SUMMA_TEST_ASSERT(summa_tar__parse_u64(wire.data + off + 124u, 12u, &sz));
            off += ((sz + 511u) / 512u) * 512u;
        }

        SummaTarDecodeOptions dopts = summa_tar_decode_options_default();
        dopts.strict_eof            = true;
        SUMMA_TEST_ASSERT(summa_tar_decode(wire.data, wire.len, &dopts, &dst) == SUMMA_TAR_OK);
        SUMMA_TEST_ASSERT_EQ_INT(7, (int)summa_tar_archive_count(&dst));

        const SummaTarEntry* e1 = summa_tar_archive_find(&dst, "pkg/hello.txt");
        SUMMA_TEST_ASSERT(e1 != nullptr);
        if (e1) {
            SUMMA_TEST_ASSERT_EQ_INT(SUMMA_TAR_TYPE_FILE, e1->type);
            SUMMA_TEST_ASSERT_EQ_INT(0640, (int)e1->mode);
            SUMMA_TEST_ASSERT_EQ_INT(501, (int)e1->uid);
            SUMMA_TEST_ASSERT_EQ_INT(20, (int)e1->gid);
            SUMMA_TEST_ASSERT_EQ_INT(1700000123, (int)e1->mtime);
            SUMMA_TEST_ASSERT_EQ_STR("alice", e1->uname);
            SUMMA_TEST_ASSERT_EQ_STR("staff", e1->gname);
            SUMMA_TEST_ASSERT_EQ_INT((int)(sizeof(TEXT) - 1u), (int)e1->size);
            SUMMA_TEST_ASSERT(memcmp(e1->data, TEXT, sizeof(TEXT) - 1u) == 0);
        }

        const SummaTarEntry* e_bin = summa_tar_archive_find(&dst, "pkg/raw.bin");
        SUMMA_TEST_ASSERT(e_bin != nullptr && e_bin->size == sizeof(BIN));
        if (e_bin) {
            SUMMA_TEST_ASSERT(memcmp(e_bin->data, BIN, sizeof(BIN)) == 0);
        }

        const SummaTarEntry* e_empty = summa_tar_archive_find(&dst, "pkg/empty.bin");
        SUMMA_TEST_ASSERT(e_empty != nullptr && e_empty->size == 0u && e_empty->data == nullptr);

        const SummaTarEntry* e_sym = summa_tar_archive_find(&dst, "pkg/link");
        SUMMA_TEST_ASSERT(e_sym != nullptr && e_sym->type == SUMMA_TAR_TYPE_SYMLINK);
        if (e_sym) {
            SUMMA_TEST_ASSERT_EQ_STR("hello.txt", e_sym->linkname);
        }

        const SummaTarEntry* e_h = summa_tar_archive_find(&dst, "pkg/hard.txt");
        SUMMA_TEST_ASSERT(e_h != nullptr && e_h->type == SUMMA_TAR_TYPE_HARDLINK);
        if (e_h) {
            SUMMA_TEST_ASSERT_EQ_STR("pkg/hello.txt", e_h->linkname);
        }

        const SummaTarEntry* e_split = summa_tar_archive_find(&dst, split_path);
        SUMMA_TEST_ASSERT(e_split != nullptr && e_split->size == sizeof(TEXT) - 1u);
    }
}

void test_tar_pax_extended_headers(void) {
    SCOPED_TAR_ARCHIVE(src)
    SCOPED_TAR_BUF(wire)
    SCOPED_TAR_BUF(wire_forced)
    SCOPED_TAR_ARCHIVE(dst)
    SCOPED_TAR_ARCHIVE(dst_forced)
    SCOPED_TAR_BUF(raw_g)
    SCOPED_TAR_BUF(pax_g)
    SCOPED_TAR_BUF(pax_x)
    SCOPED_TAR_ARCHIVE(dst_g) {
        summa_tar_archive_init(&src);
        summa_tar_archive_init(&dst);
        summa_tar_archive_init(&dst_forced);
        summa_tar_archive_init(&dst_g);

        char long_name[321];
        memset(long_name, 'x', 320u);
        long_name[320u] = '\0';

        char long_link[151];
        memset(long_link, 't', 150u);
        long_link[150u] = '\0';

        static const char DATA[] = "pax-payload";
        SUMMA_TEST_ASSERT(summa_tar_archive_add_file(&src, long_name, DATA, sizeof(DATA) - 1u, 0644u, -86400) ==
                          SUMMA_TAR_OK);
        SUMMA_TEST_ASSERT(summa_tar_archive_add_symlink(&src, "longsym", long_link, 1700000000) == SUMMA_TAR_OK);
        SUMMA_TEST_ASSERT(
            summa_tar_archive_add_file(&src, "docs/caf\xc3\xa9.txt", DATA, sizeof(DATA) - 1u, 0644u, 1700000010) ==
            SUMMA_TAR_OK);

        SUMMA_TEST_ASSERT(summa_tar_encode(&src, nullptr, &wire) == SUMMA_TAR_OK);
        SUMMA_TEST_ASSERT(summa_tar_decode(wire.data, wire.len, nullptr, &dst) == SUMMA_TAR_OK);
        SUMMA_TEST_ASSERT_EQ_INT(3, (int)summa_tar_archive_count(&dst));

        const SummaTarEntry* el = summa_tar_archive_find(&dst, long_name);
        SUMMA_TEST_ASSERT(el != nullptr);
        if (el) {
            SUMMA_TEST_ASSERT_EQ_INT(-86400, (int)el->mtime);
            SUMMA_TEST_ASSERT_EQ_INT((int)(sizeof(DATA) - 1u), (int)el->size);
            SUMMA_TEST_ASSERT(memcmp(el->data, DATA, sizeof(DATA) - 1u) == 0);
        }

        const SummaTarEntry* es = summa_tar_archive_find(&dst, "longsym");
        SUMMA_TEST_ASSERT(es != nullptr && es->linkname != nullptr);
        if (es && es->linkname) {
            SUMMA_TEST_ASSERT_EQ_STR(long_link, es->linkname);
        }

        const SummaTarEntry* eu = summa_tar_archive_find(&dst, "docs/caf\xc3\xa9.txt");
        SUMMA_TEST_ASSERT(eu != nullptr);

        SummaTarEncodeOptions fopts = summa_tar_encode_options_default();
        fopts.force_pax             = true;
        SUMMA_TEST_ASSERT(summa_tar_encode(&src, &fopts, &wire_forced) == SUMMA_TAR_OK);
        SUMMA_TEST_ASSERT(summa_tar_decode(wire_forced.data, wire_forced.len, nullptr, &dst_forced) == SUMMA_TAR_OK);
        SUMMA_TEST_ASSERT_EQ_INT(3, (int)summa_tar_archive_count(&dst_forced));

        /* Hand-crafted global 'g' header overridden on entry #2 by per-file 'x' header */
        append_pax_record(&pax_g, "uname", "global-user");
        append_pax_record(&pax_g, "gname", "global-group");
        append_pax_record(&pax_g, "mtime", "1600000000.250");

        uint8_t hdr[512];
        memset(hdr, 0, sizeof(hdr));
        memcpy(hdr, "pax_g", 5u);
        write_octal_field(hdr + 124u, 12u, (uint64_t)pax_g.len);
        hdr[156u] = (uint8_t)'g';
        finalize_raw_header(hdr);
        append_raw_bytes(&raw_g, hdr, 512u);
        append_raw_block_padded(&raw_g, pax_g.data, pax_g.len);

        memset(hdr, 0, sizeof(hdr));
        memcpy(hdr, "first.txt", 9u);
        write_octal_field(hdr + 100u, 8u, 0644u);
        write_octal_field(hdr + 124u, 12u, 2u);
        hdr[156u] = (uint8_t)'0';
        finalize_raw_header(hdr);
        append_raw_bytes(&raw_g, hdr, 512u);
        append_raw_block_padded(&raw_g, "ok", 2u);

        append_pax_record(&pax_x, "uname", "local-user");
        append_pax_record(&pax_x, "mtime", "1700000999.5");
        memset(hdr, 0, sizeof(hdr));
        memcpy(hdr, "pax_x", 5u);
        write_octal_field(hdr + 124u, 12u, (uint64_t)pax_x.len);
        hdr[156u] = (uint8_t)'x';
        finalize_raw_header(hdr);
        append_raw_bytes(&raw_g, hdr, 512u);
        append_raw_block_padded(&raw_g, pax_x.data, pax_x.len);

        memset(hdr, 0, sizeof(hdr));
        memcpy(hdr, "second.txt", 10u);
        write_octal_field(hdr + 100u, 8u, 0644u);
        write_octal_field(hdr + 124u, 12u, 2u);
        hdr[156u] = (uint8_t)'0';
        finalize_raw_header(hdr);
        append_raw_bytes(&raw_g, hdr, 512u);
        append_raw_block_padded(&raw_g, "hi", 2u);

        memset(hdr, 0, sizeof(hdr));
        append_raw_bytes(&raw_g, hdr, 512u);
        append_raw_bytes(&raw_g, hdr, 512u);

        SUMMA_TEST_ASSERT(summa_tar_decode(raw_g.data, raw_g.len, nullptr, &dst_g) == SUMMA_TAR_OK);
        SUMMA_TEST_ASSERT_EQ_INT(2, (int)summa_tar_archive_count(&dst_g));
        const SummaTarEntry* f1 = summa_tar_archive_find(&dst_g, "first.txt");
        const SummaTarEntry* f2 = summa_tar_archive_find(&dst_g, "second.txt");
        SUMMA_TEST_ASSERT(f1 != nullptr && f2 != nullptr);
        if (f1 && f2) {
            SUMMA_TEST_ASSERT_EQ_STR("global-user", f1->uname);
            SUMMA_TEST_ASSERT_EQ_STR("global-group", f1->gname);
            SUMMA_TEST_ASSERT_EQ_INT(1600000000, (int)f1->mtime);
            SUMMA_TEST_ASSERT_EQ_STR("local-user", f2->uname);
            SUMMA_TEST_ASSERT_EQ_STR("global-group", f2->gname);
            SUMMA_TEST_ASSERT_EQ_INT(1700000999, (int)f2->mtime);
        }
    }
}

void test_tar_gnu_longname_and_base256(void) {
    SCOPED_TAR_BUF(raw)
    SCOPED_TAR_ARCHIVE(dst) {
        summa_tar_archive_init(&dst);

        char long_name[140];
        memset(long_name, 'g', 139u);
        long_name[139u] = '\0';
        size_t ln_bytes = strlen(long_name) + 1u;

        char long_link[130];
        memset(long_link, 'l', 129u);
        long_link[129u] = '\0';
        size_t ll_bytes = strlen(long_link) + 1u;

        uint8_t hdr[512];
        memset(hdr, 0, sizeof(hdr));
        memcpy(hdr, "././@LongLink", 13u);
        write_octal_field(hdr + 124u, 12u, (uint64_t)ln_bytes);
        hdr[156u] = (uint8_t)'L';
        finalize_raw_header(hdr);
        append_raw_bytes(&raw, hdr, 512u);
        append_raw_block_padded(&raw, long_name, ln_bytes);

        memset(hdr, 0, sizeof(hdr));
        memcpy(hdr, "././@LongLink", 13u);
        write_octal_field(hdr + 124u, 12u, (uint64_t)ll_bytes);
        hdr[156u] = (uint8_t)'K';
        finalize_raw_header(hdr);
        append_raw_bytes(&raw, hdr, 512u);
        append_raw_block_padded(&raw, long_link, ll_bytes);

        memset(hdr, 0, sizeof(hdr));
        memcpy(hdr, "short", 5u);
        write_octal_field(hdr + 100u, 8u, 0777u);
        /* Base-256 size = 0 (positive marker 0x80) and negative mtime = -5 (0xFF...) */
        hdr[124u] = 0x80u;
        memset(hdr + 136u, 0xFFu, 11u);
        hdr[147u] = 0xFBu; /* -5 in two's complement */
        hdr[156u] = (uint8_t)'2';
        finalize_raw_header(hdr);
        append_raw_bytes(&raw, hdr, 512u);

        /* Second entry with base-256 size = 4 */
        memset(hdr, 0, sizeof(hdr));
        memcpy(hdr, "b256.bin", 8u);
        write_octal_field(hdr + 100u, 8u, 0644u);
        hdr[124u] = 0x80u;
        hdr[135u] = 4u;
        hdr[156u] = (uint8_t)'0';
        finalize_raw_header(hdr);
        append_raw_bytes(&raw, hdr, 512u);
        append_raw_block_padded(&raw, "WXYZ", 4u);

        memset(hdr, 0, sizeof(hdr));
        append_raw_bytes(&raw, hdr, 512u);
        append_raw_bytes(&raw, hdr, 512u);

        SUMMA_TEST_ASSERT(summa_tar_decode(raw.data, raw.len, nullptr, &dst) == SUMMA_TAR_OK);
        SUMMA_TEST_ASSERT_EQ_INT(2, (int)summa_tar_archive_count(&dst));

        const SummaTarEntry* e0 = summa_tar_archive_at(&dst, 0u);
        SUMMA_TEST_ASSERT(e0 != nullptr);
        if (e0) {
            SUMMA_TEST_ASSERT_EQ_STR(long_name, e0->name);
            SUMMA_TEST_ASSERT_EQ_STR(long_link, e0->linkname);
            SUMMA_TEST_ASSERT_EQ_INT(-5, (int)e0->mtime);
        }

        const SummaTarEntry* e1 = summa_tar_archive_at(&dst, 1u);
        SUMMA_TEST_ASSERT(e1 != nullptr && e1->size == 4u);
        if (e1) {
            SUMMA_TEST_ASSERT(memcmp(e1->data, "WXYZ", 4u) == 0);
        }
    }
}

typedef struct {
    size_t count;
    size_t stop_at;
} StreamState;

static bool count_cb(const SummaTarEntry* entry, const uint8_t* data, size_t size, void* user_ctx) {
    (void)entry;
    (void)data;
    (void)size;
    StreamState* st = (StreamState*)user_ctx;
    st->count++;
    return st->stop_at == 0u || st->count < st->stop_at;
}

void test_tar_gz_roundtrip(void) {
    SCOPED_TAR_ARCHIVE(src)
    SCOPED_TAR_BUF(tgz)
    SCOPED_TAR_ARCHIVE(dst) {
        summa_tar_archive_init(&src);
        summa_tar_archive_init(&dst);

        char payload[4096];
        for (size_t i = 0u; i < sizeof(payload); ++i) {
            payload[i] = (char)('A' + (i % 26u));
        }
        SUMMA_TEST_ASSERT(summa_tar_archive_add_dir(&src, "bundle/", 0755u, 1700000000) == SUMMA_TAR_OK);
        SUMMA_TEST_ASSERT(summa_tar_archive_add_file(
                              &src, "bundle/a.txt", payload, sizeof(payload), 0644u, 1700000001) == SUMMA_TAR_OK);
        SUMMA_TEST_ASSERT(summa_tar_archive_add_file(
                              &src, "bundle/b.txt", payload, sizeof(payload), 0644u, 1700000002) == SUMMA_TAR_OK);

        SUMMA_TEST_ASSERT(summa_tar_gz_encode(&src, nullptr, &tgz) == SUMMA_TAR_OK);
        SUMMA_TEST_ASSERT(tgz.len > 18u && tgz.data[0] == 0x1Fu && tgz.data[1] == 0x8Bu);
        SUMMA_TEST_ASSERT(tgz.len < sizeof(payload)); /* highly compressible */

        SUMMA_TEST_ASSERT(summa_tar_gz_decode(tgz.data, tgz.len, nullptr, &dst) == SUMMA_TAR_OK);
        SUMMA_TEST_ASSERT_EQ_INT(3, (int)summa_tar_archive_count(&dst));
        const SummaTarEntry* ea = summa_tar_archive_find(&dst, "bundle/a.txt");
        SUMMA_TEST_ASSERT(ea != nullptr && ea->size == sizeof(payload));
        if (ea) {
            SUMMA_TEST_ASSERT(memcmp(ea->data, payload, sizeof(payload)) == 0);
        }

        StreamState st = {.count = 0u, .stop_at = 0u};
        SUMMA_TEST_ASSERT(summa_tar_gz_read_stream(tgz.data, tgz.len, nullptr, count_cb, &st) == SUMMA_TAR_OK);
        SUMMA_TEST_ASSERT_EQ_INT(3, (int)st.count);
    }
}

void test_tar_streaming_and_abort(void) {
    SCOPED_TAR_ARCHIVE(src)
    SCOPED_TAR_BUF(wire) {
        summa_tar_archive_init(&src);
        SUMMA_TEST_ASSERT(summa_tar_archive_add_file(&src, "1.txt", "one", 3u, 0644u, 0) == SUMMA_TAR_OK);
        SUMMA_TEST_ASSERT(summa_tar_archive_add_file(&src, "2.txt", "two", 3u, 0644u, 0) == SUMMA_TAR_OK);
        SUMMA_TEST_ASSERT(summa_tar_archive_add_file(&src, "3.txt", "three", 5u, 0644u, 0) == SUMMA_TAR_OK);
        SUMMA_TEST_ASSERT(summa_tar_encode(&src, nullptr, &wire) == SUMMA_TAR_OK);

        StreamState all = {.count = 0u, .stop_at = 0u};
        SUMMA_TEST_ASSERT(summa_tar_read_stream(wire.data, wire.len, nullptr, count_cb, &all) == SUMMA_TAR_OK);
        SUMMA_TEST_ASSERT_EQ_INT(3, (int)all.count);

        StreamState abort2 = {.count = 0u, .stop_at = 2u};
        SUMMA_TEST_ASSERT(summa_tar_read_stream(wire.data, wire.len, nullptr, count_cb, &abort2) ==
                          SUMMA_TAR_ERR_ABORTED);
        SUMMA_TEST_ASSERT_EQ_INT(2, (int)abort2.count);
    }
}

void test_tar_errors_and_limits(void) {
    SCOPED_TAR_ARCHIVE(src)
    SCOPED_TAR_BUF(wire)
    SCOPED_TAR_ARCHIVE(unsafe_src)
    SCOPED_TAR_BUF(unsafe_wire)
    SCOPED_TAR_ARCHIVE(dst) {
        summa_tar_archive_init(&src);
        summa_tar_archive_init(&unsafe_src);
        summa_tar_archive_init(&dst);

        SUMMA_TEST_ASSERT(summa_tar_archive_add_file(&src, "a.txt", "0123456789", 10u, 0644u, 0) == SUMMA_TAR_OK);
        SUMMA_TEST_ASSERT(summa_tar_archive_add_file(&src, "b.txt", "abcdefghij", 10u, 0644u, 0) == SUMMA_TAR_OK);
        SUMMA_TEST_ASSERT(summa_tar_encode(&src, nullptr, &wire) == SUMMA_TAR_OK);

        /* Truncated */
        SUMMA_TEST_ASSERT(summa_tar_decode(wire.data, 100u, nullptr, &dst) == SUMMA_TAR_ERR_TRUNCATED);
        SUMMA_TEST_ASSERT(summa_tar_decode(wire.data, 600u, nullptr, &dst) == SUMMA_TAR_ERR_TRUNCATED);

        /* Checksum mismatch */
        wire.data[0] ^= 0x01u;
        SUMMA_TEST_ASSERT(summa_tar_decode(wire.data, wire.len, nullptr, &dst) == SUMMA_TAR_ERR_CHECKSUM);
        wire.data[0] ^= 0x01u;

        /* Strict EOF missing zero block */
        SummaTarDecodeOptions strict = summa_tar_decode_options_default();
        strict.strict_eof            = true;
        SUMMA_TEST_ASSERT(summa_tar_decode(wire.data, wire.len - 512u, &strict, &dst) == SUMMA_TAR_ERR_TRUNCATED);

        /* Limits */
        SummaTarDecodeOptions lim = summa_tar_decode_options_default();
        lim.max_entries           = 1u;
        SUMMA_TEST_ASSERT(summa_tar_decode(wire.data, wire.len, &lim, &dst) == SUMMA_TAR_ERR_LIMIT);

        lim                 = summa_tar_decode_options_default();
        lim.max_entry_bytes = 5u;
        SUMMA_TEST_ASSERT(summa_tar_decode(wire.data, wire.len, &lim, &dst) == SUMMA_TAR_ERR_LIMIT);

        lim                 = summa_tar_decode_options_default();
        lim.max_total_bytes = 15u;
        SUMMA_TEST_ASSERT(summa_tar_decode(wire.data, wire.len, &lim, &dst) == SUMMA_TAR_ERR_LIMIT);

        /* Unsafe path rejected by default, allowed when opted out */
        SUMMA_TEST_ASSERT(summa_tar_archive_add_file(&unsafe_src, "../evil.txt", "x", 1u, 0644u, 0) == SUMMA_TAR_OK);
        SUMMA_TEST_ASSERT(summa_tar_encode(&unsafe_src, nullptr, &unsafe_wire) == SUMMA_TAR_OK);
        SUMMA_TEST_ASSERT(summa_tar_decode(unsafe_wire.data, unsafe_wire.len, nullptr, &dst) ==
                          SUMMA_TAR_ERR_UNSAFE_PATH);

        SummaTarDecodeOptions allow = summa_tar_decode_options_default();
        allow.reject_unsafe_paths   = false;
        SUMMA_TEST_ASSERT(summa_tar_decode(unsafe_wire.data, unsafe_wire.len, &allow, &dst) == SUMMA_TAR_OK);
        SUMMA_TEST_ASSERT_EQ_INT(1, (int)summa_tar_archive_count(&dst));

        /* Corrupt gzip */
        static const uint8_t BAD_GZ[] = {0x00, 0x01, 0x02, 0x03};
        SUMMA_TEST_ASSERT(summa_tar_gz_decode(BAD_GZ, sizeof(BAD_GZ), nullptr, &dst) == SUMMA_TAR_ERR_GZIP);
    }
}

int main(int argc, char** argv) {
    summa_test_begin("tar", argc, argv);
    SUMMA_TEST_RUN(test_tar_path_safety);
    SUMMA_TEST_RUN(test_tar_ustar_roundtrip);
    SUMMA_TEST_RUN(test_tar_pax_extended_headers);
    SUMMA_TEST_RUN(test_tar_gnu_longname_and_base256);
    SUMMA_TEST_RUN(test_tar_gz_roundtrip);
    SUMMA_TEST_RUN(test_tar_streaming_and_abort);
    SUMMA_TEST_RUN(test_tar_errors_and_limits);
    return summa_test_end();
}
