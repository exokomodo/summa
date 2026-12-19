#define SUMMA_CRYPTO_IMPLEMENTATION
#define SUMMA_OTP_IMPLEMENTATION
#include <summa/otp/otp.h>
#include <summa/otp/otp.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdlib.h>
#include <string.h>

typedef SummaOtpUri ScopedOtpUri;
static void         destroy_otp_uri(ScopedOtpUri u) {
    summa_otp_uri_free(&u);
}
#define SCOPED_OTP_URI(var) SUMMA_TEST_SCOPED_VALUE(ScopedOtpUri, var, (ScopedOtpUri){0}, destroy_otp_uri)

typedef char* ScopedCStr;
static void   destroy_cstr(ScopedCStr s) {
    free(s);
}
#define SCOPED_CSTR(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedCStr, var, init, destroy_cstr)

static const uint8_t RFC_KEY_20[] = "12345678901234567890";
static const uint8_t RFC_KEY_32[] = "12345678901234567890123456789012";
static const uint8_t RFC_KEY_64[] = "1234567890123456789012345678901234567890123456789012345678901234";

void test_otp_rfc4226_hotp_vectors(void) {
    static const char* EXPECTED[10] = {
        "755224",
        "287082",
        "359152",
        "969429",
        "338314",
        "254676",
        "287922",
        "162583",
        "399871",
        "520489",
    };
    char code[16];
    for (uint64_t c = 0u; c < 10u; ++c) {
        SUMMA_TEST_ASSERT(summa_otp_hotp_str(RFC_KEY_20, 20u, c, SUMMA_OTP_SHA1, 6u, code, sizeof(code)) ==
                          SUMMA_OTP_OK);
        SUMMA_TEST_ASSERT_EQ_STR(EXPECTED[c], code);
    }

    /* Constant-time lookahead verification */
    bool     valid   = false;
    uint64_t matched = 0u;
    SUMMA_TEST_ASSERT(summa_otp_hotp_verify(RFC_KEY_20, 20u, 2u, 3u, SUMMA_OTP_SHA1, 6u, "254676", &valid, &matched) ==
                      SUMMA_OTP_OK);
    SUMMA_TEST_ASSERT(valid && matched == 5u);

    SUMMA_TEST_ASSERT(summa_otp_hotp_verify(RFC_KEY_20, 20u, 2u, 2u, SUMMA_OTP_SHA1, 6u, "254676", &valid, &matched) ==
                      SUMMA_OTP_OK);
    SUMMA_TEST_ASSERT(!valid);

    SUMMA_TEST_ASSERT(summa_otp_hotp_verify(RFC_KEY_20, 20u, 0u, 1u, SUMMA_OTP_SHA1, 6u, "12345a", &valid, &matched) ==
                      SUMMA_OTP_OK);
    SUMMA_TEST_ASSERT(!valid);
}

