#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#define SUMMA_DRON_IMPLEMENTATION
#include <summa/dron/dron.h>

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static void free_dron(SummaDron v) {
    summa_dron_free(&v);
}

static void free_buf(SummaDronBuffer b) {
    summa_dron_buffer_free(&b);
}

#define SCOPED_DRON(var, init) SUMMA_TEST_SCOPED_VALUE(SummaDron, var, init, free_dron)
#define SCOPED_BUF(var, init) SUMMA_TEST_SCOPED_VALUE(SummaDronBuffer, var, init, free_buf)

static void assert_text_and_binary_roundtrip(const SummaDron* const expected) {
    SummaDronBytesResult compact = summa_dron_format_text(expected, false);
    SUMMA_TEST_ASSERT(compact.ok);
    SCOPED_BUF(compact_buf, compact.buffer) {
        SummaDronResult reparsed = summa_dron_parse_text((const char*)compact_buf.data, compact_buf.len);
        SUMMA_TEST_ASSERT(reparsed.ok);
        SCOPED_DRON(reparsed_val, reparsed.value) {
            SUMMA_TEST_ASSERT(summa_dron_equals(expected, &reparsed_val));
        }
    }

    SummaDronBytesResult pretty = summa_dron_format_text(expected, true);
    SUMMA_TEST_ASSERT(pretty.ok);
    SCOPED_BUF(pretty_buf, pretty.buffer) {
        SummaDronResult reparsed = summa_dron_parse_text((const char*)pretty_buf.data, pretty_buf.len);
        SUMMA_TEST_ASSERT(reparsed.ok);
        SCOPED_DRON(reparsed_val, reparsed.value) {
            SUMMA_TEST_ASSERT(summa_dron_equals(expected, &reparsed_val));
        }
    }

    SummaDronBytesResult bin = summa_dron_encode_binary(expected);
    SUMMA_TEST_ASSERT(bin.ok);
    SCOPED_BUF(bin_buf, bin.buffer) {
        SUMMA_TEST_ASSERT(bin_buf.len >= 12u);
        SUMMA_TEST_ASSERT(memcmp(bin_buf.data, "DRON", 4u) == 0);
        SUMMA_TEST_ASSERT_EQ(1u, bin_buf.data[4]);

        SummaDronResult decoded = summa_dron_decode_binary(bin_buf.data, bin_buf.len);
        SUMMA_TEST_ASSERT(decoded.ok);
        SCOPED_DRON(decoded_val, decoded.value) {
            SUMMA_TEST_ASSERT(summa_dron_equals(expected, &decoded_val));
        }
    }
}

