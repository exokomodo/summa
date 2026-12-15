#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#define SUMMA_JSON_IMPLEMENTATION
#include <summa/json/json.h>
#include <summa/json/json.h> /* verify include guard */

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static void free_json(SummaJsonValue v) {
    summa_json_free(&v);
}

static void free_json_str(SummaJsonStringResult s) {
    summa_json_free_string(&s);
}

#define SCOPED_JSON(var, init) SUMMA_TEST_SCOPED_VALUE(SummaJsonValue, var, init, free_json)
#define SCOPED_JSON_STR(var, init) SUMMA_TEST_SCOPED_VALUE(SummaJsonStringResult, var, init, free_json_str)

static void assert_roundtrip(const SummaJsonValue* const expected) {
    SCOPED_JSON_STR(compact, summa_json_stringify(expected, false)) {
        SUMMA_TEST_ASSERT(compact.ok);
        SUMMA_TEST_ASSERT_NOT_NULL(compact.data);
        SUMMA_TEST_ASSERT_EQ(strlen(compact.data), compact.len);

        SCOPED_JSON(reparsed_wrapper, summa_json_null()) {
            SummaJsonResult res = summa_json_parse(compact.data, compact.len);
            SUMMA_TEST_ASSERT(res.ok);
            reparsed_wrapper = res.value;
            SUMMA_TEST_ASSERT(summa_json_equals(expected, &reparsed_wrapper));
        }
    }

    SCOPED_JSON_STR(pretty, summa_json_stringify(expected, true)) {
        SUMMA_TEST_ASSERT(pretty.ok);
        SUMMA_TEST_ASSERT_NOT_NULL(pretty.data);
        SUMMA_TEST_ASSERT_EQ(strlen(pretty.data), pretty.len);

        SCOPED_JSON(reparsed_wrapper, summa_json_null()) {
            SummaJsonResult res = summa_json_parse(pretty.data, pretty.len);
            SUMMA_TEST_ASSERT(res.ok);
            reparsed_wrapper = res.value;
            SUMMA_TEST_ASSERT(summa_json_equals(expected, &reparsed_wrapper));
        }
    }
}