void test_otp_rfc6238_totp_vectors(void) {
    const struct {
        int64_t     ts;
        const char* sha1;
        const char* sha256;
        const char* sha512;
    } VECTORS[] = {
        {59LL, "94287082", "46119246", "90693936"},
        {1111111109LL, "07081804", "68084774", "25091201"},
        {1111111111LL, "14050471", "67062674", "99943326"},
        {1234567890LL, "89005924", "91819424", "93441116"},
        {2000000000LL, "69279037", "90698825", "38618901"},
        {20000000000LL, "65353130", "77737706", "47863826"},
    };
    char code[16];
    for (size_t i = 0u; i < sizeof(VECTORS) / sizeof(VECTORS[0]); ++i) {
        SUMMA_TEST_ASSERT(
            summa_otp_totp_str(RFC_KEY_20, 20u, VECTORS[i].ts, 0, 30u, SUMMA_OTP_SHA1, 8u, code, sizeof(code)) ==
            SUMMA_OTP_OK);
        SUMMA_TEST_ASSERT_EQ_STR(VECTORS[i].sha1, code);
        SUMMA_TEST_ASSERT(
            summa_otp_totp_str(RFC_KEY_32, 32u, VECTORS[i].ts, 0, 30u, SUMMA_OTP_SHA256, 8u, code, sizeof(code)) ==
            SUMMA_OTP_OK);
        SUMMA_TEST_ASSERT_EQ_STR(VECTORS[i].sha256, code);
        SUMMA_TEST_ASSERT(
            summa_otp_totp_str(RFC_KEY_64, 64u, VECTORS[i].ts, 0, 30u, SUMMA_OTP_SHA512, 8u, code, sizeof(code)) ==
            SUMMA_OTP_OK);
        SUMMA_TEST_ASSERT_EQ_STR(VECTORS[i].sha512, code);
    }

    /* Skew verification: +/-1 step accepted, +/-2 rejected */
    bool    valid  = false;
    int64_t offset = 99;
    SUMMA_TEST_ASSERT(
        summa_otp_totp_verify(
            RFC_KEY_20, 20u, 1111111111LL, 0, 30u, 1u, SUMMA_OTP_SHA1, 8u, "07081804", &valid, &offset) ==
        SUMMA_OTP_OK);
    SUMMA_TEST_ASSERT(valid && offset == -1);
    SUMMA_TEST_ASSERT(
        summa_otp_totp_verify(
            RFC_KEY_20, 20u, 1111111109LL, 0, 30u, 1u, SUMMA_OTP_SHA1, 8u, "14050471", &valid, &offset) ==
        SUMMA_OTP_OK);
    SUMMA_TEST_ASSERT(valid && offset == 1);
    SUMMA_TEST_ASSERT(
        summa_otp_totp_verify(
            RFC_KEY_20, 20u, 1111111111LL, 0, 30u, 1u, SUMMA_OTP_SHA1, 8u, "14050471", &valid, &offset) ==
        SUMMA_OTP_OK);
    SUMMA_TEST_ASSERT(valid && offset == 0);
    SUMMA_TEST_ASSERT(
        summa_otp_totp_verify(
            RFC_KEY_20, 20u, 1111111171LL, 0, 30u, 1u, SUMMA_OTP_SHA1, 8u, "07081804", &valid, &offset) ==
        SUMMA_OTP_OK);
    SUMMA_TEST_ASSERT(!valid);

    SUMMA_TEST_ASSERT(summa_otp_totp_remaining(0, 0, 30u) == 30u);
    SUMMA_TEST_ASSERT(summa_otp_totp_remaining(29, 0, 30u) == 1u);
    SUMMA_TEST_ASSERT(summa_otp_totp_remaining(30, 0, 30u) == 30u);
    SUMMA_TEST_ASSERT(summa_otp_totp_remaining(-1, 0, 30u) == 0u);
}

void test_otp_base32_codec(void) {
    char   b32[64];
    size_t out_len = 0u;
    SUMMA_TEST_ASSERT(summa_otp_secret_encode_base32(RFC_KEY_20, 20u, false, b32, sizeof(b32), &out_len) ==
                      SUMMA_OTP_OK);
    SUMMA_TEST_ASSERT_EQ_STR("GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ", b32);
    SUMMA_TEST_ASSERT(out_len == 32u);

    static const uint8_t HI[] = "fo";
    SUMMA_TEST_ASSERT(summa_otp_secret_encode_base32(HI, 2u, true, b32, sizeof(b32), &out_len) == SUMMA_OTP_OK);
    SUMMA_TEST_ASSERT_EQ_STR("MZXQ====", b32);
    SUMMA_TEST_ASSERT(summa_otp_secret_encode_base32(HI, 2u, false, b32, sizeof(b32), &out_len) == SUMMA_OTP_OK);
    SUMMA_TEST_ASSERT_EQ_STR("MZXQ", b32);

    /* Case-insensitive with spaces & hyphens */
    static const char MESSY[] = "gezd-gnbv gy3t qojq";
    uint8_t           raw[32];
    SUMMA_TEST_ASSERT(summa_otp_secret_decode_base32(MESSY, strlen(MESSY), nullptr, 0u, &out_len) ==
                      SUMMA_OTP_ERR_BUFFER_TOO_SMALL);
    SUMMA_TEST_ASSERT(out_len == 10u);
    SUMMA_TEST_ASSERT(summa_otp_secret_decode_base32(MESSY, strlen(MESSY), raw, sizeof(raw), &out_len) ==
                      SUMMA_OTP_OK);
    SUMMA_TEST_ASSERT(out_len == 10u && memcmp(raw, "1234567890", 10u) == 0);

    SUMMA_TEST_ASSERT(summa_otp_secret_decode_base32("INVALID!1", 9u, raw, sizeof(raw), &out_len) ==
                      SUMMA_OTP_ERR_INVALID_SECRET);
    SUMMA_TEST_ASSERT(summa_otp_secret_decode_base32("", 0u, raw, sizeof(raw), &out_len) ==
                      SUMMA_OTP_ERR_INVALID_SECRET);
}

