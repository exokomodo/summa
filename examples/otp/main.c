#define SUMMA_CRYPTO_IMPLEMENTATION
#define SUMMA_OTP_IMPLEMENTATION
#include <summa/otp/otp.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void) {
    static const uint8_t SECRET[] = "12345678901234567890";
    char                 code[16];
    summa_otp_totp_str(SECRET, 20u, 1234567890LL, 0, 30u, SUMMA_OTP_SHA1, 6u, code, sizeof(code));
    printf("totp(1234567890) = %s (remaining=%us)\n", code, summa_otp_totp_remaining(1234567890LL, 0, 30u));

    bool    valid  = false;
    int64_t offset = 0;
    summa_otp_totp_verify(SECRET, 20u, 1234567920LL, 0, 30u, 1u, SUMMA_OTP_SHA1, 6u, code, &valid, &offset);
    printf("verify(+30s, skew=1): valid=%s offset=%lld\n", valid ? "true" : "false", (long long)offset);

    SummaOtpUri uri;
    summa_otp_uri_init(&uri);
    uri.kind       = SUMMA_OTP_TOTP;
    uri.issuer     = "Summa";
    uri.account    = "demo@example.com";
    uri.secret     = (uint8_t*)SECRET;
    uri.secret_len = 20u;
    uri.alg        = SUMMA_OTP_SHA1;
    uri.digits     = 6u;
    uri.period     = 30u;

    char*  built = nullptr;
    size_t blen  = 0u;
    if (summa_otp_uri_build(&uri, &built, &blen) == SUMMA_OTP_OK) {
        printf("uri: %s\n", built);
        SummaOtpUri parsed;
        if (summa_otp_uri_parse(built, blen, &parsed) == SUMMA_OTP_OK) {
            printf("parsed: issuer=%s account=%s digits=%u period=%u\n",
                   parsed.issuer,
                   parsed.account,
                   parsed.digits,
                   parsed.period);
            summa_otp_uri_free(&parsed);
        }
        free(built);
    }
    return 0;
}
