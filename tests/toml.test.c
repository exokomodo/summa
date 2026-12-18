#define SUMMA_TOML_IMPLEMENTATION
#include <summa/toml/toml.h>
#include <summa/toml/toml.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void destroy_toml_result(SummaTomlResult r) {
    if (r.ok) {
        summa_toml_free(&r.value);
    }
}

static void destroy_toml_value(SummaTomlValue v) {
    summa_toml_free(&v);
}

static void destroy_toml_str(SummaTomlStringResult s) {
    summa_toml_free_string(&s);
}

#define SCOPED_PARSE(var, text) \
    SUMMA_TEST_SCOPED_VALUE(SummaTomlResult, var, summa_toml_parse_cstr(text), destroy_toml_result)

#define SCOPED_TOML_TABLE(var) SUMMA_TEST_SCOPED_VALUE(SummaTomlValue, var, summa_toml_table(), destroy_toml_value)

#define SCOPED_TOML_STR(var, tree_ptr) \
    SUMMA_TEST_SCOPED_VALUE(SummaTomlStringResult, var, summa_toml_stringify(tree_ptr), destroy_toml_str)

static void assert_invalid_toml(const char* input) {
    SCOPED_PARSE(res, input) {
        SUMMA_TEST_ASSERT(!res.ok);
        SUMMA_TEST_ASSERT(res.error.line >= 1u);
        SUMMA_TEST_ASSERT(res.error.col >= 1u);
    }
}

void test_toml_strings_and_escapes(void) {
    const char* doc = "basic = \"Hello, \\\"TOML\\\"!\\n\\t\\u0041\\U0001F600\"\n"
                      "ml_basic = \"\"\"\n"
                      "Roses are red\n"
                      "Violets \"\"are\"\" blue\"\"\"\n"
                      "ml_cont = \"\"\"\n"
                      "  line1 \\\n"
                      "    line2\"\"\"\n"
                      "ml_quotes = \"\"\"three: \"\"\"\"\"\"\"\"\" # oops wait\n"
                      "";
    (void)doc;

    const char* valid = "basic = \"Hello, \\\"TOML\\\"!\\n\\t\\u0041\\U0001F600\"\n"
                        "ml_basic = \"\"\"\n"
                        "Roses are red\n"
                        "Violets \"\"are\"\" blue\"\"\"\n"
                        "ml_cont = \"\"\"\n"
                        "line1 \\\n"
                        "   \n"
                        "   line2\"\"\"\n"
                        "ml_end_q = \"\"\"has two quotes \"\"\"\"\"\n"
                        "lit = 'C:\\Users\\nodejs\\templates'\n"
                        "ml_lit = '''\n"
                        "verbatim ''single''\n"
                        "quotes'''\n"
                        "\"\" = \"empty-key\"\n"
                        "'127.0.0.1' = 'loopback'\n";

    SCOPED_PARSE(res, valid) {
        SUMMA_TEST_ASSERT(res.ok);
        const SummaTomlValue* basic = summa_toml_table_get(&res.value, "basic");
        SUMMA_TEST_ASSERT(basic && basic->type == SUMMA_TOML_STRING);
        SUMMA_TEST_ASSERT_EQ_STR("Hello, \"TOML\"!\n\tA\xF0\x9F\x98\x80", basic->as.string.data);

        const SummaTomlValue* ml_basic = summa_toml_table_get(&res.value, "ml_basic");
        SUMMA_TEST_ASSERT(ml_basic && ml_basic->type == SUMMA_TOML_STRING);
        SUMMA_TEST_ASSERT_EQ_STR("Roses are red\nViolets \"\"are\"\" blue", ml_basic->as.string.data);

        const SummaTomlValue* ml_cont = summa_toml_table_get(&res.value, "ml_cont");
        SUMMA_TEST_ASSERT(ml_cont && ml_cont->type == SUMMA_TOML_STRING);
        SUMMA_TEST_ASSERT_EQ_STR("line1 line2", ml_cont->as.string.data);

        const SummaTomlValue* ml_end_q = summa_toml_table_get(&res.value, "ml_end_q");
        SUMMA_TEST_ASSERT(ml_end_q && ml_end_q->type == SUMMA_TOML_STRING);
        SUMMA_TEST_ASSERT_EQ_STR("has two quotes \"\"", ml_end_q->as.string.data);

        const SummaTomlValue* lit = summa_toml_table_get(&res.value, "lit");
        SUMMA_TEST_ASSERT(lit && lit->type == SUMMA_TOML_STRING);
        SUMMA_TEST_ASSERT_EQ_STR("C:\\Users\\nodejs\\templates", lit->as.string.data);

        const SummaTomlValue* ml_lit = summa_toml_table_get(&res.value, "ml_lit");
        SUMMA_TEST_ASSERT(ml_lit && ml_lit->type == SUMMA_TOML_STRING);
        SUMMA_TEST_ASSERT_EQ_STR("verbatim ''single''\nquotes", ml_lit->as.string.data);

        const SummaTomlValue* emptyk = summa_toml_table_get(&res.value, "");
        SUMMA_TEST_ASSERT(emptyk && emptyk->type == SUMMA_TOML_STRING);
        SUMMA_TEST_ASSERT_EQ_STR("empty-key", emptyk->as.string.data);
    }

    assert_invalid_toml("bad = \"unterminated");
    assert_invalid_toml("bad = \"line1\nline2\"");
    assert_invalid_toml("bad = \"surrogate \\uD800\"");
    assert_invalid_toml("bad = \"bad escape \\q\"");
    assert_invalid_toml("bad = \"\"\"six quotes \"\"\"\"\"\"");
    assert_invalid_toml("\"\"\"multi-key\"\"\" = 1");
    assert_invalid_toml("bad = \"bare\rcr\"");
}

