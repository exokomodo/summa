#define SUMMA_BASE_IMPLEMENTATION
#include <summa/base/base.h>
#include <summa/base/base.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <string.h>

static void destroy_buf(SummaBaseBuffer b) {
    summa_base_buffer_free(&b);
}
#define SCOPED_BUF(var) SUMMA_TEST_SCOPED_VALUE(SummaBaseBuffer, var, (SummaBaseBuffer){0}, destroy_buf)

void test_base_hex_and_base32(void) {
    SCOPED_BUF(enc)
    SCOPED_BUF(dec) {
        SUMMA_TEST_ASSERT(summa_base_hex_encode((const uint8_t*)"foobar", 6u, true, &enc) == SUMMA_BASE_OK);
        SUMMA_TEST_ASSERT_EQ_STR("666F6F626172", (const char*)enc.data);
        SUMMA_TEST_ASSERT(summa_base_hex_decode("666f6F626172", 12u, &dec) == SUMMA_BASE_OK);
        SUMMA_TEST_ASSERT_EQ_STR("foobar", (const char*)dec.data);
    }
    SCOPED_BUF(bad) {
        SUMMA_TEST_ASSERT(summa_base_hex_decode("abc", 3u, &bad) == SUMMA_BASE_ERR_INVALID_LENGTH);
        SUMMA_TEST_ASSERT(summa_base_hex_decode("zz", 2u, &bad) == SUMMA_BASE_ERR_INVALID_CHAR);
    }

    static const char* const INPUTS[] = {"", "f", "fo", "foo", "foob", "fooba", "foobar"};
    static const char* const B32[]    = {
        "", "MY======", "MZXQ====", "MZXW6===", "MZXW6YQ=", "MZXW6YTB", "MZXW6YTBOI======"};
    static const char* const B32H[] = {
        "", "CO======", "CPNG====", "CPNMU===", "CPNMUOG=", "CPNMUOJ1", "CPNMUOJ1E8======"};
    for (size_t i = 0u; i < sizeof(INPUTS) / sizeof(INPUTS[0]); ++i) {
        SCOPED_BUF(e1)
        SCOPED_BUF(d1)
        SCOPED_BUF(e2)
        SCOPED_BUF(d2) {
            size_t ilen = strlen(INPUTS[i]);
            SUMMA_TEST_ASSERT(summa_base32_encode((const uint8_t*)INPUTS[i], ilen, SUMMA_BASE32_STANDARD, true, &e1) ==
                              SUMMA_BASE_OK);
            SUMMA_TEST_ASSERT_EQ_STR(B32[i], (const char*)e1.data);
            SUMMA_TEST_ASSERT(summa_base32_decode((const char*)e1.data, e1.len, SUMMA_BASE32_STANDARD, &d1) ==
                              SUMMA_BASE_OK);
            SUMMA_TEST_ASSERT_EQ_STR(INPUTS[i], (const char*)d1.data);

            SUMMA_TEST_ASSERT(summa_base32_encode((const uint8_t*)INPUTS[i], ilen, SUMMA_BASE32_HEX, true, &e2) ==
                              SUMMA_BASE_OK);
            SUMMA_TEST_ASSERT_EQ_STR(B32H[i], (const char*)e2.data);
            SUMMA_TEST_ASSERT(summa_base32_decode((const char*)e2.data, e2.len, SUMMA_BASE32_HEX, &d2) ==
                              SUMMA_BASE_OK);
            SUMMA_TEST_ASSERT_EQ_STR(INPUTS[i], (const char*)d2.data);
        }
    }
    SCOPED_BUF(cr_enc)
    SCOPED_BUF(cr_dec) {
        SUMMA_TEST_ASSERT(
            summa_base32_encode((const uint8_t*)"\x00\x01\x02", 3u, SUMMA_BASE32_CROCKFORD, false, &cr_enc) ==
            SUMMA_BASE_OK);
        SUMMA_TEST_ASSERT(summa_base32_decode("o-i-l", 5u, SUMMA_BASE32_CROCKFORD, &cr_dec) ==
                          SUMMA_BASE_ERR_INVALID_LENGTH);
        SUMMA_TEST_ASSERT(summa_base32_decode("0O-10", 5u, SUMMA_BASE32_CROCKFORD, &cr_dec) == SUMMA_BASE_OK);
        SUMMA_TEST_ASSERT_EQ_INT(2, (int)cr_dec.len);
        SUMMA_TEST_ASSERT(cr_dec.len == 2u && cr_dec.data[0] == 0x00u && cr_dec.data[1] == 0x02u);
        summa_base_buffer_free(&cr_dec);
        SUMMA_TEST_ASSERT(summa_base32_decode("0O-1L", 5u, SUMMA_BASE32_CROCKFORD, &cr_dec) ==
                          SUMMA_BASE_ERR_INVALID_PADDING);
    }
    SCOPED_BUF(bad32) {
        SUMMA_TEST_ASSERT(summa_base32_decode("MZ======", 8u, SUMMA_BASE32_STANDARD, &bad32) ==
                          SUMMA_BASE_ERR_INVALID_PADDING); /* non-zero trailing bits */
        SUMMA_TEST_ASSERT(summa_base32_decode("MZXW6==", 7u, SUMMA_BASE32_STANDARD, &bad32) ==
                          SUMMA_BASE_ERR_INVALID_PADDING);
        SUMMA_TEST_ASSERT(summa_base32_decode("M", 1u, SUMMA_BASE32_STANDARD, &bad32) ==
                          SUMMA_BASE_ERR_INVALID_LENGTH);
    }
}

