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
#include <summa/crypto/tls13.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

typedef SummaTls13Conn* ScopedTlsConn;
static void             destroy_tls_conn(ScopedTlsConn c) {
    summa_tls13_free(c);
}
#define SCOPED_TLS(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedTlsConn, var, init, destroy_tls_conn)

typedef uint8_t* ScopedDerBytes;
static void      destroy_der_bytes(ScopedDerBytes p) {
    free(p);
}
#define SCOPED_DER(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedDerBytes, var, init, destroy_der_bytes)

typedef struct {
    int fds[2];
} ScopedSockPair;

static ScopedSockPair make_sock_pair(void) {
    ScopedSockPair p = {.fds = {-1, -1}};
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, p.fds) != 0) {
        p.fds[0] = -1;
        p.fds[1] = -1;
    }
    return p;
}

static void destroy_sock_pair(ScopedSockPair p) {
    if (p.fds[0] >= 0) {
        close(p.fds[0]);
    }
    if (p.fds[1] >= 0) {
        close(p.fds[1]);
    }
}
#define SCOPED_SOCK_PAIR(var) SUMMA_TEST_SCOPED_VALUE(ScopedSockPair, var, make_sock_pair(), destroy_sock_pair)

typedef struct {
    int  fd;
    bool flip_first_appdata_byte;
    bool flipped;
} SockIoCtx;

static ptrdiff_t test_sock_read(void* ctx, uint8_t* buf, size_t len) {
    SockIoCtx* io = (SockIoCtx*)ctx;
    for (;;) {
        ssize_t n = read(io->fd, buf, len);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        return (ptrdiff_t)n;
    }
}

static ptrdiff_t test_sock_write(void* ctx, const uint8_t* buf, size_t len) {
    SockIoCtx*     io = (SockIoCtx*)ctx;
    uint8_t        tmp[5u + SUMMA_TLS13_MAX_CIPHERTEXT];
    const uint8_t* src = buf;
    if (io->flip_first_appdata_byte && !io->flipped && len > 10u && buf[0] == 0x17u) {
        memcpy(tmp, buf, len);
        tmp[len - 1u] ^= 0x80u;
        src         = tmp;
        io->flipped = true;
    }
    for (;;) {
        ssize_t n = write(io->fd, src, len);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        return (ptrdiff_t)n;
    }
}

static bool write_all_tls(SummaTls13Conn* conn, const uint8_t* buf, size_t len) {
    size_t           w  = 0u;
    SummaTls13Status st = summa_tls13_write(conn, buf, len, &w);
    return st == SUMMA_TLS13_OK && w == len;
}

static bool read_exact_tls(SummaTls13Conn* conn, uint8_t* buf, size_t len, size_t chunk_cap) {
    size_t got = 0u;
    while (got < len) {
        size_t want = (len - got < chunk_cap) ? (len - got) : chunk_cap;
        size_t r    = 0u;
        if (summa_tls13_read(conn, buf + got, want, &r) != SUMMA_TLS13_OK || r == 0u) {
            return false;
        }
        got += r;
    }
    return true;
}