void test_primitives_and_numbers(void) {
    SummaJsonResult r_null = summa_json_parse_cstr("null");
    SCOPED_JSON(v_null, r_null.value) {
        SUMMA_TEST_ASSERT(r_null.ok);
        SUMMA_TEST_ASSERT_EQ(SUMMA_JSON_NULL, v_null.type);
        assert_roundtrip(&v_null);
    }

    SummaJsonResult r_true = summa_json_parse_cstr("true");
    SCOPED_JSON(v_true, r_true.value) {
        SUMMA_TEST_ASSERT(r_true.ok);
        SUMMA_TEST_ASSERT_EQ(SUMMA_JSON_BOOL, v_true.type);
        SUMMA_TEST_ASSERT(v_true.as.boolean);
        assert_roundtrip(&v_true);
    }

    SummaJsonResult r_false = summa_json_parse_cstr("false");
    SCOPED_JSON(v_false, r_false.value) {
        SUMMA_TEST_ASSERT(r_false.ok);
        SUMMA_TEST_ASSERT_EQ(SUMMA_JSON_BOOL, v_false.type);
        SUMMA_TEST_ASSERT(!v_false.as.boolean);
        assert_roundtrip(&v_false);
    }

    SummaJsonResult r_ws = summa_json_parse_cstr(" \t\r\n 42 \r\n\t ");
    SCOPED_JSON(v_ws, r_ws.value) {
        SUMMA_TEST_ASSERT(r_ws.ok);
        SUMMA_TEST_ASSERT_EQ(SUMMA_JSON_NUMBER, v_ws.type);
        SUMMA_TEST_ASSERT(v_ws.as.number == 42.0);
    }

    const struct {
        const char* input;
        double      expected;
        bool        check_neg_zero;
    } num_cases[] = {
        {"0", 0.0, false},
        {"-0", -0.0, true},
        {"42", 42.0, false},
        {"-42", -42.0, false},
        {"0.25", 0.25, false},
        {"1e+10", 1e+10, false},
        {"1E-10", 1E-10, false},
        {"3.141592653589793", 3.141592653589793, false},
        {"1e-400", 0.0, false},
    };

    for (size_t i = 0u; i < sizeof(num_cases) / sizeof(num_cases[0]); i++) {
        SummaJsonResult r = summa_json_parse_cstr(num_cases[i].input);
        SCOPED_JSON(v, r.value) {
            SUMMA_TEST_ASSERT(r.ok);
            SUMMA_TEST_ASSERT_EQ(SUMMA_JSON_NUMBER, v.type);
            SUMMA_TEST_ASSERT(v.as.number == num_cases[i].expected);
            if (num_cases[i].check_neg_zero) {
                SUMMA_TEST_ASSERT(signbit(v.as.number) != 0);
            }
            assert_roundtrip(&v);
        }
    }

    SummaJsonResult r_empty_arr = summa_json_parse_cstr(" [ ] ");
    SCOPED_JSON(v_empty_arr, r_empty_arr.value) {
        SUMMA_TEST_ASSERT(r_empty_arr.ok);
        SUMMA_TEST_ASSERT_EQ(SUMMA_JSON_ARRAY, v_empty_arr.type);
        SUMMA_TEST_ASSERT_EQ(0u, summa_json_array_len(&v_empty_arr));
        assert_roundtrip(&v_empty_arr);
    }

    SummaJsonResult r_empty_obj = summa_json_parse_cstr(" { } ");
    SCOPED_JSON(v_empty_obj, r_empty_obj.value) {
        SUMMA_TEST_ASSERT(r_empty_obj.ok);
        SUMMA_TEST_ASSERT_EQ(SUMMA_JSON_OBJECT, v_empty_obj.type);
        SUMMA_TEST_ASSERT_EQ(0u, summa_json_object_len(&v_empty_obj));
        assert_roundtrip(&v_empty_obj);
    }
}

