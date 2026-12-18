#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#define SUMMA_DEFLATE_IMPLEMENTATION
#include <summa/deflate/deflate.h>
#include <summa/deflate/deflate.h> /* verify include guard */

#include <stdlib.h>
#include <string.h>

typedef uint8_t* DeflateTestBytePtr;

static void free_deflate_res(SummaDeflateResult r) {
    summa_deflate_result_free(&r);
}

static void free_byte_buf(DeflateTestBytePtr p) {
    free(p);
}

#define SCOPED_RES(var, init) SUMMA_TEST_SCOPED_VALUE(SummaDeflateResult, var, init, free_deflate_res)
#define SCOPED_BYTES(var, n) SUMMA_TEST_SCOPED_VALUE(DeflateTestBytePtr, var, malloc(n), free_byte_buf)

static uint32_t xorshift32(uint32_t* s) {
    uint32_t x = *s;
    x ^= x << 13u;
    x ^= x >> 17u;
    x ^= x << 5u;
    *s = x;
    return x;
}

static void assert_roundtrip_all_codecs(const uint8_t* src, size_t len, int level) {
    SummaDeflateCompressOptions   copts = {.level = level};
    SummaDeflateDecompressOptions dopts = summa_deflate_decompress_options_default();
    dopts.reject_trailing               = true;

    SCOPED_RES(d_comp, summa_deflate_compress(src, len, &copts)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_OK, d_comp.error);
        SUMMA_TEST_ASSERT_NOT_NULL(d_comp.data);
        SUMMA_TEST_ASSERT_EQ(len, d_comp.bytes_consumed);
        SCOPED_RES(d_out, summa_deflate_decompress(d_comp.data, d_comp.len, &dopts)) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_OK, d_out.error);
            SUMMA_TEST_ASSERT_NOT_NULL(d_out.data);
            SUMMA_TEST_ASSERT_EQ(len, d_out.len);
            SUMMA_TEST_ASSERT_EQ(d_comp.len, d_out.bytes_consumed);
            if (len > 0u) {
                SUMMA_TEST_ASSERT_EQ(0, memcmp(src, d_out.data, len));
            }
        }
    }

    SCOPED_RES(z_comp, summa_zlib_compress(src, len, &copts)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_OK, z_comp.error);
        SUMMA_TEST_ASSERT_NOT_NULL(z_comp.data);
        SCOPED_RES(z_out, summa_zlib_decompress(z_comp.data, z_comp.len, &dopts)) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_OK, z_out.error);
            SUMMA_TEST_ASSERT_NOT_NULL(z_out.data);
            SUMMA_TEST_ASSERT_EQ(len, z_out.len);
            SUMMA_TEST_ASSERT_EQ(z_comp.len, z_out.bytes_consumed);
            if (len > 0u) {
                SUMMA_TEST_ASSERT_EQ(0, memcmp(src, z_out.data, len));
            }
        }
    }

    SCOPED_RES(g_comp, summa_gzip_compress(src, len, &copts)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_OK, g_comp.error);
        SUMMA_TEST_ASSERT_NOT_NULL(g_comp.data);
        SCOPED_RES(g_out, summa_gzip_decompress(g_comp.data, g_comp.len, &dopts)) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_OK, g_out.error);
            SUMMA_TEST_ASSERT_NOT_NULL(g_out.data);
            SUMMA_TEST_ASSERT_EQ(len, g_out.len);
            SUMMA_TEST_ASSERT_EQ(g_comp.len, g_out.bytes_consumed);
            if (len > 0u) {
                SUMMA_TEST_ASSERT_EQ(0, memcmp(src, g_out.data, len));
            }
        }
    }
}