void test_scalars_and_edges(void) {
    SummaDronResult r =
        summa_dron_parse_cstr("; header comment\n"
                              "(nil #t #f 0 -0 42 -42 0xff -0x10 9223372036854775807 -9223372036854775808 "
                              "-0x8000000000000000 1.0 -0.0 3.141592653589793 1e-310 "
                              "\"hello\\n\\r\\t\\\"\\\\\\x7f\" #x\"\" #x\"deadbeef00ff\" "
                              "foo -> + - :kw @player/1 ^Vec2 (1.0 2.0))");
    SUMMA_TEST_ASSERT(r.ok);
    SCOPED_DRON(v, r.value) {
        SUMMA_TEST_ASSERT_EQ(SummaDronList, v.type);
        SUMMA_TEST_ASSERT_EQ(26u, v.as.list.len);

        SUMMA_TEST_ASSERT_EQ(SummaDronNil, v.as.list.items[0].type);
        SUMMA_TEST_ASSERT_EQ(SummaDronBool, v.as.list.items[1].type);
        SUMMA_TEST_ASSERT(v.as.list.items[1].as.boolean);
        SUMMA_TEST_ASSERT_EQ(SummaDronBool, v.as.list.items[2].type);
        SUMMA_TEST_ASSERT(!v.as.list.items[2].as.boolean);

        SUMMA_TEST_ASSERT_EQ(0, v.as.list.items[3].as.integer);
        SUMMA_TEST_ASSERT_EQ(0, v.as.list.items[4].as.integer);
        SUMMA_TEST_ASSERT_EQ(42, v.as.list.items[5].as.integer);
        SUMMA_TEST_ASSERT_EQ(-42, v.as.list.items[6].as.integer);
        SUMMA_TEST_ASSERT_EQ(255, v.as.list.items[7].as.integer);
        SUMMA_TEST_ASSERT_EQ(-16, v.as.list.items[8].as.integer);
        SUMMA_TEST_ASSERT_EQ(INT64_MAX, v.as.list.items[9].as.integer);
        SUMMA_TEST_ASSERT_EQ(INT64_MIN, v.as.list.items[10].as.integer);
        SUMMA_TEST_ASSERT_EQ(INT64_MIN, v.as.list.items[11].as.integer);

        SUMMA_TEST_ASSERT_EQ(SummaDronFloat, v.as.list.items[12].type);
        SUMMA_TEST_ASSERT(v.as.list.items[12].as.floating == 1.0);
        SUMMA_TEST_ASSERT_EQ(SummaDronFloat, v.as.list.items[13].type);
        SUMMA_TEST_ASSERT(signbit(v.as.list.items[13].as.floating) != 0);
        SUMMA_TEST_ASSERT_EQ(SummaDronFloat, v.as.list.items[14].type);
        SUMMA_TEST_ASSERT(v.as.list.items[14].as.floating == 3.141592653589793);
        SUMMA_TEST_ASSERT_EQ(SummaDronFloat, v.as.list.items[15].type);

        SUMMA_TEST_ASSERT_EQ_STR("hello\n\r\t\"\\\x7f", v.as.list.items[16].as.slice.data);
        SUMMA_TEST_ASSERT_EQ(0u, v.as.list.items[17].as.slice.len);
        SUMMA_TEST_ASSERT_EQ(6u, v.as.list.items[18].as.slice.len);
        SUMMA_TEST_ASSERT_EQ((uint8_t)0xde, (uint8_t)v.as.list.items[18].as.slice.data[0]);
        SUMMA_TEST_ASSERT_EQ((uint8_t)0xff, (uint8_t)v.as.list.items[18].as.slice.data[5]);

        SUMMA_TEST_ASSERT_EQ(SummaDronSymbol, v.as.list.items[19].type);
        SUMMA_TEST_ASSERT_EQ_STR("foo", v.as.list.items[19].as.slice.data);
        SUMMA_TEST_ASSERT_EQ_STR("->", v.as.list.items[20].as.slice.data);
        SUMMA_TEST_ASSERT_EQ_STR("+", v.as.list.items[21].as.slice.data);
        SUMMA_TEST_ASSERT_EQ_STR("-", v.as.list.items[22].as.slice.data);

        SUMMA_TEST_ASSERT_EQ(SummaDronKeyword, v.as.list.items[23].type);
        SUMMA_TEST_ASSERT_EQ_STR("kw", v.as.list.items[23].as.slice.data);

        SUMMA_TEST_ASSERT_EQ(SummaDronRef, v.as.list.items[24].type);
        SUMMA_TEST_ASSERT_EQ_STR("player/1", v.as.list.items[24].as.slice.data);

        SUMMA_TEST_ASSERT_EQ(SummaDronTagged, v.as.list.items[25].type);
        SUMMA_TEST_ASSERT_EQ_STR("Vec2", v.as.list.items[25].as.tagged.tag);
        SUMMA_TEST_ASSERT_EQ(SummaDronList, v.as.list.items[25].as.tagged.inner->type);
        SUMMA_TEST_ASSERT_EQ(2u, v.as.list.items[25].as.tagged.inner->as.list.len);

        assert_text_and_binary_roundtrip(&v);
    }
}

void test_embedded_nul_strings_and_roundtrip(void) {
    const char raw[] = {'a', '\0', 'b', '\x01', 'c'};
    SCOPED_DRON(s, summa_dron_make_string_len(raw, sizeof(raw))) {
        SUMMA_TEST_ASSERT_EQ(SummaDronString, s.type);
        SUMMA_TEST_ASSERT_EQ(sizeof(raw), s.as.slice.len);
        SUMMA_TEST_ASSERT(memcmp(s.as.slice.data, raw, sizeof(raw)) == 0);
        assert_text_and_binary_roundtrip(&s);
    }

    SummaDronResult parsed = summa_dron_parse_cstr("\"x\\0y\\x00z\"");
    SUMMA_TEST_ASSERT(parsed.ok);
    SCOPED_DRON(pv, parsed.value) {
        SUMMA_TEST_ASSERT_EQ(5u, pv.as.slice.len);
        SUMMA_TEST_ASSERT_EQ('\0', pv.as.slice.data[1]);
        SUMMA_TEST_ASSERT_EQ('\0', pv.as.slice.data[3]);
        assert_text_and_binary_roundtrip(&pv);
    }
}