void test_strings_escapes_and_surrogates(void) {
    /* All RFC 8259 simple escapes */
    SummaJsonResult r_esc = summa_json_parse_cstr("\"\\\"\\\\\\/\\b\\f\\n\\r\\t\\u0041\"");
    SCOPED_JSON(v_esc, r_esc.value) {
        SUMMA_TEST_ASSERT(r_esc.ok);
        SUMMA_TEST_ASSERT_EQ(SUMMA_JSON_STRING, v_esc.type);
        SUMMA_TEST_ASSERT_EQ(9u, v_esc.as.string.len);
        SUMMA_TEST_ASSERT_EQ_STR("\"\\/\b\f\n\r\tA", v_esc.as.string.data);
        assert_roundtrip(&v_esc);
    }

    /* Embedded NUL via \u0000 */
    SummaJsonResult r_nul = summa_json_parse_cstr("\"a\\u0000b\"");
    SCOPED_JSON(v_nul, r_nul.value) {
        SUMMA_TEST_ASSERT(r_nul.ok);
        SUMMA_TEST_ASSERT_EQ(SUMMA_JSON_STRING, v_nul.type);
        SUMMA_TEST_ASSERT_EQ(3u, v_nul.as.string.len);
        SUMMA_TEST_ASSERT_EQ('a', v_nul.as.string.data[0]);
        SUMMA_TEST_ASSERT_EQ('\0', v_nul.as.string.data[1]);
        SUMMA_TEST_ASSERT_EQ('b', v_nul.as.string.data[2]);
        SUMMA_TEST_ASSERT_EQ('\0', v_nul.as.string.data[3]);

        SCOPED_JSON_STR(s, summa_json_stringify(&v_nul, false)) {
            SUMMA_TEST_ASSERT(s.ok);
            SUMMA_TEST_ASSERT_EQ_STR("\"a\\u0000b\"", s.data);
        }
    }

    /* Control characters 0x00..0x1F serialized as \u00XX or short escapes */
    const char ctrl[] = {'\x01', '\b', '\f', '\n', '\r', '\t', '\x1f'};
    SCOPED_JSON(v_ctrl, summa_json_string_n(ctrl, sizeof(ctrl))) {
        SCOPED_JSON_STR(s, summa_json_stringify(&v_ctrl, false)) {
            SUMMA_TEST_ASSERT(s.ok);
            SUMMA_TEST_ASSERT_EQ_STR("\"\\u0001\\b\\f\\n\\r\\t\\u001f\"", s.data);

            SummaJsonResult rep = summa_json_parse(s.data, s.len);
            SCOPED_JSON(v_rep, rep.value) {
                SUMMA_TEST_ASSERT(rep.ok);
                SUMMA_TEST_ASSERT(summa_json_equals(&v_ctrl, &v_rep));
            }
        }
    }

    /* 2-byte and 3-byte BMP \uXXXX escapes */
    SummaJsonResult r_bmp = summa_json_parse_cstr("\"\\u00E9\\u4e2d\"");
    SCOPED_JSON(v_bmp, r_bmp.value) {
        SUMMA_TEST_ASSERT(r_bmp.ok);
        SUMMA_TEST_ASSERT_EQ(5u, v_bmp.as.string.len);
        const uint8_t expected_bmp[] = {0xC3u, 0xA9u, 0xE4u, 0xB8u, 0xADu};
        SUMMA_TEST_ASSERT(memcmp(v_bmp.as.string.data, expected_bmp, sizeof(expected_bmp)) == 0);
        assert_roundtrip(&v_bmp);
    }

    /* UTF-16 surrogate pairs -> 4-byte UTF-8 */
    SummaJsonResult r_sur = summa_json_parse_cstr("\"\\uD83D\\uDE00|\\uD834\\uDD1E|\\uD800\\uDC00|\\uDBFF\\uDFFF\"");
    SCOPED_JSON(v_sur, r_sur.value) {
        SUMMA_TEST_ASSERT(r_sur.ok);
        const uint8_t expected_utf8[] = {
            0xF0u,
            0x9Fu,
            0x98u,
            0x80u,
            '|', /* U+1F600 */
            0xF0u,
            0x9Du,
            0x84u,
            0x9Eu,
            '|', /* U+1D11E */
            0xF0u,
            0x90u,
            0x80u,
            0x80u,
            '|', /* U+10000 */
            0xF4u,
            0x8Fu,
            0xBFu,
            0xBFu /* U+10FFFF */
        };
        SUMMA_TEST_ASSERT_EQ(sizeof(expected_utf8), v_sur.as.string.len);
        SUMMA_TEST_ASSERT(memcmp(v_sur.as.string.data, expected_utf8, sizeof(expected_utf8)) == 0);
        assert_roundtrip(&v_sur);
    }

    /* Raw UTF-8 literal pass-through */
    const char      raw_utf8[] = "\"caf\xc3\xa9 \xf0\x9f\x98\x80\"";
    SummaJsonResult r_raw      = summa_json_parse_cstr(raw_utf8);
    SCOPED_JSON(v_raw, r_raw.value) {
        SUMMA_TEST_ASSERT(r_raw.ok);
        SUMMA_TEST_ASSERT_EQ_STR("caf\xc3\xa9 \xf0\x9f\x98\x80", v_raw.as.string.data);
        assert_roundtrip(&v_raw);
    }
}