void test_toml_numbers_bools_and_datetimes(void) {
    const char* input = "dec = +1_000_000\n"
                        "zero = -0\n"
                        "min_i64 = -9223372036854775808\n"
                        "max_i64 = 9223372036854775807\n"
                        "hex = 0xdead_beef\n"
                        "oct = 0o755\n"
                        "bin = 0b1101_0110\n"
                        "flt = -0.0\n"
                        "sci = 5e+2_2\n"
                        "neg_inf = -inf\n"
                        "pos_inf = inf\n"
                        "not_num = nan\n"
                        "flag = true\n"
                        "off = false\n"
                        "odt_z = 1979-05-27T07:32:00Z\n"
                        "odt_off = 1979-05-27 00:32:00.999999-07:00\n"
                        "ldt = 2000-02-29t07:32:00.125\n"
                        "ld = 1979-05-27 # space after date\n"
                        "lt = 07:32:00.5\n";

    SCOPED_PARSE(res, input) {
        SUMMA_TEST_ASSERT(res.ok);
        SUMMA_TEST_ASSERT_EQ(1000000LL, summa_toml_table_get(&res.value, "dec")->as.integer);
        SUMMA_TEST_ASSERT_EQ(0LL, summa_toml_table_get(&res.value, "zero")->as.integer);
        SUMMA_TEST_ASSERT_EQ(INT64_MIN, summa_toml_table_get(&res.value, "min_i64")->as.integer);
        SUMMA_TEST_ASSERT_EQ(INT64_MAX, summa_toml_table_get(&res.value, "max_i64")->as.integer);
        SUMMA_TEST_ASSERT_EQ((int64_t)0xdeadbeefULL, summa_toml_table_get(&res.value, "hex")->as.integer);
        SUMMA_TEST_ASSERT_EQ(493LL, summa_toml_table_get(&res.value, "oct")->as.integer);
        SUMMA_TEST_ASSERT_EQ(214LL, summa_toml_table_get(&res.value, "bin")->as.integer);

        const SummaTomlValue* flt = summa_toml_table_get(&res.value, "flt");
        SUMMA_TEST_ASSERT(flt && flt->type == SUMMA_TOML_FLOAT && flt->as.floating == 0.0 &&
                          signbit(flt->as.floating));
        SUMMA_TEST_ASSERT(summa_toml_table_get(&res.value, "sci")->as.floating > 1e22);
        SUMMA_TEST_ASSERT(isinf(summa_toml_table_get(&res.value, "neg_inf")->as.floating));
        SUMMA_TEST_ASSERT(summa_toml_table_get(&res.value, "neg_inf")->as.floating < 0);
        SUMMA_TEST_ASSERT(isinf(summa_toml_table_get(&res.value, "pos_inf")->as.floating));
        SUMMA_TEST_ASSERT(isnan(summa_toml_table_get(&res.value, "not_num")->as.floating));

        SUMMA_TEST_ASSERT(summa_toml_table_get(&res.value, "flag")->as.boolean == true);
        SUMMA_TEST_ASSERT(summa_toml_table_get(&res.value, "off")->as.boolean == false);

        const SummaTomlValue* odt_off = summa_toml_table_get(&res.value, "odt_off");
        SUMMA_TEST_ASSERT(odt_off && odt_off->type == SUMMA_TOML_DATETIME);
        SUMMA_TEST_ASSERT_EQ(SUMMA_TOML_DT_OFFSET_DATETIME, odt_off->as.datetime.kind);
        SUMMA_TEST_ASSERT_EQ(999999000u, odt_off->as.datetime.nanosecond);
        SUMMA_TEST_ASSERT_EQ(-420, odt_off->as.datetime.offset_minutes);

        const SummaTomlValue* ldt = summa_toml_table_get(&res.value, "ldt");
        SUMMA_TEST_ASSERT(ldt && ldt->as.datetime.kind == SUMMA_TOML_DT_LOCAL_DATETIME);
        SUMMA_TEST_ASSERT_EQ(2000, ldt->as.datetime.year);
        SUMMA_TEST_ASSERT_EQ(29u, ldt->as.datetime.day);

        const SummaTomlValue* ld = summa_toml_table_get(&res.value, "ld");
        SUMMA_TEST_ASSERT(ld && ld->as.datetime.kind == SUMMA_TOML_DT_LOCAL_DATE);

        const SummaTomlValue* lt = summa_toml_table_get(&res.value, "lt");
        SUMMA_TEST_ASSERT(lt && lt->as.datetime.kind == SUMMA_TOML_DT_LOCAL_TIME);
        SUMMA_TEST_ASSERT_EQ(500000000u, lt->as.datetime.nanosecond);
    }

    assert_invalid_toml("lead_zero = 01");
    assert_invalid_toml("bad_neg = -0x1");
    assert_invalid_toml("bad_under = 1__0");
    assert_invalid_toml("trail_dot = 1.");
    assert_invalid_toml("lead_dot = .5");
    assert_invalid_toml("bad_case_bool = True");
    assert_invalid_toml("bad_case_inf = Inf");
    assert_invalid_toml("bad_leap = 1900-02-29");
    assert_invalid_toml("bad_month = 2024-13-01");
    assert_invalid_toml("bad_hour = 24:00:00");
    assert_invalid_toml("overflow = 9223372036854775808");
}

