#define SUMMA_QRCODE_IMPLEMENTATION
#include <summa/qrcode/qrcode.h>

#include <stdio.h>
#include <string.h>

int main(void) {
    const char* text = "https://github.com/exokomodo/summa";
    SummaQrCode qr   = {0};
    if (summa_qr_encode_text(text, strlen(text), SUMMA_QR_ECC_MEDIUM, &qr) != SUMMA_QR_OK) {
        return 1;
    }

    printf("QR v%d (%dx%d), mask=%d, ecc=%d\n", qr.version, qr.size, qr.size, qr.mask, (int)qr.ecc);
    SummaQrBuffer utf8 = {0};
    if (summa_qr_to_utf8(&qr, 2, false, &utf8) == SUMMA_QR_OK) {
        printf("%s", utf8.data);
        summa_qr_buffer_free(&utf8);
    }
    summa_qr_free(&qr);
    return 0;
}
