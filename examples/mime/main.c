#define SUMMA_MIME_IMPLEMENTATION
#include <summa/mime/mime.h>

#include <stdio.h>
#include <string.h>

int main(void) {
    static const uint8_t PNG_MAGIC[] = {0x89u, 'P', 'N', 'G', 0x0du, 0x0au, 0x1au, 0x0au, 0x00u};
    printf("ext=%s sniff=%s\n",
           summa_mime_from_extension("assets/logo.png"),
           summa_mime_sniff(PNG_MAGIC, sizeof(PNG_MAGIC)));

    SummaMimeMediaType mt   = {0};
    static const char  CT[] = "multipart/form-data; boundary=\"b1\"";
    if (summa_mime_parse_media_type(CT, strlen(CT), &mt) == SUMMA_MIME_OK) {
        printf("type=%s/%s boundary=%s\n", mt.type, mt.subtype, summa_mime_media_type_param(&mt, "boundary"));
        summa_mime_media_type_free(&mt);
    }

    SummaMimeBuffer   decoded = {0};
    static const char HDR[]   = "=?UTF-8?Q?Caf=C3=A9_Menu?=";
    if (summa_mime_decode_words(HDR, strlen(HDR), &decoded) == SUMMA_MIME_OK) {
        printf("decoded=%s\n", (const char*)decoded.data);
        summa_mime_buffer_free(&decoded);
    }

    SummaMimeMultipart mp;
    summa_mime_multipart_init(&mp);
    (void)summa_mime_multipart_add_field(&mp, "user", "alice", 5u);
    (void)summa_mime_multipart_add_file(&mp, "icon", "logo.png", "image/png", PNG_MAGIC, sizeof(PNG_MAGIC));

    SummaMimeBuffer wire = {0};
    if (summa_mime_multipart_write(&mp, "b1", &wire) == SUMMA_MIME_OK) {
        SummaMimeMultipart parsed;
        if (summa_mime_multipart_parse(wire.data, wire.len, "b1", &parsed) == SUMMA_MIME_OK) {
            printf("multipart parts=%zu\n", parsed.count);
            summa_mime_multipart_free(&parsed);
        }
        summa_mime_buffer_free(&wire);
    }
    summa_mime_multipart_free(&mp);
    return 0;
}