void test_maps_tags_refs_and_mutation(void) {
    SCOPED_DRON(root, summa_dron_make_map()) {
        SUMMA_TEST_ASSERT(summa_dron_map_set(&root, summa_dron_make_keyword("id"), summa_dron_make_ref("hero")));
        SUMMA_TEST_ASSERT(summa_dron_map_set(&root, summa_dron_make_keyword("hp"), summa_dron_make_int(50)));
        SUMMA_TEST_ASSERT(summa_dron_map_set(&root, summa_dron_make_keyword("hp"), summa_dron_make_int(100)));
        SUMMA_TEST_ASSERT(summa_dron_map_set(&root, summa_dron_make_string("label"), summa_dron_make_string("Ace")));

        SummaDron pos_list = summa_dron_make_list();
        SUMMA_TEST_ASSERT(summa_dron_list_push(&pos_list, summa_dron_make_float(1.0)));
        SUMMA_TEST_ASSERT(summa_dron_list_push(&pos_list, summa_dron_make_float(-2.5)));
        SummaDron pos_tagged = summa_dron_make_tagged("Vec2", pos_list);
        SUMMA_TEST_ASSERT(
            summa_dron_map_set(&root, summa_dron_make_keyword("pos"), summa_dron_make_tagged("World", pos_tagged)));

        SUMMA_TEST_ASSERT_EQ(4u, root.as.map.len);
        const SummaDron* hp = summa_dron_map_get_keyword(&root, "hp");
        SUMMA_TEST_ASSERT_NOT_NULL(hp);
        SUMMA_TEST_ASSERT_EQ(100, hp->as.integer);

        const SummaDron* lbl = summa_dron_map_get_string(&root, "label");
        SUMMA_TEST_ASSERT_NOT_NULL(lbl);
        SUMMA_TEST_ASSERT_EQ_STR("Ace", lbl->as.slice.data);

        const SummaDron* id = summa_dron_map_get_keyword(&root, "id");
        SUMMA_TEST_ASSERT_NOT_NULL(id);
        SUMMA_TEST_ASSERT_EQ(SummaDronRef, id->type);
        SUMMA_TEST_ASSERT_EQ_STR("hero", id->as.slice.data);

        assert_text_and_binary_roundtrip(&root);

        SCOPED_DRON(cloned, summa_dron_clone(&root)) {
            SUMMA_TEST_ASSERT(summa_dron_equals(&root, &cloned));
            SUMMA_TEST_ASSERT(summa_dron_map_set(&cloned, summa_dron_make_keyword("hp"), summa_dron_make_int(1)));
            SUMMA_TEST_ASSERT(!summa_dron_equals(&root, &cloned));
        }
    }

    /* Duplicate keys in parsed map resolve cleanly without leaking */
    SummaDronResult dup = summa_dron_parse_cstr("{:a \"first\" :a \"second\" :b 2}");
    SUMMA_TEST_ASSERT(dup.ok);
    SCOPED_DRON(dv, dup.value) {
        SUMMA_TEST_ASSERT_EQ(2u, dv.as.map.len);
        const SummaDron* a = summa_dron_map_get_keyword(&dv, "a");
        SUMMA_TEST_ASSERT_NOT_NULL(a);
        SUMMA_TEST_ASSERT_EQ_STR("second", a->as.slice.data);
    }
}