void test_otp_uri_parse_and_build(void) {
    static const char TOTP_URI[] =
        "otpauth://totp/Acme%20Corp:alice%40example.com?secret=GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ"
        "&issuer=Acme%20Corp&algorithm=SHA256&digits=8&period=60";

    SCOPED_OTP_URI(u)
    SCOPED_OTP_URI(u2) {
        SUMMA_TEST_ASSERT(summa_otp_uri_parse(TOTP_URI, strlen(TOTP_URI), &u) == SUMMA_OTP_OK);
        SUMMA_TEST_ASSERT(u.kind == SUMMA_OTP_TOTP);
        SUMMA_TEST_ASSERT_EQ_STR("Acme Corp", u.issuer);
        SUMMA_TEST_ASSERT_EQ_STR("alice@example.com", u.account);
        SUMMA_TEST_ASSERT(u.secret_len == 20u && memcmp(u.secret, RFC_KEY_20, 20u) == 0);
        SUMMA_TEST_ASSERT(u.alg == SUMMA_OTP_SHA256 && u.digits == 8u && u.period == 60u);

        char*  built = nullptr;
        size_t blen  = 0u;
        SUMMA_TEST_ASSERT(summa_otp_uri_build(&u, &built, &blen) == SUMMA_OTP_OK);
        SCOPED_CSTR(sb, built) {
            SUMMA_TEST_ASSERT(summa_otp_uri_parse(sb, blen, &u2) == SUMMA_OTP_OK);
            SUMMA_TEST_ASSERT(u2.kind == SUMMA_OTP_TOTP && u2.alg == SUMMA_OTP_SHA256 && u2.digits == 8u &&
                              u2.period == 60u);
            SUMMA_TEST_ASSERT_EQ_STR("Acme Corp", u2.issuer);
            SUMMA_TEST_ASSERT_EQ_STR("alice@example.com", u2.account);
            SUMMA_TEST_ASSERT(u2.secret_len == 20u && memcmp(u2.secret, RFC_KEY_20, 20u) == 0);
        }
    }

    static const char HOTP_URI[] = "otpauth://hotp/bob?secret=GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ&counter=42";
    SCOPED_OTP_URI(h) {
        SUMMA_TEST_ASSERT(summa_otp_uri_parse(HOTP_URI, strlen(HOTP_URI), &h) == SUMMA_OTP_OK);
        SUMMA_TEST_ASSERT(h.kind == SUMMA_OTP_HOTP && h.has_counter && h.counter == 42u);
        SUMMA_TEST_ASSERT(h.issuer == nullptr);
        SUMMA_TEST_ASSERT_EQ_STR("bob", h.account);
        char*  built = nullptr;
        size_t blen  = 0u;
        SUMMA_TEST_ASSERT(summa_otp_uri_build(&h, &built, &blen) == SUMMA_OTP_OK);
        SCOPED_CSTR(sb, built) {
            SUMMA_TEST_ASSERT(strstr(sb, "counter=42") != nullptr);
        }
    }

    SCOPED_OTP_URI(bad) {
        const char* no_secret = "otpauth://totp/a?period=30";
        const char* no_ctr    = "otpauth://hotp/a?secret=MZXQ";
        const char* bad_sch   = "https://totp/a?secret=MZXQ";
        const char* bad_pct   = "otpauth://totp/a%2G?secret=MZXQ";
        SUMMA_TEST_ASSERT(summa_otp_uri_parse(no_secret, strlen(no_secret), &bad) == SUMMA_OTP_ERR_INVALID_SECRET);
        SUMMA_TEST_ASSERT(summa_otp_uri_parse(no_ctr, strlen(no_ctr), &bad) == SUMMA_OTP_ERR_INVALID_URI);
        SUMMA_TEST_ASSERT(summa_otp_uri_parse(bad_sch, strlen(bad_sch), &bad) == SUMMA_OTP_ERR_INVALID_URI);
        SUMMA_TEST_ASSERT(summa_otp_uri_parse(bad_pct, strlen(bad_pct), &bad) == SUMMA_OTP_ERR_INVALID_URI);
    }
}

