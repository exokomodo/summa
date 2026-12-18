#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#define SUMMA_CRYPTO_IMPLEMENTATION
#include <summa/crypto/crypto.h>
#include <summa/crypto/crypto.h> /* verify include guard */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t* CryptoTestBytes;
#define SCOPED_BYTES(var, size) SUMMA_TEST_SCOPED_VALUE(CryptoTestBytes, var, (uint8_t*)malloc(size), free)

static void encode_hex_str(const uint8_t* bytes, size_t len, char* out, size_t out_cap) {
    size_t n = summa_crypto_hex_encode(bytes, len, out, out_cap, false);
    if (n < out_cap) {
        out[n] = '\0';
    }
}

static size_t decode_hex_bytes(const char* hex, uint8_t* out, size_t out_cap) {
    size_t out_len = 0u;
    bool   ok      = summa_crypto_hex_decode(hex, strlen(hex), out, out_cap, &out_len);
    SUMMA_TEST_ASSERT(ok);
    return out_len;
}

#define ASSERT_HEX_EQ(bytes, len, expected_hex)                            \
    do {                                                                   \
        char _actual_hex[256];                                             \
        SUMMA_TEST_ASSERT((size_t)(len) * 2u + 1u <= sizeof(_actual_hex)); \
        encode_hex_str((bytes), (len), _actual_hex, sizeof(_actual_hex));  \
        SUMMA_TEST_ASSERT_EQ_STR((expected_hex), _actual_hex);             \
    } while (0)

void test_crypto_ct_eq_and_wipe(void) {
    const uint8_t a[4] = {0x10, 0x20, 0x30, 0x40};
    uint8_t       b[4] = {0x10, 0x20, 0x30, 0x40};

    SUMMA_TEST_ASSERT(summa_crypto_ct_eq(a, b, 4u));
    SUMMA_TEST_ASSERT(summa_crypto_ct_eq(nullptr, nullptr, 0u));
    SUMMA_TEST_ASSERT(summa_crypto_ct_eq(a, nullptr, 0u));
    SUMMA_TEST_ASSERT(!summa_crypto_ct_eq(a, nullptr, 1u));
    SUMMA_TEST_ASSERT(!summa_crypto_ct_eq(nullptr, b, 1u));

    b[0] ^= 0x01u;
    SUMMA_TEST_ASSERT(!summa_crypto_ct_eq(a, b, 4u));
    b[0] ^= 0x01u;

    b[3] ^= 0x80u;
    SUMMA_TEST_ASSERT(!summa_crypto_ct_eq(a, b, 4u));

    uint8_t secret[64];
    memset(secret, 0xa5, sizeof(secret));
    summa_crypto_wipe(secret, sizeof(secret));
    for (size_t i = 0u; i < sizeof(secret); i++) {
        SUMMA_TEST_ASSERT_EQ(0u, secret[i]);
    }
    summa_crypto_wipe(nullptr, 0u);
    summa_crypto_wipe(secret, 0u);
}

