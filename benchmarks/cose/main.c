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
#define SUMMA_CBOR_IMPLEMENTATION
#define SUMMA_CRYPTO_IMPLEMENTATION
#define SUMMA_COSE_IMPLEMENTATION
#include <summa/time/time.h>

#include <summa/crypto/cose.h>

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

    uint8_t       seed[32]  = {1, 2, 3, 4};
    uint8_t       key[32]   = {5, 6, 7, 8};
    uint8_t       nonce[12] = {9};
    uint8_t       pub[32];
    const uint8_t payload[] = "summa-cose-benchmark-payload-1234567890";
    summa_ed25519_public_key(pub, seed);

    volatile size_t sink = 0u;
    uint8_t*        s1   = nullptr;
    size_t          s1l  = 0u;
    SummaStopwatch  sw   = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        uint8_t* b = nullptr;
        size_t   l = 0u;
        if (summa_cose_sign1_ed25519(payload, sizeof(payload) - 1u, seed, nullptr, 0u, nullptr, &b, &l) ==
            SUMMA_COSE_OK) {
            sink += l;
            if (i == 0) {
                s1  = b;
                s1l = l;
            } else {
                free(b);
            }
        }
    }
    printf("%-22s %8d iters  %8.2f ms\n", "cose-sign1-ed25519", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaCoseResult r = {0};
        if (summa_cose_verify1_ed25519(s1, s1l, pub, nullptr, 0u, &r) == SUMMA_COSE_OK) {
            sink += r.len;
            summa_cose_result_free(&r);
        }
    }
    printf("%-22s %8d iters  %8.2f ms\n", "cose-verify1-ed25519", iterations, summa_stopwatch_elapsed_ms(&sw));
    free(s1);

    uint8_t* e0  = nullptr;
    size_t   e0l = 0u;
    sw           = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        uint8_t* b = nullptr;
        size_t   l = 0u;
        if (summa_cose_encrypt0_chacha20(payload, sizeof(payload) - 1u, key, nonce, nullptr, 0u, nullptr, &b, &l) ==
            SUMMA_COSE_OK) {
            sink += l;
            if (i == 0) {
                e0  = b;
                e0l = l;
            } else {
                free(b);
            }
        }
    }
    printf("%-22s %8d iters  %8.2f ms\n", "cose-enc0-chacha20", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaCoseResult r = {0};
        if (summa_cose_decrypt0_chacha20(e0, e0l, key, nullptr, 0u, &r) == SUMMA_COSE_OK) {
            sink += r.len;
            summa_cose_result_free(&r);
        }
    }
    printf("%-22s %8d iters  %8.2f ms\n", "cose-dec0-chacha20", iterations, summa_stopwatch_elapsed_ms(&sw));
    free(e0);

    SummaCwtClaims in = {.iss = "summa", .sub = "bench", .aud = "api", .exp = 2000000000, .has_exp = true};
    sw                = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        uint8_t* t  = nullptr;
        size_t   tl = 0u;
        if (summa_cwt_sign_ed25519(&in, seed, nullptr, 0u, &t, &tl) == SUMMA_COSE_OK) {
            SummaCwtClaims       out  = {0};
            SummaCwtValidateOpts opts = {.now_unix = 1766000000};
            if (summa_cwt_verify_ed25519(t, tl, pub, &opts, &out) == SUMMA_COSE_OK) {
                sink += out.exp;
                summa_cwt_claims_free(&out);
            }
            free(t);
        }
    }
    printf("%-22s %8d iters  %8.2f ms\n", "cwt-roundtrip", iterations, summa_stopwatch_elapsed_ms(&sw));

    (void)sink;
    return 0;
}
