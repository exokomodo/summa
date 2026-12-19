#define SUMMA_CBOR_IMPLEMENTATION
#define SUMMA_CRYPTO_IMPLEMENTATION
#define SUMMA_COSE_IMPLEMENTATION
#include <stdio.h>
#include <stdlib.h>
#include <summa/crypto/cose.h>

int main(void) {
    uint8_t seed[32] = {1, 2, 3, 4, 5};
    uint8_t pub[32];
    summa_ed25519_public_key(pub, seed);

    SummaCwtClaims in = {
        .iss     = "summa",
        .sub     = "agent-1",
        .aud     = "edge",
        .exp     = 2000000000,
        .has_exp = true,
        .iat     = 1766000000,
        .has_iat = true,
    };
    uint8_t* tok     = nullptr;
    size_t   tok_len = 0u;
    if (summa_cwt_sign_ed25519(&in, seed, (const uint8_t*)"k1", 2u, &tok, &tok_len) != SUMMA_COSE_OK) {
        return 1;
    }

    SummaCwtClaims       out  = {0};
    SummaCwtValidateOpts opts = {.now_unix = 1766000005, .expected_iss = "summa", .expected_aud = "edge"};
    if (summa_cwt_verify_ed25519(tok, tok_len, pub, &opts, &out) != SUMMA_COSE_OK) {
        free(tok);
        return 1;
    }
    printf("CWT (%zu bytes): iss=%s sub=%s aud=%s exp=%lld\n", tok_len, out.iss, out.sub, out.aud, (long long)out.exp);
    summa_cwt_claims_free(&out);
    free(tok);
    return 0;
}