void test_binary_symbol_deduplication_and_zigzag(void) {
    /* Repeat the same tag, keywords, symbol, and ref many times to verify intern table deduplication */
    const char*     doc = "("
                          " ^Entity {:tag player :ref @ship :sym rocket :id 1}"
                          " ^Entity {:tag player :ref @ship :sym rocket :id 2}"
                          " ^Entity {:tag player :ref @ship :sym rocket :id 3}"
                          " ^Entity {:tag player :ref @ship :sym rocket :id -9223372036854775808}"
                          " ^Entity {:tag player :ref @ship :sym rocket :id 9223372036854775807}"
                          ")";
    SummaDronResult res = summa_dron_parse_cstr(doc);
    SUMMA_TEST_ASSERT(res.ok);
    SCOPED_DRON(val, res.value) {
        assert_text_and_binary_roundtrip(&val);

        SummaDronBytesResult bin = summa_dron_encode_binary(&val);
        SUMMA_TEST_ASSERT(bin.ok);
        SCOPED_BUF(buf, bin.buffer) {
            const uint32_t sym_count = (uint32_t)buf.data[8] | ((uint32_t)buf.data[9] << 8) |
                                       ((uint32_t)buf.data[10] << 16) | ((uint32_t)buf.data[11] << 24);
            /* Unique interned names: Entity, tag, player, ref, ship, sym, rocket, id = 8 */
            SUMMA_TEST_ASSERT_EQ(8u, sym_count);
            SUMMA_TEST_ASSERT(buf.len < strlen(doc));
        }
    }
}

void test_parse_errors_and_line_tracking(void) {
    const struct {
        const char*        input;
        SummaDronErrorCode expected;
    } cases[] = {
        {"", SummaDronErrUnexpectedEof},
        {"   ; only comment\n", SummaDronErrUnexpectedEof},
        {"\"unterminated", SummaDronErrUnexpectedEof},
        {"\"bad\\q\"", SummaDronErrSyntax},
        {"\"bad\\x1\"", SummaDronErrSyntax},
        {"\"bad\\xzz\"", SummaDronErrSyntax},
        {"\"raw\nnewline\"", SummaDronErrSyntax},
        {"#z", SummaDronErrSyntax},
        {"#t1", SummaDronErrSyntax},
        {"#x\"abc\"", SummaDronErrSyntax},
        {"#x\"zz\"", SummaDronErrSyntax},
        {"#x\"aa", SummaDronErrUnexpectedEof},
        {"(", SummaDronErrUnexpectedEof},
        {"(1 2", SummaDronErrUnexpectedEof},
        {"{", SummaDronErrUnexpectedEof},
        {"{:a}", SummaDronErrSyntax},
        {"{:a 1 :b}", SummaDronErrSyntax},
        {")", SummaDronErrSyntax},
        {"}", SummaDronErrSyntax},
        {":", SummaDronErrSyntax},
        {"@", SummaDronErrSyntax},
        {"^", SummaDronErrSyntax},
        {"^Tag", SummaDronErrUnexpectedEof},
        {"123abc", SummaDronErrSyntax},
        {"12.", SummaDronErrSyntax},
        {"1e", SummaDronErrSyntax},
        {"0x", SummaDronErrSyntax},
        {"9223372036854775808", SummaDronErrOverflow},
        {"-9223372036854775809", SummaDronErrOverflow},
        {"1e500", SummaDronErrOverflow},
        {"1 2", SummaDronErrTrailingInput},
        {"{:a 1} extra", SummaDronErrTrailingInput},
    };

    for (size_t i = 0u; i < sizeof(cases) / sizeof(cases[0]); i++) {
        SummaDronResult r = summa_dron_parse_cstr(cases[i].input);
        SUMMA_TEST_ASSERT(!r.ok);
        SUMMA_TEST_ASSERT_EQ(cases[i].expected, r.error.code);
        summa_dron_free(&r.value);
    }

    SummaDronResult multiline = summa_dron_parse_cstr("(\n  1\n  :bad-odd\n{:x})");
    SUMMA_TEST_ASSERT(!multiline.ok);
    SUMMA_TEST_ASSERT_EQ(4u, multiline.error.line);
    summa_dron_free(&multiline.value);
}