void test_nested_roundtrip_and_formatting(void) {
    const char* doc = "{\n"
                      "  \"title\": \"Summa\",\n"
                      "  \"version\": 23,\n"
                      "  \"flags\": [true, false, null],\n"
                      "  \"nested\": {\n"
                      "    \"empty_arr\": [],\n"
                      "    \"empty_obj\": {},\n"
                      "    \"emoji\": \"\\uD83D\\uDE00\"\n"
                      "  }\n"
                      "}";

    SummaJsonResult res = summa_json_parse_cstr(doc);
    SCOPED_JSON(val, res.value) {
        SUMMA_TEST_ASSERT(res.ok);

        const char* expected_compact =
            "{\"title\":\"Summa\",\"version\":23,\"flags\":[true,false,null],"
            "\"nested\":{\"empty_arr\":[],\"empty_obj\":{},\"emoji\":\"\xf0\x9f\x98\x80\"}}";
        SCOPED_JSON_STR(compact, summa_json_stringify(&val, false)) {
            SUMMA_TEST_ASSERT(compact.ok);
            SUMMA_TEST_ASSERT_EQ_STR(expected_compact, compact.data);
        }

        const char* expected_pretty = "{\n"
                                      "  \"title\": \"Summa\",\n"
                                      "  \"version\": 23,\n"
                                      "  \"flags\": [\n"
                                      "    true,\n"
                                      "    false,\n"
                                      "    null\n"
                                      "  ],\n"
                                      "  \"nested\": {\n"
                                      "    \"empty_arr\": [],\n"
                                      "    \"empty_obj\": {},\n"
                                      "    \"emoji\": \"\xf0\x9f\x98\x80\"\n"
                                      "  }\n"
                                      "}";
        SCOPED_JSON_STR(pretty, summa_json_stringify(&val, true)) {
            SUMMA_TEST_ASSERT(pretty.ok);
            SUMMA_TEST_ASSERT_EQ_STR(expected_pretty, pretty.data);
        }

        assert_roundtrip(&val);
    }

    /* Duplicate keys in parsed object update in place cleanly without leaking */
    SummaJsonResult dup = summa_json_parse_cstr("{\"k\":\"first\",\"other\":1,\"k\":\"second\"}");
    SCOPED_JSON(dv, dup.value) {
        SUMMA_TEST_ASSERT(dup.ok);
        SUMMA_TEST_ASSERT_EQ(2u, summa_json_object_len(&dv));
        const SummaJsonValue* k = summa_json_object_get(&dv, "k");
        SUMMA_TEST_ASSERT_NOT_NULL(k);
        SUMMA_TEST_ASSERT_EQ(SUMMA_JSON_STRING, k->type);
        SUMMA_TEST_ASSERT_EQ_STR("second", k->as.string.data);
    }
}

