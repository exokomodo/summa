#define SUMMA_CRYPTO_IMPLEMENTATION
#define SUMMA_X509_IMPLEMENTATION
#include <summa/crypto/x509.h>
#include <summa/crypto/x509.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t* ScopedDerBytes;
static void      destroy_der_bytes(ScopedDerBytes p) {
    free(p);
}
#define SCOPED_DER(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedDerBytes, var, init, destroy_der_bytes)

typedef char* ScopedPemStr;
static void   destroy_pem_str(ScopedPemStr p) {
    free(p);
}
#define SCOPED_PEM(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedPemStr, var, init, destroy_pem_str)

static void destroy_asn1_buf(SummaAsn1Buf b) {
    summa_asn1_buf_free(&b);
}
#define SCOPED_ASN1_BUF(var) SUMMA_TEST_SCOPED_VALUE(SummaAsn1Buf, var, (SummaAsn1Buf){0}, destroy_asn1_buf)

void test_asn1_der_codec_and_strictness(void) {
    SCOPED_ASN1_BUF(buf) {
        size_t seq_mark = buf.len;
        SUMMA_TEST_ASSERT(summa_asn1_write_boolean(&buf, true));
        SUMMA_TEST_ASSERT(summa_asn1_write_u64(&buf, 0u));
        SUMMA_TEST_ASSERT(summa_asn1_write_u64(&buf, 128u));
        SUMMA_TEST_ASSERT(summa_asn1_write_u64(&buf, 0x0102030405060708ULL));
        const uint8_t bits[2] = {0xA0u, 0x00u};
        SUMMA_TEST_ASSERT(summa_asn1_write_bit_string(&buf, bits, 1u, 5u));
        const uint8_t oid_ed[3] = {0x2Bu, 0x65u, 0x70u};
        SUMMA_TEST_ASSERT(summa_asn1_write_oid_raw(&buf, oid_ed, sizeof(oid_ed)));
        SUMMA_TEST_ASSERT(summa_asn1_write_time(&buf, 1766048400LL)); /* 2025-12-18T09:00:00Z (UTCTime) */
        SUMMA_TEST_ASSERT(summa_asn1_write_time(&buf, 2556144000LL)); /* 2051-01-01T00:00:00Z (GeneralizedTime) */
        SUMMA_TEST_ASSERT(summa_asn1_wrap_tag(&buf, SUMMA_ASN1_TAG_SEQUENCE, seq_mark));

        SummaAsn1Reader r;
        summa_asn1_reader_init(&r, buf.data, buf.len);
        SummaAsn1Tlv seq = {0};
        SUMMA_TEST_ASSERT(summa_asn1_read_expect(&r, SUMMA_ASN1_TAG_SEQUENCE, &seq));
        SUMMA_TEST_ASSERT(summa_asn1_reader_done(&r));

        SummaAsn1Reader sr   = summa_asn1_tlv_reader(&seq);
        bool            bval = false;
        uint64_t        u0 = 99u, u1 = 0u, u2 = 0u;
        const uint8_t*  bs_ptr = nullptr;
        size_t          bs_len = 0u;
        uint8_t         unused = 0u;
        SummaAsn1Oid    oid    = {0};
        char            oid_str[64];
        int64_t         t1 = 0, t2 = 0;

        SUMMA_TEST_ASSERT(summa_asn1_read_boolean(&sr, &bval) && bval == true);
        SUMMA_TEST_ASSERT(summa_asn1_read_u64(&sr, &u0) && u0 == 0u);
        SUMMA_TEST_ASSERT(summa_asn1_read_u64(&sr, &u1) && u1 == 128u);
        SUMMA_TEST_ASSERT(summa_asn1_read_u64(&sr, &u2) && u2 == 0x0102030405060708ULL);
        SUMMA_TEST_ASSERT(summa_asn1_read_bit_string(&sr, &bs_ptr, &bs_len, &unused));
        SUMMA_TEST_ASSERT(bs_len == 1u && bs_ptr[0] == 0xA0u && unused == 5u);
        SUMMA_TEST_ASSERT(summa_asn1_read_oid(&sr, &oid));
        SUMMA_TEST_ASSERT(summa_asn1_oid_format(&oid, oid_str, sizeof(oid_str)));
        SUMMA_TEST_ASSERT_EQ_STR("1.3.101.112", oid_str);
        SUMMA_TEST_ASSERT(summa_asn1_read_time(&sr, &t1) && t1 == 1766048400LL);
        SUMMA_TEST_ASSERT(summa_asn1_read_time(&sr, &t2) && t2 == 2556144000LL);
        SUMMA_TEST_ASSERT(summa_asn1_reader_done(&sr));
    }

    /* Strict BER malleability rejections */
    const uint8_t indef_len[]    = {0x30u, 0x80u, 0x00u, 0x00u};
    const uint8_t nonmin_len[]   = {0x04u, 0x81u, 0x01u, 0xAAu};
    const uint8_t nonmin_bool[]  = {0x01u, 0x01u, 0x01u};
    const uint8_t nonmin_int[]   = {0x02u, 0x02u, 0x00u, 0x7Fu};
    const uint8_t dirty_bitstr[] = {0x03u, 0x02u, 0x01u, 0x01u};
    const uint8_t nonmin_oid[]   = {0x06u, 0x03u, 0x2Bu, 0x80u, 0x01u};
    const uint8_t bad_leap_utc[] = {0x17u, 13u, '2', '3', '0', '2', '2', '9', '0', '0', '0', '0', '0', '0', 'Z'};

    SummaAsn1Reader r;
    SummaAsn1Tlv    tlv = {0};
    summa_asn1_reader_init(&r, indef_len, sizeof(indef_len));
    SUMMA_TEST_ASSERT(!summa_asn1_read_tlv(&r, &tlv));

    summa_asn1_reader_init(&r, nonmin_len, sizeof(nonmin_len));
    SUMMA_TEST_ASSERT(!summa_asn1_read_tlv(&r, &tlv));

    bool b = false;
    summa_asn1_reader_init(&r, nonmin_bool, sizeof(nonmin_bool));
    SUMMA_TEST_ASSERT(!summa_asn1_read_boolean(&r, &b));

    uint64_t u = 0u;
    summa_asn1_reader_init(&r, nonmin_int, sizeof(nonmin_int));
    SUMMA_TEST_ASSERT(!summa_asn1_read_u64(&r, &u));

    const uint8_t* p  = nullptr;
    size_t         n  = 0u;
    uint8_t        un = 0u;
    summa_asn1_reader_init(&r, dirty_bitstr, sizeof(dirty_bitstr));
    SUMMA_TEST_ASSERT(!summa_asn1_read_bit_string(&r, &p, &n, &un));

    SummaAsn1Oid oid = {0};
    summa_asn1_reader_init(&r, nonmin_oid, sizeof(nonmin_oid));
    SUMMA_TEST_ASSERT(!summa_asn1_read_oid(&r, &oid));

    int64_t ts = 0;
    summa_asn1_reader_init(&r, bad_leap_utc, sizeof(bad_leap_utc));
    SUMMA_TEST_ASSERT(!summa_asn1_read_time(&r, &ts));
}