void test_base64_variants_and_strictness(void) {
    static const char* const INPUTS[] = {"", "f", "fo", "foo", "foob", "fooba", "foobar"};
    static const char* const B64[]    = {"", "Zg==", "Zm8=", "Zm9v", "Zm9vYg==", "Zm9vYmE=", "Zm9vYmFy"};
    for (size_t i = 0u; i < sizeof(INPUTS) / sizeof(INPUTS[0]); ++i) {
        SCOPED_BUF(e)
        SCOPED_BUF(d) {
            SUMMA_TEST_ASSERT(
                summa_base64_encode((const uint8_t*)INPUTS[i], strlen(INPUTS[i]), SUMMA_BASE64_STD, &e) ==
                SUMMA_BASE_OK);
            SUMMA_TEST_ASSERT_EQ_STR(B64[i], (const char*)e.data);
            SUMMA_TEST_ASSERT(summa_base64_decode((const char*)e.data, e.len, SUMMA_BASE64_STRICT_PAD, &d) ==
                              SUMMA_BASE_OK);
            SUMMA_TEST_ASSERT_EQ_STR(INPUTS[i], (const char*)d.data);
        }
    }
    static const uint8_t URL_BYTES[3] = {0xfbu, 0xffu, 0xfeu};
    SCOPED_BUF(ue)
    SCOPED_BUF(ud) {
        SUMMA_TEST_ASSERT(summa_base64_encode(URL_BYTES, 3u, SUMMA_BASE64_URL | SUMMA_BASE64_NO_PAD, &ue) ==
                          SUMMA_BASE_OK);
        SUMMA_TEST_ASSERT_EQ_STR("-__-", (const char*)ue.data);
        SUMMA_TEST_ASSERT(summa_base64_decode("-__-\n", 5u, SUMMA_BASE64_URL | SUMMA_BASE64_IGNORE_WS, &ud) ==
                          SUMMA_BASE_OK);
        SUMMA_TEST_ASSERT(memcmp(ud.data, URL_BYTES, 3u) == 0);
    }
    SCOPED_BUF(bad) {
        SUMMA_TEST_ASSERT(summa_base64_decode("Zh==", 4u, SUMMA_BASE64_STD, &bad) == SUMMA_BASE_ERR_INVALID_PADDING);
        SUMMA_TEST_ASSERT(summa_base64_decode("Zg", 2u, SUMMA_BASE64_STRICT_PAD, &bad) ==
                          SUMMA_BASE_ERR_INVALID_PADDING);
        SUMMA_TEST_ASSERT(summa_base64_decode("Z", 1u, SUMMA_BASE64_STD, &bad) == SUMMA_BASE_ERR_INVALID_LENGTH);
    }
}