void test_dom_mutation_clone_and_equals(void) {
    SCOPED_JSON(obj, summa_json_object()) {
        SUMMA_TEST_ASSERT(summa_json_object_set(&obj, "name", summa_json_string("alpha")));
        SUMMA_TEST_ASSERT(summa_json_object_set(&obj, "count", summa_json_number(1.0)));
        SUMMA_TEST_ASSERT(summa_json_object_set(&obj, "count", summa_json_number(2.0)));
        SUMMA_TEST_ASSERT(summa_json_object_set(&obj, "drop_me", summa_json_bool(true)));

        SummaJsonValue arr = summa_json_array();
        SUMMA_TEST_ASSERT(summa_json_array_push(&arr, summa_json_number(10.0)));
        SUMMA_TEST_ASSERT(summa_json_array_push(&arr, summa_json_string("twenty")));
        SUMMA_TEST_ASSERT(summa_json_object_set(&obj, "items", arr));

        SUMMA_TEST_ASSERT_EQ(4u, summa_json_object_len(&obj));
        SUMMA_TEST_ASSERT(summa_json_object_has(&obj, "name"));
        SUMMA_TEST_ASSERT(!summa_json_object_has(&obj, "missing"));

        /* Indexed access */
        size_t      klen = 0u;
        const char* k0   = summa_json_object_key_at(&obj, 0u, &klen);
        SUMMA_TEST_ASSERT_NOT_NULL(k0);
        SUMMA_TEST_ASSERT_EQ(4u, klen);
        SUMMA_TEST_ASSERT_EQ_STR("name", k0);
        SUMMA_TEST_ASSERT_NOT_NULL(summa_json_object_key_at(&obj, 1u, nullptr));
        SUMMA_TEST_ASSERT_NULL(summa_json_object_key_at(&obj, 99u, &klen));
        SUMMA_TEST_ASSERT_EQ(0u, klen);

        const SummaJsonValue* v1 = summa_json_object_value_at(&obj, 1u);
        SUMMA_TEST_ASSERT_NOT_NULL(v1);
        SUMMA_TEST_ASSERT_EQ(SUMMA_JSON_NUMBER, v1->type);
        SUMMA_TEST_ASSERT(v1->as.number == 2.0);
        SUMMA_TEST_ASSERT_NULL(summa_json_object_value_at(&obj, 99u));

        /* Array mutation through get_mut */
        SummaJsonValue* items_mut = summa_json_object_get_mut(&obj, "items");
        SUMMA_TEST_ASSERT_NOT_NULL(items_mut);
        SUMMA_TEST_ASSERT_EQ(2u, summa_json_array_len(items_mut));
        SummaJsonValue* elem0 = summa_json_array_get_mut(items_mut, 0u);
        SUMMA_TEST_ASSERT_NOT_NULL(elem0);
        elem0->as.number = 99.0;
        SUMMA_TEST_ASSERT(summa_json_array_get(items_mut, 0u)->as.number == 99.0);
        SUMMA_TEST_ASSERT_NULL(summa_json_array_get(items_mut, 5u));
        SUMMA_TEST_ASSERT_NULL(summa_json_array_get_mut(items_mut, 5u));

        /* Remove entry and check order preserved */
        SUMMA_TEST_ASSERT(summa_json_object_remove(&obj, "drop_me"));
        SUMMA_TEST_ASSERT(!summa_json_object_remove(&obj, "drop_me"));
        SUMMA_TEST_ASSERT_EQ(3u, summa_json_object_len(&obj));
        SUMMA_TEST_ASSERT_EQ_STR("items", summa_json_object_key_at(&obj, 2u, nullptr));

        /* Binary-safe key with embedded NUL */
        const char bin_key[] = {'k', '\0', '1'};
        SUMMA_TEST_ASSERT(summa_json_object_set_n(&obj, bin_key, sizeof(bin_key), summa_json_null()));
        const SummaJsonValue* bin_val = summa_json_object_get_n(&obj, bin_key, sizeof(bin_key));
        SUMMA_TEST_ASSERT_NOT_NULL(bin_val);
        SUMMA_TEST_ASSERT_EQ(SUMMA_JSON_NULL, bin_val->type);
        SUMMA_TEST_ASSERT(summa_json_object_remove_n(&obj, bin_key, sizeof(bin_key)));

        /* Deep clone & independence */
        bool clone_ok = false;
        SCOPED_JSON(cloned, summa_json_clone(&obj, &clone_ok)) {
            SUMMA_TEST_ASSERT(clone_ok);
            SUMMA_TEST_ASSERT(summa_json_equals(&obj, &cloned));

            SUMMA_TEST_ASSERT(summa_json_object_set(&cloned, "count", summa_json_number(777.0)));
            SUMMA_TEST_ASSERT(!summa_json_equals(&obj, &cloned));
            SUMMA_TEST_ASSERT(summa_json_object_get(&obj, "count")->as.number == 2.0);
        }
    }

    /* Clone nullptr fails cleanly */
    bool           null_clone_ok = true;
    SummaJsonValue null_clone    = summa_json_clone(nullptr, &null_clone_ok);
    SCOPED_JSON(nc, null_clone) {
        SUMMA_TEST_ASSERT(!null_clone_ok);
        SUMMA_TEST_ASSERT_EQ(SUMMA_JSON_NULL, nc.type);
    }

    /* Order-independent object equality and -0.0 == 0.0 */
    SummaJsonResult ra = summa_json_parse_cstr("{\"a\":1,\"b\":[true,-0]}");
    SummaJsonResult rb = summa_json_parse_cstr("{\"b\":[true,0],\"a\":1}");
    SCOPED_JSON(va, ra.value)
    SCOPED_JSON(vb, rb.value) {
        SUMMA_TEST_ASSERT(ra.ok && rb.ok);
        SUMMA_TEST_ASSERT(summa_json_equals(&va, &vb));
    }

    /* Order-sensitive array inequality */
    SummaJsonResult rc = summa_json_parse_cstr("[1,2]");
    SummaJsonResult rd = summa_json_parse_cstr("[2,1]");
    SCOPED_JSON(vc, rc.value)
    SCOPED_JSON(vd, rd.value) {
        SUMMA_TEST_ASSERT(rc.ok && rd.ok);
        SUMMA_TEST_ASSERT(!summa_json_equals(&vc, &vd));
    }

    /* nullptr string constructor produces empty string */
    SCOPED_JSON(empty_s, summa_json_string(nullptr)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_JSON_STRING, empty_s.type);
        SUMMA_TEST_ASSERT_EQ(0u, empty_s.as.string.len);
        SUMMA_TEST_ASSERT_EQ_STR("", empty_s.as.string.data);
    }
}