void test_deflate_checksums(void) {
    const uint8_t digits[] = "123456789";
    SUMMA_TEST_ASSERT_EQ(UINT32_C(0), summa_deflate_crc32(0u, nullptr, 0u));
    SUMMA_TEST_ASSERT_EQ(UINT32_C(0xCBF43926), summa_deflate_crc32(0u, digits, 9u));

    uint32_t inc_crc = summa_deflate_crc32(0u, digits, 4u);
    inc_crc          = summa_deflate_crc32(inc_crc, digits + 4u, 5u);
    SUMMA_TEST_ASSERT_EQ(UINT32_C(0xCBF43926), inc_crc);

    SUMMA_TEST_ASSERT_EQ(UINT32_C(1), summa_deflate_adler32(0u, nullptr, 0u));
    SUMMA_TEST_ASSERT_EQ(UINT32_C(0x091E01DE), summa_deflate_adler32(SUMMA_DEFLATE_ADLER32_INIT, digits, 9u));

    const uint8_t wiki[] = "Wikipedia";
    SUMMA_TEST_ASSERT_EQ(UINT32_C(0x11E60398), summa_deflate_adler32(SUMMA_DEFLATE_ADLER32_INIT, wiki, 9u));

    uint32_t inc_adler = summa_deflate_adler32(SUMMA_DEFLATE_ADLER32_INIT, wiki, 4u);
    inc_adler          = summa_deflate_adler32(inc_adler, wiki + 4u, 5u);
    SUMMA_TEST_ASSERT_EQ(UINT32_C(0x11E60398), inc_adler);
}

