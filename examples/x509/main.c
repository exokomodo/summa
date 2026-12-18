#define SUMMA_CRYPTO_IMPLEMENTATION
#define SUMMA_X509_IMPLEMENTATION
#include <summa/crypto/x509.h>

#include <stdio.h>
#include <stdlib.h>

int main(void) {
    uint8_t root_seed[32];
    uint8_t leaf_seed[32];
    if (!summa_crypto_random_bytes(root_seed, sizeof(root_seed)) ||
        !summa_crypto_random_bytes(leaf_seed, sizeof(leaf_seed))) {
        fprintf(stderr, "CSPRNG failed\n");
        return 1;
    }

    int64_t  t0       = 1760000000LL;
    int64_t  now      = 1766000000LL;
    int64_t  t1       = 1820000000LL;
    uint8_t* root_der = nullptr;
    size_t   root_len = 0u;
    if (summa_x509_build_ed25519(
            &(SummaX509BuildParams){
                .subject_seed        = root_seed,
                .common_name         = "Summa Example Root",
                .organization        = "Summa",
                .not_before_unix     = t0,
                .not_after_unix      = t1,
                .is_ca               = true,
                .path_len_constraint = 0,
                .key_usage           = SUMMA_X509_KU_KEY_CERT_SIGN,
            },
            &root_der,
            &root_len) != SUMMA_X509_OK) {
        return 1;
    }

    SummaX509Cert root_cert = {0};
    if (summa_x509_parse_der(root_der, root_len, &root_cert) != SUMMA_X509_OK) {
        free(root_der);
        return 1;
    }

    const char* sans[1]  = {"api.summa.local"};
    uint8_t*    leaf_der = nullptr;
    size_t      leaf_len = 0u;
    if (summa_x509_build_ed25519(
            &(SummaX509BuildParams){
                .subject_seed        = leaf_seed,
                .common_name         = "api.summa.local",
                .organization        = "Summa",
                .issuer_seed         = root_seed,
                .issuer_cert         = &root_cert,
                .not_before_unix     = t0,
                .not_after_unix      = t1,
                .path_len_constraint = -1,
                .key_usage           = SUMMA_X509_KU_DIGITAL_SIGNATURE,
                .dns_sans            = sans,
                .dns_san_count       = 1u,
            },
            &leaf_der,
            &leaf_len) != SUMMA_X509_OK) {
        free(root_der);
        return 1;
    }

    SummaX509Cert   leaf_cert = {0};
    SummaX509Status parse_st  = summa_x509_parse_der(leaf_der, leaf_len, &leaf_cert);
    SummaX509Status verify_st = summa_x509_verify_chain(&leaf_cert, 1u, &root_cert, 1u, now, "api.summa.local");

    uint8_t fp[32];
    char    fp_hex[65];
    summa_x509_fingerprint_sha256(leaf_der, leaf_len, fp);
    summa_crypto_hex_encode(fp, sizeof(fp), fp_hex, sizeof(fp_hex), false);

    size_t pem_len = 0u;
    summa_pem_encode("CERTIFICATE", leaf_der, leaf_len, nullptr, 0u, &pem_len);
    char* pem = (char*)malloc(pem_len + 1u);
    if (pem && summa_pem_encode("CERTIFICATE", leaf_der, leaf_len, pem, pem_len + 1u, nullptr)) {
        printf("Parse: %s | Verify: %s\n", summa_x509_status_str(parse_st), summa_x509_status_str(verify_st));
        printf("SHA-256: %s\n%s", fp_hex, pem);
    }

    free(pem);
    free(leaf_der);
    free(root_der);
    return verify_st == SUMMA_X509_OK ? 0 : 1;
}