void test_depth_limits_text_and_binary(void) {
    /* 140 nested lists exceeds SUMMA_DRON_MAX_DEPTH (128) */
    char text[300];
    for (int i = 0; i < 140; i++) {
        text[i] = '(';
    }
    text[140] = '1';
    for (int i = 0; i < 140; i++) {
        text[141 + i] = ')';
    }
    text[281] = '\0';

    SummaDronResult tr = summa_dron_parse_cstr(text);
    SUMMA_TEST_ASSERT(!tr.ok);
    SUMMA_TEST_ASSERT_EQ(SummaDronErrDepthExceeded, tr.error.code);
    summa_dron_free(&tr.value);

    /* Construct binary payload with 140 nested single-element lists + nil */
    uint8_t bin[12 + 140 * 2 + 1];
    memset(bin, 0, sizeof(bin));
    memcpy(bin, "DRON", 4u);
    bin[4] = 1u;
    for (int i = 0; i < 140; i++) {
        bin[12 + i * 2]     = 0x0Au; /* LIST */
        bin[12 + i * 2 + 1] = 0x01u; /* count = 1 */
    }
    bin[sizeof(bin) - 1] = 0x00u; /* NIL */

    SummaDronResult br = summa_dron_decode_binary(bin, sizeof(bin));
    SUMMA_TEST_ASSERT(!br.ok);
    SUMMA_TEST_ASSERT_EQ(SummaDronErrDepthExceeded, br.error.code);
    summa_dron_free(&br.value);
}

void test_corrupt_and_truncated_binary(void) {
    SummaDronResult src = summa_dron_parse_cstr(
        "^Scene {:title \"A\" :bytes #x\"010203\" :refs (@a @b) :n -77 :f 2.5 :flag #t :empty nil}");
    SUMMA_TEST_ASSERT(src.ok);
    SCOPED_DRON(val, src.value) {
        SummaDronBytesResult enc = summa_dron_encode_binary(&val);
        SUMMA_TEST_ASSERT(enc.ok);
        SCOPED_BUF(buf, enc.buffer) {
            /* Every strict prefix length 0..len-1 must fail cleanly without leaks */
            for (size_t cut = 0u; cut < buf.len; cut++) {
                SummaDronResult dec = summa_dron_decode_binary(buf.data, cut);
                SUMMA_TEST_ASSERT(!dec.ok);
                summa_dron_free(&dec.value);
            }

            /* Trailing byte after valid payload must fail */
            uint8_t* with_tail = (uint8_t*)malloc(buf.len + 1u);
            SUMMA_TEST_ASSERT_NOT_NULL(with_tail);
            memcpy(with_tail, buf.data, buf.len);
            with_tail[buf.len]       = 0x00u;
            SummaDronResult tail_res = summa_dron_decode_binary(with_tail, buf.len + 1u);
            SUMMA_TEST_ASSERT(!tail_res.ok);
            SUMMA_TEST_ASSERT_EQ(SummaDronErrTrailingInput, tail_res.error.code);
            free(with_tail);
        }
    }

    /* Bad magic */
    uint8_t bad_magic[13] = {'N', 'O', 'P', 'E', 1, 0, 0, 0, 0, 0, 0, 0, 0};
    SUMMA_TEST_ASSERT_EQ(SummaDronErrInvalidFormat, summa_dron_decode_binary(bad_magic, sizeof(bad_magic)).error.code);

    /* Bad version */
    uint8_t bad_ver[13] = {'D', 'R', 'O', 'N', 2, 0, 0, 0, 0, 0, 0, 0, 0};
    SUMMA_TEST_ASSERT_EQ(SummaDronErrInvalidFormat, summa_dron_decode_binary(bad_ver, sizeof(bad_ver)).error.code);

    /* Non-zero flags */
    uint8_t bad_flags[13] = {'D', 'R', 'O', 'N', 1, 1, 0, 0, 0, 0, 0, 0, 0};
    SUMMA_TEST_ASSERT_EQ(SummaDronErrInvalidFormat, summa_dron_decode_binary(bad_flags, sizeof(bad_flags)).error.code);

    /* Bad opcode */
    uint8_t bad_op[13] = {'D', 'R', 'O', 'N', 1, 0, 0, 0, 0, 0, 0, 0, 0x7Fu};
    SUMMA_TEST_ASSERT_EQ(SummaDronErrInvalidFormat, summa_dron_decode_binary(bad_op, sizeof(bad_op)).error.code);

    /* Out-of-range symbol index */
    uint8_t bad_sym[14] = {'D', 'R', 'O', 'N', 1, 0, 0, 0, 0, 0, 0, 0, 0x07u, 0x00u};
    SUMMA_TEST_ASSERT_EQ(SummaDronErrInvalidFormat, summa_dron_decode_binary(bad_sym, sizeof(bad_sym)).error.code);

    /* Forged huge sym_count */
    uint8_t huge_syms[13] = {'D', 'R', 'O', 'N', 1, 0, 0, 0, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0x00u};
    SUMMA_TEST_ASSERT_EQ(SummaDronErrUnexpectedEof, summa_dron_decode_binary(huge_syms, sizeof(huge_syms)).error.code);

    /* Overlong ULEB128 */
    uint8_t bad_uleb[24] = {'D',   'R',   'O',   'N',   1,     0,     0,     0,     0,     0,     0,     0,
                            0x03u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x02u, 0x00u};
    SUMMA_TEST_ASSERT_EQ(SummaDronErrOverflow, summa_dron_decode_binary(bad_uleb, sizeof(bad_uleb)).error.code);

    /* Non-finite float rejected on format and encode */
    SummaDron nanv = summa_dron_make_float(NAN);
    SUMMA_TEST_ASSERT(!summa_dron_format_text(&nanv, false).ok);
    SUMMA_TEST_ASSERT(!summa_dron_encode_binary(&nanv).ok);
}