void test_deflate_golden_vectors(void) {
    SummaDeflateDecompressOptions strict = summa_deflate_decompress_options_default();
    strict.reject_trailing               = true;

    const uint8_t raw_stored[] = {0x01u, 0x05u, 0x00u, 0xFAu, 0xFFu, 0x48u, 0x65u, 0x6Cu, 0x6Cu, 0x6Fu};
    SCOPED_RES(r1, summa_deflate_decompress(raw_stored, sizeof(raw_stored), &strict)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_OK, r1.error);
        SUMMA_TEST_ASSERT_EQ(5u, r1.len);
        SUMMA_TEST_ASSERT_EQ_STR("Hello", (const char*)r1.data);
        SUMMA_TEST_ASSERT_EQ(sizeof(raw_stored), r1.bytes_consumed);
    }

    const uint8_t raw_fixed[] = {
        0xF3u, 0x48u, 0xCDu, 0xC9u, 0xC9u, 0x57u, 0x08u, 0x2Eu, 0xCDu, 0xCDu, 0x4Du,
        0x54u, 0x70u, 0x71u, 0x75u, 0xF3u, 0x71u, 0x0Cu, 0x71u, 0x55u, 0x04u, 0x00u,
    };
    SCOPED_RES(r2, summa_deflate_decompress(raw_fixed, sizeof(raw_fixed), &strict)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_OK, r2.error);
        SUMMA_TEST_ASSERT_EQ_STR("Hello Summa DEFLATE!", (const char*)r2.data);
    }

    const uint8_t raw_dyn[] = {
        0xABu, 0x56u, 0xCAu, 0x4Cu, 0x51u, 0xB2u, 0x32u, 0xD4u, 0x51u, 0xCAu, 0xCEu, 0xCCu, 0x03u, 0x32u, 0x94u,
        0x0Au, 0x72u, 0x12u, 0x2Bu, 0x53u, 0x8Bu, 0x94u, 0x74u, 0x94u, 0x12u, 0x73u, 0x32u, 0xCBu, 0x52u, 0x95u,
        0xACu, 0x4Au, 0x8Au, 0x4Au, 0x53u, 0x75u, 0x94u, 0x32u, 0x0Au, 0x80u, 0x6Au, 0x0Cu, 0x0Cu, 0x74u, 0x94u,
        0x4Au, 0x12u, 0xD3u, 0x8Bu, 0x95u, 0xACu, 0xA2u, 0x95u, 0x12u, 0x81u, 0x2Au, 0x92u, 0x80u, 0x38u, 0x59u,
        0x29u, 0xB6u, 0x96u, 0xABu, 0x7Au, 0xD4u, 0x8Cu, 0x61u, 0x6Bu, 0x06u, 0x00u,
    };
    SCOPED_RES(r3, summa_deflate_decompress(raw_dyn, sizeof(raw_dyn), &strict)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_OK, r3.error);
        const char* row  = "{\"id\":1,\"kind\":\"player\",\"alive\":true,\"hp\":100,\"tags\":[\"a\",\"b\",\"c\"]}\n";
        size_t      rlen = strlen(row);
        SUMMA_TEST_ASSERT_EQ(rlen * 8u, r3.len);
        for (size_t k = 0u; k < 8u; k++) {
            SUMMA_TEST_ASSERT_EQ(0, memcmp(r3.data + k * rlen, row, rlen));
        }
    }

    const uint8_t zlib_digits[] = {
        0x78u,
        0x9Cu,
        0x33u,
        0x34u,
        0x32u,
        0x36u,
        0x31u,
        0x35u,
        0x33u,
        0xB7u,
        0xB0u,
        0x04u,
        0x00u,
        0x09u,
        0x1Eu,
        0x01u,
        0xDEu,
    };
    SCOPED_RES(r4, summa_zlib_decompress(zlib_digits, sizeof(zlib_digits), &strict)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_OK, r4.error);
        SUMMA_TEST_ASSERT_EQ_STR("123456789", (const char*)r4.data);
    }

    const uint8_t gz_meta[] = {
        0x1Fu, 0x8Bu, 0x08u, 0x1Eu, 0x78u, 0x56u, 0x34u, 0x12u, 0x00u, 0x03u, 0x03u, 0x00u, 0xAAu, 0xBBu, 0xCCu,
        0x68u, 0x65u, 0x6Cu, 0x6Cu, 0x6Fu, 0x2Eu, 0x74u, 0x78u, 0x74u, 0x00u, 0x73u, 0x75u, 0x6Du, 0x6Du, 0x61u,
        0x2Du, 0x63u, 0x6Fu, 0x6Du, 0x6Du, 0x65u, 0x6Eu, 0x74u, 0x00u, 0xE7u, 0x6Cu, 0x73u, 0xAFu, 0xCAu, 0x2Cu,
        0x50u, 0xC8u, 0x4Du, 0x2Du, 0x49u, 0x4Cu, 0x49u, 0x2Cu, 0x49u, 0x54u, 0x50u, 0x53u, 0xC8u, 0x2Du, 0xCDu,
        0x29u, 0xC9u, 0xD4u, 0xCDu, 0x4Du, 0xCDu, 0x4Du, 0x4Au, 0x2Du, 0x52u, 0x28u, 0x49u, 0x2Du, 0x2Eu, 0x51u,
        0x04u, 0x00u, 0xAEu, 0x5Eu, 0x5Bu, 0x19u, 0x22u, 0x00u, 0x00u, 0x00u,
    };
    SCOPED_RES(r5, summa_gzip_decompress(gz_meta, sizeof(gz_meta), &strict)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_OK, r5.error);
        SUMMA_TEST_ASSERT_EQ_STR("Gzip metadata & multi-member test!", (const char*)r5.data);
    }

    const uint8_t gz_two[] = {
        0x1Fu, 0x8Bu, 0x08u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x02u, 0xFFu, 0x73u, 0xCBu, 0x2Cu, 0x2Au,
        0x2Eu, 0x51u, 0x00u, 0x00u, 0xCAu, 0x7Fu, 0x5Du, 0x1Bu, 0x06u, 0x00u, 0x00u, 0x00u, 0x1Fu, 0x8Bu,
        0x08u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x02u, 0xFFu, 0x0Bu, 0x4Eu, 0x4Du, 0xCEu, 0xCFu, 0x4Bu,
        0x51u, 0x04u, 0x00u, 0xA2u, 0x00u, 0x0Eu, 0x65u, 0x07u, 0x00u, 0x00u, 0x00u,
    };
    SCOPED_RES(r6, summa_gzip_decompress(gz_two, sizeof(gz_two), &strict)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_OK, r6.error);
        SUMMA_TEST_ASSERT_EQ_STR("First Second!", (const char*)r6.data);
    }
}

