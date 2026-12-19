#define SUMMA_QRCODE_IMPLEMENTATION
#include <summa/qrcode/qrcode.h>
#include <summa/qrcode/qrcode.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <string.h>

static void destroy_qr(SummaQrCode qr) {
    summa_qr_free(&qr);
}
#define SCOPED_QR(var) SUMMA_TEST_SCOPED_VALUE(SummaQrCode, var, ((SummaQrCode){0}), destroy_qr)

static void destroy_qr_buf(SummaQrBuffer b) {
    summa_qr_buffer_free(&b);
}
#define SCOPED_QR_BUF(var) SUMMA_TEST_SCOPED_VALUE(SummaQrBuffer, var, ((SummaQrBuffer){0}), destroy_qr_buf)

static void assert_finder(const SummaQrCode* qr, int ox, int oy) {
    for (int dy = 0; dy < 7; ++dy) {
        for (int dx = 0; dx < 7; ++dx) {
            bool expect = (dx == 0 || dx == 6 || dy == 0 || dy == 6 || (dx >= 2 && dx <= 4 && dy >= 2 && dy <= 4));
            SUMMA_TEST_ASSERT(summa_qr_get_module(qr, ox + dx, oy + dy) == expect);
        }
    }
}

static uint32_t bch_rem(uint32_t val, uint32_t poly, int deg) {
    uint32_t rem = val;
    for (int i = 18; i >= deg; --i) {
        if ((rem >> i) & 1u) {
            rem ^= (poly << (i - deg));
        }
    }
    return rem;
}

static void assert_format_and_version_bch(const SummaQrCode* qr) {
    int      s    = qr->size;
    uint32_t fmt1 = 0u;
    uint32_t fmt2 = 0u;
    for (int i = 0; i <= 5; ++i) {
        fmt1 |= (summa_qr_get_module(qr, 8, i) ? 1u : 0u) << i;
    }
    fmt1 |= (summa_qr_get_module(qr, 8, 7) ? 1u : 0u) << 6;
    fmt1 |= (summa_qr_get_module(qr, 8, 8) ? 1u : 0u) << 7;
    fmt1 |= (summa_qr_get_module(qr, 7, 8) ? 1u : 0u) << 8;
    for (int i = 9; i < 15; ++i) {
        fmt1 |= (summa_qr_get_module(qr, 14 - i, 8) ? 1u : 0u) << i;
    }
    for (int i = 0; i < 8; ++i) {
        fmt2 |= (summa_qr_get_module(qr, s - 1 - i, 8) ? 1u : 0u) << i;
    }
    for (int i = 8; i < 15; ++i) {
        fmt2 |= (summa_qr_get_module(qr, 8, s - 15 + i) ? 1u : 0u) << i;
    }
    SUMMA_TEST_ASSERT(fmt1 == fmt2);
    SUMMA_TEST_ASSERT(bch_rem(fmt1 ^ 0x5412u, 0x537u, 10) == 0u);
    SUMMA_TEST_ASSERT(summa_qr_get_module(qr, 8, s - 8)); /* dark module */

    if (qr->version >= 7) {
        uint32_t v1 = 0u;
        uint32_t v2 = 0u;
        for (int i = 0; i < 18; ++i) {
            int a = s - 11 + (i % 3);
            int b = i / 3;
            v1 |= (summa_qr_get_module(qr, a, b) ? 1u : 0u) << i;
            v2 |= (summa_qr_get_module(qr, b, a) ? 1u : 0u) << i;
        }
        SUMMA_TEST_ASSERT(v1 == v2);
        SUMMA_TEST_ASSERT((v1 >> 12) == (uint32_t)qr->version);
        SUMMA_TEST_ASSERT(bch_rem(v1, 0x1F25u, 12) == 0u);
    }
}