void test_pem_codec_and_bundle(void) {
    uint8_t d1[100];
    uint8_t d2[12];
    for (size_t i = 0u; i < sizeof(d1); ++i) {
        d1[i] = (uint8_t)(i * 3u + 7u);
    }
    for (size_t i = 0u; i < sizeof(d2); ++i) {
        d2[i] = (uint8_t)(0xF0u - i);
    }

    size_t p1_len = 0u, p2_len = 0u;
    SUMMA_TEST_ASSERT(summa_pem_encode("CERTIFICATE", d1, sizeof(d1), nullptr, 0u, &p1_len));
    SUMMA_TEST_ASSERT(summa_pem_encode("PRIVATE KEY", d2, sizeof(d2), nullptr, 0u, &p2_len));

    SCOPED_PEM(bundle, (char*)malloc(p1_len + p2_len + 1u)) {
        SUMMA_TEST_ASSERT(bundle != nullptr);
        SUMMA_TEST_ASSERT(summa_pem_encode("CERTIFICATE", d1, sizeof(d1), bundle, p1_len + 1u, nullptr));
        SUMMA_TEST_ASSERT(summa_pem_encode("PRIVATE KEY", d2, sizeof(d2), bundle + p1_len, p2_len + 1u, nullptr));

        size_t  cursor = 0u;
        char    label[64];
        uint8_t out[128];
        size_t  out_len = 0u;

        SUMMA_TEST_ASSERT(
            summa_pem_decode_next(bundle, p1_len + p2_len, &cursor, label, sizeof(label), out, sizeof(out), &out_len));
        SUMMA_TEST_ASSERT_EQ_STR("CERTIFICATE", label);
        SUMMA_TEST_ASSERT_EQ(sizeof(d1), out_len);
        SUMMA_TEST_ASSERT(memcmp(d1, out, sizeof(d1)) == 0);

        SUMMA_TEST_ASSERT(
            summa_pem_decode_next(bundle, p1_len + p2_len, &cursor, label, sizeof(label), out, sizeof(out), &out_len));
        SUMMA_TEST_ASSERT_EQ_STR("PRIVATE KEY", label);
        SUMMA_TEST_ASSERT_EQ(sizeof(d2), out_len);
        SUMMA_TEST_ASSERT(memcmp(d2, out, sizeof(d2)) == 0);

        SUMMA_TEST_ASSERT(!summa_pem_decode_next(
            bundle, p1_len + p2_len, &cursor, label, sizeof(label), out, sizeof(out), &out_len));
    }

    const char* bad_footer = "-----BEGIN CERTIFICATE-----\nAQID\n-----END PRIVATE KEY-----\n";
    size_t      cur        = 0u;
    uint8_t     tmp[16];
    size_t      tlen = 0u;
    SUMMA_TEST_ASSERT(
        !summa_pem_decode_next(bad_footer, strlen(bad_footer), &cur, nullptr, 0u, tmp, sizeof(tmp), &tlen));
}