/* The bytes of `path`, NUL-terminated. */
static SummaDronBuffer slurp(const char* const path) {
    FILE* const f = fopen(path, "rb");
    SUMMA_TEST_ASSERT(f != nullptr);
    if (!f) {
        return (SummaDronBuffer){};
    }
    uint8_t* const data = calloc(1u, 4096u);
    const size_t   len  = fread(data, 1u, 4095u, f);
    fclose(f);
    return (SummaDronBuffer){.data = data, .len = len};
}

static void spit(const char* const path, const void* const data, const size_t len) {
    FILE* const f = fopen(path, "wb");
    SUMMA_TEST_ASSERT(f != nullptr);
    if (f) {
        SUMMA_TEST_ASSERT_EQ(len, fwrite(data, 1u, len, f));
        fclose(f);
    }
}

static void tmp_path(char* const out, const size_t cap, const char* const name) {
    const char* const dir = getenv("TEST_TMPDIR");
    snprintf(out, cap, "%s/%s", dir ? dir : "/tmp", name);
}

static const char CANONICAL[] = "^Scene {\n"
                                "  :title \"Sector 1\"\n"
                                "  :gravity 0.1\n"
                                "  :none nil\n"
                                "  :raw #x\"00ff\"\n"
                                "  :rows (\"#..#\" \"....\")\n"
                                "  :hero @hero/1\n"
                                "}\n";

void test_files_detect_format_and_round_trip(void) {
    char text_path[512];
    char bin_path[512];
    char back_path[512];
    tmp_path(text_path, sizeof(text_path), "c_a.dron");
    tmp_path(bin_path, sizeof(bin_path), "c_a.dronb");
    tmp_path(back_path, sizeof(back_path), "c_b.dron");

    spit(text_path, CANONICAL, strlen(CANONICAL));
    SummaDronError err = {};
    SCOPED_DRON(v, summa_dron_read_file(text_path).value) {
        SUMMA_TEST_ASSERT(summa_dron_write_file(bin_path, &v, &err));
    }
    SCOPED_DRON(v, summa_dron_read_file(bin_path).value) {
        SUMMA_TEST_ASSERT(summa_dron_write_file(back_path, &v, &err));
    }
    SCOPED_BUF(bin, slurp(bin_path))
    SCOPED_BUF(back, slurp(back_path)) {
        SUMMA_TEST_ASSERT(memcmp(bin.data, "DRON\x01", 5u) == 0);
        SUMMA_TEST_ASSERT_EQ_STR(CANONICAL, (const char*)back.data);
        /* The name does not decide how a file is read. */
        spit(text_path, bin.data, bin.len);
        const SummaDronResult misnamed = summa_dron_read_file(text_path);
        SUMMA_TEST_ASSERT(misnamed.ok);
        SCOPED_DRON(v, misnamed.value) {
            SUMMA_TEST_ASSERT_EQ(SummaDronTagged, v.type);
        }
    }

    /* Text whose root is a symbol that starts like the binary magic. */
    static const char* const SYMBOLS[] = {"DRON", "DRONE", "DRON\n", "DRON ; note"};
    for (size_t i = 0u; i < sizeof(SYMBOLS) / sizeof(SYMBOLS[0]); i++) {
        const SummaDronResult r = summa_dron_parse_any((const uint8_t*)SYMBOLS[i], strlen(SYMBOLS[i]));
        SUMMA_TEST_ASSERT(r.ok);
        SCOPED_DRON(v, r.value) {
            SUMMA_TEST_ASSERT_EQ(SummaDronSymbol, v.type);
        }
    }
    SUMMA_TEST_ASSERT_EQ(SummaDronErrInvalidFormat,
                         summa_dron_parse_any((const uint8_t*)"DRON\x02\0\0\0\0\0\0\0\0", 13u).error.code);

    spit(text_path, "{:a 1\n :b", 9u);
    const SummaDronResult bad = summa_dron_read_file(text_path);
    SUMMA_TEST_ASSERT(!bad.ok);
    char msg[192];
    summa_dron_error_describe(&bad.error, msg, sizeof(msg));
    SUMMA_TEST_ASSERT_EQ_STR("line 1, column 1: unterminated map '{'", msg);
    SUMMA_TEST_ASSERT_EQ(SummaDronErrIo, summa_dron_read_file("/no/such/file.dron").error.code);
}

