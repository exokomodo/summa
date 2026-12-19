#define SUMMA_CBOR_IMPLEMENTATION
#include <summa/cbor/cbor.h>

#include <stdio.h>
#include <stdlib.h>

int main(void) {
    SummaCborValue doc = summa_cbor_map();
    summa_cbor_map_set_text(&doc, "name", summa_cbor_text("summa"));
    summa_cbor_map_set_text(&doc, "ratio", summa_cbor_float(1.5));
    const uint8_t raw[3] = {0xCAu, 0xFEu, 0x42u};
    summa_cbor_map_set_text(&doc, "sig", summa_cbor_bytes(raw, sizeof(raw)));
    bool tok = false;
    summa_cbor_map_set_text(&doc, "ts", summa_cbor_tag(1u, summa_cbor_uint(1766048400u), &tok));

    SummaCborEncodeResult enc = summa_cbor_encode(&doc);
    if (enc.status != SUMMA_CBOR_OK) {
        fprintf(stderr, "encode error: %s\n", summa_cbor_status_str(enc.status));
        summa_cbor_free(&doc);
        return 1;
    }

    char* diag = nullptr;
    summa_cbor_to_diagnostic(&doc, &diag, nullptr);
    printf("Diagnostic: %s\nCBOR (%zu bytes): ", diag ? diag : "", enc.len);
    for (size_t i = 0u; i < enc.len; ++i) {
        printf("%02x", enc.data[i]);
    }
    putchar('\n');

    SummaCborDecodeOptions strict = summa_cbor_default_decode_options();
    strict.require_deterministic  = true;
    strict.reject_duplicate_keys  = true;
    SummaCborDecodeResult dec     = summa_cbor_decode_opts(enc.data, enc.len, &strict);
    int                   rc      = (dec.status == SUMMA_CBOR_OK && summa_cbor_equals(&doc, &dec.value)) ? 0 : 1;

    if (dec.status == SUMMA_CBOR_OK) {
        summa_cbor_free(&dec.value);
    }
    free(diag);
    summa_cbor_free_encode(&enc);
    summa_cbor_free(&doc);
    return rc;
}
