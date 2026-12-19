#define SUMMA_BASE_IMPLEMENTATION
#include <summa/base/base.h>

#include <stdio.h>
#include <string.h>

int main(void) {
    static const uint8_t MSG[] = "Hello World!";
    SummaBaseBuffer      b16   = {0};
    SummaBaseBuffer      b32   = {0};
    SummaBaseBuffer      b64   = {0};
    SummaBaseBuffer      b58   = {0};
    SummaBaseBuffer      b32m  = {0};

    (void)summa_base_hex_encode(MSG, 5u, false, &b16);
    (void)summa_base32_encode(MSG, 5u, SUMMA_BASE32_CROCKFORD, false, &b32);
    (void)summa_base64_encode(MSG, sizeof(MSG) - 1u, SUMMA_BASE64_URL | SUMMA_BASE64_NO_PAD, &b64);
    (void)summa_base58_encode(MSG, sizeof(MSG) - 1u, &b58);
    (void)summa_bech32_encode("summa", MSG, 5u, SUMMA_BECH32_M, &b32m);

    printf("hex=%s\ncrockford=%s\nb64url=%s\nb58=%s\nbech32m=%s\n",
           (const char*)b16.data,
           (const char*)b32.data,
           (const char*)b64.data,
           (const char*)b58.data,
           (const char*)b32m.data);

    summa_base_buffer_free(&b32m);
    summa_base_buffer_free(&b58);
    summa_base_buffer_free(&b64);
    summa_base_buffer_free(&b32);
    summa_base_buffer_free(&b16);
    return 0;
}