void test_parse_options_depth_and_trailing(void) {
    /* Default max_depth = 256: 256 nested arrays succeeds, 257 fails */
    char ok_depth[256 * 2 + 4];
    for (size_t i = 0u; i < 256u; i++) {
        ok_depth[i]        = '[';
        ok_depth[256u + i] = ']';
    }
    ok_depth[512] = '\0';

    SummaJsonResult r_ok = summa_json_parse_cstr(ok_depth);
    SCOPED_JSON(v_ok, r_ok.value) {
        SUMMA_TEST_ASSERT(r_ok.ok);
    }

    char bad_depth[257 * 2 + 4];
    for (size_t i = 0u; i < 257u; i++) {
        bad_depth[i]        = '[';
        bad_depth[257u + i] = ']';
    }
    bad_depth[514] = '\0';

    SummaJsonResult r_bad = summa_json_parse_cstr(bad_depth);
    SCOPED_JSON(v_bad, r_bad.value) {
        SUMMA_TEST_ASSERT(!r_bad.ok);
        SUMMA_TEST_ASSERT_EQ(256u, r_bad.error.offset);
        SUMMA_TEST_ASSERT_EQ(1u, r_bad.error.line);
        SUMMA_TEST_ASSERT_EQ(257u, r_bad.error.col);
    }

    /* Custom max_depth = 3 for arrays and objects */
    SummaJsonParseOptions opts = summa_json_default_parse_options();
    SUMMA_TEST_ASSERT_EQ(SUMMA_JSON_DEFAULT_MAX_DEPTH, opts.max_depth);
    SUMMA_TEST_ASSERT(!opts.allow_trailing_garbage);
    opts.max_depth = 3u;

    SummaJsonResult arr3_ok = summa_json_parse_opts("[[[1]]]", 7u, &opts);
    SCOPED_JSON(va3, arr3_ok.value) {
        SUMMA_TEST_ASSERT(arr3_ok.ok);
    }

    SummaJsonResult arr4_fail = summa_json_parse_opts("[[[[1]]]]", 9u, &opts);
    SCOPED_JSON(va4, arr4_fail.value) {
        SUMMA_TEST_ASSERT(!arr4_fail.ok);
    }

    const char*     obj3_src = "{\"a\":{\"b\":{\"c\":1}}}";
    SummaJsonResult obj3_ok  = summa_json_parse_opts(obj3_src, strlen(obj3_src), &opts);
    SCOPED_JSON(vo3, obj3_ok.value) {
        SUMMA_TEST_ASSERT(obj3_ok.ok);
    }

    const char*     obj4_src  = "{\"a\":{\"b\":{\"c\":{\"d\":1}}}}";
    SummaJsonResult obj4_fail = summa_json_parse_opts(obj4_src, strlen(obj4_src), &opts);
    SCOPED_JSON(vo4, obj4_fail.value) {
        SUMMA_TEST_ASSERT(!obj4_fail.ok);
    }

    /* Trailing garbage option */
    SummaJsonResult trail_rejected = summa_json_parse_cstr("{\"x\":1} trailing");
    SCOPED_JSON(vt_rej, trail_rejected.value) {
        SUMMA_TEST_ASSERT(!trail_rejected.ok);
    }

    opts                          = summa_json_default_parse_options();
    opts.allow_trailing_garbage   = true;
    const char*     trail_src     = "{\"x\":1} trailing";
    SummaJsonResult trail_allowed = summa_json_parse_opts(trail_src, strlen(trail_src), &opts);
    SCOPED_JSON(vt_ok, trail_allowed.value) {
        SUMMA_TEST_ASSERT(trail_allowed.ok);
        SUMMA_TEST_ASSERT(summa_json_object_get(&vt_ok, "x")->as.number == 1.0);
    }

    /* nullptr inputs */
    SummaJsonResult r_null_cstr = summa_json_parse_cstr(nullptr);
    SCOPED_JSON(vn1, r_null_cstr.value) {
        SUMMA_TEST_ASSERT(!r_null_cstr.ok);
    }

    SummaJsonResult r_null_nz = summa_json_parse(nullptr, 4u);
    SCOPED_JSON(vn2, r_null_nz.value) {
        SUMMA_TEST_ASSERT(!r_null_nz.ok);
    }
}

