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
#define SUMMA_OTP_IMPLEMENTATION
#include <summa/time/time.h>

#include <summa/otp/otp.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(const char* prog) {
    printf("Usage: %s [--iterations N] [--help]\n", prog);
}

int main(int argc, char** argv) {
    int iterations = 10000;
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

    static const uint8_t K20[] = "12345678901234567890";
    static const uint8_t K32[] = "12345678901234567890123456789012";
    static const char    URI[] = "otpauth://totp/Summa:alice%40example.com?secret=GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ"
                                 "&issuer=Summa&algorithm=SHA256&digits=6&period=30";

    volatile uint64_t sink = 0u;
    SummaStopwatch    sw   = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        uint32_t code = 0u;
        (void)summa_otp_totp_u32(K20, 20u, 1700000000LL + (int64_t)i, 0, 30u, SUMMA_OTP_SHA1, 6u, &code);
        sink += code;
    }
    printf("%-18s %8d iters  %8.2f ms\n", "otp-totp-sha1", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        uint32_t code = 0u;
        (void)summa_otp_totp_u32(K32, 32u, 1700000000LL + (int64_t)i, 0, 30u, SUMMA_OTP_SHA256, 6u, &code);
        sink += code;
    }
    printf("%-18s %8d iters  %8.2f ms\n", "otp-totp-sha256", iterations, summa_stopwatch_elapsed_ms(&sw));

    char target[16];
    (void)summa_otp_totp_str(K20, 20u, 1700000000LL, 0, 30u, SUMMA_OTP_SHA1, 6u, target, sizeof(target));
    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        bool    valid  = false;
        int64_t offset = 0;
        (void)summa_otp_totp_verify(K20, 20u, 1700000000LL, 0, 30u, 1u, SUMMA_OTP_SHA1, 6u, target, &valid, &offset);
        sink += valid ? 1u : 0u;
    }
    printf("%-18s %8d iters  %8.2f ms\n", "otp-totp-verify", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaOtpUri u;
        if (summa_otp_uri_parse(URI, sizeof(URI) - 1u, &u) == SUMMA_OTP_OK) {
            char*  built = nullptr;
            size_t blen  = 0u;
            if (summa_otp_uri_build(&u, &built, &blen) == SUMMA_OTP_OK) {
                sink += blen;
                free(built);
            }
            summa_otp_uri_free(&u);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "otp-uri-roundtrip", iterations, summa_stopwatch_elapsed_ms(&sw));

    (void)sink;
    return 0;
}