void test_toml_tables_arrays_and_scoping(void) {
    const char* input = "# top level dotted\n"
                        "fruit.apple.color = \"red\"\n"
                        "fruit.apple.taste.sweet = true\n"
                        "[fruit.apple.texture]\n"
                        "smooth = true\n"
                        "[inline_holder]\n"
                        "pt = { x = 1, y.z = 2 }\n"
                        "mix = [1, \"two\", { k = [3, 4] }, 1979-05-27, ]\n"
                        "[[products]]\n"
                        "name = \"Hammer\"\n"
                        "sku = 738594937\n"
                        "[[products]]\n"
                        "[[products]]\n"
                        "name = \"Nail\"\n"
                        "[products.dims]\n"
                        "length = 12\n";

    SCOPED_PARSE(res, input) {
        SUMMA_TEST_ASSERT(res.ok);
        const SummaTomlValue* sweet = summa_toml_path_get(&res.value, "fruit.apple.taste.sweet");
        SUMMA_TEST_ASSERT(sweet && sweet->type == SUMMA_TOML_BOOL && sweet->as.boolean);
        const SummaTomlValue* smooth = summa_toml_path_get(&res.value, "fruit.apple.texture.smooth");
        SUMMA_TEST_ASSERT(smooth && smooth->type == SUMMA_TOML_BOOL && smooth->as.boolean);
        const SummaTomlValue* yz = summa_toml_path_get(&res.value, "inline_holder.pt.y.z");
        SUMMA_TEST_ASSERT(yz && yz->type == SUMMA_TOML_INT && yz->as.integer == 2);

        const SummaTomlValue* products = summa_toml_table_get(&res.value, "products");
        SUMMA_TEST_ASSERT(products && products->type == SUMMA_TOML_ARRAY && summa_toml_array_len(products) == 3u);
        SUMMA_TEST_ASSERT_EQ_STR("Hammer",
                                 summa_toml_table_get(summa_toml_array_get(products, 0u), "name")->as.string.data);
        SUMMA_TEST_ASSERT_EQ(0u, summa_toml_table_len(summa_toml_array_get(products, 1u)));
        SUMMA_TEST_ASSERT_EQ(12LL, summa_toml_path_get(summa_toml_array_get(products, 2u), "dims.length")->as.integer);
    }

    /* Duplicate key / redefinition / inline immutability / nesting guard */
    assert_invalid_toml("a = 1\na = 2\n");
    assert_invalid_toml("a.b = 1\n[a]\nc = 2\n");
    assert_invalid_toml("[a]\nb = 1\n[a]\nc = 2\n");
    assert_invalid_toml("[a.b]\nx = 1\n[a]\nb.y = 2\n");
    assert_invalid_toml("p = { x = 1, }\n");
    assert_invalid_toml("p = {\nx = 1\n}\n");
    assert_invalid_toml("p = { x = 1 }\n[p.sub]\na = 2\n");
    assert_invalid_toml("a = []\n[[a]]\n");
    assert_invalid_toml("[[a]]\n[a]\n");

    SummaTomlParseOptions shallow = {.max_depth = 2u};
    SUMMA_TEST_SCOPED_VALUE(
        SummaTomlResult, deep_res, summa_toml_parse_opts("a = [[[1]]]", 11u, &shallow), destroy_toml_result) {
        SUMMA_TEST_ASSERT(!deep_res.ok);
    }
}

