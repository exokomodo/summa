#define SUMMA_UTF8_IMPLEMENTATION
#include <summa/utf8/utf8.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    const char*  text = "Caf\xC3\xA9 \xE6\x97\xA5\xE6\x9C\xAC \xF0\x9F\x98\x80";
    const size_t len  = strlen(text);

    size_t err_off = 0u;
    if (!summa_utf8_validate(text, len, &err_off)) {
        fprintf(stderr, "invalid UTF-8 at offset %zu\n", err_off);
        return 1;
    }

    bool         valid = false;
    const size_t count = summa_utf8_count(text, len, &valid);
    printf("Text (%zu bytes, %zu codepoints, width=%zu): %s\n", len, count, summa_utf8_display_width(text, len), text);

    bool         found = false;
    const size_t cp5   = summa_utf8_byte_offset_of_cp(text, len, 5u, &found);
    if (found) {
        printf("Codepoint #5 starts at byte offset %zu\n", cp5);
    }

    printf("Forward codepoints:");
    size_t   off = 0u;
    uint32_t cp  = 0u;
    while (summa_utf8_decode(text, len, &off, &cp)) {
        printf(" U+%04X(w=%d)", cp, summa_utf8_char_width(cp));
    }
    printf("\n");

    printf("Backward codepoints:");
    while (summa_utf8_decode_prev(text, &off, &cp)) {
        printf(" U+%04X", cp);
    }
    printf("\n");

    /* Demonstrate invalid UTF-8 detection with exact byte offset */
    const uint8_t bad[] = {'o', 'k', 0xEDu, 0xA0u, 0x80u};
    if (!summa_utf8_validate((const char*)bad, sizeof(bad), &err_off)) {
        printf("Detected invalid UTF-8 surrogate at byte offset %zu\n", err_off);
    }

    /* Encode a supplementary scalar and roundtrip through UTF-16 */
    char         enc[4]  = {};
    const size_t enc_len = summa_utf8_encode(0x1F680u, enc);
    printf("Encoded U+1F680 in %zu bytes\n", enc_len);

    size_t    u16_units = 0u;
    uint16_t* u16       = summa_utf8_to_utf16(text, len, &u16_units);
    if (!u16) {
        fprintf(stderr, "UTF-16 conversion failed\n");
        return 1;
    }

    size_t back_len = 0u;
    char*  back     = summa_utf8_from_utf16(u16, u16_units, &back_len);
    if (!back) {
        summa_utf8_free_buf(u16);
        fprintf(stderr, "UTF-8 conversion failed\n");
        return 1;
    }

    printf("UTF-16 units=%zu -> roundtrip match=%s\n",
           u16_units,
           (back_len == len && memcmp(back, text, len) == 0) ? "true" : "false");

    summa_utf8_free_buf(back);
    summa_utf8_free_buf(u16);
    return 0;
}