void test_otp_errors_and_helpers(void) {
    uint32_t    code = 0u;
    SummaOtpAlg alg  = SUMMA_OTP_SHA1;
    SUMMA_TEST_ASSERT(summa_otp_hotp_u32(nullptr, 0u, 0u, SUMMA_OTP_SHA1, 6u, &code) == SUMMA_OTP_ERR_INVALID_SECRET);
    SUMMA_TEST_ASSERT(summa_otp_hotp_u32(RFC_KEY_20, 20u, 0u, SUMMA_OTP_SHA1, 5u, &code) ==
                      SUMMA_OTP_ERR_INVALID_DIGITS);
    SUMMA_TEST_ASSERT(summa_otp_hotp_u32(RFC_KEY_20, 20u, 0u, SUMMA_OTP_SHA1, 10u, &code) ==
                      SUMMA_OTP_ERR_INVALID_DIGITS);
    SUMMA_TEST_ASSERT(summa_otp_totp_u32(RFC_KEY_20, 20u, 100, 0, 0u, SUMMA_OTP_SHA1, 6u, &code) ==
                      SUMMA_OTP_ERR_INVALID_ARG);
    SUMMA_TEST_ASSERT(summa_otp_totp_u32(RFC_KEY_20, 20u, -5, 0, 30u, SUMMA_OTP_SHA1, 6u, &code) ==
                      SUMMA_OTP_ERR_INVALID_ARG);

    char small[4];
    SUMMA_TEST_ASSERT(summa_otp_hotp_str(RFC_KEY_20, 20u, 0u, SUMMA_OTP_SHA1, 6u, small, sizeof(small)) ==
                      SUMMA_OTP_ERR_BUFFER_TOO_SMALL);
    SUMMA_TEST_ASSERT(summa_otp_alg_parse("sha-256", &alg) && alg == SUMMA_OTP_SHA256);
    SUMMA_TEST_ASSERT(summa_otp_alg_parse("SHA512", &alg) && alg == SUMMA_OTP_SHA512);
    SUMMA_TEST_ASSERT(!summa_otp_alg_parse("MD5", &alg));
    SUMMA_TEST_ASSERT_EQ_STR("SHA256", summa_otp_alg_name(SUMMA_OTP_SHA256));
    SUMMA_TEST_ASSERT_EQ_STR("ok", summa_otp_status_str(SUMMA_OTP_OK));
    SUMMA_TEST_ASSERT(strlen(summa_otp_status_str((SummaOtpStatus)99)) > 0u);
}

int main(int argc, char** argv) {
    summa_test_begin("otp", argc, argv);
    SUMMA_TEST_RUN(test_otp_rfc4226_hotp_vectors);
    SUMMA_TEST_RUN(test_otp_rfc6238_totp_vectors);
    SUMMA_TEST_RUN(test_otp_base32_codec);
    SUMMA_TEST_RUN(test_otp_uri_parse_and_build);
    SUMMA_TEST_RUN(test_otp_errors_and_helpers);
    return summa_test_end();
}