void test_tls13_rfc8448_key_schedule(void) {
    /* RFC 8448 Section 3 (Simple 1-RTT Handshake) exact SHA-256 vectors */
    uint8_t zeros[32] = {0};
    uint8_t empty_hash[32];
    summa_sha256(nullptr, 0u, empty_hash);

    const uint8_t exp_early[32] = {0x33u, 0xadu, 0x0au, 0x1cu, 0x60u, 0x7eu, 0xc0u, 0x3bu, 0x09u, 0xe6u, 0xcdu,
                                   0x98u, 0x93u, 0x68u, 0x0cu, 0xe2u, 0x10u, 0xadu, 0xf3u, 0x00u, 0xaau, 0x1fu,
                                   0x26u, 0x60u, 0xe1u, 0xb2u, 0x2eu, 0x10u, 0xf1u, 0x70u, 0xf9u, 0x2au};
    uint8_t       early[32];
    summa_hkdf_sha256_extract(zeros, 32u, zeros, 32u, early);
    SUMMA_TEST_ASSERT(memcmp(early, exp_early, 32u) == 0);

    const uint8_t exp_derived[32] = {0x6fu, 0x26u, 0x15u, 0xa1u, 0x08u, 0xc7u, 0x02u, 0xc5u, 0x67u, 0x8fu, 0x54u,
                                     0xfcu, 0x9du, 0xbau, 0xb6u, 0x97u, 0x16u, 0xc0u, 0x76u, 0x18u, 0x9cu, 0x48u,
                                     0x25u, 0x0cu, 0xebu, 0xeau, 0xc3u, 0x57u, 0x6cu, 0x36u, 0x11u, 0xbau};
    uint8_t       derived[32];
    SUMMA_TEST_ASSERT(summa_tls13_derive_secret(early, "derived", empty_hash, derived));
    SUMMA_TEST_ASSERT(memcmp(derived, exp_derived, 32u) == 0);

    const uint8_t shared[32] = {0x8bu, 0xd4u, 0x05u, 0x4fu, 0xb5u, 0x5bu, 0x9du, 0x63u, 0xfdu, 0xfbu, 0xacu,
                                0xf9u, 0xf0u, 0x4bu, 0x9fu, 0x0du, 0x35u, 0xe6u, 0xd6u, 0x3fu, 0x53u, 0x75u,
                                0x63u, 0xefu, 0xd4u, 0x62u, 0x72u, 0x90u, 0x0fu, 0x89u, 0x49u, 0x2du};
    const uint8_t exp_hs[32] = {0x1du, 0xc8u, 0x26u, 0xe9u, 0x36u, 0x06u, 0xaau, 0x6fu, 0xdcu, 0x0au, 0xadu,
                                0xc1u, 0x2fu, 0x74u, 0x1bu, 0x01u, 0x04u, 0x6au, 0xa6u, 0xb9u, 0x9fu, 0x69u,
                                0x1eu, 0xd2u, 0x21u, 0xa9u, 0xf0u, 0xcau, 0x04u, 0x3fu, 0xbeu, 0xacu};
    uint8_t       hs[32];
    summa_hkdf_sha256_extract(derived, 32u, shared, 32u, hs);
    SUMMA_TEST_ASSERT(memcmp(hs, exp_hs, 32u) == 0);

    uint8_t key[32], iv[12], fin[32];
    SUMMA_TEST_ASSERT(summa_tls13_derive_traffic_keys(hs, key, iv));
    SUMMA_TEST_ASSERT(summa_tls13_compute_finished(hs, empty_hash, fin));
}

typedef struct {
    SummaTls13Conn*  srv;
    SummaTls13Status status;
    bool             run_echo_and_key_update;
} ServerWorkerArgs;

static void* server_worker_fn(void* arg) {
    ServerWorkerArgs* wa = (ServerWorkerArgs*)arg;
    wa->status           = summa_tls13_handshake(wa->srv);
    if (wa->status != SUMMA_TLS13_OK || !wa->run_echo_and_key_update) {
        return nullptr;
    }

    uint8_t* payload = (uint8_t*)malloc(40000u);
    if (!payload) {
        wa->status = SUMMA_TLS13_ERR_OOM;
        return nullptr;
    }
    if (!read_exact_tls(wa->srv, payload, 40000u, 137u) || !write_all_tls(wa->srv, payload, 40000u)) {
        free(payload);
        wa->status = SUMMA_TLS13_ERR_IO;
        return nullptr;
    }
    free(payload);

    /* Receive post-KeyUpdate message ("after-update"), reply "pong", then observe close_notify */
    uint8_t msg[64];
    size_t  got = 0u;
    if (summa_tls13_read(wa->srv, msg, sizeof(msg), &got) != SUMMA_TLS13_OK || got != 12u ||
        memcmp(msg, "after-update", 12u) != 0) {
        wa->status = SUMMA_TLS13_ERR_PROTOCOL;
        return nullptr;
    }
    if (!write_all_tls(wa->srv, (const uint8_t*)"pong", 4u)) {
        wa->status = SUMMA_TLS13_ERR_IO;
        return nullptr;
    }
    size_t eof_read = 99u;
    wa->status      = summa_tls13_read(wa->srv, msg, sizeof(msg), &eof_read);
    if (wa->status == SUMMA_TLS13_OK && eof_read != 0u) {
        wa->status = SUMMA_TLS13_ERR_PROTOCOL;
    }
    (void)summa_tls13_close(wa->srv);
    return nullptr;
}