void test_deflate_roundtrip_levels(void) {
    const int levels[] = {0, 1, 3, 6, 9};
    for (size_t li = 0u; li < sizeof(levels) / sizeof(levels[0]); li++) {
        int lvl = levels[li];
        assert_roundtrip_all_codecs((const uint8_t*)"", 0u, lvl);
        assert_roundtrip_all_codecs((const uint8_t*)"X", 1u, lvl);
        assert_roundtrip_all_codecs((const uint8_t*)"The quick brown fox jumps over the lazy dog.", 44u, lvl);
    }

    /* Long RLE ('A' * 100000) & periodic ("abc" * 20000) */
    SCOPED_BYTES(rle_buf, 100000u) {
        SUMMA_TEST_ASSERT_NOT_NULL(rle_buf);
        memset(rle_buf, 'A', 100000u);
        for (size_t li = 0u; li < sizeof(levels) / sizeof(levels[0]); li++) {
            assert_roundtrip_all_codecs(rle_buf, 100000u, levels[li]);
        }
        SummaDeflateCompressOptions fast = {.level = 6};
        SCOPED_RES(comp, summa_deflate_compress(rle_buf, 100000u, &fast)) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_OK, comp.error);
            SUMMA_TEST_ASSERT(comp.len < 1000u);
        }
    }

    SCOPED_BYTES(abc_buf, 60000u) {
        SUMMA_TEST_ASSERT_NOT_NULL(abc_buf);
        for (size_t i = 0u; i < 60000u; i++) {
            abc_buf[i] = (uint8_t)('a' + (i % 3u));
        }
        assert_roundtrip_all_codecs(abc_buf, 60000u, 1);
        assert_roundtrip_all_codecs(abc_buf, 60000u, 6);
        assert_roundtrip_all_codecs(abc_buf, 60000u, 9);
    }

    /* Structured repetitive JSON/DRON corpus (~40 KiB, check ratio < 0.35) */
    const char* row  = "^Entity {:id #ref/item-01 :name \"Orbital Drone\" :hp 100 :pos [1.5 2.5 -0.25]}\n";
    size_t      rlen = strlen(row);
    size_t      nrep = 500u;
    SCOPED_BYTES(dron_buf, rlen * nrep) {
        SUMMA_TEST_ASSERT_NOT_NULL(dron_buf);
        for (size_t i = 0u; i < nrep; i++) {
            memcpy(dron_buf + i * rlen, row, rlen);
            dron_buf[i * rlen + 20u] = (uint8_t)('0' + (i % 10u));
        }
        assert_roundtrip_all_codecs(dron_buf, rlen * nrep, 6);
        SCOPED_RES(comp, summa_deflate_compress(dron_buf, rlen * nrep, nullptr)) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_OK, comp.error);
            SUMMA_TEST_ASSERT((double)comp.len < 0.35 * (double)(rlen * nrep));
        }
    }

    /* Incompressible PRNG (65536 bytes): stored fallback keeps overhead tiny */
    SCOPED_BYTES(rand_buf, 65536u) {
        SUMMA_TEST_ASSERT_NOT_NULL(rand_buf);
        uint32_t rng = UINT32_C(0xA5A51234);
        for (size_t i = 0u; i < 65536u; i++) {
            rand_buf[i] = (uint8_t)(xorshift32(&rng) >> 16u);
        }
        assert_roundtrip_all_codecs(rand_buf, 65536u, 6);
        SCOPED_RES(comp, summa_deflate_compress(rand_buf, 65536u, nullptr)) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_OK, comp.error);
            SUMMA_TEST_ASSERT(comp.len <= 65536u + 64u);
        }
    }

    /* Large multi-block payload (> 140 KiB mixing PRNG + repeats) */
    SCOPED_BYTES(big_buf, 150000u) {
        SUMMA_TEST_ASSERT_NOT_NULL(big_buf);
        uint32_t rng = UINT32_C(0x13572468);
        for (size_t i = 0u; i < 150000u; i++) {
            if ((i % 256u) < 128u) {
                big_buf[i] = (uint8_t)('A' + (i % 13u));
            } else {
                big_buf[i] = (uint8_t)(xorshift32(&rng) & 0xFFu);
            }
        }
        assert_roundtrip_all_codecs(big_buf, 150000u, 1);
        assert_roundtrip_all_codecs(big_buf, 150000u, 6);
        assert_roundtrip_all_codecs(big_buf, 150000u, 9);
    }

    /* Pathological Fibonacci-frequency payload triggering 15-bit Huffman length-limiting */
    size_t fib_total = 0u;
    size_t fibs[22]  = {1u, 1u};
    for (size_t i = 2u; i < 22u; i++) {
        fibs[i] = fibs[i - 1u] + fibs[i - 2u];
    }
    for (size_t i = 0u; i < 22u; i++) {
        fib_total += fibs[i];
    }
    SCOPED_BYTES(fib_buf, fib_total) {
        SUMMA_TEST_ASSERT_NOT_NULL(fib_buf);
        size_t off = 0u;
        for (size_t i = 0u; i < 22u; i++) {
            memset(fib_buf + off, (int)('A' + i), fibs[i]);
            off += fibs[i];
        }
        assert_roundtrip_all_codecs(fib_buf, fib_total, 6);
        assert_roundtrip_all_codecs(fib_buf, fib_total, 9);
    }
}

