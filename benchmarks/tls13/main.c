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
#define SUMMA_TLS13_IMPLEMENTATION
#include <summa/time/time.h>

#include <summa/crypto/tls13.h>

#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static void print_usage(const char* prog) {
    printf("Usage: %s [--iterations N] [--help]\n", prog);
}

static ptrdiff_t fd_read(void* ctx, uint8_t* buf, size_t len) {
    int fd = *(int*)ctx;
    for (;;) {
        ssize_t n = read(fd, buf, len);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        return (ptrdiff_t)n;
    }
}

static ptrdiff_t fd_write(void* ctx, const uint8_t* buf, size_t len) {
    int fd = *(int*)ctx;
    for (;;) {
        ssize_t n = write(fd, buf, len);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        return (ptrdiff_t)n;
    }
}

static void* hs_server_fn(void* arg) {
    SummaTls13Conn* srv = (SummaTls13Conn*)arg;
    summa_tls13_handshake(srv);
    return nullptr;
}

typedef struct {
    SummaTls13Conn* srv;
    int             count;
} BulkServerArgs;

static void* bulk_server_fn(void* arg) {
    BulkServerArgs* ba = (BulkServerArgs*)arg;
    if (summa_tls13_handshake(ba->srv) != SUMMA_TLS13_OK) {
        return nullptr;
    }
    uint8_t* buf = (uint8_t*)malloc(16384u);
    if (!buf) {
        return nullptr;
    }
    size_t target = (size_t)ba->count * 16384u;
    size_t total  = 0u;
    while (total < target) {
        size_t got = 0u;
        if (summa_tls13_read(ba->srv, buf, 16384u, &got) != SUMMA_TLS13_OK || got == 0u) {
            break;
        }
        total += got;
    }
    free(buf);
    return nullptr;
}

int main(int argc, char** argv) {
    signal(SIGPIPE, SIG_IGN);
    int iterations = 200;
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

    volatile size_t sink    = 0u;
    uint8_t         sec[32] = {0x42u};
    uint8_t         hsh[32] = {0x11u};
    uint8_t         out[32] = {0};
    uint8_t         iv[12]  = {0};
    SummaStopwatch  sw      = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        summa_tls13_derive_secret(sec, "s ap traffic", hsh, out);
        summa_tls13_derive_traffic_keys(out, sec, iv);
        sink += out[0] + iv[0];
    }
    printf("%-20s %8d iters  %8.2f ms\n", "tls13-key-schedule", iterations, summa_stopwatch_elapsed_ms(&sw));

    uint8_t  root_seed[32] = {1}, leaf_seed[32] = {2};
    int64_t  t0 = 1760000000LL, now = 1766000000LL, t1 = 1820000000LL;
    uint8_t *root_der = nullptr, *leaf_der = nullptr;
    size_t   root_len = 0u, leaf_len = 0u;
    summa_x509_build_ed25519(
        &(SummaX509BuildParams){
            .subject_seed        = root_seed,
            .common_name         = "Bench CA",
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

    const char* sans[1] = {"bench.summa.local"};
    summa_x509_build_ed25519(
        &(SummaX509BuildParams){
            .subject_seed    = leaf_seed,
            .common_name     = "bench.summa.local",
            .issuer_seed     = root_seed,
            .issuer_cert     = &root_cert,
            .not_before_unix = t0,
            .not_after_unix  = t1,
            .key_usage       = SUMMA_X509_KU_DIGITAL_SIGNATURE,
            .dns_sans        = sans,
            .dns_san_count   = 1u,
        },
        &leaf_der,
        &leaf_len);
    const uint8_t* chain_ders[1] = {leaf_der};
    const size_t   chain_lens[1] = {leaf_len};

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        int fds[2];
        if (socketpair(AF_UNIX, SOCK_STREAM, 0, fds) != 0) {
            break;
        }
        SummaTls13Conn* srv = summa_tls13_server_create(&(SummaTls13ServerConfig){
            .io_read          = fd_read,
            .io_write         = fd_write,
            .io_ctx           = &fds[0],
            .cert_chain_der   = chain_ders,
            .cert_chain_lens  = chain_lens,
            .cert_chain_count = 1u,
            .ed25519_seed     = leaf_seed,
        });
        SummaTls13Conn* cli = summa_tls13_client_create(&(SummaTls13ClientConfig){
            .io_read          = fd_read,
            .io_write         = fd_write,
            .io_ctx           = &fds[1],
            .server_name      = "bench.summa.local",
            .trust_roots      = &root_cert,
            .trust_root_count = 1u,
            .now_unix         = now,
        });
        pthread_t       tid;
        pthread_create(&tid, nullptr, hs_server_fn, srv);
        if (summa_tls13_handshake(cli) == SUMMA_TLS13_OK) {
            sink += 1u;
        }
        pthread_join(tid, nullptr);
        summa_tls13_free(cli);
        summa_tls13_free(srv);
        close(fds[0]);
        close(fds[1]);
    }
    printf("%-20s %8d iters  %8.2f ms\n", "tls13-handshake", iterations, summa_stopwatch_elapsed_ms(&sw));

    int fds[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0) {
        SummaTls13Conn* srv = summa_tls13_server_create(&(SummaTls13ServerConfig){
            .io_read          = fd_read,
            .io_write         = fd_write,
            .io_ctx           = &fds[0],
            .cert_chain_der   = chain_ders,
            .cert_chain_lens  = chain_lens,
            .cert_chain_count = 1u,
            .ed25519_seed     = leaf_seed,
        });
        SummaTls13Conn* cli = summa_tls13_client_create(&(SummaTls13ClientConfig){
            .io_read          = fd_read,
            .io_write         = fd_write,
            .io_ctx           = &fds[1],
            .server_name      = "bench.summa.local",
            .trust_roots      = &root_cert,
            .trust_root_count = 1u,
            .now_unix         = now,
        });
        BulkServerArgs  ba  = {.srv = srv, .count = iterations};
        pthread_t       tid;
        pthread_create(&tid, nullptr, bulk_server_fn, &ba);

        uint8_t* payload = (uint8_t*)calloc(1u, 16384u);
        if (payload && summa_tls13_handshake(cli) == SUMMA_TLS13_OK) {
            sw = summa_stopwatch_start();
            for (int i = 0; i < iterations; ++i) {
                size_t w = 0u;
                summa_tls13_write(cli, payload, 16384u, &w);
                sink += w;
            }
            printf("%-20s %8d iters  %8.2f ms\n", "tls13-record-16k", iterations, summa_stopwatch_elapsed_ms(&sw));
        }
        summa_tls13_close(cli);
        pthread_join(tid, nullptr);
        free(payload);
        summa_tls13_free(cli);
        summa_tls13_free(srv);
        close(fds[0]);
        close(fds[1]);
    }

    free(leaf_der);
    free(root_der);
    (void)sink;
    return 0;
}
