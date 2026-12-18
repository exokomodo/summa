#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_WORKER_POOL_IMPLEMENTATION
#define SUMMA_DEFLATE_IMPLEMENTATION
#define SUMMA_REGEX_IMPLEMENTATION
#define SUMMA_UTF8_IMPLEMENTATION
#define SUMMA_JSON_IMPLEMENTATION
#define SUMMA_HTTP_IMPLEMENTATION
#define SUMMA_HTTP_HEADERS_IMPLEMENTATION
#define SUMMA_HTTP_JSON_IMPLEMENTATION
#define SUMMA_HTTP_FORM_IMPLEMENTATION
#define SUMMA_HTTP_STREAM_IMPLEMENTATION
#define SUMMA_HTTP_SSE_IMPLEMENTATION
#define SUMMA_HTTP_WS_IMPLEMENTATION
#define SUMMA_HTTP_ROUTER_IMPLEMENTATION
#define SUMMA_HTTP_CLIENT_IMPLEMENTATION
#define SUMMA_CRYPTO_IMPLEMENTATION
#define SUMMA_X509_IMPLEMENTATION
#define SUMMA_TLS13_IMPLEMENTATION
#define SUMMA_HTTP_TLS_IMPLEMENTATION

#include <summa/http/http_tls.h>
#include <summa/http/http_tls.h> /* verify include & _ONCE guards */
#include <summa/http/http_router.h>

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t* ScopedDerBytes;
static void      destroy_der(ScopedDerBytes p) {
    free(p);
}
#define SCOPED_DER(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedDerBytes, var, init, destroy_der)

typedef SummaHttpsServer* ScopedHttpsSrv;
static void               destroy_https_srv(ScopedHttpsSrv s) {
    summa_https_server_destroy(s);
}
#define SCOPED_HTTPS_SRV(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedHttpsSrv, var, init, destroy_https_srv)

typedef SummaHttpRouter* ScopedRouter;
static void              destroy_router(ScopedRouter r) {
    summa_http_router_destroy(r);
}
#define SCOPED_ROUTER(var) SUMMA_TEST_SCOPED_VALUE(ScopedRouter, var, summa_http_router_create(), destroy_router)

typedef SummaHttpClient* ScopedHttpClient;
static void              destroy_client(ScopedHttpClient c) {
    summa_http_client_destroy(c);
}
#define SCOPED_CLIENT(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedHttpClient, var, init, destroy_client)

static void destroy_resp(SummaHttpClientResponse r) {
    summa_http_client_response_free(&r);
}
#define SCOPED_RESP(var) \
    SUMMA_TEST_SCOPED_VALUE(SummaHttpClientResponse, var, (SummaHttpClientResponse){0}, destroy_resp)

static void handle_hello(const SummaHttpRequest*   req,
                         SummaHttpResponse*        resp,
                         [[maybe_unused]] uint32_t worker_id,
                         [[maybe_unused]] void*    worker_tls,
                         [[maybe_unused]] void*    userdata) {
    const char* name = summa_http_router_param(req, "name");
    char        body[128];
    snprintf(body, sizeof(body), "hello,%s", name ? name : "world");
    resp->status = 200;
    summa_http_response_set_header(resp, "Content-Type", "text/plain");
    summa_http_response_set_body_cstr(resp, body);
}

static void handle_echo(const SummaHttpRequest*   req,
                        SummaHttpResponse*        resp,
                        [[maybe_unused]] uint32_t worker_id,
                        [[maybe_unused]] void*    worker_tls,
                        [[maybe_unused]] void*    userdata) {
    resp->status = 200;
    summa_http_response_set_header(resp, "Content-Type", "text/plain");
    summa_http_response_set_body(resp, req->body ? req->body : "", req->body_len);
}

static void handle_search(const SummaHttpRequest*   req,
                          SummaHttpResponse*        resp,
                          [[maybe_unused]] uint32_t worker_id,
                          [[maybe_unused]] void*    worker_tls,
                          [[maybe_unused]] void*    userdata) {
    if (!summa_http_request_validate_query(req)) {
        resp->status = 415;
        summa_http_response_set_body_cstr(resp, "missing content-type");
        return;
    }
    resp->status = 200;
    summa_http_response_set_header(resp, "Content-Type", "application/json");
    summa_http_response_set_body(resp, req->body ? req->body : "{}", req->body_len);
}