void test_strict_rfc8259_errors_and_locations(void) {
    const char* invalid_inputs[] = {
        "",
        "   \n\t ",
        "\v1",
        "\f1",
        "// comment\n1",
        "/* comment */ 1",
        "NaN",
        "Infinity",
        "-Infinity",
        "True",
        "FALSE",
        "NULL",
        "nul",
        "tru",
        "fals",
        "+1",
        "-",
        "01",
        "-01",
        "00",
        ".5",
        "-.5",
        "1.",
        "-1.",
        "1e",
        "1E",
        "1e+",
        "1e-",
        "1e500",
        "-1e500",
        "0x10",
        "123abc",
        "[1,]",
        "[1, 2, ]",
        "[,]",
        "[1 2]",
        "[1",
        "{\"a\":1,}",
        "{,}",
        "{'a':1}",
        "{a:1}",
        "{\"a\" 1}",
        "{\"a\":}",
        "{\"a\":1",
        "\"unterminated",
        "\"\\'",
        "\"\\0\"",
        "\"\\a\"",
        "\"\\x20\"",
        "\"\\\"",
        "\"\\u\"",
        "\"\\u123\"",
        "\"\\u123g\"",
        "\"raw\nnewline\"",
        "\"raw\ttab\"",
        "\"raw\rret\"",
        "\"\\uD83D\"",
        "\"\\uD83Da\"",
        "\"\\uD83D\\n\"",
        "\"\\uD83D\\u\"",
        "\"\\uD83D\\u123\"",
        "\"\\uD83D\\u0041\"",
        "\"\\uD83D\\uD83D\"",
        "\"\\uD83D\\uDE0\"",
        "\"\\uDE00\"",
        "\"\\uDE00\\uD83D\"",
        "\"\x80\"",
        "\"\xC0\xAF\"",
        "\"\xE0\x80\xAF\"",
        "\"\xED\xA0\x80\"",
        "\"\xF4\x90\x80\x80\"",
        "1 2",
    };

    for (size_t i = 0u; i < sizeof(invalid_inputs) / sizeof(invalid_inputs[0]); i++) {
        SummaJsonResult r = summa_json_parse_cstr(invalid_inputs[i]);
        SCOPED_JSON(v, r.value) {
            SUMMA_TEST_ASSERT(!r.ok);
            SUMMA_TEST_ASSERT_EQ(SUMMA_JSON_NULL, v.type);
            SUMMA_TEST_ASSERT(r.error.line >= 1u);
            SUMMA_TEST_ASSERT(r.error.col >= 1u);
            SUMMA_TEST_ASSERT(r.error.message[0] != '\0');
        }
    }

    /* Raw embedded NUL byte inside string literal (not via \u0000) must be rejected */
    const char      raw_nul_json[] = {'"', 'a', '\0', 'b', '"'};
    SummaJsonResult r_raw_nul      = summa_json_parse(raw_nul_json, sizeof(raw_nul_json));
    SCOPED_JSON(vn, r_raw_nul.value) {
        SUMMA_TEST_ASSERT(!r_raw_nul.ok);
        SUMMA_TEST_ASSERT_EQ(2u, r_raw_nul.error.offset);
        SUMMA_TEST_ASSERT_EQ(1u, r_raw_nul.error.line);
        SUMMA_TEST_ASSERT_EQ(3u, r_raw_nul.error.col);
    }

    /* Multi-line 1-based line, col, and offset accuracy */
    const char*     multiline = "{\n  \"ok\": true,\n  \"bad\": 01\n}";
    SummaJsonResult r_ml      = summa_json_parse_cstr(multiline);
    SCOPED_JSON(v_ml, r_ml.value) {
        SUMMA_TEST_ASSERT(!r_ml.ok);
        SUMMA_TEST_ASSERT_EQ(3u, r_ml.error.line);
        SUMMA_TEST_ASSERT_EQ(11u, r_ml.error.col); /* second digit '1' in "01" */
        SUMMA_TEST_ASSERT_EQ(26u, r_ml.error.offset);
    }

    /* Trailing garbage position on multi-line input */
    const char*     ml_trail = "[\n  1\n]\n  extra";
    SummaJsonResult r_tr     = summa_json_parse_cstr(ml_trail);
    SCOPED_JSON(v_tr, r_tr.value) {
        SUMMA_TEST_ASSERT(!r_tr.ok);
        SUMMA_TEST_ASSERT_EQ(4u, r_tr.error.line);
        SUMMA_TEST_ASSERT_EQ(3u, r_tr.error.col);
        SUMMA_TEST_ASSERT_EQ(10u, r_tr.error.offset);
    }
}