void test_deflate_gzip_metadata_and_multimember(void) {
    const uint8_t payload_a[] = "Member alpha payload -- summa/deflate.";
    const uint8_t payload_b[] = "Member beta payload -- multi-member gzip!";

    SummaGzipHeader hdr = {
        .mtime        = UINT32_C(1700000000),
        .os           = 3u,
        .filename     = "alpha.dron",
        .comment      = "created by summa/deflate",
        .include_hcrc = true,
    };
    SummaDeflateCompressOptions copts = {.level = 6};

    SCOPED_RES(ga, summa_gzip_compress_ex(payload_a, sizeof(payload_a) - 1u, &copts, &hdr))
    SCOPED_RES(gb, summa_gzip_compress(payload_b, sizeof(payload_b) - 1u, &copts)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_OK, ga.error);
        SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_OK, gb.error);
        SUMMA_TEST_ASSERT_EQ((uint8_t)0x1Au, ga.data[3]); /* FHCRC | FNAME | FCOMMENT */

        size_t combined_len = ga.len + gb.len;
        SCOPED_BYTES(combined, combined_len) {
            SUMMA_TEST_ASSERT_NOT_NULL(combined);
            memcpy(combined, ga.data, ga.len);
            memcpy(combined + ga.len, gb.data, gb.len);

            SummaDeflateDecompressOptions strict = summa_deflate_decompress_options_default();
            strict.reject_trailing               = true;
            SCOPED_RES(out, summa_gzip_decompress(combined, combined_len, &strict)) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_OK, out.error);
                SUMMA_TEST_ASSERT_EQ(combined_len, out.bytes_consumed);
                SUMMA_TEST_ASSERT_EQ_STR(
                    "Member alpha payload -- summa/deflate.Member beta payload -- multi-member gzip!",
                    (const char*)out.data);
            }
        }
    }
}