void test_qr_modes_options_and_spec_structure(void) {
    SCOPED_QR(qn) {
        SUMMA_TEST_ASSERT(summa_qr_encode_text("0123456789", 10u, SUMMA_QR_ECC_LOW, &qn) == SUMMA_QR_OK);
        SUMMA_TEST_ASSERT(qn.mode == SUMMA_QR_MODE_NUMERIC);
        SUMMA_TEST_ASSERT(qn.version == 1 && qn.size == 21);
        SUMMA_TEST_ASSERT(qn.ecc == SUMMA_QR_ECC_HIGH); /* boost_ecc upgrades V1 numeric */
        assert_finder(&qn, 0, 0);
        assert_finder(&qn, qn.size - 7, 0);
        assert_finder(&qn, 0, qn.size - 7);
        for (int i = 8; i < qn.size - 8; ++i) {
            SUMMA_TEST_ASSERT(summa_qr_get_module(&qn, i, 6) == ((i % 2) == 0));
            SUMMA_TEST_ASSERT(summa_qr_get_module(&qn, 6, i) == ((i % 2) == 0));
        }
        assert_format_and_version_bch(&qn);
    }

    SCOPED_QR(qa) {
        SUMMA_TEST_ASSERT(summa_qr_encode_text("HELLO WORLD", 11u, SUMMA_QR_ECC_MEDIUM, &qa) == SUMMA_QR_OK);
        SUMMA_TEST_ASSERT(qa.mode == SUMMA_QR_MODE_ALPHANUMERIC);
        assert_format_and_version_bch(&qa);
    }

    SCOPED_QR(qb) {
        const char* url = "https://summa.dev";
        SUMMA_TEST_ASSERT(summa_qr_encode_text(url, strlen(url), SUMMA_QR_ECC_QUARTILE, &qb) == SUMMA_QR_OK);
        SUMMA_TEST_ASSERT(qb.mode == SUMMA_QR_MODE_BYTE);
        SUMMA_TEST_ASSERT(qb.version == 2 && qb.size == 25);
        SUMMA_TEST_ASSERT(summa_qr_get_module(&qb, 18, 18)); /* V2 alignment center */
        assert_format_and_version_bch(&qb);
    }

    SCOPED_QR(bad) {
        SummaQrOptions o = summa_qr_options_default();
        o.mode           = SUMMA_QR_MODE_NUMERIC;
        SUMMA_TEST_ASSERT(summa_qr_encode((const uint8_t*)"12A", 3u, &o, &bad) == SUMMA_QR_ERR_INVALID_MODE_CHAR);
        o.mode        = SUMMA_QR_MODE_BYTE;
        o.max_version = 1;
        SUMMA_TEST_ASSERT(summa_qr_encode((const uint8_t*)"012345678901234567890123456789", 30u, &o, &bad) ==
                          SUMMA_QR_ERR_DATA_TOO_LONG);
    }
}