void test_rfc8410_ed25519_x25519_keys(void) {
    /* RFC 8410 Section 10.3 Ed25519 Private Key vector */
    const char*   rfc8410_ed_priv_pem = "-----BEGIN PRIVATE KEY-----\n"
                                        "MC4CAQAwBQYDK2VwBCIEINTuctv5E1hK1bbY8fdp+K06/nwoy/HU++CXqI9EdVhC\n"
                                        "-----END PRIVATE KEY-----\n";
    const uint8_t expected_seed[32]   = {0xd4u, 0xeeu, 0x72u, 0xdbu, 0xf9u, 0x13u, 0x58u, 0x4au, 0xd5u, 0xb6u, 0xd8u,
                                         0xf1u, 0xf7u, 0x69u, 0xf8u, 0xadu, 0x3au, 0xfeu, 0x7cu, 0x28u, 0xcbu, 0xf1u,
                                         0xd4u, 0xfbu, 0xe0u, 0x97u, 0xa8u, 0x8fu, 0x44u, 0x75u, 0x58u, 0x42u};

    uint8_t pkcs8_der[SUMMA_X509_ED25519_PKCS8_SIZE];
    size_t  der_len = 0u;
    size_t  cur     = 0u;
    char    label[64];
    SUMMA_TEST_ASSERT(summa_pem_decode_next(rfc8410_ed_priv_pem,
                                            strlen(rfc8410_ed_priv_pem),
                                            &cur,
                                            label,
                                            sizeof(label),
                                            pkcs8_der,
                                            sizeof(pkcs8_der),
                                            &der_len));
    SUMMA_TEST_ASSERT_EQ_STR("PRIVATE KEY", label);
    SUMMA_TEST_ASSERT_EQ(SUMMA_X509_ED25519_PKCS8_SIZE, der_len);

    uint8_t decoded_seed[32];
    SUMMA_TEST_ASSERT(summa_x509_ed25519_decode_pkcs8(pkcs8_der, der_len, decoded_seed));
    SUMMA_TEST_ASSERT(memcmp(expected_seed, decoded_seed, 32u) == 0);

    uint8_t reencoded_pkcs8[SUMMA_X509_ED25519_PKCS8_SIZE];
    SUMMA_TEST_ASSERT(summa_x509_ed25519_encode_pkcs8(expected_seed, reencoded_pkcs8));
    SUMMA_TEST_ASSERT(memcmp(pkcs8_der, reencoded_pkcs8, sizeof(pkcs8_der)) == 0);

    /* Ed25519 SPKI round-trip + sign/verify */
    uint8_t pub[32];
    summa_ed25519_public_key(pub, decoded_seed);
    uint8_t spki[SUMMA_X509_ED25519_SPKI_SIZE];
    SUMMA_TEST_ASSERT(summa_x509_ed25519_encode_spki(pub, spki));
    uint8_t decoded_pub[32];
    SUMMA_TEST_ASSERT(summa_x509_ed25519_decode_spki(spki, sizeof(spki), decoded_pub));
    SUMMA_TEST_ASSERT(memcmp(pub, decoded_pub, 32u) == 0);

    /* Wrong OID must reject cross-decoding */
    SUMMA_TEST_ASSERT(!summa_x509_x25519_decode_spki(spki, sizeof(spki), decoded_pub));
    SUMMA_TEST_ASSERT(!summa_x509_x25519_decode_pkcs8(pkcs8_der, der_len, decoded_seed));

    /* X25519 SPKI & PKCS#8 round-trip */
    uint8_t x_scalar[32] = {0x77u, 0x07u, 0x6du, 0x0au, 0x73u, 0x18u, 0xa5u, 0x7du};
    uint8_t x_pub[32];
    summa_x25519_public_key(x_pub, x_scalar);
    uint8_t x_spki[SUMMA_X509_X25519_SPKI_SIZE];
    uint8_t x_pkcs8[SUMMA_X509_X25519_PKCS8_SIZE];
    uint8_t x_pub_out[32];
    uint8_t x_scalar_out[32];

    SUMMA_TEST_ASSERT(summa_x509_x25519_encode_spki(x_pub, x_spki));
    SUMMA_TEST_ASSERT(summa_x509_x25519_decode_spki(x_spki, sizeof(x_spki), x_pub_out));
    SUMMA_TEST_ASSERT(memcmp(x_pub, x_pub_out, 32u) == 0);

    SUMMA_TEST_ASSERT(summa_x509_x25519_encode_pkcs8(x_scalar, x_pkcs8));
    SUMMA_TEST_ASSERT(summa_x509_x25519_decode_pkcs8(x_pkcs8, sizeof(x_pkcs8), x_scalar_out));
    SUMMA_TEST_ASSERT(memcmp(x_scalar, x_scalar_out, 32u) == 0);
}