void test_deflate_errors_and_security(void) {
    /* Invalid args */
    SCOPED_RES(e_null, summa_deflate_compress(nullptr, 10u, nullptr)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_ERR_INVALID_ARG, e_null.error);
    }
    SummaDeflateCompressOptions bad_lvl = {.level = 42};
    SCOPED_RES(e_lvl, summa_deflate_compress((const uint8_t*)"abc", 3u, &bad_lvl)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_ERR_INVALID_ARG, e_lvl.error);
    }
    SCOPED_RES(e_dec_null, summa_deflate_decompress(nullptr, 4u, nullptr)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_ERR_INVALID_ARG, e_dec_null.error);
    }
    SCOPED_RES(e_dec_empty, summa_deflate_decompress((const uint8_t*)"", 0u, nullptr)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_ERR_TRUNCATED, e_dec_empty.error);
    }

    /* Corrupt BTYPE=3 & bad stored LEN/NLEN */
    const uint8_t bad_btype3[] = {0x07u};
    SCOPED_RES(e_b3, summa_deflate_decompress(bad_btype3, sizeof(bad_btype3), nullptr)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_ERR_CORRUPT, e_b3.error);
    }
    const uint8_t bad_nlen[] = {0x01u, 0x05u, 0x00u, 0x00u, 0x00u, 'h', 'e', 'l', 'l', 'o'};
    SCOPED_RES(e_nlen, summa_deflate_decompress(bad_nlen, sizeof(bad_nlen), nullptr)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_ERR_CORRUPT, e_nlen.error);
    }

    /* Corrupt dynamic Huffman: oversubscribed codelen tree */
    const uint8_t bad_oversub[] = {0x05u, 0xC0u, 0x08u, 0x92u, 0x24u, 0x49u, 0x92u, 0x24u, 0x00u};
    SCOPED_RES(e_over, summa_deflate_decompress(bad_oversub, sizeof(bad_oversub), nullptr)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_ERR_CORRUPT, e_over.error);
    }

    /* Fixed Huffman invalid symbol 286: BFINAL=1, BTYPE=01, sym 286 (0b11000110 -> MSB first 0x63) */
    const uint8_t bad_sym286[] = {0xC3u, 0x06u, 0x00u};
    SCOPED_RES(e_286, summa_deflate_decompress(bad_sym286, sizeof(bad_sym286), nullptr)) {
        SUMMA_TEST_ASSERT(e_286.error == SUMMA_DEFLATE_ERR_CORRUPT || e_286.error == SUMMA_DEFLATE_ERR_TRUNCATED);
    }

    /* Distance past output start: emit 'A' then backreference with dist=2 */
    /* BFINAL=1 (1), BTYPE=01 (01), lit 'A'=65 (01110001), len=3 sym257 (0000001), dist=1 (00001 -> dist 2), EOB */
    /* Packed LSB-first: bits [0]=1, [1..2]=01 -> 0x03 ... construct programmatically to be exact! */
    uint8_t dist_past[4] = {0};
    {
        uint64_t b = 0u;
        unsigned k = 0u;
        b |= UINT64_C(1) << k;
        k += 1u; /* BFINAL=1 */
        b |= UINT64_C(1) << k;
        k += 2u; /* BTYPE=01 */
        b |= UINT64_C(0x8E) << k;
        k += 8u; /* lit 'A'=65: raw 0x30+65=0x71=0b01110001, rev8=0b10001110=0x8E */
        b |= UINT64_C(0x40) << k;
        k += 7u; /* sym 257 (len 3): raw 0x01, rev7=0x40 */
        b |= UINT64_C(0x10) << k;
        k += 5u; /* dsym 1 (dist 2 > 1!): raw 0x01, rev5=0x10 */
        k += 7u; /* EOB (0000000) */
        dist_past[0] = (uint8_t)(b & 0xFFu);
        dist_past[1] = (uint8_t)((b >> 8u) & 0xFFu);
        dist_past[2] = (uint8_t)((b >> 16u) & 0xFFu);
        dist_past[3] = (uint8_t)((b >> 24u) & 0xFFu);
    }
    SCOPED_RES(e_dpast, summa_deflate_decompress(dist_past, sizeof(dist_past), nullptr)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_ERR_CORRUPT, e_dpast.error);
    }

    /* Prefix truncation sweep across raw, zlib, and gzip */
    const uint8_t sample[] = "Prefix truncation sweep test -- dynamic Huffman and LZ77 matches -- repeat repeat!";
    SCOPED_RES(cd, summa_deflate_compress(sample, sizeof(sample) - 1u, nullptr))
    SCOPED_RES(cz, summa_zlib_compress(sample, sizeof(sample) - 1u, nullptr))
    SCOPED_RES(cg, summa_gzip_compress(sample, sizeof(sample) - 1u, nullptr)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_OK, cd.error);
        SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_OK, cz.error);
        SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_OK, cg.error);

        for (size_t p = 0u; p < cd.len; p++) {
            SCOPED_RES(t, summa_deflate_decompress(cd.data, p, nullptr)) {
                SUMMA_TEST_ASSERT(t.error != SUMMA_DEFLATE_OK);
            }
        }
        for (size_t p = 0u; p < cz.len; p++) {
            SCOPED_RES(t, summa_zlib_decompress(cz.data, p, nullptr)) {
                SUMMA_TEST_ASSERT(t.error != SUMMA_DEFLATE_OK);
            }
        }
        for (size_t p = 0u; p < cg.len; p++) {
            SCOPED_RES(t, summa_gzip_decompress(cg.data, p, nullptr)) {
                SUMMA_TEST_ASSERT(t.error != SUMMA_DEFLATE_OK);
            }
        }

        /* Corrupted zlib Adler-32 & header checks */
        SCOPED_BYTES(z_bad, cz.len) {
            memcpy(z_bad, cz.data, cz.len);
            z_bad[cz.len - 1u] ^= 0x01u;
            SCOPED_RES(t, summa_zlib_decompress(z_bad, cz.len, nullptr)) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_ERR_CHECKSUM, t.error);
            }
            z_bad[cz.len - 1u] ^= 0x01u;
            z_bad[0] = 0x79u; /* invalid FCHECK / CM */
            SCOPED_RES(t2, summa_zlib_decompress(z_bad, cz.len, nullptr)) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_ERR_CORRUPT, t2.error);
            }
            z_bad[0] = 0x78u;
            z_bad[1] =
                0x20u; /* FDICT=1, fix FCHECK: 0x78*256 + 0x20 = 30752, 30752%31=0! wait: 0x78BB: (0x78<<8)|0xBB */
            z_bad[1] = 0xBBu; /* (0x78*256+0xBB)%31 == 0 and bit 5 (FDICT) set */
            SCOPED_RES(t3, summa_zlib_decompress(z_bad, cz.len, nullptr)) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_ERR_CORRUPT, t3.error);
            }
        }

        /* Corrupted gzip checksums, reserved bits & trailing data */
        SCOPED_BYTES(g_bad, cg.len + 4u) {
            memcpy(g_bad, cg.data, cg.len);
            g_bad[cg.len - 6u] ^= 0x80u; /* CRC32 bit flip */
            SCOPED_RES(tg1, summa_gzip_decompress(g_bad, cg.len, nullptr)) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_ERR_CHECKSUM, tg1.error);
            }
            g_bad[cg.len - 6u] ^= 0x80u;
            g_bad[cg.len - 1u] ^= 0x01u; /* ISIZE bit flip */
            SCOPED_RES(tg2, summa_gzip_decompress(g_bad, cg.len, nullptr)) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_ERR_CHECKSUM, tg2.error);
            }
            g_bad[cg.len - 1u] ^= 0x01u;
            g_bad[3] |= 0x80u; /* reserved FLG bit */
            SCOPED_RES(tg3, summa_gzip_decompress(g_bad, cg.len, nullptr)) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_ERR_CORRUPT, tg3.error);
            }
            g_bad[3] &= (uint8_t)~0x80u;
            g_bad[cg.len]      = 0x99u;
            g_bad[cg.len + 1u] = 0xAAu;

            SummaDeflateDecompressOptions opts_allow = summa_deflate_decompress_options_default();
            SummaDeflateDecompressOptions opts_rej   = summa_deflate_decompress_options_default();
            opts_rej.reject_trailing                 = true;
            SCOPED_RES(ok_tr, summa_gzip_decompress(g_bad, cg.len + 2u, &opts_allow)) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_OK, ok_tr.error);
                SUMMA_TEST_ASSERT_EQ(cg.len, ok_tr.bytes_consumed);
            }
            SCOPED_RES(bad_tr, summa_gzip_decompress(g_bad, cg.len + 2u, &opts_rej)) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_ERR_TRAILING_DATA, bad_tr.error);
            }
        }
    }

    /* Zip-bomb protection: max_output_bytes enforced cleanly */
    SCOPED_BYTES(bomb_in, 8192u) {
        memset(bomb_in, 'Z', 8192u);
        SCOPED_RES(bomb_comp, summa_deflate_compress(bomb_in, 8192u, nullptr)) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_OK, bomb_comp.error);
            SummaDeflateDecompressOptions cap_opts = {.max_output_bytes = 1024u, .reject_trailing = false};
            SCOPED_RES(capped, summa_deflate_decompress(bomb_comp.data, bomb_comp.len, &cap_opts)) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_DEFLATE_ERR_OUTPUT_LIMIT, capped.error);
            }
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("deflate", argc, argv);
    SUMMA_TEST_RUN(test_deflate_checksums);
    SUMMA_TEST_RUN(test_deflate_golden_vectors);
    SUMMA_TEST_RUN(test_deflate_roundtrip_levels);
    SUMMA_TEST_RUN(test_deflate_gzip_metadata_and_multimember);
    SUMMA_TEST_RUN(test_deflate_errors_and_security);
    return summa_test_end();
}