void test_stringify_invalid_values(void) {
    SCOPED_JSON_STR(null_ptr_res, summa_json_stringify(nullptr, false)) {
        SUMMA_TEST_ASSERT(!null_ptr_res.ok);
        SUMMA_TEST_ASSERT_NULL(null_ptr_res.data);
        SUMMA_TEST_ASSERT_EQ(0u, null_ptr_res.len);
    }

    const double bad_nums[] = {NAN, INFINITY, -INFINITY};
    for (size_t i = 0u; i < sizeof(bad_nums) / sizeof(bad_nums[0]); i++) {
        SCOPED_JSON(v, summa_json_number(bad_nums[i])) {
            SCOPED_JSON_STR(s, summa_json_stringify(&v, false)) {
                SUMMA_TEST_ASSERT(!s.ok);
                SUMMA_TEST_ASSERT_NULL(s.data);
                SUMMA_TEST_ASSERT_EQ(0u, s.len);
            }
        }

        /* Nested inside an object/array must clean up intermediate writer buffer */
        SCOPED_JSON(obj, summa_json_object()) {
            SUMMA_TEST_ASSERT(summa_json_object_set(&obj, "label", summa_json_string("before_bad")));
            SummaJsonValue arr = summa_json_array();
            SUMMA_TEST_ASSERT(summa_json_array_push(&arr, summa_json_number(1.0)));
            SUMMA_TEST_ASSERT(summa_json_array_push(&arr, summa_json_number(bad_nums[i])));
            SUMMA_TEST_ASSERT(summa_json_object_set(&obj, "nums", arr));

            SCOPED_JSON_STR(s, summa_json_stringify(&obj, true)) {
                SUMMA_TEST_ASSERT(!s.ok);
                SUMMA_TEST_ASSERT_NULL(s.data);
                SUMMA_TEST_ASSERT_EQ(0u, s.len);
            }
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("json", argc, argv);
    SUMMA_TEST_RUN(test_primitives_and_numbers);
    SUMMA_TEST_RUN(test_strings_escapes_and_surrogates);
    SUMMA_TEST_RUN(test_nested_roundtrip_and_formatting);
    SUMMA_TEST_RUN(test_dom_mutation_clone_and_equals);
    SUMMA_TEST_RUN(test_parse_options_depth_and_trailing);
    SUMMA_TEST_RUN(test_strict_rfc8259_errors_and_locations);
    SUMMA_TEST_RUN(test_stringify_invalid_values);
    return summa_test_end();
}
