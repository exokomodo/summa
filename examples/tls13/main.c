#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_CRYPTO_IMPLEMENTATION
#define SUMMA_X509_IMPLEMENTATION
#define SUMMA_TLS13_IMPLEMENTATION
#include <summa/crypto/tls13.h>

#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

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

static void* run_server(void* arg) {
    SummaTls13Conn* srv = (SummaTls13Conn*)arg;
    if (summa_tls13_handshake(srv) != SUMMA_TLS13_OK) {
        return nullptr;
    }
    char   buf[256];
    size_t got = 0u;
    if (summa_tls13_read(srv, buf, sizeof(buf) - 1u, &got) == SUMMA_TLS13_OK && got > 0u) {
        size_t w = 0u;
        summa_tls13_write(srv, buf, got, &w);
    }
    size_t eof_n = 0u;
    summa_tls13_read(srv, buf, sizeof(buf), &eof_n);
    summa_tls13_close(srv);
    return nullptr;
}

int main(void) {
    signal(SIGPIPE, SIG_IGN);
    uint8_t root_seed[32], leaf_seed[32];
    summa_crypto_random_bytes(root_seed, sizeof(root_seed));
    summa_crypto_random_bytes(leaf_seed, sizeof(leaf_seed));

    int64_t  t0 = 1760000000LL, now = 1766000000LL, t1 = 1820000000LL;
    uint8_t* root_der = nullptr;
    size_t   root_len = 0u;
    summa_x509_build_ed25519(
        &(SummaX509BuildParams){
            .subject_seed        = root_seed,
            .common_name         = "Summa TLS Root",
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

    const char* sans[1]  = {"api.summa.local"};
    uint8_t*    leaf_der = nullptr;
    size_t      leaf_len = 0u;
    summa_x509_build_ed25519(
        &(SummaX509BuildParams){
            .subject_seed    = leaf_seed,
            .common_name     = "api.summa.local",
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

    int fds[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, fds) != 0) {
        free(leaf_der);
        free(root_der);
        return 1;
    }

    const uint8_t* chain_ders[1] = {leaf_der};
    const size_t   chain_lens[1] = {leaf_len};
    const char*    alpns[1]      = {"http/1.1"};

    SummaTls13Conn* srv = summa_tls13_server_create(&(SummaTls13ServerConfig){
        .io_read          = fd_read,
        .io_write         = fd_write,
        .io_ctx           = &fds[0],
        .cert_chain_der   = chain_ders,
        .cert_chain_lens  = chain_lens,
        .cert_chain_count = 1u,
        .ed25519_seed     = leaf_seed,
        .alpn_protocols   = alpns,
        .alpn_count       = 1u,
    });
    SummaTls13Conn* cli = summa_tls13_client_create(&(SummaTls13ClientConfig){
        .io_read          = fd_read,
        .io_write         = fd_write,
        .io_ctx           = &fds[1],
        .server_name      = "api.summa.local",
        .trust_roots      = &root_cert,
        .trust_root_count = 1u,
        .now_unix         = now,
        .alpn_protocols   = alpns,
        .alpn_count       = 1u,
    });

    pthread_t tid;
    pthread_create(&tid, nullptr, run_server, srv);

    int rc = 1;
    if (summa_tls13_handshake(cli) == SUMMA_TLS13_OK) {
        summa_tls13_key_update(cli, true);
        const char* msg = "hello over RFC 8446 TLS 1.3";
        size_t      w   = 0u;
        summa_tls13_write(cli, msg, strlen(msg), &w);
        char   reply[128] = {0};
        size_t got        = 0u;
        summa_tls13_read(cli, reply, sizeof(reply) - 1u, &got);
        summa_tls13_close(cli);
        printf("TLS 1.3 established | ALPN=%s | SNI=%s | Echo=%.*s\n",
               summa_tls13_negotiated_alpn(cli),
               summa_tls13_peer_sni(srv),
               (int)got,
               reply);
        rc = 0;
    }

    pthread_join(tid, nullptr);
    summa_tls13_free(cli);
    summa_tls13_free(srv);
    close(fds[0]);
    close(fds[1]);
    free(leaf_der);
    free(root_der);
    return rc;
}