void test_base58_vectors_and_leading_zeros(void) {
    SCOPED_BUF(e1)
    SCOPED_BUF(d1) {
        SUMMA_TEST_ASSERT(summa_base58_encode((const uint8_t*)"Hello World!", 12u, &e1) == SUMMA_BASE_OK);
        SUMMA_TEST_ASSERT_EQ_STR("2NEpo7TZRRrLZSi2U", (const char*)e1.data);
        SUMMA_TEST_ASSERT(summa_base58_decode((const char*)e1.data, e1.len, &d1) == SUMMA_BASE_OK);
        SUMMA_TEST_ASSERT_EQ_STR("Hello World!", (const char*)d1.data);
    }
    static const uint8_t ZEROS[5] = {0x00u, 0x00u, 0x01u, 0x02u, 0x03u};
    SCOPED_BUF(e2)
    SCOPED_BUF(d2) {
        SUMMA_TEST_ASSERT(summa_base58_encode(ZEROS, sizeof(ZEROS), &e2) == SUMMA_BASE_OK);
        SUMMA_TEST_ASSERT(e2.data[0] == '1' && e2.data[1] == '1');
        SUMMA_TEST_ASSERT(summa_base58_decode((const char*)e2.data, e2.len, &d2) == SUMMA_BASE_OK);
        SUMMA_TEST_ASSERT_EQ_INT(5, (int)d2.len);
        SUMMA_TEST_ASSERT(memcmp(d2.data, ZEROS, 5u) == 0);
    }
    SCOPED_BUF(bad) {
        SUMMA_TEST_ASSERT(summa_base58_decode("0OIl", 4u, &bad) == SUMMA_BASE_ERR_INVALID_CHAR);
    }
}

void test_base85_and_z85(void) {
    SCOPED_BUF(e)
    SCOPED_BUF(d) {
        SUMMA_TEST_ASSERT(summa_base85_encode((const uint8_t*)"Man ", 4u, true, &e) == SUMMA_BASE_OK);
        SUMMA_TEST_ASSERT_EQ_STR("<~9jqo^~>", (const char*)e.data);
        SUMMA_TEST_ASSERT(summa_base85_decode((const char*)e.data, e.len, &d) == SUMMA_BASE_OK);
        SUMMA_TEST_ASSERT_EQ_STR("Man ", (const char*)d.data);
    }
    static const uint8_t ZERO4[4] = {0u, 0u, 0u, 0u};
    SCOPED_BUF(ez)
    SCOPED_BUF(dz) {
        SUMMA_TEST_ASSERT(summa_base85_encode(ZERO4, 4u, false, &ez) == SUMMA_BASE_OK);
        SUMMA_TEST_ASSERT_EQ_STR("z", (const char*)ez.data);
        SUMMA_TEST_ASSERT(summa_base85_decode("z", 1u, &dz) == SUMMA_BASE_OK);
        SUMMA_TEST_ASSERT(dz.len == 4u && memcmp(dz.data, ZERO4, 4u) == 0);
    }
    static const uint8_t Z85_RAW[8] = {0x86u, 0x4fu, 0xd2u, 0x6fu, 0xb5u, 0x59u, 0xf7u, 0x5bu};
    SCOPED_BUF(ze)
    SCOPED_BUF(zd) {
        SUMMA_TEST_ASSERT(summa_z85_encode(Z85_RAW, sizeof(Z85_RAW), &ze) == SUMMA_BASE_OK);
        SUMMA_TEST_ASSERT_EQ_STR("HelloWorld", (const char*)ze.data);
        SUMMA_TEST_ASSERT(summa_z85_decode("HelloWorld", 10u, &zd) == SUMMA_BASE_OK);
        SUMMA_TEST_ASSERT(zd.len == 8u && memcmp(zd.data, Z85_RAW, 8u) == 0);
    }
    SCOPED_BUF(bad) {
        SUMMA_TEST_ASSERT(summa_base85_decode("az", 2u, &bad) == SUMMA_BASE_ERR_INVALID_CHAR);
        SUMMA_TEST_ASSERT(summa_base85_decode("uuuuu", 5u, &bad) == SUMMA_BASE_ERR_INVALID_CHAR);
        SUMMA_TEST_ASSERT(summa_z85_encode(ZERO4, 3u, &bad) == SUMMA_BASE_ERR_INVALID_LENGTH);
        SUMMA_TEST_ASSERT(summa_z85_decode("abcd", 4u, &bad) == SUMMA_BASE_ERR_INVALID_LENGTH);
    }
}

