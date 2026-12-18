#define SUMMA_CRYPTO_IMPLEMENTATION
#include <summa/crypto/crypto.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double elapsed_ms(struct timespec a, struct timespec b) {
    return (double)(b.tv_sec - a.tv_sec) * 1000.0 + (double)(b.tv_nsec - a.tv_nsec) / 1.0e6;
}

static void print_usage(const char* prog) {
    printf("Usage: %s [--iterations N] [--help]\n", prog);
}

int main(int argc, char** argv) {
    int iterations = 1000;
    for (int i = 1; i < argc; i++) {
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

    const size_t payload_len = 65536u;
    uint8_t*     buf         = (uint8_t*)malloc(payload_len);
    uint8_t*     out_buf     = (uint8_t*)malloc(payload_len);
    if (buf == nullptr || out_buf == nullptr) {
        free(buf);
        free(out_buf);
        fprintf(stderr, "error: out of memory\n");
        return 1;
    }
    for (size_t i = 0u; i < payload_len; i++) {
        buf[i] = (uint8_t)(i * 31u + 7u);
    }

    const uint8_t key[32]   = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
                               1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    const uint8_t nonce[12] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    uint8_t       sink      = 0u;

    struct timespec t0, t1;

    timespec_get(&t0, TIME_UTC);
    for (int i = 0; i < iterations; i++) {
        uint8_t d[32];
        summa_sha256(buf, payload_len, d);
        sink ^= d[0];
    }
    timespec_get(&t1, TIME_UTC);
    double ms  = elapsed_ms(t0, t1);
    double mib = ((double)payload_len * (double)iterations) / (1024.0 * 1024.0);
    printf("%-20s %8d iters  %8.2f ms  %8.2f MiB/s\n",
           "sha256-64k",
           iterations,
           ms,
           ms > 0.0 ? mib / (ms / 1000.0) : 0.0);

    timespec_get(&t0, TIME_UTC);
    for (int i = 0; i < iterations; i++) {
        uint8_t d[64];
        summa_sha512(buf, payload_len, d);
        sink ^= d[0];
    }
    timespec_get(&t1, TIME_UTC);
    ms = elapsed_ms(t0, t1);
    printf("%-20s %8d iters  %8.2f ms  %8.2f MiB/s\n",
           "sha512-64k",
           iterations,
           ms,
           ms > 0.0 ? mib / (ms / 1000.0) : 0.0);

    timespec_get(&t0, TIME_UTC);
    for (int i = 0; i < iterations; i++) {
        uint8_t mac[32];
        summa_hmac_sha256(key, sizeof(key), buf, payload_len, mac);
        sink ^= mac[0];
    }
    timespec_get(&t1, TIME_UTC);
    ms = elapsed_ms(t0, t1);
    printf("%-20s %8d iters  %8.2f ms  %8.2f MiB/s\n",
           "hmac-sha256-64k",
           iterations,
           ms,
           ms > 0.0 ? mib / (ms / 1000.0) : 0.0);

    timespec_get(&t0, TIME_UTC);
    for (int i = 0; i < iterations; i++) {
        uint8_t tag[16];
        summa_chacha20_poly1305_encrypt(key, nonce, key, 16u, buf, payload_len, out_buf, tag);
        sink ^= tag[0] ^ out_buf[0];
    }
    timespec_get(&t1, TIME_UTC);
    ms = elapsed_ms(t0, t1);
    printf("%-20s %8d iters  %8.2f ms  %8.2f MiB/s\n",
           "chacha20-poly1305",
           iterations,
           ms,
           ms > 0.0 ? mib / (ms / 1000.0) : 0.0);

    uint8_t scalar[32];
    memcpy(scalar, key, 32u);
    uint8_t peer_pub[32];
    summa_x25519_public_key(peer_pub, key);
    int x_iters = iterations > 100 ? iterations : 100;
    timespec_get(&t0, TIME_UTC);
    for (int i = 0; i < x_iters; i++) {
        uint8_t shared[32];
        (void)summa_x25519(shared, scalar, peer_pub);
        sink ^= shared[0];
    }
    timespec_get(&t1, TIME_UTC);
    ms = elapsed_ms(t0, t1);
    printf("%-20s %8d ops    %8.2f ms  %8.1f ops/s\n",
           "x25519",
           x_iters,
           ms,
           ms > 0.0 ? (double)x_iters / (ms / 1000.0) : 0.0);

    uint8_t ed_pub[32], ed_sig[64];
    summa_ed25519_public_key(ed_pub, key);
    timespec_get(&t0, TIME_UTC);
    for (int i = 0; i < x_iters; i++) {
        summa_ed25519_sign(ed_sig, "summa-ed25519-bench", 19u, key);
        sink ^= ed_sig[0];
    }
    timespec_get(&t1, TIME_UTC);
    ms = elapsed_ms(t0, t1);
    printf("%-20s %8d ops    %8.2f ms  %8.1f ops/s\n",
           "ed25519-sign",
           x_iters,
           ms,
           ms > 0.0 ? (double)x_iters / (ms / 1000.0) : 0.0);

    timespec_get(&t0, TIME_UTC);
    for (int i = 0; i < x_iters; i++) {
        bool ok = summa_ed25519_verify(ed_sig, "summa-ed25519-bench", 19u, ed_pub);
        sink ^= (uint8_t)ok;
    }
    timespec_get(&t1, TIME_UTC);
    ms = elapsed_ms(t0, t1);
    printf("%-20s %8d ops    %8.2f ms  %8.1f ops/s\n",
           "ed25519-verify",
           x_iters,
           ms,
           ms > 0.0 ? (double)x_iters / (ms / 1000.0) : 0.0);

    if (sink == 0xffu) {
        fprintf(stderr, "sink\n");
    }
    free(buf);
    free(out_buf);
    return 0;
}