void test_https_router_get_post_query_and_keepalive(void) {
    uint8_t root_seed[32] = {1};
    uint8_t leaf_seed[32] = {2};
    int64_t t0 = 1760000000LL, now = 1766000000LL, t1 = 1820000000LL;

    uint8_t* raw_root = nullptr;
    size_t   len_root = 0u;
    SUMMA_TEST_ASSERT_EQ(SUMMA_X509_OK,
                         summa_x509_build_ed25519(
                             &(SummaX509BuildParams){
                                 .subject_seed        = root_seed,
                                 .common_name         = "Summa HTTPS Root",
                                 .not_before_unix     = t0,
                                 .not_after_unix      = t1,
                                 .is_ca               = true,
                                 .path_len_constraint = 0,
                                 .key_usage           = SUMMA_X509_KU_KEY_CERT_SIGN,
                             },
                             &raw_root,
                             &len_root));
    SCOPED_DER(root_der, raw_root) {
        SummaX509Cert root_cert = {0};
        SUMMA_TEST_ASSERT_EQ(SUMMA_X509_OK, summa_x509_parse_der(root_der, len_root, &root_cert));

        const char*   dns[1]    = {"api.summa.local"};
        const uint8_t ip4[1][4] = {{127u, 0u, 0u, 1u}};
        uint8_t*      raw_leaf  = nullptr;
        size_t        len_leaf  = 0u;
        SUMMA_TEST_ASSERT_EQ(SUMMA_X509_OK,
                             summa_x509_build_ed25519(
                                 &(SummaX509BuildParams){
                                     .subject_seed    = leaf_seed,
                                     .common_name     = "api.summa.local",
                                     .issuer_seed     = root_seed,
                                     .issuer_cert     = &root_cert,
                                     .not_before_unix = t0,
                                     .not_after_unix  = t1,
                                     .key_usage       = SUMMA_X509_KU_DIGITAL_SIGNATURE,
                                     .dns_sans        = dns,
                                     .dns_san_count   = 1u,
                                     .ip4_sans        = ip4,
                                     .ip4_san_count   = 1u,
                                 },
                                 &raw_leaf,
                                 &len_leaf));
        SCOPED_DER(leaf_der, raw_leaf) {
            SCOPED_ROUTER(router) {
                SUMMA_TEST_ASSERT(summa_http_router_get(router, "/hello/:name", handle_hello, nullptr));
                SUMMA_TEST_ASSERT(summa_http_router_post(router, "/echo", handle_echo, nullptr));
                SUMMA_TEST_ASSERT(
                    summa_http_router_query(router, "/search", handle_search, nullptr, "application/json"));

                const uint8_t*         chain_ders[1] = {leaf_der};
                const size_t           chain_lens[1] = {len_leaf};
                SummaHttpsServerConfig scfg          = summa_https_server_config_default();
                scfg.thread_count                    = 2u;
                scfg.keep_alive                      = true;
                scfg.cert_chain_der                  = chain_ders;
                scfg.cert_chain_lens                 = chain_lens;
                scfg.cert_chain_count                = 1u;
                scfg.ed25519_seed                    = leaf_seed;
                scfg.handler                         = summa_http_router_handler;
                scfg.handler_userdata                = router;

                SCOPED_HTTPS_SRV(srv, summa_https_server_create(&scfg)) {
                    SUMMA_TEST_ASSERT(srv != nullptr);
                    SUMMA_TEST_ASSERT(summa_https_server_start(srv));
                    uint16_t port = summa_https_server_port(srv);
                    SUMMA_TEST_ASSERT(port > 0u);

                    SummaHttpTlsClientConfig tls_cfg = {
                        .trust_roots      = &root_cert,
                        .trust_root_count = 1u,
                        .now_unix         = now,
                    };
                    SummaHttpClientConfig ccfg = summa_http_client_config_default();
                    ccfg.thread_count          = 1u;
                    ccfg.dial_fn               = summa_http_tls_dial;
                    ccfg.dial_ctx              = &tls_cfg;

                    SCOPED_CLIENT(client, summa_http_client_create(&ccfg)) {
                        SUMMA_TEST_ASSERT(client != nullptr);
                        char url[128];

                        /* 1. GET */
                        snprintf(url, sizeof(url), "https://127.0.0.1:%u/hello/summa", (unsigned)port);
                        SCOPED_RESP(r1) {
                            SummaHttpClientRequest req = summa_http_client_request_default();
                            req.method                 = "GET";
                            req.url                    = url;
                            SUMMA_TEST_ASSERT_EQ(
                                SUMMA_HTTP_CLIENT_OK,
                                summa_http_client_perform_pooled(client, &req, nullptr, nullptr, &r1));
                            SUMMA_TEST_ASSERT_EQ(200, r1.status);
                            SUMMA_TEST_ASSERT_EQ_STR("hello,summa", r1.body);
                        }

                        /* 2. POST (reuses keep-alive TLS 1.3 connection) */
                        snprintf(url, sizeof(url), "https://127.0.0.1:%u/echo", (unsigned)port);
                        SCOPED_RESP(r2) {
                            SummaHttpClientRequest req = summa_http_client_request_default();
                            req.method                 = "POST";
                            req.url                    = url;
                            req.body                   = "encrypted-body";
                            req.body_len               = 14u;
                            SUMMA_TEST_ASSERT_EQ(
                                SUMMA_HTTP_CLIENT_OK,
                                summa_http_client_perform_pooled(client, &req, nullptr, nullptr, &r2));
                            SUMMA_TEST_ASSERT_EQ(200, r2.status);
                            SUMMA_TEST_ASSERT_EQ_STR("encrypted-body", r2.body);
                        }

                        /* 3. RFC 10008 QUERY (also reuses keep-alive TLS 1.3 connection) */
                        snprintf(url, sizeof(url), "https://127.0.0.1:%u/search", (unsigned)port);
                        const SummaHttpHeader qhdr[1] = {{"Content-Type", "application/json"}};
                        SCOPED_RESP(r3) {
                            SummaHttpClientRequest req = summa_http_client_request_default();
                            req.method                 = "QUERY";
                            req.url                    = url;
                            req.headers                = qhdr;
                            req.header_count           = 1u;
                            req.body                   = "{\"q\":\"tls13\"}";
                            req.body_len               = 13u;
                            SUMMA_TEST_ASSERT_EQ(
                                SUMMA_HTTP_CLIENT_OK,
                                summa_http_client_perform_pooled(client, &req, nullptr, nullptr, &r3));
                            SUMMA_TEST_ASSERT_EQ(200, r3.status);
                            SUMMA_TEST_ASSERT_EQ_STR("{\"q\":\"tls13\"}", r3.body);
                        }
                    }

                    /* 4. One-shot with SNI override ("api.summa.local") connecting to 127.0.0.1 */
                    char sni_url[128];
                    snprintf(sni_url, sizeof(sni_url), "https://127.0.0.1:%u/hello/sni", (unsigned)port);
                    SummaHttpTlsClientConfig sni_cfg = {
                        .trust_roots      = &root_cert,
                        .trust_root_count = 1u,
                        .now_unix         = now,
                        .sni_override     = "api.summa.local",
                    };
                    SCOPED_RESP(r4) {
                        SummaHttpClientRequest req = summa_http_client_request_default();
                        req.method                 = "GET";
                        req.url                    = sni_url;
                        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK, summa_http_tls_client_request(&req, &sni_cfg, &r4));
                        SUMMA_TEST_ASSERT_EQ(200, r4.status);
                        SUMMA_TEST_ASSERT_EQ_STR("hello,sni", r4.body);
                    }

                    summa_https_server_stop(srv);
                    SummaHttpsServerStats stats = summa_https_server_stats(srv);
                    SUMMA_TEST_ASSERT(stats.requests_handled >= 4u);
                    SUMMA_TEST_ASSERT(stats.tls_handshakes_ok >= 2u);
                    SUMMA_TEST_ASSERT(stats.keep_alive_reuses >= 1u);
                }
            }
        }
    }
}