void test_bech32_and_bech32m(void) {
    static const uint8_t PAYLOAD[] = {0x00u, 0x14u, 0x75u, 0x1eu, 0x76u, 0xe8u, 0x19u, 0x91u};
    SCOPED_BUF(enc_orig)
    SCOPED_BUF(enc_m)
    SCOPED_BUF(dec) {
        char               hrp[84] = {0};
        SummaBech32Variant var     = SUMMA_BECH32_ORIG;
        SUMMA_TEST_ASSERT(summa_bech32_encode("bc", PAYLOAD, sizeof(PAYLOAD), SUMMA_BECH32_ORIG, &enc_orig) ==
                          SUMMA_BASE_OK);
        SUMMA_TEST_ASSERT(
            summa_bech32_decode((const char*)enc_orig.data, enc_orig.len, hrp, sizeof(hrp), &dec, &var) ==
            SUMMA_BASE_OK);
        SUMMA_TEST_ASSERT_EQ_STR("bc", hrp);
        SUMMA_TEST_ASSERT(var == SUMMA_BECH32_ORIG);
        SUMMA_TEST_ASSERT(dec.len == sizeof(PAYLOAD) && memcmp(dec.data, PAYLOAD, sizeof(PAYLOAD)) == 0);
        summa_base_buffer_free(&dec);

        SUMMA_TEST_ASSERT(summa_bech32_encode("TB", PAYLOAD, sizeof(PAYLOAD), SUMMA_BECH32_M, &enc_m) ==
                          SUMMA_BASE_OK);
        SUMMA_TEST_ASSERT(memcmp(enc_m.data, "tb1", 3u) == 0);
        SUMMA_TEST_ASSERT(summa_bech32_decode((const char*)enc_m.data, enc_m.len, hrp, sizeof(hrp), &dec, &var) ==
                          SUMMA_BASE_OK);
        SUMMA_TEST_ASSERT_EQ_STR("tb", hrp);
        SUMMA_TEST_ASSERT(var == SUMMA_BECH32_M);
        SUMMA_TEST_ASSERT(dec.len == sizeof(PAYLOAD) && memcmp(dec.data, PAYLOAD, sizeof(PAYLOAD)) == 0);
        summa_base_buffer_free(&dec);

        /* Flip 1 char and verify checksum rejects it. */
        enc_m.data[enc_m.len - 1u] = (enc_m.data[enc_m.len - 1u] == 'q') ? 'p' : 'q';
        SUMMA_TEST_ASSERT(summa_bech32_decode((const char*)enc_m.data, enc_m.len, hrp, sizeof(hrp), &dec, &var) ==
                          SUMMA_BASE_ERR_CHECKSUM);
        SUMMA_TEST_ASSERT(summa_bech32_decode("Bc1qpzry9x", 10u, hrp, sizeof(hrp), &dec, &var) ==
                          SUMMA_BASE_ERR_INVALID_CHAR);
        SUMMA_TEST_ASSERT(strcmp(summa_base_status_str(SUMMA_BASE_OK), "ok") == 0);
    }
}

int main(int argc, char** argv) {
    summa_test_begin("base", argc, argv);
    SUMMA_TEST_RUN(test_base_hex_and_base32);
    SUMMA_TEST_RUN(test_base64_variants_and_strictness);
    SUMMA_TEST_RUN(test_base58_vectors_and_leading_zeros);
    SUMMA_TEST_RUN(test_base85_and_z85);
    SUMMA_TEST_RUN(test_bech32_and_bech32m);
    return summa_test_end();
}