void test_toml_roundtrip_builder_and_file(void) {
    const char* complex_doc = "title = \"Summa Config\"\n"
                              "neg_zero = -0.0\n"
                              "nan_val = nan\n"
                              "inf_val = inf\n"
                              "list = [1, 2.5, \"three\", { nested = true }]\n"
                              "ts = 2026-12-18T09:00:00Z\n"
                              "[database]\n"
                              "ports = [8000, 8001, 8002]\n"
                              "\"a.b\" = \"quoted-dot\"\n"
                              "[empty_section]\n"
                              "[[items]]\n"
                              "id = 1\n"
                              "[items.meta]\n"
                              "tag = \"alpha\"\n"
                              "[[items]]\n"
                              "id = 2\n";

    SCOPED_PARSE(orig, complex_doc) {
        SUMMA_TEST_ASSERT(orig.ok);
        SCOPED_TOML_STR(sres, &orig.value) {
            SUMMA_TEST_ASSERT(sres.ok);
            SCOPED_PARSE(re_parsed, sres.data) {
                SUMMA_TEST_ASSERT(re_parsed.ok);
                SUMMA_TEST_ASSERT(summa_toml_equals(&orig.value, &re_parsed.value));
            }
        }
    }

    SCOPED_TOML_TABLE(built) {
        SUMMA_TEST_ASSERT(summa_toml_table_set(&built, "name", summa_toml_string("summa")));
        SUMMA_TEST_ASSERT(summa_toml_table_set(&built, "ver", summa_toml_int(23)));
        SUMMA_TEST_ASSERT(summa_toml_table_set(&built, "temp", summa_toml_string("drop")));
        SUMMA_TEST_ASSERT(summa_toml_table_remove(&built, "temp"));
        SUMMA_TEST_ASSERT(!summa_toml_table_has(&built, "temp"));

        bool cloned_ok = false;
        SUMMA_TEST_SCOPED_VALUE(SummaTomlValue, copy, summa_toml_clone(&built, &cloned_ok), destroy_toml_value) {
            SUMMA_TEST_ASSERT(cloned_ok);
            SUMMA_TEST_ASSERT(summa_toml_equals(&built, &copy));
        }
    }

    /* Invalid UTF-8 & file helper */
    const char bad_utf8[6] = {'a', '=', '"', (char)0xFFu, '"', '\n'};
    SUMMA_TEST_SCOPED_VALUE(
        SummaTomlResult, utf8_res, summa_toml_parse(bad_utf8, sizeof(bad_utf8)), destroy_toml_result) {
        SUMMA_TEST_ASSERT(!utf8_res.ok);
    }

    const char* tmpdir = getenv("TEST_TMPDIR");
    char        path[512];
    snprintf(path, sizeof(path), "%s/summa_toml_test_fixture.toml", tmpdir ? tmpdir : ".");
    FILE* fp = fopen(path, "wb");
    SUMMA_TEST_ASSERT(fp != nullptr);
    if (fp) {
        const char* body = "pkg = \"summa\"\n[build]\nc_std = 23\n";
        size_t      blen = strlen(body);
        SUMMA_TEST_ASSERT(fwrite(body, 1u, blen, fp) == blen);
        fclose(fp);

        SUMMA_TEST_SCOPED_VALUE(SummaTomlResult, fres, summa_toml_parse_file(path, nullptr), destroy_toml_result) {
            SUMMA_TEST_ASSERT(fres.ok);
            SUMMA_TEST_ASSERT_EQ(23LL, summa_toml_path_get(&fres.value, "build.c_std")->as.integer);
        }
        (void)remove(path);
    }
}

int main(int argc, char** argv) {
    summa_test_begin("toml", argc, argv);
    SUMMA_TEST_RUN(test_toml_strings_and_escapes);
    SUMMA_TEST_RUN(test_toml_numbers_bools_and_datetimes);
    SUMMA_TEST_RUN(test_toml_tables_arrays_and_scoping);
    SUMMA_TEST_RUN(test_toml_roundtrip_builder_and_file);
    return summa_test_end();
}