void test_tls13_full_handshake_alpn_large_data_and_key_update(void) {
    uint8_t root_seed[32]  = {1};
    uint8_t inter_seed[32] = {2};
    uint8_t leaf_seed[32]  = {3};
    int64_t t0             = 1760000000LL;
    int64_t now            = 1766000000LL;
    int64_t t1             = 1820000000LL;

    uint8_t* raw_root = nullptr;
    size_t   len_root = 0u;
    SUMMA_TEST_ASSERT_EQ(SUMMA_X509_OK,
                         summa_x509_build_ed25519(
                             &(SummaX509BuildParams){
                                 .subject_seed        = root_seed,
                                 .common_name         = "Summa TLS Root",
                                 .not_before_unix     = t0,
                                 .not_after_unix      = t1,
                                 .is_ca               = true,
                                 .path_len_constraint = 1,
                                 .key_usage           = SUMMA_X509_KU_KEY_CERT_SIGN,
                             },
                             &raw_root,
                             &len_root));

    SCOPED_DER(root_der, raw_root) {
        SummaX509Cert root_cert = {0};
        SUMMA_TEST_ASSERT_EQ(SUMMA_X509_OK, summa_x509_parse_der(root_der, len_root, &root_cert));

        uint8_t* raw_inter = nullptr;
        size_t   len_inter = 0u;
        SUMMA_TEST_ASSERT_EQ(SUMMA_X509_OK,
                             summa_x509_build_ed25519(
                                 &(SummaX509BuildParams){
                                     .subject_seed        = inter_seed,
                                     .common_name         = "Summa TLS Intermediate",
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

            const char* dns[1]   = {"tls.summa.local"};
            uint8_t*    raw_leaf = nullptr;
            size_t      len_leaf = 0u;
            SUMMA_TEST_ASSERT_EQ(SUMMA_X509_OK,
                                 summa_x509_build_ed25519(
                                     &(SummaX509BuildParams){
                                         .subject_seed    = leaf_seed,
                                         .common_name     = "tls.summa.local",
                                         .issuer_seed     = inter_seed,
                                         .issuer_cert     = &inter_cert,
                                         .not_before_unix = t0,
                                         .not_after_unix  = t1,
                                         .key_usage       = SUMMA_X509_KU_DIGITAL_SIGNATURE,
                                         .dns_sans        = dns,
                                         .dns_san_count   = 1u,
                                     },
                                     &raw_leaf,
                                     &len_leaf));

            SCOPED_DER(leaf_der, raw_leaf) {
                SCOPED_SOCK_PAIR(sp) {
                    SUMMA_TEST_ASSERT(sp.fds[0] >= 0 && sp.fds[1] >= 0);
                    SockIoCtx srv_io = {.fd = sp.fds[0]};
                    SockIoCtx cli_io = {.fd = sp.fds[1]};

                    const uint8_t* chain_ders[2] = {leaf_der, inter_der};
                    const size_t   chain_lens[2] = {len_leaf, len_inter};
                    const char*    srv_alpns[2]  = {"http/1.1", "summa-rpc"};
                    const char*    cli_alpns[2]  = {"h2", "http/1.1"};

                    SCOPED_TLS(srv,
                               summa_tls13_server_create(&(SummaTls13ServerConfig){
                                   .io_read          = test_sock_read,
                                   .io_write         = test_sock_write,
                                   .io_ctx           = &srv_io,
                                   .cert_chain_der   = chain_ders,
                                   .cert_chain_lens  = chain_lens,
                                   .cert_chain_count = 2u,
                                   .ed25519_seed     = leaf_seed,
                                   .alpn_protocols   = srv_alpns,
                                   .alpn_count       = 2u,
                               }))
                    SCOPED_TLS(cli,
                               summa_tls13_client_create(&(SummaTls13ClientConfig){
                                   .io_read          = test_sock_read,
                                   .io_write         = test_sock_write,
                                   .io_ctx           = &cli_io,
                                   .server_name      = "tls.summa.local",
                                   .trust_roots      = &root_cert,
                                   .trust_root_count = 1u,
                                   .now_unix         = now,
                                   .alpn_protocols   = cli_alpns,
                                   .alpn_count       = 2u,
                               })) {
                        SUMMA_TEST_ASSERT(srv != nullptr && cli != nullptr);
                        ServerWorkerArgs wa = {.srv = srv, .run_echo_and_key_update = true};
                        pthread_t        tid;
                        SUMMA_TEST_ASSERT(pthread_create(&tid, nullptr, server_worker_fn, &wa) == 0);

                        SUMMA_TEST_ASSERT_EQ(SUMMA_TLS13_OK, summa_tls13_handshake(cli));
                        SUMMA_TEST_ASSERT(summa_tls13_is_established(cli));
                        SUMMA_TEST_ASSERT_EQ_STR("http/1.1", summa_tls13_negotiated_alpn(cli));

                        SCOPED_DER(tx, (uint8_t*)malloc(40000u))
                        SCOPED_DER(rx, (uint8_t*)malloc(40000u)) {
                            for (size_t i = 0u; i < 40000u; ++i) {
                                tx[i] = (uint8_t)(i * 17u + 5u);
                            }
                            SUMMA_TEST_ASSERT(write_all_tls(cli, tx, 40000u));
                            SUMMA_TEST_ASSERT(read_exact_tls(cli, rx, 40000u, 251u));
                            SUMMA_TEST_ASSERT(memcmp(tx, rx, 40000u) == 0);
                        }

                        SUMMA_TEST_ASSERT_EQ(SUMMA_TLS13_OK, summa_tls13_key_update(cli, true));
                        SUMMA_TEST_ASSERT(write_all_tls(cli, (const uint8_t*)"after-update", 12u));
                        uint8_t pong[16];
                        SUMMA_TEST_ASSERT(read_exact_tls(cli, pong, 4u, 4u));
                        SUMMA_TEST_ASSERT(memcmp(pong, "pong", 4u) == 0);

                        SUMMA_TEST_ASSERT_EQ(SUMMA_TLS13_OK, summa_tls13_close(cli));
                        uint8_t rem[16];
                        size_t  rem_read = 99u;
                        SUMMA_TEST_ASSERT_EQ(SUMMA_TLS13_OK, summa_tls13_read(cli, rem, sizeof(rem), &rem_read));
                        SUMMA_TEST_ASSERT_EQ(0u, rem_read);

                        pthread_join(tid, nullptr);
                        SUMMA_TEST_ASSERT_EQ(SUMMA_TLS13_OK, wa.status);
                        SUMMA_TEST_ASSERT_EQ_STR("http/1.1", summa_tls13_negotiated_alpn(srv));
                        SUMMA_TEST_ASSERT_EQ_STR("tls.summa.local", summa_tls13_peer_sni(srv));
                    }
                }
            }
        }
    }
}

void test_tls13_security_rejections(void) {
    uint8_t root_seed[32]  = {10};
    uint8_t other_seed[32] = {20};
    uint8_t leaf_seed[32]  = {30};
    int64_t t0             = 1760000000LL;
    int64_t now            = 1766000000LL;
    int64_t t1             = 1820000000LL;

    uint8_t* raw_root = nullptr;
    size_t   len_root = 0u;
    summa_x509_build_ed25519(
        &(SummaX509BuildParams){
            .subject_seed        = root_seed,
            .common_name         = "Good Root",
            .not_before_unix     = t0,
            .not_after_unix      = t1,
            .is_ca               = true,
            .path_len_constraint = 0,
            .key_usage           = SUMMA_X509_KU_KEY_CERT_SIGN,
        },
        &raw_root,
        &len_root);

    uint8_t* raw_other = nullptr;
    size_t   len_other = 0u;
    summa_x509_build_ed25519(
        &(SummaX509BuildParams){
            .subject_seed        = other_seed,
            .common_name         = "Other Root",
            .not_before_unix     = t0,
            .not_after_unix      = t1,
            .is_ca               = true,
            .path_len_constraint = 0,
            .key_usage           = SUMMA_X509_KU_KEY_CERT_SIGN,
        },
        &raw_other,
        &len_other);

    SCOPED_DER(root_der, raw_root)
    SCOPED_DER(other_der, raw_other) {
        SummaX509Cert root_cert = {0}, other_cert = {0};
        SUMMA_TEST_ASSERT_EQ(SUMMA_X509_OK, summa_x509_parse_der(root_der, len_root, &root_cert));
        SUMMA_TEST_ASSERT_EQ(SUMMA_X509_OK, summa_x509_parse_der(other_der, len_other, &other_cert));

        const char* dns[1]   = {"good.summa.local"};
        uint8_t*    raw_leaf = nullptr;
        size_t      len_leaf = 0u;
        summa_x509_build_ed25519(
            &(SummaX509BuildParams){
                .subject_seed    = leaf_seed,
                .common_name     = "good.summa.local",
                .issuer_seed     = root_seed,
                .issuer_cert     = &root_cert,
                .not_before_unix = t0,
                .not_after_unix  = t1,
                .key_usage       = SUMMA_X509_KU_DIGITAL_SIGNATURE,
                .dns_sans        = dns,
                .dns_san_count   = 1u,
            },
            &raw_leaf,
            &len_leaf);

        SCOPED_DER(leaf_der, raw_leaf) {
            const uint8_t* chain_ders[1] = {leaf_der};
            const size_t   chain_lens[1] = {len_leaf};

            /* Case 1: Tampered ciphertext byte -> SUMMA_TLS13_ERR_BAD_MAC */
            SCOPED_SOCK_PAIR(sp1) {
                SockIoCtx srv_io = {.fd = sp1.fds[0], .flip_first_appdata_byte = true};
                SockIoCtx cli_io = {.fd = sp1.fds[1]};
                SCOPED_TLS(srv,
                           summa_tls13_server_create(&(SummaTls13ServerConfig){
                               .io_read          = test_sock_read,
                               .io_write         = test_sock_write,
                               .io_ctx           = &srv_io,
                               .cert_chain_der   = chain_ders,
                               .cert_chain_lens  = chain_lens,
                               .cert_chain_count = 1u,
                               .ed25519_seed     = leaf_seed,
                           }))
                SCOPED_TLS(cli,
                           summa_tls13_client_create(&(SummaTls13ClientConfig){
                               .io_read          = test_sock_read,
                               .io_write         = test_sock_write,
                               .io_ctx           = &cli_io,
                               .server_name      = "good.summa.local",
                               .trust_roots      = &root_cert,
                               .trust_root_count = 1u,
                               .now_unix         = now,
                           })) {
                    ServerWorkerArgs wa = {.srv = srv};
                    pthread_t        tid;
                    pthread_create(&tid, nullptr, server_worker_fn, &wa);
                    SUMMA_TEST_ASSERT_EQ(SUMMA_TLS13_ERR_BAD_MAC, summa_tls13_handshake(cli));
                    close(sp1.fds[1]);
                    sp1.fds[1] = -1;
                    pthread_join(tid, nullptr);
                }
            }

            /* Case 2: Hostname mismatch -> SUMMA_TLS13_ERR_CERT_VERIFY */
            SCOPED_SOCK_PAIR(sp2) {
                SockIoCtx srv_io = {.fd = sp2.fds[0]};
                SockIoCtx cli_io = {.fd = sp2.fds[1]};
                SCOPED_TLS(srv,
                           summa_tls13_server_create(&(SummaTls13ServerConfig){
                               .io_read          = test_sock_read,
                               .io_write         = test_sock_write,
                               .io_ctx           = &srv_io,
                               .cert_chain_der   = chain_ders,
                               .cert_chain_lens  = chain_lens,
                               .cert_chain_count = 1u,
                               .ed25519_seed     = leaf_seed,
                           }))
                SCOPED_TLS(cli,
                           summa_tls13_client_create(&(SummaTls13ClientConfig){
                               .io_read          = test_sock_read,
                               .io_write         = test_sock_write,
                               .io_ctx           = &cli_io,
                               .server_name      = "wrong.summa.local",
                               .trust_roots      = &root_cert,
                               .trust_root_count = 1u,
                               .now_unix         = now,
                           })) {
                    ServerWorkerArgs wa = {.srv = srv};
                    pthread_t        tid;
                    pthread_create(&tid, nullptr, server_worker_fn, &wa);
                    SUMMA_TEST_ASSERT_EQ(SUMMA_TLS13_ERR_CERT_VERIFY, summa_tls13_handshake(cli));
                    close(sp2.fds[1]);
                    sp2.fds[1] = -1;
                    pthread_join(tid, nullptr);
                }
            }

            /* Case 3: Untrusted CA -> SUMMA_TLS13_ERR_CERT_VERIFY */
            SCOPED_SOCK_PAIR(sp3) {
                SockIoCtx srv_io = {.fd = sp3.fds[0]};
                SockIoCtx cli_io = {.fd = sp3.fds[1]};
                SCOPED_TLS(srv,
                           summa_tls13_server_create(&(SummaTls13ServerConfig){
                               .io_read          = test_sock_read,
                               .io_write         = test_sock_write,
                               .io_ctx           = &srv_io,
                               .cert_chain_der   = chain_ders,
                               .cert_chain_lens  = chain_lens,
                               .cert_chain_count = 1u,
                               .ed25519_seed     = leaf_seed,
                           }))
                SCOPED_TLS(cli,
                           summa_tls13_client_create(&(SummaTls13ClientConfig){
                               .io_read          = test_sock_read,
                               .io_write         = test_sock_write,
                               .io_ctx           = &cli_io,
                               .server_name      = "good.summa.local",
                               .trust_roots      = &other_cert,
                               .trust_root_count = 1u,
                               .now_unix         = now,
                           })) {
                    ServerWorkerArgs wa = {.srv = srv};
                    pthread_t        tid;
                    pthread_create(&tid, nullptr, server_worker_fn, &wa);
                    SUMMA_TEST_ASSERT_EQ(SUMMA_TLS13_ERR_CERT_VERIFY, summa_tls13_handshake(cli));
                    close(sp3.fds[1]);
                    sp3.fds[1] = -1;
                    pthread_join(tid, nullptr);
                }
            }

            /* Case 4: Expired cert -> SUMMA_TLS13_ERR_CERT_VERIFY */
            SCOPED_SOCK_PAIR(sp4) {
                SockIoCtx srv_io = {.fd = sp4.fds[0]};
                SockIoCtx cli_io = {.fd = sp4.fds[1]};
                SCOPED_TLS(srv,
                           summa_tls13_server_create(&(SummaTls13ServerConfig){
                               .io_read          = test_sock_read,
                               .io_write         = test_sock_write,
                               .io_ctx           = &srv_io,
                               .cert_chain_der   = chain_ders,
                               .cert_chain_lens  = chain_lens,
                               .cert_chain_count = 1u,
                               .ed25519_seed     = leaf_seed,
                           }))
                SCOPED_TLS(cli,
                           summa_tls13_client_create(&(SummaTls13ClientConfig){
                               .io_read          = test_sock_read,
                               .io_write         = test_sock_write,
                               .io_ctx           = &cli_io,
                               .server_name      = "good.summa.local",
                               .trust_roots      = &root_cert,
                               .trust_root_count = 1u,
                               .now_unix         = t1 + 100,
                           })) {
                    ServerWorkerArgs wa = {.srv = srv};
                    pthread_t        tid;
                    pthread_create(&tid, nullptr, server_worker_fn, &wa);
                    SUMMA_TEST_ASSERT_EQ(SUMMA_TLS13_ERR_CERT_VERIFY, summa_tls13_handshake(cli));
                    close(sp4.fds[1]);
                    sp4.fds[1] = -1;
                    pthread_join(tid, nullptr);
                }
            }

            /* Case 5: Mismatched server Ed25519 private key -> SUMMA_TLS13_ERR_BAD_SIGNATURE */
            SCOPED_SOCK_PAIR(sp5) {
                SockIoCtx srv_io = {.fd = sp5.fds[0]};
                SockIoCtx cli_io = {.fd = sp5.fds[1]};
                SCOPED_TLS(srv,
                           summa_tls13_server_create(&(SummaTls13ServerConfig){
                               .io_read          = test_sock_read,
                               .io_write         = test_sock_write,
                               .io_ctx           = &srv_io,
                               .cert_chain_der   = chain_ders,
                               .cert_chain_lens  = chain_lens,
                               .cert_chain_count = 1u,
                               .ed25519_seed     = other_seed, /* does not match leaf cert pubkey */
                           }))
                SCOPED_TLS(cli,
                           summa_tls13_client_create(&(SummaTls13ClientConfig){
                               .io_read          = test_sock_read,
                               .io_write         = test_sock_write,
                               .io_ctx           = &cli_io,
                               .server_name      = "good.summa.local",
                               .trust_roots      = &root_cert,
                               .trust_root_count = 1u,
                               .now_unix         = now,
                           })) {
                    ServerWorkerArgs wa = {.srv = srv};
                    pthread_t        tid;
                    pthread_create(&tid, nullptr, server_worker_fn, &wa);
                    SUMMA_TEST_ASSERT_EQ(SUMMA_TLS13_ERR_BAD_SIGNATURE, summa_tls13_handshake(cli));
                    close(sp5.fds[1]);
                    sp5.fds[1] = -1;
                    pthread_join(tid, nullptr);
                }
            }
        }
    }
}

int main(int argc, char** argv) {
    signal(SIGPIPE, SIG_IGN);
    summa_test_begin("tls13", argc, argv);
    SUMMA_TEST_RUN(test_tls13_rfc8448_key_schedule);
    SUMMA_TEST_RUN(test_tls13_full_handshake_alpn_large_data_and_key_update);
    SUMMA_TEST_RUN(test_tls13_security_rejections);
    return summa_test_end();
}
