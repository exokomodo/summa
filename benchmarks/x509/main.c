#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_TIME_IMPLEMENTATION
#define SUMMA_CRYPTO_IMPLEMENTATION
#define SUMMA_X509_IMPLEMENTATION
#include <summa/time/time.h>

#include <summa/crypto/x509.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(const char* prog) {
    printf("Usage: %s [--iterations N] [--help]\n", prog);
}

int main(int argc, char** argv) {
    int iterations = 500;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage(argv[0]);
            return 0;
        }
        if (strcmp(argv[i], "--iterations") == 0 && i + 1 < argc) {
            iterations = atoi(argv[++i]);
            if (iterations <= 0) {
                fprintf(stderr, "error: --iterations must be positive\n");
                return 2;
            }
            continue;
        }
        fprintf(stderr, "unknown option: %s\n", argv[i]);
        print_usage(argv[0]);
        return 2;
    }

    uint8_t root_seed[32] = {1};
    uint8_t leaf_seed[32] = {2};
    int64_t t0            = 1760000000LL;
    int64_t now           = 1766000000LL;
    int64_t t1            = 1820000000LL;

    uint8_t* root_der = nullptr;
    size_t   root_len = 0u;
    summa_x509_build_ed25519(
        &(SummaX509BuildParams){
            .subject_seed        = root_seed,
            .common_name         = "Bench Root",
            .not_before_unix     = t0,
            .not_after_unix      = t1,
            .is_ca               = true,
            .path_len_constraint = 0,
            .key_usage           = SUMMA_X509_KU_KEY_CERT_SIGN,
        },
        &root_der,
        &root_len);

    SummaX509Cert root_cert = {0};
    summa_x509_parse_der(root_der, root_len, &root_cert);

    const char*          sans[1] = {"bench.summa.local"};
    SummaX509BuildParams lparams = {
        .subject_seed        = leaf_seed,
        .common_name         = "bench.summa.local",
        .issuer_seed         = root_seed,
        .issuer_cert         = &root_cert,
        .not_before_unix     = t0,
        .not_after_unix      = t1,
        .path_len_constraint = -1,
        .key_usage           = SUMMA_X509_KU_DIGITAL_SIGNATURE,
        .dns_sans            = sans,
        .dns_san_count       = 1u,
    };

    volatile size_t sink = 0u;
    SummaStopwatch  sw   = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        uint8_t* der = nullptr;
        size_t   len = 0u;
        if (summa_x509_build_ed25519(&lparams, &der, &len) == SUMMA_X509_OK) {
            sink += len;
            free(der);
        }
    }
    printf("%-20s %8d iters  %8.2f ms\n", "x509-build-ed25519", iterations, summa_stopwatch_elapsed_ms(&sw));

    uint8_t* leaf_der = nullptr;
    size_t   leaf_len = 0u;
    summa_x509_build_ed25519(&lparams, &leaf_der, &leaf_len);
    SummaX509Cert leaf_cert = {0};

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        if (summa_x509_parse_der(leaf_der, leaf_len, &leaf_cert) == SUMMA_X509_OK) {
            sink += leaf_cert.san_count;
        }
    }
    printf("%-20s %8d iters  %8.2f ms\n", "x509-parse-der", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        if (summa_x509_verify_chain(&leaf_cert, 1u, &root_cert, 1u, now, "bench.summa.local") == SUMMA_X509_OK) {
            sink += 1u;
        }
    }
    printf("%-20s %8d iters  %8.2f ms\n", "x509-verify-chain", iterations, summa_stopwatch_elapsed_ms(&sw));

    char    pem[2048];
    uint8_t out_der[1024];
    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        size_t plen = 0u, dlen = 0u, cur = 0u;
        if (summa_pem_encode("CERTIFICATE", leaf_der, leaf_len, pem, sizeof(pem), &plen) &&
            summa_pem_decode_next(pem, plen, &cur, nullptr, 0u, out_der, sizeof(out_der), &dlen)) {
            sink += dlen;
        }
    }
    printf("%-20s %8d iters  %8.2f ms\n", "pem-encode-decode", iterations, summa_stopwatch_elapsed_ms(&sw));

    free(leaf_der);
    free(root_der);
    (void)sink;
    return 0;
}