void test_x509_build_parse_and_chain_verify(void) {
    uint8_t root_seed[32]  = {1};
    uint8_t inter_seed[32] = {2};
    uint8_t leaf_seed[32]  = {3};
    int64_t t0             = 1760000000LL;
    int64_t now            = 1766000000LL;
    int64_t t1             = 1800000000LL;

    uint8_t* raw_root = nullptr;
    size_t   len_root = 0u;
    SUMMA_TEST_ASSERT_EQ(SUMMA_X509_OK,
                         summa_x509_build_ed25519(
                             &(SummaX509BuildParams){
                                 .subject_seed        = root_seed,
                                 .common_name         = "Summa Root CA",
                                 .organization        = "Summa",
                                 .not_before_unix     = t0,
                                 .not_after_unix      = t1,
                                 .is_ca               = true,
                                 .path_len_constraint = 1,
                                 .key_usage           = SUMMA_X509_KU_KEY_CERT_SIGN | SUMMA_X509_KU_CRL_SIGN,
                             },
                             &raw_root,
                             &len_root));

    SCOPED_DER(root_der, raw_root) {
        SummaX509Cert root_cert = {0};
        SUMMA_TEST_ASSERT_EQ(SUMMA_X509_OK, summa_x509_parse_der(root_der, len_root, &root_cert));
        SUMMA_TEST_ASSERT_EQ(2, root_cert.version);
        SUMMA_TEST_ASSERT_EQ_STR("Summa Root CA", root_cert.subject_cn);
        SUMMA_TEST_ASSERT_EQ_STR("Summa", root_cert.subject_org);
        SUMMA_TEST_ASSERT(root_cert.is_ca);
        SUMMA_TEST_ASSERT_EQ(1, root_cert.path_len_constraint);

        uint8_t* raw_inter = nullptr;
        size_t   len_inter = 0u;
        SUMMA_TEST_ASSERT_EQ(SUMMA_X509_OK,
                             summa_x509_build_ed25519(
                                 &(SummaX509BuildParams){
                                     .subject_seed        = inter_seed,
                                     .common_name         = "Summa Intermediate CA",
                                     .organization        = "Summa",
                                     .issuer_seed         = root_seed,
                                     .issuer_cert         = &root_cert,
                                     .not_before_unix     = t0,
                                     .not_after_unix      = t1,
                                     .is_ca               = true,
                                     .path_len_constraint = 0,
                                     .key_usage           = SUMMA_X509_KU_KEY_CERT_SIGN,
                                 },
                                 &raw_inter,
                                 &len_inter));

        SCOPED_DER(inter_der, raw_inter) {
            SummaX509Cert inter_cert = {0};
            SUMMA_TEST_ASSERT_EQ(SUMMA_X509_OK, summa_x509_parse_der(inter_der, len_inter, &inter_cert));
            SUMMA_TEST_ASSERT_EQ(0, inter_cert.path_len_constraint);

            const char*   dns_list[2]    = {"api.example.com", "*.svc.example.com"};
            const uint8_t ip4_list[1][4] = {{127u, 0u, 0u, 1u}};
            uint8_t*      raw_leaf       = nullptr;
            size_t        len_leaf       = 0u;
            SUMMA_TEST_ASSERT_EQ(SUMMA_X509_OK,
                                 summa_x509_build_ed25519(
                                     &(SummaX509BuildParams){
                                         .subject_seed        = leaf_seed,
                                         .common_name         = "api.example.com",
                                         .organization        = "Summa",
                                         .issuer_seed         = inter_seed,
                                         .issuer_cert         = &inter_cert,
                                         .not_before_unix     = t0,
                                         .not_after_unix      = t1,
                                         .is_ca               = false,
                                         .path_len_constraint = -1,
                                         .key_usage           = SUMMA_X509_KU_DIGITAL_SIGNATURE,
                                         .dns_sans            = dns_list,
                                         .dns_san_count       = 2u,
                                         .ip4_sans            = ip4_list,
                                         .ip4_san_count       = 1u,
                                     },
                                     &raw_leaf,
                                     &len_leaf));

            SCOPED_DER(leaf_der, raw_leaf) {
                SummaX509Cert leaf_cert = {0};
                SUMMA_TEST_ASSERT_EQ(SUMMA_X509_OK, summa_x509_parse_der(leaf_der, len_leaf, &leaf_cert));
                SUMMA_TEST_ASSERT(!leaf_cert.is_ca);
                SUMMA_TEST_ASSERT_EQ(3u, leaf_cert.san_count);

                /* Hostname & IP matching */
                SUMMA_TEST_ASSERT(summa_x509_match_hostname(&leaf_cert, "API.EXAMPLE.COM"));
                SUMMA_TEST_ASSERT(summa_x509_match_hostname(&leaf_cert, "auth.svc.example.com"));
                SUMMA_TEST_ASSERT(!summa_x509_match_hostname(&leaf_cert, "svc.example.com"));
                SUMMA_TEST_ASSERT(!summa_x509_match_hostname(&leaf_cert, "a.b.svc.example.com"));
                SUMMA_TEST_ASSERT(summa_x509_match_hostname(&leaf_cert, "127.0.0.1"));
                SUMMA_TEST_ASSERT(!summa_x509_match_hostname(&leaf_cert, "127.0.0.2"));

                /* Fingerprint */
                uint8_t fp1[32], fp2[32];
                SUMMA_TEST_ASSERT(summa_x509_fingerprint_sha256(leaf_der, len_leaf, fp1));
                summa_sha256(leaf_der, len_leaf, fp2);
                SUMMA_TEST_ASSERT(memcmp(fp1, fp2, 32u) == 0);

                /* Chain with trust anchor separate and included */
                const SummaX509Cert chain_no_root[2] = {leaf_cert, inter_cert};
                SUMMA_TEST_ASSERT_EQ(
                    SUMMA_X509_OK, summa_x509_verify_chain(chain_no_root, 2u, &root_cert, 1u, now, "api.example.com"));
                SUMMA_TEST_ASSERT_EQ(SUMMA_X509_OK,
                                     summa_x509_verify_chain(chain_no_root, 2u, &root_cert, 1u, now, "127.0.0.1"));

                const SummaX509Cert chain_with_root[3] = {leaf_cert, inter_cert, root_cert};
                SUMMA_TEST_ASSERT_EQ(
                    SUMMA_X509_OK,
                    summa_x509_verify_chain(chain_with_root, 3u, &root_cert, 1u, now, "edge.svc.example.com"));

                /* PEM encode/decode round-trip of leaf */
                size_t pem_len = 0u;
                SUMMA_TEST_ASSERT(summa_pem_encode("CERTIFICATE", leaf_der, len_leaf, nullptr, 0u, &pem_len));
                SCOPED_PEM(pem_buf, (char*)malloc(pem_len + 1u)) {
                    SUMMA_TEST_ASSERT(
                        summa_pem_encode("CERTIFICATE", leaf_der, len_leaf, pem_buf, pem_len + 1u, nullptr));
                    SCOPED_DER(rt_der, (uint8_t*)malloc(len_leaf)) {
                        size_t cur = 0u, rt_len = 0u;
                        char   lbl[32];
                        SUMMA_TEST_ASSERT(summa_pem_decode_next(
                            pem_buf, pem_len, &cur, lbl, sizeof(lbl), rt_der, len_leaf, &rt_len));
                        SUMMA_TEST_ASSERT_EQ_STR("CERTIFICATE", lbl);
                        SUMMA_TEST_ASSERT_EQ(len_leaf, rt_len);
                        SUMMA_TEST_ASSERT(memcmp(leaf_der, rt_der, len_leaf) == 0);
                    }
                }
            }
        }
    }
}