void test_crypto_sha1_sha256_sha512(void) {
    uint8_t d20[SUMMA_CRYPTO_SHA1_DIGEST_SIZE];
    uint8_t d32[SUMMA_CRYPTO_SHA256_DIGEST_SIZE];
    uint8_t d64[SUMMA_CRYPTO_SHA512_DIGEST_SIZE];

    /* Empty string */
    summa_sha1("", 0u, d20);
    ASSERT_HEX_EQ(d20, sizeof(d20), "da39a3ee5e6b4b0d3255bfef95601890afd80709");

    summa_sha256("", 0u, d32);
    ASSERT_HEX_EQ(d32, sizeof(d32), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");

    summa_sha512("", 0u, d64);
    ASSERT_HEX_EQ(d64,
                  sizeof(d64),
                  "cf83e1357eefb8bdf1542850d66d8007d620e4050b5715dc83f4a921d36ce9ce47d0d13c5d85f2b0ff8318d2877eec2f63b"
                  "931bd47417a81a538327af927da3e");

    /* "abc" */
    summa_sha1("abc", 3u, d20);
    ASSERT_HEX_EQ(d20, sizeof(d20), "a9993e364706816aba3e25717850c26c9cd0d89d");

    summa_sha256("abc", 3u, d32);
    ASSERT_HEX_EQ(d32, sizeof(d32), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

    summa_sha512("abc", 3u, d64);
    ASSERT_HEX_EQ(d64,
                  sizeof(d64),
                  "ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a2192992a274fc1a836ba3c23a3feebbd454"
                  "d4423643ce80e2a9ac94fa54ca49f");

    /* FIPS 180-4 multi-block boundary vectors */
    const char* msg56 = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    summa_sha1(msg56, strlen(msg56), d20);
    ASSERT_HEX_EQ(d20, sizeof(d20), "84983e441c3bd26ebaae4aa1f95129e5e54670f1");

    summa_sha256(msg56, strlen(msg56), d32);
    ASSERT_HEX_EQ(d32, sizeof(d32), "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");

    const char* msg112 = "abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopqklmnopqrlmno"
                         "pqrsmnopqrstnopqrstu";
    summa_sha512(msg112, strlen(msg112), d64);
    ASSERT_HEX_EQ(d64,
                  sizeof(d64),
                  "8e959b75dae313da8cf4f72814fc143f8f7779c6eb9f7fa17299aeadb6889018501d289e4900f7e4331b99dec4b5433ac7d"
                  "329eeb6dd26545e96e55b874be909");

    /* 1,000,000 x 'a' + streaming chunk parity */
    SCOPED_BYTES(million_a, 1000000u) {
        SUMMA_TEST_ASSERT_NOT_NULL(million_a);
        memset(million_a, 'a', 1000000u);

        summa_sha1(million_a, 1000000u, d20);
        ASSERT_HEX_EQ(d20, sizeof(d20), "34aa973cd4c4daa4f61eeb2bdbad27316534016f");

        summa_sha256(million_a, 1000000u, d32);
        ASSERT_HEX_EQ(d32, sizeof(d32), "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");

        summa_sha512(million_a, 1000000u, d64);
        ASSERT_HEX_EQ(d64,
                      sizeof(d64),
                      "e718483d0ce769644e2e42c7bc15b4638e1f98b13b2044285632a803afa973ebde0ff244877ea60a4cb0432ce577c31"
                      "beb009c5c2c49aa2e4eadb217ad8cc09b");

        /* Streaming with odd prime chunk sizes */
        SummaSha1Ctx   s1;
        SummaSha256Ctx s256;
        SummaSha512Ctx s512;
        summa_sha1_init(&s1);
        summa_sha256_init(&s256);
        summa_sha512_init(&s512);
        size_t pos      = 0u;
        size_t step_idx = 0u;
        size_t steps[4] = {1u, 7u, 63u, 137u};
        while (pos < 1000000u) {
            size_t chunk = steps[step_idx++ & 3u];
            if (pos + chunk > 1000000u) {
                chunk = 1000000u - pos;
            }
            summa_sha1_update(&s1, million_a + pos, chunk);
            summa_sha256_update(&s256, million_a + pos, chunk);
            summa_sha512_update(&s512, million_a + pos, chunk);
            pos += chunk;
        }
        uint8_t sd20[20], sd32[32], sd64[64];
        summa_sha1_final(&s1, sd20);
        summa_sha256_final(&s256, sd32);
        summa_sha512_final(&s512, sd64);
        SUMMA_TEST_ASSERT(summa_crypto_ct_eq(d20, sd20, sizeof(d20)));
        SUMMA_TEST_ASSERT(summa_crypto_ct_eq(d32, sd32, sizeof(d32)));
        SUMMA_TEST_ASSERT(summa_crypto_ct_eq(d64, sd64, sizeof(d64)));
    }
}

void test_crypto_hmac_hkdf_pbkdf2(void) {
    /* RFC 4231 Test Cases 1..7 for HMAC-SHA256 & HMAC-SHA512 */
    uint8_t k20_0b[20];
    memset(k20_0b, 0x0b, sizeof(k20_0b));
    uint8_t k20_aa[20];
    memset(k20_aa, 0xaa, sizeof(k20_aa));
    uint8_t k25[25];
    for (size_t i = 0u; i < 25u; i++) {
        k25[i] = (uint8_t)(i + 1u);
    }
    uint8_t k20_0c[20];
    memset(k20_0c, 0x0c, sizeof(k20_0c));
    uint8_t k131_aa[131];
    memset(k131_aa, 0xaa, sizeof(k131_aa));

    uint8_t d50_dd[50];
    memset(d50_dd, 0xdd, sizeof(d50_dd));
    uint8_t d50_cd[50];
    memset(d50_cd, 0xcd, sizeof(d50_cd));

    struct {
        const void* key;
        size_t      key_len;
        const void* data;
        size_t      data_len;
        const char* mac256;
        const char* mac512;
    } cases[7] = {
        {k20_0b,
         20u,
         "Hi There",
         8u,
         "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7",
         "87aa7cdea5ef619d4ff0b4241a1d6cb02379f4e2ce4ec2787ad0b30545e17cdedaa833b7d6b8a702038b274eaea3f4e4be9d914eeb61"
         "f1702e696c203a126854"},
        {"Jefe",
         4u,
         "what do ya want for nothing?",
         28u,
         "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843",
         "164b7a7bfcf819e2e395fbe73b56e0a387bd64222e831fd610270cd7ea2505549758bf75c05a994a6d034f65f8f0e6fdcaeab1a34d4a"
         "6b4b636e070a38bce737"},
        {k20_aa,
         20u,
         d50_dd,
         50u,
         "773ea91e36800e46854db8ebd09181a72959098b3ef8c122d9635514ced565fe",
         "fa73b0089d56a284efb0f0756c890be9b1b5dbdd8ee81a3655f83e33b2279d39bf3e848279a722c806b485a47e67c807b946a337bee8"
         "942674278859e13292fb"},
        {k25,
         25u,
         d50_cd,
         50u,
         "82558a389a443c0ea4cc819899f2083a85f0faa3e578f8077a2e3ff46729665b",
         "b0ba465637458c6990e5a8c5f61d4af7e576d97ff94b872de76f8050361ee3dba91ca5c11aa25eb4d679275cc5788063a5f19741120c"
         "4f2de2adebeb10a298dd"},
        {k20_0c,
         20u,
         "Test With Truncation",
         20u,
         "a3b6167473100ee06e0c796c2955552bfa6f7c0a6a8aef8b93f860aab0cd20c5",
         "415fad6271580a531d4179bc891d87a650188707922a4fbb36663a1eb16da008711c5b50ddd0fc235084eb9d3364a1454fb2ef67cd1d"
         "29fe6773068ea266e96b"},
        {k131_aa,
         131u,
         "Test Using Larger Than Block-Size Key - Hash Key First",
         54u,
         "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54",
         "80b24263c7c1a3ebb71493c1dd7be8b49b46d1f41b4aeec1121b013783f8f3526b56d037e05f2598bd0fd2215d6a1e5295e64f73f63f"
         "0aec8b915a985d786598"},
        {k131_aa,
         131u,
         "This is a test using a larger than block-size key and a larger than block-size data. The key needs to be "
         "hashed before being used by the HMAC algorithm.",
         152u,
         "9b09ffa71b942fcb27635fbcd5b0e944bfdc63644f0713938a7f51535c3a35e2",
         "e37b6a775dc87dbaa4dfa9f96e5e3ffddebd71f8867289865df5a32d20cdc944b6022cac3c4982b10d5eeb55c3e4de15134676fb6de0"
         "446065c97440fa8c6a58"},
    };

    for (size_t i = 0u; i < 7u; i++) {
        uint8_t m256[32], m512[64];
        summa_hmac_sha256(cases[i].key, cases[i].key_len, cases[i].data, cases[i].data_len, m256);
        ASSERT_HEX_EQ(m256, 32u, cases[i].mac256);
        SUMMA_TEST_ASSERT(
            summa_hmac_sha256_verify(cases[i].key, cases[i].key_len, cases[i].data, cases[i].data_len, m256));
        m256[31] ^= 0x01u;
        SUMMA_TEST_ASSERT(
            !summa_hmac_sha256_verify(cases[i].key, cases[i].key_len, cases[i].data, cases[i].data_len, m256));

        summa_hmac_sha512(cases[i].key, cases[i].key_len, cases[i].data, cases[i].data_len, m512);
        ASSERT_HEX_EQ(m512, 64u, cases[i].mac512);
        SUMMA_TEST_ASSERT(
            summa_hmac_sha512_verify(cases[i].key, cases[i].key_len, cases[i].data, cases[i].data_len, m512));
        m512[0] ^= 0x01u;
        SUMMA_TEST_ASSERT(
            !summa_hmac_sha512_verify(cases[i].key, cases[i].key_len, cases[i].data, cases[i].data_len, m512));
    }

    /* Streaming HMAC parity check on case 7 */
    SummaHmacSha256Ctx h256;
    summa_hmac_sha256_init(&h256, cases[6].key, cases[6].key_len);
    const uint8_t* p7 = (const uint8_t*)cases[6].data;
    summa_hmac_sha256_update(&h256, p7, 13u);
    summa_hmac_sha256_update(&h256, p7 + 13u, cases[6].data_len - 13u);
    uint8_t s256[32];
    summa_hmac_sha256_final(&h256, s256);
    ASSERT_HEX_EQ(s256, 32u, cases[6].mac256);

    /* RFC 5869 HKDF-SHA256 Case 1 */
    uint8_t ikm1[22];
    memset(ikm1, 0x0b, sizeof(ikm1));
    uint8_t salt1[13];
    for (size_t i = 0u; i < 13u; i++) {
        salt1[i] = (uint8_t)i;
    }
    uint8_t info1[10];
    for (size_t i = 0u; i < 10u; i++) {
        info1[i] = (uint8_t)(0xf0u + i);
    }
    uint8_t prk[32], okm1[42];
    summa_hkdf_sha256_extract(salt1, sizeof(salt1), ikm1, sizeof(ikm1), prk);
    ASSERT_HEX_EQ(prk, 32u, "077709362c2e32df0ddc3f0dc47bba6390b6c73bb50f9c3122ec844ad7c2b3e5");
    SUMMA_TEST_ASSERT(
        summa_hkdf_sha256(salt1, sizeof(salt1), ikm1, sizeof(ikm1), info1, sizeof(info1), okm1, sizeof(okm1)));
    ASSERT_HEX_EQ(okm1, 42u, "3cb25f25faacd57a90434f64d0362f2a2d2d0a90cf1a5a4c5db02d56ecc4c5bf34007208d5b887185865");

    /* RFC 5869 Case 2 */
    uint8_t ikm2[80], salt2[80], info2[80], okm2[82];
    for (size_t i = 0u; i < 80u; i++) {
        ikm2[i]  = (uint8_t)i;
        salt2[i] = (uint8_t)(0x60u + i);
        info2[i] = (uint8_t)(0xb0u + i);
    }
    SUMMA_TEST_ASSERT(
        summa_hkdf_sha256(salt2, sizeof(salt2), ikm2, sizeof(ikm2), info2, sizeof(info2), okm2, sizeof(okm2)));
    ASSERT_HEX_EQ(okm2,
                  82u,
                  "b11e398dc80327a1c8e7f78c596a49344f012eda2d4efad8a050cc4c19afa97c59045a99cac7827271cb41c65e590e09da3"
                  "275600c2f09b8367793a9aca3db71cc30c58179ec3e87c14c01d5c1f3434f1d87");

    /* RFC 5869 Case 3 (empty salt and empty info) + error bounds */
    uint8_t okm3[42];
    SUMMA_TEST_ASSERT(summa_hkdf_sha256(nullptr, 0u, ikm1, sizeof(ikm1), nullptr, 0u, okm3, sizeof(okm3)));
    ASSERT_HEX_EQ(okm3, 42u, "8da4e775a563c18f715f802a063c5a31b8a11f5c5ee1879ec3454e5f3c738d2d9d201395faa4b61a96c8");
    SUMMA_TEST_ASSERT(summa_hkdf_sha256_expand(prk, 32u, nullptr, 0u, nullptr, 0u));
    uint8_t tiny_okm[1];
    SUMMA_TEST_ASSERT(!summa_hkdf_sha256_expand(prk, 31u, nullptr, 0u, tiny_okm, 1u));
    SUMMA_TEST_ASSERT(!summa_hkdf_sha256(nullptr, 0u, "k", 1u, nullptr, 0u, tiny_okm, 255u * 32u + 1u));

    /* PBKDF2-HMAC-SHA256 */
    uint8_t dk32[32], dk40[40];
    SUMMA_TEST_ASSERT(summa_pbkdf2_hmac_sha256("password", 8u, "salt", 4u, 1u, dk32, 32u));
    ASSERT_HEX_EQ(dk32, 32u, "120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b");

    SUMMA_TEST_ASSERT(summa_pbkdf2_hmac_sha256("password", 8u, "salt", 4u, 2u, dk32, 32u));
    ASSERT_HEX_EQ(dk32, 32u, "ae4d0c95af6b46d32d0adff928f06dd02a303f8ef3c251dfd6e2d85a95474c43");

    SUMMA_TEST_ASSERT(summa_pbkdf2_hmac_sha256("password", 8u, "salt", 4u, 4096u, dk32, 32u));
    ASSERT_HEX_EQ(dk32, 32u, "c5e478d59288c841aa530db6845c4c8d962893a001ce4e11a4963873aa98134a");

    SUMMA_TEST_ASSERT(summa_pbkdf2_hmac_sha256(
        "passwordPASSWORDpassword", 24u, "saltSALTsaltSALTsaltSALTsaltSALTsalt", 36u, 4096u, dk40, 40u));
    ASSERT_HEX_EQ(dk40, 40u, "348c89dbcbd32b2f32d814b8116e84cf2b17347ebc1800181c4e2a1fb8dd53e1c635518c7dac47e9");

    SUMMA_TEST_ASSERT(!summa_pbkdf2_hmac_sha256("password", 8u, "salt", 4u, 0u, dk32, 32u));
}

void test_crypto_chacha20_poly1305_aead(void) {
    /* RFC 8439 Section 2.3.2 block keystream */
    uint8_t key32[32];
    for (size_t i = 0u; i < 32u; i++) {
        key32[i] = (uint8_t)i;
    }
    uint8_t nonce232[12];
    decode_hex_bytes("000000090000004a00000000", nonce232, sizeof(nonce232));
    uint8_t zeros64[64] = {0};
    uint8_t ks64[64];
    summa_chacha20_xor(key32, nonce232, 1u, zeros64, ks64, sizeof(ks64));
    ASSERT_HEX_EQ(ks64,
                  64u,
                  "10f1e7e4d13b5915500fdd1fa32071c4c7d1f4c733c068030422aa9ac3d46c4ed2826446079faa0914c2d705d98b02a2b51"
                  "29cd1de164eb9cbd083e8a2503c4e");

    /* RFC 8439 Section 2.4.2 Sunscreen encryption */
    uint8_t nonce242[12];
    decode_hex_bytes("000000000000004a00000000", nonce242, sizeof(nonce242));
    const char* pt242 = "Ladies and Gentlemen of the class of '99: If I could offer you only one tip for the future, "
                        "sunscreen would be it.";
    size_t      pt242_len = strlen(pt242);
    uint8_t     ct242[128];
    summa_chacha20_xor(key32, nonce242, 1u, pt242, ct242, pt242_len);
    ASSERT_HEX_EQ(ct242,
                  pt242_len,
                  "6e2e359a2568f98041ba0728dd0d6981e97e7aec1d4360c20a27afccfd9fae0bf91b65c5524733ab8f593dabcd62b357163"
                  "9d624e65152ab8f530c359f0861d807ca0dbf500d6a6156a38e088a22b65e52bc514d16ccf806818ce91ab77937365af90b"
                  "bf74a35be6b40b8eedf2785e42874d");

    /* RFC 8439 Section 2.5.2 Poly1305 one-shot + 1-byte streaming */
    uint8_t poly_key[32];
    decode_hex_bytes("85d6be7857556d337f4452fe42d506a80103808afb0db2fd4abff6af4149f51b", poly_key, sizeof(poly_key));
    const char* poly_msg = "Cryptographic Forum Research Group";
    uint8_t     poly_tag[16];
    summa_poly1305(poly_key, poly_msg, strlen(poly_msg), poly_tag);
    ASSERT_HEX_EQ(poly_tag, 16u, "a8061dc1305136c6c22b8baf0c0127a9");

    SummaPoly1305Ctx pctx;
    summa_poly1305_init(&pctx, poly_key);
    for (size_t i = 0u; i < strlen(poly_msg); i++) {
        summa_poly1305_update(&pctx, poly_msg + i, 1u);
    }
    uint8_t poly_tag_stream[16];
    summa_poly1305_final(&pctx, poly_tag_stream);
    SUMMA_TEST_ASSERT(summa_crypto_ct_eq(poly_tag, poly_tag_stream, 16u));

    /* RFC 8439 Section 2.8.2 AEAD */
    uint8_t aead_key[32];
    for (size_t i = 0u; i < 32u; i++) {
        aead_key[i] = (uint8_t)(0x80u + i);
    }
    uint8_t aead_nonce[12], aead_aad[12];
    decode_hex_bytes("070000004041424344454647", aead_nonce, sizeof(aead_nonce));
    decode_hex_bytes("50515253c0c1c2c3c4c5c6c7", aead_aad, sizeof(aead_aad));
    uint8_t aead_ct[128], aead_tag[16], aead_dec[128];
    SUMMA_TEST_ASSERT(summa_chacha20_poly1305_encrypt(
        aead_key, aead_nonce, aead_aad, sizeof(aead_aad), pt242, pt242_len, aead_ct, aead_tag));
    ASSERT_HEX_EQ(aead_ct,
                  pt242_len,
                  "d31a8d34648e60db7b86afbc53ef7ec2a4aded51296e08fea9e2b5a736ee62d63dbea45e8ca9671282fafb69da92728b1a7"
                  "1de0a9e060b2905d6a5b67ecd3b3692ddbd7f2d778b8c9803aee328091b58fab324e4fad675945585808b4831d7bc3ff4de"
                  "f08e4b7a9de576d26586cec64b6116");
    ASSERT_HEX_EQ(aead_tag, 16u, "1ae10b594f09e26a7e902ecbd0600691");

    SUMMA_TEST_ASSERT(summa_chacha20_poly1305_decrypt(
        aead_key, aead_nonce, aead_aad, sizeof(aead_aad), aead_ct, pt242_len, aead_tag, aead_dec));
    SUMMA_TEST_ASSERT(memcmp(aead_dec, pt242, pt242_len) == 0);

    /* In-place encrypt + decrypt */
    memcpy(aead_dec, pt242, pt242_len);
    uint8_t inplace_tag[16];
    SUMMA_TEST_ASSERT(summa_chacha20_poly1305_encrypt(
        aead_key, aead_nonce, aead_aad, sizeof(aead_aad), aead_dec, pt242_len, aead_dec, inplace_tag));
    SUMMA_TEST_ASSERT(summa_crypto_ct_eq(aead_ct, aead_dec, pt242_len));
    SUMMA_TEST_ASSERT(summa_crypto_ct_eq(aead_tag, inplace_tag, 16u));
    SUMMA_TEST_ASSERT(summa_chacha20_poly1305_decrypt(
        aead_key, aead_nonce, aead_aad, sizeof(aead_aad), aead_dec, pt242_len, inplace_tag, aead_dec));
    SUMMA_TEST_ASSERT(memcmp(aead_dec, pt242, pt242_len) == 0);

    /* Tamper detection must return false and wipe plaintext output */
    uint8_t bad_tag[16];
    memcpy(bad_tag, aead_tag, 16u);
    bad_tag[0] ^= 0x01u;
    memset(aead_dec, 0xff, pt242_len);
    SUMMA_TEST_ASSERT(!summa_chacha20_poly1305_decrypt(
        aead_key, aead_nonce, aead_aad, sizeof(aead_aad), aead_ct, pt242_len, bad_tag, aead_dec));
    for (size_t i = 0u; i < pt242_len; i++) {
        SUMMA_TEST_ASSERT_EQ(0u, aead_dec[i]);
    }

    uint8_t bad_aad[12];
    memcpy(bad_aad, aead_aad, sizeof(aead_aad));
    bad_aad[11] ^= 0x04u;
    memset(aead_dec, 0xff, pt242_len);
    SUMMA_TEST_ASSERT(!summa_chacha20_poly1305_decrypt(
        aead_key, aead_nonce, bad_aad, sizeof(bad_aad), aead_ct, pt242_len, aead_tag, aead_dec));
    for (size_t i = 0u; i < pt242_len; i++) {
        SUMMA_TEST_ASSERT_EQ(0u, aead_dec[i]);
    }

    /* Empty plaintext & empty AAD */
    uint8_t empty_tag[16];
    SUMMA_TEST_ASSERT(
        summa_chacha20_poly1305_encrypt(aead_key, aead_nonce, "aad", 3u, nullptr, 0u, nullptr, empty_tag));
    SUMMA_TEST_ASSERT(
        summa_chacha20_poly1305_decrypt(aead_key, aead_nonce, "aad", 3u, nullptr, 0u, empty_tag, nullptr));

    uint8_t small_ct[5], small_pt[5];
    SUMMA_TEST_ASSERT(
        summa_chacha20_poly1305_encrypt(aead_key, aead_nonce, nullptr, 0u, "hello", 5u, small_ct, empty_tag));
    SUMMA_TEST_ASSERT(
        summa_chacha20_poly1305_decrypt(aead_key, aead_nonce, nullptr, 0u, small_ct, 5u, empty_tag, small_pt));
    SUMMA_TEST_ASSERT(memcmp(small_pt, "hello", 5u) == 0);
}

void test_crypto_x25519(void) {
    /* RFC 7748 Section 5.2 iterated test on u = 9 */
    uint8_t k[32] = {0};
    uint8_t u[32] = {0};
    k[0]          = 9u;
    u[0]          = 9u;
    for (int iter = 1; iter <= 1000; iter++) {
        uint8_t r[32];
        SUMMA_TEST_ASSERT(summa_x25519(r, k, u));
        memcpy(u, k, 32u);
        memcpy(k, r, 32u);
        if (iter == 1) {
            ASSERT_HEX_EQ(k, 32u, "422c8e7a6227d7bca1350b3e2bb7279f7897b87bb6854b783c60e80311ae3079");
        }
    }
    ASSERT_HEX_EQ(k, 32u, "684cf59ba83309552800ef566f2f4d3c1c3887c49360e3875f2eb94d99532c51");

    /* RFC 7748 Section 6.1 Alice/Bob Diffie-Hellman */
    uint8_t alice_priv[32], bob_priv[32];
    decode_hex_bytes("77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a", alice_priv, 32u);
    decode_hex_bytes("5dab087e624a8a4b79e17f8b83800ee66f3bb1292618b6fd1c2f8b27ff88e0eb", bob_priv, 32u);

    uint8_t alice_pub[32], bob_pub[32], s_ab[32], s_ba[32];
    summa_x25519_public_key(alice_pub, alice_priv);
    summa_x25519_public_key(bob_pub, bob_priv);
    ASSERT_HEX_EQ(alice_pub, 32u, "8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a");
    ASSERT_HEX_EQ(bob_pub, 32u, "de9edb7d7b7dc1b4d35b61c2ece435373f8343c85b78674dadfc7e146f882b4f");

    SUMMA_TEST_ASSERT(summa_x25519(s_ab, alice_priv, bob_pub));
    SUMMA_TEST_ASSERT(summa_x25519(s_ba, bob_priv, alice_pub));
    ASSERT_HEX_EQ(s_ab, 32u, "4a5d9d5ba4ce2de1728e3bf480350f25e07e21c947d19e3376f09b3c1e161742");
    SUMMA_TEST_ASSERT(summa_crypto_ct_eq(s_ab, s_ba, 32u));

    /* Low-order zero point must reject cleanly */
    uint8_t zero_point[32] = {0};
    uint8_t shared[32];
    memset(shared, 0xff, sizeof(shared));
    SUMMA_TEST_ASSERT(!summa_x25519(shared, alice_priv, zero_point));
    for (size_t i = 0u; i < 32u; i++) {
        SUMMA_TEST_ASSERT_EQ(0u, shared[i]);
    }
}

void test_crypto_hex_and_base64(void) {
    /* Hex encode / decode */
    const uint8_t raw[4] = {0x00u, 0x0fu, 0xa5u, 0xffu};
    char          hex_buf[16];
    SUMMA_TEST_ASSERT_EQ(8u, summa_crypto_hex_encode(raw, 4u, nullptr, 0u, false));
    SUMMA_TEST_ASSERT_EQ(8u, summa_crypto_hex_encode(raw, 4u, hex_buf, sizeof(hex_buf), false));
    hex_buf[8] = '\0';
    SUMMA_TEST_ASSERT_EQ_STR("000fa5ff", hex_buf);
    SUMMA_TEST_ASSERT_EQ(8u, summa_crypto_hex_encode(raw, 4u, hex_buf, sizeof(hex_buf), true));
    hex_buf[8] = '\0';
    SUMMA_TEST_ASSERT_EQ_STR("000FA5FF", hex_buf);

    uint8_t dec_buf[16];
    size_t  dec_len = 99u;
    SUMMA_TEST_ASSERT(summa_crypto_hex_decode("000fA5Ff", 8u, dec_buf, sizeof(dec_buf), &dec_len));
    SUMMA_TEST_ASSERT_EQ(4u, dec_len);
    SUMMA_TEST_ASSERT(memcmp(dec_buf, raw, 4u) == 0);
    SUMMA_TEST_ASSERT(summa_crypto_hex_decode("", 0u, nullptr, 0u, &dec_len));
    SUMMA_TEST_ASSERT_EQ(0u, dec_len);
    SUMMA_TEST_ASSERT(!summa_crypto_hex_decode("abc", 3u, dec_buf, sizeof(dec_buf), &dec_len));
    SUMMA_TEST_ASSERT(!summa_crypto_hex_decode("0g", 2u, dec_buf, sizeof(dec_buf), &dec_len));
    SUMMA_TEST_ASSERT(!summa_crypto_hex_decode("000f", 4u, dec_buf, 1u, &dec_len));

    /* RFC 4648 Base64 vectors */
    const char* inputs[7]  = {"", "f", "fo", "foo", "foob", "fooba", "foobar"};
    const char* encoded[7] = {"", "Zg==", "Zm8=", "Zm9v", "Zm9vYg==", "Zm9vYmE=", "Zm9vYmFy"};
    char        b64[32];
    for (size_t i = 0u; i < 7u; i++) {
        size_t slen = strlen(inputs[i]);
        size_t elen = summa_crypto_base64_encode((const uint8_t*)inputs[i], slen, b64, sizeof(b64));
        b64[elen]   = '\0';
        SUMMA_TEST_ASSERT_EQ_STR(encoded[i], b64);

        size_t need = 0u;
        SUMMA_TEST_ASSERT(summa_crypto_base64_decode(b64, elen, nullptr, 0u, &need));
        SUMMA_TEST_ASSERT_EQ(slen, need);

        size_t out_n = 0u;
        SUMMA_TEST_ASSERT(summa_crypto_base64_decode(b64, elen, dec_buf, sizeof(dec_buf), &out_n));
        SUMMA_TEST_ASSERT_EQ(slen, out_n);
        if (slen > 0u) {
            SUMMA_TEST_ASSERT(memcmp(dec_buf, inputs[i], slen) == 0);
        }
    }

    /* Base64 strict validation: invalid char, bad length, non-zero trailing pad bits */
    SUMMA_TEST_ASSERT(!summa_crypto_base64_decode("Zm9v!", 5u, dec_buf, sizeof(dec_buf), &dec_len));
    SUMMA_TEST_ASSERT(!summa_crypto_base64_decode("abc", 3u, dec_buf, sizeof(dec_buf), &dec_len));
    SUMMA_TEST_ASSERT(!summa_crypto_base64_decode("Zg=", 3u, dec_buf, sizeof(dec_buf), &dec_len));
    SUMMA_TEST_ASSERT(!summa_crypto_base64_decode("Zh==", 4u, dec_buf, sizeof(dec_buf), &dec_len));
    SUMMA_TEST_ASSERT(!summa_crypto_base64_decode("Zm9=", 4u, dec_buf, sizeof(dec_buf), &dec_len));
    SUMMA_TEST_ASSERT(!summa_crypto_base64_decode("A===", 4u, dec_buf, sizeof(dec_buf), &dec_len));

    /* Base64URL padded + unpadded with '-' and '_' alphabet */
    const uint8_t url_raw[4] = {0xfbu, 0xffu, 0xefu, 0xfeu};
    size_t        n_pad      = summa_crypto_base64url_encode(url_raw, 4u, b64, sizeof(b64), true);
    b64[n_pad]               = '\0';
    SUMMA_TEST_ASSERT_EQ_STR("-__v_g==", b64);
    SUMMA_TEST_ASSERT(summa_crypto_base64url_decode(b64, n_pad, dec_buf, sizeof(dec_buf), &dec_len));
    SUMMA_TEST_ASSERT_EQ(4u, dec_len);
    SUMMA_TEST_ASSERT(memcmp(dec_buf, url_raw, 4u) == 0);

    size_t n_nopad = summa_crypto_base64url_encode(url_raw, 4u, b64, sizeof(b64), false);
    b64[n_nopad]   = '\0';
    SUMMA_TEST_ASSERT_EQ_STR("-__v_g", b64);
    SUMMA_TEST_ASSERT(summa_crypto_base64url_decode(b64, n_nopad, dec_buf, sizeof(dec_buf), &dec_len));
    SUMMA_TEST_ASSERT_EQ(4u, dec_len);
    SUMMA_TEST_ASSERT(memcmp(dec_buf, url_raw, 4u) == 0);

    /* Base64URL rejects standard '+'/'/' and length % 4 == 1 */
    SUMMA_TEST_ASSERT(!summa_crypto_base64url_decode("+/+/", 4u, dec_buf, sizeof(dec_buf), &dec_len));
    SUMMA_TEST_ASSERT(!summa_crypto_base64url_decode("aaaaa", 5u, dec_buf, sizeof(dec_buf), &dec_len));
}

void test_crypto_random_bytes(void) {
    uint8_t dummy = 0xAAu;
    SUMMA_TEST_ASSERT(summa_crypto_random_bytes(&dummy, 0u));
    SUMMA_TEST_ASSERT_EQ(0xAAu, dummy);
    SUMMA_TEST_ASSERT(!summa_crypto_random_bytes(nullptr, 16u));

    uint8_t a[32] = {0};
    uint8_t b[32] = {0};
    SUMMA_TEST_ASSERT(summa_crypto_random_bytes(a, sizeof(a)));
    SUMMA_TEST_ASSERT(summa_crypto_random_bytes(b, sizeof(b)));
    SUMMA_TEST_ASSERT(!summa_crypto_ct_eq(a, b, sizeof(a)));

    uint8_t zeros[32] = {0};
    SUMMA_TEST_ASSERT(!summa_crypto_ct_eq(a, zeros, sizeof(a)));

    uint8_t wide[256] = {0};
    SUMMA_TEST_ASSERT(summa_crypto_random_bytes(wide, sizeof(wide)));
    bool   seen[256] = {false};
    size_t uniq      = 0u;
    for (size_t i = 0u; i < sizeof(wide); i++) {
        if (!seen[wide[i]]) {
            seen[wide[i]] = true;
            uniq++;
        }
    }
    SUMMA_TEST_ASSERT(uniq >= 64u);
}

void test_crypto_ed25519(void) {
    /* RFC 8032 Section 7.1 Test Vector 1 (empty message) */
    uint8_t seed1[32], msg_tv4[64], pub[32], sig[64];
    decode_hex_bytes("9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60", seed1, sizeof(seed1));
    summa_ed25519_public_key(pub, seed1);
    ASSERT_HEX_EQ(pub, 32u, "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a");
    summa_ed25519_sign(sig, nullptr, 0u, seed1);
    ASSERT_HEX_EQ(sig,
                  64u,
                  "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25"
                  "bf5f0595bbe24655141438e7a100b");
    SUMMA_TEST_ASSERT(summa_ed25519_verify(sig, nullptr, 0u, pub));

    /* RFC 8032 Section 7.1 Test Vector 2 (1-byte message 0x72) */
    uint8_t       seed2[32];
    const uint8_t m2[1] = {0x72u};
    decode_hex_bytes("4ccd089b28ff96da9db6c346ec114e0f5b8a319f35aba624da8cf6ed4fb8a6fb", seed2, sizeof(seed2));
    summa_ed25519_public_key(pub, seed2);
    ASSERT_HEX_EQ(pub, 32u, "3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c");
    summa_ed25519_sign(sig, m2, sizeof(m2), seed2);
    ASSERT_HEX_EQ(sig,
                  64u,
                  "92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da085ac1e43e15996e458f3613d0f11d8c387"
                  "b2eaeb4302aeeb00d291612bb0c00");
    SUMMA_TEST_ASSERT(summa_ed25519_verify(sig, m2, sizeof(m2), pub));

    /* RFC 8032 Section 7.1 Test Vector 3 (2-byte message 0xaf82) */
    uint8_t       seed3[32];
    const uint8_t m3[2] = {0xafu, 0x82u};
    decode_hex_bytes("c5aa8df43f9f837bedb7442f31dcb7b166d38535076f094b85ce3a2e0b4458f7", seed3, sizeof(seed3));
    summa_ed25519_public_key(pub, seed3);
    ASSERT_HEX_EQ(pub, 32u, "fc51cd8e6218a1a38da47ed00230f0580816ed13ba3303ac5deb911548908025");
    summa_ed25519_sign(sig, m3, sizeof(m3), seed3);
    ASSERT_HEX_EQ(sig,
                  64u,
                  "6291d657deec24024827e69c3abe01a30ce548a284743a445e3680d7db5ac3ac18ff9b538d16f290ae67f760984dc6594a7"
                  "c15e9716ed28dc027beceea1ec40a");
    SUMMA_TEST_ASSERT(summa_ed25519_verify(sig, m3, sizeof(m3), pub));

    /* RFC 8032 Section 7.1 Test Vector 4 (SHA(abc), 64 bytes) */
    uint8_t seed4[32];
    decode_hex_bytes("f5e5767cf153319517630f226876b86c8160cc583bc013744c6bf255f5cc0ee5", seed4, sizeof(seed4));
    decode_hex_bytes("ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a2192992a274fc1a836ba3c23a3feebbd"
                     "454d4423643ce80e2a9ac94fa54ca49f",
                     msg_tv4,
                     sizeof(msg_tv4));
    summa_ed25519_public_key(pub, seed4);
    ASSERT_HEX_EQ(pub, 32u, "278117fc144c72340f67d0f2316e8386ceffbf2b2428c9c51fef7c597f1d426e");
    summa_ed25519_sign(sig, msg_tv4, sizeof(msg_tv4), seed4);
    ASSERT_HEX_EQ(sig,
                  64u,
                  "f43f7b7aa9758bce7bdcc41d3774acb1950b27fff41aab020cd8be565f6428b8675a79a6b50708dbe80c10686dc84377aff"
                  "be4aef5a66c750fa2237cc085b20f");
    SUMMA_TEST_ASSERT(summa_ed25519_verify(sig, msg_tv4, sizeof(msg_tv4), pub));

    /* Tampered message, signature R/S, public key, malleable S >= L, and non-canonical y must fail */
    uint8_t bad_msg[64];
    memcpy(bad_msg, msg_tv4, sizeof(msg_tv4));
    bad_msg[0] ^= 0x01u;
    SUMMA_TEST_ASSERT(!summa_ed25519_verify(sig, bad_msg, sizeof(bad_msg), pub));

    uint8_t bad_sig[64];
    memcpy(bad_sig, sig, 64u);
    bad_sig[0] ^= 0x01u;
    SUMMA_TEST_ASSERT(!summa_ed25519_verify(bad_sig, msg_tv4, sizeof(msg_tv4), pub));

    memcpy(bad_sig, sig, 64u);
    bad_sig[63] ^= 0x01u;
    SUMMA_TEST_ASSERT(!summa_ed25519_verify(bad_sig, msg_tv4, sizeof(msg_tv4), pub));

    /* Malleability check: adding L to sig[32..63] must fail */
    static const uint8_t L_LE[32] = {
        0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58, 0xd6, 0x9c, 0xf7, 0xa2, 0xde, 0xf9, 0xde, 0x14,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10,
    };
    memcpy(bad_sig, sig, 64u);
    uint16_t carry = 0u;
    for (int i = 0; i < 32; i++) {
        uint16_t s      = (uint16_t)bad_sig[32 + i] + (uint16_t)L_LE[i] + carry;
        bad_sig[32 + i] = (uint8_t)(s & 0xffu);
        carry           = s >> 8u;
    }
    SUMMA_TEST_ASSERT(!summa_ed25519_verify(bad_sig, msg_tv4, sizeof(msg_tv4), pub));

    /* Non-canonical y = p (= 2^255 - 19 = ed ff ff ... 7f) and negative zero (01 00 ... 80) rejected */
    uint8_t non_canon[32];
    memset(non_canon, 0xff, sizeof(non_canon));
    non_canon[0]  = 0xedu;
    non_canon[31] = 0x7fu;
    SUMMA_TEST_ASSERT(!summa_ed25519_verify(sig, msg_tv4, sizeof(msg_tv4), non_canon));

    uint8_t neg_zero[32] = {0};
    neg_zero[0]          = 0x01u;
    neg_zero[31]         = 0x80u;
    SUMMA_TEST_ASSERT(!summa_ed25519_verify(sig, msg_tv4, sizeof(msg_tv4), neg_zero));
}

int main(int argc, char** argv) {
    summa_test_begin("crypto", argc, argv);
    SUMMA_TEST_RUN(test_crypto_ct_eq_and_wipe);
    SUMMA_TEST_RUN(test_crypto_sha1_sha256_sha512);
    SUMMA_TEST_RUN(test_crypto_hmac_hkdf_pbkdf2);
    SUMMA_TEST_RUN(test_crypto_chacha20_poly1305_aead);
    SUMMA_TEST_RUN(test_crypto_x25519);
    SUMMA_TEST_RUN(test_crypto_hex_and_base64);
    SUMMA_TEST_RUN(test_crypto_random_bytes);
    SUMMA_TEST_RUN(test_crypto_ed25519);
    return summa_test_end();
}
