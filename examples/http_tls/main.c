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
#define SUMMA_HTTP_CLIENT_IMPLEMENTATION
#define SUMMA_CRYPTO_IMPLEMENTATION
#define SUMMA_X509_IMPLEMENTATION
#define SUMMA_TLS13_IMPLEMENTATION
#define SUMMA_HTTP_TLS_IMPLEMENTATION

#include <summa/http/http_tls.h>

#include <stdio.h>
#include <stdlib.h>

static void hello_handler([[maybe_unused]] const SummaHttpRequest* req,
                          SummaHttpResponse*                       resp,
                          [[maybe_unused]] uint32_t                worker_id,
                          [[maybe_unused]] void*                   worker_tls,
                          [[maybe_unused]] void*                   userdata) {
    resp->status = 200;
    summa_http_response_set_header(resp, "Content-Type", "text/plain");
    summa_http_response_set_body_cstr(resp, "hello over native HTTPS/TLS 1.3\n");
}

int main(void) {
    uint8_t root_seed[32], leaf_seed[32];
    summa_crypto_random_bytes(root_seed, sizeof(root_seed));
    summa_crypto_random_bytes(leaf_seed, sizeof(leaf_seed));
    int64_t t0 = 1760000000LL, now = 1766000000LL, t1 = 1820000000LL;

    uint8_t *root_der = nullptr, *leaf_der = nullptr;
    size_t   root_len = 0u, leaf_len = 0u;
    summa_x509_build_ed25519(
        &(SummaX509BuildParams){
            .subject_seed        = root_seed,
            .common_name         = "Summa Example Root",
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

    const uint8_t ip4[1][4] = {{127u, 0u, 0u, 1u}};
    summa_x509_build_ed25519(
        &(SummaX509BuildParams){
            .subject_seed    = leaf_seed,
            .common_name     = "127.0.0.1",
            .issuer_seed     = root_seed,
            .issuer_cert     = &root_cert,
            .not_before_unix = t0,
            .not_after_unix  = t1,
            .key_usage       = SUMMA_X509_KU_DIGITAL_SIGNATURE,
            .ip4_sans        = ip4,
            .ip4_san_count   = 1u,
        },
        &leaf_der,
        &leaf_len);

    const uint8_t*         chain_ders[1] = {leaf_der};
    const size_t           chain_lens[1] = {leaf_len};
    SummaHttpsServerConfig scfg          = summa_https_server_config_default();
    scfg.cert_chain_der                  = chain_ders;
    scfg.cert_chain_lens                 = chain_lens;
    scfg.cert_chain_count                = 1u;
    scfg.ed25519_seed                    = leaf_seed;
    scfg.handler                         = hello_handler;

    SummaHttpsServer* srv = summa_https_server_create(&scfg);
    if (!srv || !summa_https_server_start(srv)) {
        fprintf(stderr, "failed to start HTTPS server\n");
        return 1;
    }

    char url[128];
    snprintf(url, sizeof(url), "https://127.0.0.1:%u/hello", (unsigned)summa_https_server_port(srv));

    SummaHttpTlsClientConfig tls_cfg = {
        .trust_roots      = &root_cert,
        .trust_root_count = 1u,
        .now_unix         = now,
    };
    SummaHttpClientRequest req = summa_http_client_request_default();
    req.method                 = "GET";
    req.url                    = url;

    SummaHttpClientResponse resp = {0};
    SummaHttpClientError    err  = summa_http_tls_client_request(&req, &tls_cfg, &resp);
    if (err == SUMMA_HTTP_CLIENT_OK) {
        printf("HTTPS %d: %s", resp.status, resp.body ? resp.body : "");
    } else {
        fprintf(stderr, "HTTPS request failed: %d (%s)\n", (int)err, resp.error_message);
    }

    summa_http_client_response_free(&resp);
    summa_https_server_destroy(srv);
    free(leaf_der);
    free(root_der);
    return err == SUMMA_HTTP_CLIENT_OK ? 0 : 1;
}