void test_x509_negative_security_checks(void) {
    uint8_t root_seed[32]  = {11};
    uint8_t inter_seed[32] = {12};
    uint8_t leaf_seed[32]  = {13};
    int64_t t0             = 1760000000LL;
    int64_t now            = 1766000000LL;
    int64_t t1             = 1800000000LL;

    uint8_t* raw_root = nullptr;
    size_t   len_root = 0u;
    SUMMA_TEST_ASSERT_EQ(SUMMA_X509_OK,
                         summa_x509_build_ed25519(
                             &(SummaX509BuildParams){
                                 .subject_seed        = root_seed,
                                 .common_name         = "Tight Root CA",
                                 .not_before_unix     = t0,
                                 .not_after_unix      = t1,
                                 .is_ca               = true,
                                 .path_len_constraint = 0, /* no intermediates allowed */
                                 .key_usage           = SUMMA_X509_KU_KEY_CERT_SIGN,
                             },
                             &raw_root,
                             &len_root));

    SCOPED_DER(root_der, raw_root) {
        SummaX509Cert root_cert = {0};
        SUMMA_TEST_ASSERT_EQ(SUMMA_X509_OK, summa_x509_parse_der(root_der, len_root, &root_cert));

        /* Intermediate issued by Tight Root CA (violates pathLen = 0 when leaf follows) */
        uint8_t* raw_inter = nullptr;
        size_t   len_inter = 0u;
        SUMMA_TEST_ASSERT_EQ(SUMMA_X509_OK,
                             summa_x509_build_ed25519(
                                 &(SummaX509BuildParams){
                                     .subject_seed        = inter_seed,
                                     .common_name         = "Forbidden Intermediate",
                                     .issuer_seed         = root_seed,
                                     .issuer_cert         = &root_cert,
                                     .not_before_unix     = t0,
                                     .not_after_unix      = t1,
                                     .is_ca               = true,
                                     .path_len_constraint = -1,
                                     .key_usage           = SUMMA_X509_KU_KEY_CERT_SIGN,
                                 },
                                 &raw_inter,
                                 &len_inter));

        SCOPED_DER(inter_der, raw_inter) {
            SummaX509Cert inter_cert = {0};
            SUMMA_TEST_ASSERT_EQ(SUMMA_X509_OK, summa_x509_parse_der(inter_der, len_inter, &inter_cert));

            const char* host_sans[1] = {"leaf.example.com"};
            uint8_t*    raw_leaf     = nullptr;
            size_t      len_leaf     = 0u;
            SUMMA_TEST_ASSERT_EQ(SUMMA_X509_OK,
                                 summa_x509_build_ed25519(
                                     &(SummaX509BuildParams){
                                         .subject_seed    = leaf_seed,
                                         .common_name     = "leaf.example.com",
                                         .issuer_seed     = inter_seed,
                                         .issuer_cert     = &inter_cert,
                                         .not_before_unix = t0,
                                         .not_after_unix  = t1,
                                         .dns_sans        = host_sans,
                                         .dns_san_count   = 1u,
                                     },
                                     &raw_leaf,
                                     &len_leaf));

            SCOPED_DER(leaf_der, raw_leaf) {
                SummaX509Cert leaf_cert = {0};
                SUMMA_TEST_ASSERT_EQ(SUMMA_X509_OK, summa_x509_parse_der(leaf_der, len_leaf, &leaf_cert));

                const SummaX509Cert chain[2] = {leaf_cert, inter_cert};
                SUMMA_TEST_ASSERT_EQ(SUMMA_X509_ERR_PATH_LEN_EXCEEDED,
                                     summa_x509_verify_chain(chain, 2u, &root_cert, 1u, now, "leaf.example.com"));
                SUMMA_TEST_ASSERT_EQ(SUMMA_X509_ERR_HOSTNAME_MISMATCH,
                                     summa_x509_verify_chain(chain, 2u, &root_cert, 1u, now, "evil.example.com"));
                SUMMA_TEST_ASSERT_EQ(SUMMA_X509_ERR_NOT_YET_VALID,
                                     summa_x509_verify_chain(chain, 2u, &root_cert, 1u, t0 - 1, "leaf.example.com"));
                SUMMA_TEST_ASSERT_EQ(SUMMA_X509_ERR_EXPIRED,
                                     summa_x509_verify_chain(chain, 2u, &root_cert, 1u, t1 + 1, "leaf.example.com"));

                /* Non-CA cannot issue certs */
                SUMMA_TEST_ASSERT_EQ(SUMMA_X509_ERR_UNTRUSTED_ROOT,
                                     summa_x509_verify_chain(&inter_cert, 1u, &leaf_cert, 1u, now, nullptr));

                /* Tampered signature failure */
                SCOPED_DER(tampered, (uint8_t*)malloc(len_inter)) {
                    memcpy(tampered, inter_der, len_inter);
                    tampered[len_inter - 5u] ^= 0x55u;
                    SummaX509Cert bad_inter = {0};
                    SUMMA_TEST_ASSERT_EQ(SUMMA_X509_OK, summa_x509_parse_der(tampered, len_inter, &bad_inter));
                    SUMMA_TEST_ASSERT_EQ(SUMMA_X509_ERR_BAD_SIGNATURE,
                                         summa_x509_verify_signature(&bad_inter, &root_cert));
                }
            }

            /* Leaf issuing another cert must fail with SUMMA_X509_ERR_NOT_CA */
            uint8_t* raw_nonca_child = nullptr;
            size_t   len_nonca_child = 0u;
            uint8_t* raw_nonca       = nullptr;
            size_t   len_nonca       = 0u;
            SUMMA_TEST_ASSERT_EQ(SUMMA_X509_OK,
                                 summa_x509_build_ed25519(
                                     &(SummaX509BuildParams){
                                         .subject_seed        = inter_seed,
                                         .common_name         = "Not-A-CA",
                                         .not_before_unix     = t0,
                                         .not_after_unix      = t1,
                                         .is_ca               = false,
                                         .path_len_constraint = -1,
                                     },
                                     &raw_nonca,
                                     &len_nonca));
            SCOPED_DER(nonca_der, raw_nonca) {
                SummaX509Cert nonca_cert = {0};
                SUMMA_TEST_ASSERT_EQ(SUMMA_X509_OK, summa_x509_parse_der(nonca_der, len_nonca, &nonca_cert));
                SUMMA_TEST_ASSERT_EQ(SUMMA_X509_OK,
                                     summa_x509_build_ed25519(
                                         &(SummaX509BuildParams){
                                             .subject_seed    = leaf_seed,
                                             .common_name     = "sub.example.com",
                                             .issuer_seed     = inter_seed,
                                             .issuer_cert     = &nonca_cert,
                                             .not_before_unix = t0,
                                             .not_after_unix  = t1,
                                         },
                                         &raw_nonca_child,
                                         &len_nonca_child));
                SCOPED_DER(child_der, raw_nonca_child) {
                    SummaX509Cert child_cert = {0};
                    SUMMA_TEST_ASSERT_EQ(SUMMA_X509_OK, summa_x509_parse_der(child_der, len_nonca_child, &child_cert));
                    SUMMA_TEST_ASSERT_EQ(SUMMA_X509_ERR_NOT_CA,
                                         summa_x509_verify_chain(&child_cert, 1u, &nonca_cert, 1u, now, nullptr));
                }
            }
        }
    }

    /* Unknown critical extension must be rejected by parser */
    SCOPED_ASN1_BUF(ext_doc) {
        uint8_t spki[SUMMA_X509_ED25519_SPKI_SIZE];
        uint8_t pub[32];
        summa_ed25519_public_key(pub, root_seed);
        summa_x509_ed25519_encode_spki(pub, spki);

        size_t tbs_mark = ext_doc.len;
        size_t vm       = ext_doc.len;
        summa_asn1_write_u64(&ext_doc, 2u);
        summa_asn1_wrap_tag(&ext_doc, SUMMA_ASN1_CTX_CONSTRUCTED(0u), vm);
        summa_asn1_write_u64(&ext_doc, 1u);
        const uint8_t oid_ed[3] = {0x2Bu, 0x65u, 0x70u};
        size_t        am        = ext_doc.len;
        summa_asn1_write_oid_raw(&ext_doc, oid_ed, 3u);
        summa_asn1_wrap_tag(&ext_doc, SUMMA_ASN1_TAG_SEQUENCE, am);
        /* empty issuer & subject Name SEQUENCEs + validity */
        summa_asn1_write_tlv(&ext_doc, SUMMA_ASN1_TAG_SEQUENCE, nullptr, 0u);
        size_t valm = ext_doc.len;
        summa_asn1_write_time(&ext_doc, t0);
        summa_asn1_write_time(&ext_doc, t1);
        summa_asn1_wrap_tag(&ext_doc, SUMMA_ASN1_TAG_SEQUENCE, valm);
        summa_asn1_write_tlv(&ext_doc, SUMMA_ASN1_TAG_SEQUENCE, nullptr, 0u);
        /* SPKI */
        summa_asn1_buf_free(&ext_doc);
        (void)tbs_mark;
    }

    /* Construct full cert with unknown critical OID 1.3.6.1.4.1.99999.1 */
    SCOPED_ASN1_BUF(der) {
        uint8_t pub[32];
        summa_ed25519_public_key(pub, root_seed);
        uint8_t spki[SUMMA_X509_ED25519_SPKI_SIZE];
        summa_x509_ed25519_encode_spki(pub, spki);

        size_t vm = der.len;
        summa_asn1_write_u64(&der, 2u);
        summa_asn1_wrap_tag(&der, SUMMA_ASN1_CTX_CONSTRUCTED(0u), vm);
        summa_asn1_write_u64(&der, 1u);

        const uint8_t oid_ed[3] = {0x2Bu, 0x65u, 0x70u};
        size_t        am        = der.len;
        summa_asn1_write_oid_raw(&der, oid_ed, 3u);
        summa_asn1_wrap_tag(&der, SUMMA_ASN1_TAG_SEQUENCE, am);

        summa_asn1_write_tlv(&der, SUMMA_ASN1_TAG_SEQUENCE, nullptr, 0u);
        size_t valm = der.len;
        summa_asn1_write_time(&der, t0);
        summa_asn1_write_time(&der, t1);
        summa_asn1_wrap_tag(&der, SUMMA_ASN1_TAG_SEQUENCE, valm);
        summa_asn1_write_tlv(&der, SUMMA_ASN1_TAG_SEQUENCE, nullptr, 0u);

        /* Copy SPKI bytes cleanly via raw TLV sequence unpack -> write content */
        SummaAsn1Reader spki_r;
        SummaAsn1Tlv    spki_tlv = {0};
        summa_asn1_reader_init(&spki_r, spki, sizeof(spki));
        SUMMA_TEST_ASSERT(summa_asn1_read_expect(&spki_r, SUMMA_ASN1_TAG_SEQUENCE, &spki_tlv));
        SUMMA_TEST_ASSERT(summa_asn1_write_tlv(&der, SUMMA_ASN1_TAG_SEQUENCE, spki_tlv.content, spki_tlv.content_len));

        size_t        ewm        = der.len;
        size_t        esm        = der.len;
        size_t        em         = der.len;
        const uint8_t unk_oid[4] = {0x2Bu, 0x06u, 0x01u, 0x7Fu};
        summa_asn1_write_oid_raw(&der, unk_oid, sizeof(unk_oid));
        summa_asn1_write_boolean(&der, true); /* critical = TRUE */
        const uint8_t val[2] = {0x05u, 0x00u};
        summa_asn1_write_octet_string(&der, val, sizeof(val));
        summa_asn1_wrap_tag(&der, SUMMA_ASN1_TAG_SEQUENCE, em);
        summa_asn1_wrap_tag(&der, SUMMA_ASN1_TAG_SEQUENCE, esm);
        summa_asn1_wrap_tag(&der, SUMMA_ASN1_CTX_CONSTRUCTED(3u), ewm);
        summa_asn1_wrap_tag(&der, SUMMA_ASN1_TAG_SEQUENCE, 0u);

        uint8_t sig[64];
        summa_ed25519_sign(sig, der.data, der.len, root_seed);
        size_t am2 = der.len;
        summa_asn1_write_oid_raw(&der, oid_ed, 3u);
        summa_asn1_wrap_tag(&der, SUMMA_ASN1_TAG_SEQUENCE, am2);
        summa_asn1_write_bit_string(&der, sig, 64u, 0u);
        summa_asn1_wrap_tag(&der, SUMMA_ASN1_TAG_SEQUENCE, 0u);

        SummaX509Cert bad = {0};
        SUMMA_TEST_ASSERT_EQ(SUMMA_X509_ERR_UNKNOWN_CRITICAL_EXT, summa_x509_parse_der(der.data, der.len, &bad));
    }
}

int main(int argc, char** argv) {
    summa_test_begin("x509", argc, argv);
    SUMMA_TEST_RUN(test_asn1_der_codec_and_strictness);
    SUMMA_TEST_RUN(test_pem_codec_and_bundle);
    SUMMA_TEST_RUN(test_rfc8410_ed25519_x25519_keys);
    SUMMA_TEST_RUN(test_x509_build_parse_and_chain_verify);
    SUMMA_TEST_RUN(test_x509_negative_security_checks);
    return summa_test_end();
}