void test_failed_write_keeps_old_file(void) {
    char path[512];
    char dir_path[512];
    char leftover[600];
    tmp_path(path, sizeof(path), "c_keep.dron");
    spit(path, "42\n", 3u);

    SummaDronError err = {};
    SCOPED_DRON(bad_name, summa_dron_make_symbol("two words")) {
        SUMMA_TEST_ASSERT(!summa_dron_write_file(path, &bad_name, &err));
        SUMMA_TEST_ASSERT_EQ(SummaDronErrInvalidFormat, err.code);
    }
    const SummaDron nan_value = summa_dron_make_float(NAN);
    SUMMA_TEST_ASSERT(!summa_dron_write_file(path, &nan_value, &err));
    SCOPED_BUF(kept, slurp(path)) {
        SUMMA_TEST_ASSERT_EQ_STR("42\n", (const char*)kept.data);
    }

    const SummaDron one = summa_dron_make_int(1);
    SUMMA_TEST_ASSERT(!summa_dron_write_file("x.txt", &one, &err));
    SUMMA_TEST_ASSERT_EQ(SummaDronErrInvalidArg, err.code);

    /* The final move fails when the target is a directory; the temporary file must go too. */
    tmp_path(dir_path, sizeof(dir_path), "c_dir.dron");
    mkdir(dir_path, 0755);
    SUMMA_TEST_ASSERT(!summa_dron_write_file(dir_path, &one, &err));
    SUMMA_TEST_ASSERT_EQ(SummaDronErrIo, err.code);
    snprintf(leftover, sizeof(leftover), "%s.0.tmp", dir_path);
    FILE* const f = fopen(leftover, "rb");
    SUMMA_TEST_ASSERT(f == nullptr);
    if (f) {
        fclose(f);
    }

    /* A temporary file left by a crash does not block the next save. */
    snprintf(leftover, sizeof(leftover), "%s.0.tmp", path);
    spit(leftover, "junk", 4u);
    SUMMA_TEST_ASSERT(summa_dron_write_file(path, &one, &err));
    SCOPED_BUF(replaced, slurp(path)) {
        SUMMA_TEST_ASSERT_EQ_STR("1\n", (const char*)replaced.data);
    }
    remove(leftover);
}

int main(int argc, char** argv) {
    summa_test_begin("dron", argc, argv);
    SUMMA_TEST_RUN(test_scalars_and_edges);
    SUMMA_TEST_RUN(test_embedded_nul_strings_and_roundtrip);
    SUMMA_TEST_RUN(test_maps_tags_refs_and_mutation);
    SUMMA_TEST_RUN(test_binary_symbol_deduplication_and_zigzag);
    SUMMA_TEST_RUN(test_parse_errors_and_line_tracking);
    SUMMA_TEST_RUN(test_depth_limits_text_and_binary);
    SUMMA_TEST_RUN(test_corrupt_and_truncated_binary);
    SUMMA_TEST_RUN(test_files_detect_format_and_round_trip);
    SUMMA_TEST_RUN(test_failed_write_keeps_old_file);
    return summa_test_end();
}
