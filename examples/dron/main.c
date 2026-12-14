#define SUMMA_DRON_IMPLEMENTATION
#include <summa/dron/dron.h>

#include <stdio.h>
#include <string.h>

int main(void) {
    const char* scene_text =
        "; Sample Komodo entity scene in S-expression DRON\n"
        "^Scene {\n"
        "  :title \"Sector 1\"\n"
        "  :seed 1337\n"
        "  :entities (\n"
        "    ^Entity {:id @player :sprite \"ship.png\" :pos ^Vec2 (120.0 360.0) :active #t :palette "
        "#x\"1a1c2c5d275d\"}\n"
        "    ^Entity {:id @boss   :sprite \"squid.png\" :pos ^Vec2 (960.0 360.0) :active #t :hp 250}\n"
        "  )\n"
        "}\n";

    SummaDronResult parsed = summa_dron_parse_cstr(scene_text);
    if (!parsed.ok) {
        fprintf(stderr, "parse error (%zu:%zu): %s\n", parsed.error.line, parsed.error.column, parsed.error.message);
        return 1;
    }

    SummaDronBytesResult binary = summa_dron_encode_binary(&parsed.value);
    if (!binary.ok) {
        fprintf(stderr, "encode error: %s\n", binary.error.message);
        summa_dron_free(&parsed.value);
        return 1;
    }

    SummaDronResult decoded = summa_dron_decode_binary(binary.buffer.data, binary.buffer.len);
    if (!decoded.ok || !summa_dron_equals(&parsed.value, &decoded.value)) {
        fprintf(stderr, "decode mismatch: %s\n", decoded.error.message);
        summa_dron_free(&decoded.value);
        summa_dron_buffer_free(&binary.buffer);
        summa_dron_free(&parsed.value);
        return 1;
    }

    SummaDronBytesResult pretty = summa_dron_format_text(&decoded.value, true);
    if (!pretty.ok) {
        fprintf(stderr, "format error: %s\n", pretty.error.message);
        summa_dron_free(&decoded.value);
        summa_dron_buffer_free(&binary.buffer);
        summa_dron_free(&parsed.value);
        return 1;
    }

    printf("Text input:  %zu bytes\n", strlen(scene_text));
    printf("Binary DRON: %zu bytes\n", binary.buffer.len);
    printf("Round-trip:\n%s\n", (const char*)pretty.buffer.data);

    summa_dron_buffer_free(&pretty.buffer);
    summa_dron_free(&decoded.value);
    summa_dron_buffer_free(&binary.buffer);
    summa_dron_free(&parsed.value);
    return 0;
}