void test_https_tls_security_errors(void) {
    uint8_t root_seed[32]  = {11};
    uint8_t other_seed[32] = {12};
    uint8_t leaf_seed[32]  = {13};
    int64_t t0 = 1760000000LL, now = 1766000000LL, t1 = 1820000000LL;

    uint8_t *raw_root = nullptr, *raw_other = nullptr;
    size_t   len_root = 0u, len_other = 0u;
    summa_x509_build_ed25519(
        &(SummaX509BuildParams){
            .subject_seed        = root_seed,
            .common_name         = "HTTPS Root",
            .not_before_unix     = t0,
            .not_after_unix      = t1,
            .is_ca               = true,
            .path_len_constraint = 0,
            .key_usage           = SUMMA_X509_KU_KEY_CERT_SIGN,
        },
        &raw_root,
        &len_root);
    summa_x509_build_ed25519(
        &(SummaX509BuildParams){
            .subject_seed        = other_seed,
            .common_name         = "Untrusted Root",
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

        const char* dns[1]   = {"valid.summa.local"};
        uint8_t*    raw_leaf = nullptr;
        size_t      len_leaf = 0u;
        summa_x509_build_ed25519(
            &(SummaX509BuildParams){
                .subject_seed    = leaf_seed,
                .common_name     = "valid.summa.local",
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
            const uint8_t*         chain_ders[1] = {leaf_der};
            const size_t           chain_lens[1] = {len_leaf};
            SummaHttpsServerConfig scfg          = summa_https_server_config_default();
            scfg.thread_count                    = 2u;
            scfg.cert_chain_der                  = chain_ders;
            scfg.cert_chain_lens                 = chain_lens;
            scfg.cert_chain_count                = 1u;
            scfg.ed25519_seed                    = leaf_seed;

            SCOPED_HTTPS_SRV(srv, summa_https_server_create(&scfg)) {
                SUMMA_TEST_ASSERT(summa_https_server_start(srv));
                char url[128];
                snprintf(url, sizeof(url), "https://127.0.0.1:%u/", (unsigned)summa_https_server_port(srv));

                /* 1. Default client without custom dial_fn still rejects https:// */
                SCOPED_RESP(r_noscheme) {
                    SummaHttpClientRequest req = summa_http_client_request_default();
                    req.method                 = "GET";
                    req.url                    = url;
                    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_ERR_UNSUPPORTED_SCHEME,
                                         summa_http_client_perform(&req, nullptr, nullptr, &r_noscheme));
                }

                /* 2. Untrusted root */
                SummaHttpTlsClientConfig bad_root = {
                    .trust_roots      = &other_cert,
                    .trust_root_count = 1u,
                    .now_unix         = now,
                    .sni_override     = "valid.summa.local",
                };
                SCOPED_RESP(r_bad_root) {
                    SummaHttpClientRequest req = summa_http_client_request_default();
                    req.method                 = "GET";
                    req.url                    = url;
                    SUMMA_TEST_ASSERT(summa_http_tls_client_request(&req, &bad_root, &r_bad_root) !=
                                      SUMMA_HTTP_CLIENT_OK);
                }

                /* 3. Hostname mismatch */
                SummaHttpTlsClientConfig bad_sni = {
                    .trust_roots      = &root_cert,
                    .trust_root_count = 1u,
                    .now_unix         = now,
                    .sni_override     = "evil.summa.local",
                };
                SCOPED_RESP(r_bad_sni) {
                    SummaHttpClientRequest req = summa_http_client_request_default();
                    req.method                 = "GET";
                    req.url                    = url;
                    SUMMA_TEST_ASSERT(summa_http_tls_client_request(&req, &bad_sni, &r_bad_sni) !=
                                      SUMMA_HTTP_CLIENT_OK);
                }

                /* 4. Expired certificate */
                SummaHttpTlsClientConfig expired = {
                    .trust_roots      = &root_cert,
                    .trust_root_count = 1u,
                    .now_unix         = t1 + 100,
                    .sni_override     = "valid.summa.local",
                };
                SCOPED_RESP(r_exp) {
                    SummaHttpClientRequest req = summa_http_client_request_default();
                    req.method                 = "GET";
                    req.url                    = url;
                    SUMMA_TEST_ASSERT(summa_http_tls_client_request(&req, &expired, &r_exp) != SUMMA_HTTP_CLIENT_OK);
                }

                summa_https_server_stop(srv);
                SummaHttpsServerStats stats = summa_https_server_stats(srv);
                SUMMA_TEST_ASSERT(stats.tls_handshakes_failed >= 3u);
            }
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("http_tls", argc, argv);
    SUMMA_TEST_RUN(test_https_router_get_post_query_and_keepalive);
    SUMMA_TEST_RUN(test_https_tls_security_errors);
    return summa_test_end();
}