void test_qr_versions_masks_and_rs_syndrome(void) {
    /* Verify V7, V32 (special step 26), and V40 BCH + alignment centers. */
    int check_versions[] = {7, 32, 40};
    for (size_t i = 0u; i < 3u; ++i) {
        SCOPED_QR(qr) {
            SummaQrOptions o = summa_qr_options_default();
            o.min_version    = check_versions[i];
            o.max_version    = check_versions[i];
            o.ecc            = SUMMA_QR_ECC_MEDIUM;
            o.boost_ecc      = false;
            o.mask           = (int)(i * 2u);
            SUMMA_TEST_ASSERT(summa_qr_encode((const uint8_t*)"SUMMA", 5u, &o, &qr) == SUMMA_QR_OK);
            SUMMA_TEST_ASSERT_EQ_INT(check_versions[i], qr.version);
            SUMMA_TEST_ASSERT_EQ_INT((int)(i * 2u), qr.mask);
            assert_format_and_version_bch(&qr);
            int pos[7];
            int npos = summa_qr__align_positions(qr.version, pos);
            for (int r = 0; r < npos; ++r) {
                for (int c = 0; c < npos; ++c) {
                    if ((r == 0 && c == 0) || (r == 0 && c == npos - 1) || (r == npos - 1 && c == 0)) {
                        continue;
                    }
                    SUMMA_TEST_ASSERT(summa_qr_get_module(&qr, pos[r], pos[c]));
                }
            }
        }
    }

    /* Forced masks 0..7 all produce valid format BCH. */
    for (int m = 0; m < 8; ++m) {
        SCOPED_QR(qm) {
            SummaQrOptions o = summa_qr_options_default();
            o.mask           = m;
            SUMMA_TEST_ASSERT(summa_qr_encode((const uint8_t*)"MASK", 4u, &o, &qm) == SUMMA_QR_OK);
            SUMMA_TEST_ASSERT_EQ_INT(m, qm.mask);
            assert_format_and_version_bch(&qm);
        }
    }

    /* Verify GF(256) Reed-Solomon codeword syndrome == 0 at all generator roots alpha^0..alpha^{d-1}. */
    const uint8_t sample[] = {
        0x40, 0xD2, 0x75, 0x47, 0x76, 0x17, 0x32, 0x06, 0x27, 0x26, 0x96, 0xC6, 0xC6, 0x96, 0x70, 0xEC};
    uint8_t gen[16] = {0};
    uint8_t rem[16] = {0};
    summa_qr__rs_compute_divisor(10, gen);
    summa_qr__rs_compute_remainder(sample, 16u, gen, 10, rem);
    uint8_t root = 1u;
    for (int r = 0; r < 10; ++r) {
        uint8_t val = 0u;
        for (size_t i = 0u; i < 16u; ++i) {
            val = (uint8_t)(summa_qr__gf_mul(val, root) ^ sample[i]);
        }
        for (int i = 0; i < 10; ++i) {
            val = (uint8_t)(summa_qr__gf_mul(val, root) ^ rem[i]);
        }
        SUMMA_TEST_ASSERT(val == 0u);
        root = summa_qr__gf_mul(root, 0x02u);
    }
}

void test_qr_renderers(void) {
    SCOPED_QR(qr) {
        SUMMA_TEST_ASSERT(summa_qr_encode_text("SUMMA", 5u, SUMMA_QR_ECC_MEDIUM, &qr) == SUMMA_QR_OK);

        SCOPED_QR_BUF(svg) {
            SUMMA_TEST_ASSERT(summa_qr_to_svg(&qr, 4, &svg) == SUMMA_QR_OK);
            SUMMA_TEST_ASSERT(strstr(svg.data, "<svg ") != nullptr);
            SUMMA_TEST_ASSERT(strstr(svg.data, "<path d=\"M") != nullptr);
            SUMMA_TEST_ASSERT(strstr(svg.data, "viewBox=\"0 0 29 29\"") != nullptr);
        }
        SCOPED_QR_BUF(utf8) {
            SUMMA_TEST_ASSERT(summa_qr_to_utf8(&qr, 2, false, &utf8) == SUMMA_QR_OK);
            SUMMA_TEST_ASSERT(utf8.len > 0u);
        }
        SCOPED_QR_BUF(pbm) {
            SUMMA_TEST_ASSERT(summa_qr_to_pbm(&qr, 4, 2, &pbm) == SUMMA_QR_OK);
            SUMMA_TEST_ASSERT(strstr(pbm.data, "P1\n58 58\n") == pbm.data);
        }
        SCOPED_QR_BUF(asc) {
            SUMMA_TEST_ASSERT(summa_qr_to_ascii(&qr, 1, &asc) == SUMMA_QR_OK);
            SUMMA_TEST_ASSERT(strstr(asc.data, "##") != nullptr);
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("qrcode", argc, argv);
    SUMMA_TEST_RUN(test_qr_modes_options_and_spec_structure);
    SUMMA_TEST_RUN(test_qr_versions_masks_and_rs_syndrome);
    SUMMA_TEST_RUN(test_qr_renderers);
    return summa_test_end();
}
