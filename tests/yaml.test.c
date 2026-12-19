#define SUMMA_YAML_IMPLEMENTATION
#include <summa/yaml/yaml.h>
#include <summa/yaml/yaml.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdio.h>
#include <string.h>

static void destroy_yaml_val(SummaYamlValue v) {
    summa_yaml_value_free(&v);
}

static void destroy_yaml_stream(SummaYamlStream s) {
    summa_yaml_stream_free(&s);
}

static void destroy_yaml_buf(SummaYamlBuffer b) {
    summa_yaml_buffer_free(&b);
}

#define SCOPED_YAML_VAL(var) SUMMA_TEST_SCOPED_VALUE(SummaYamlValue, var, summa_yaml_null(), destroy_yaml_val)
#define SCOPED_YAML_STREAM(var) \
    SUMMA_TEST_SCOPED_VALUE(SummaYamlStream, var, (SummaYamlStream){0}, destroy_yaml_stream)
#define SCOPED_YAML_BUF(var) SUMMA_TEST_SCOPED_VALUE(SummaYamlBuffer, var, (SummaYamlBuffer){0}, destroy_yaml_buf)

void test_yaml_core_schema_scalars(void) {
    static const char DOC[] = "n1: ~\n"
                              "n2: null\n"
                              "n3: NULL\n"
                              "n4:\n"
                              "bt: true\n"
                              "bf: FALSE\n"
                              "y12_yes: yes\n"
                              "y12_no: no\n"
                              "y12_on: on\n"
                              "y12_off: off\n"
                              "dec: -42\n"
                              "hex: 0x2a\n"
                              "oct: 0o52\n"
                              "flt: 3.14\n"
                              "sci: 1.5e2\n"
                              "pinf: .inf\n"
                              "ninf: -.inf\n"
                              "nanv: .nan\n"
                              "sq: 'it''s 123'\n"
                              "dq: \"hi\\n\\u00e9\\U0001f600\"\n";

    SCOPED_YAML_VAL(v) {
        SUMMA_TEST_ASSERT(summa_yaml_parse(DOC, strlen(DOC), nullptr, &v, nullptr) == SUMMA_YAML_OK);
        SUMMA_TEST_ASSERT(v.type == SUMMA_YAML_MAP);

        SUMMA_TEST_ASSERT(summa_yaml_map_get(&v, "n1")->type == SUMMA_YAML_NULL);
        SUMMA_TEST_ASSERT(summa_yaml_map_get(&v, "n2")->type == SUMMA_YAML_NULL);
        SUMMA_TEST_ASSERT(summa_yaml_map_get(&v, "n3")->type == SUMMA_YAML_NULL);
        SUMMA_TEST_ASSERT(summa_yaml_map_get(&v, "n4")->type == SUMMA_YAML_NULL);
        SUMMA_TEST_ASSERT(summa_yaml_map_get(&v, "bt")->as.b == true);
        SUMMA_TEST_ASSERT(summa_yaml_map_get(&v, "bf")->as.b == false);

        /* Strict YAML 1.2: yes/no/on/off are strings */
        SUMMA_TEST_ASSERT(summa_yaml_map_get(&v, "y12_yes")->type == SUMMA_YAML_STRING);
        SUMMA_TEST_ASSERT_EQ_STR("yes", summa_yaml_map_get(&v, "y12_yes")->as.str.data);
        SUMMA_TEST_ASSERT(summa_yaml_map_get(&v, "y12_no")->type == SUMMA_YAML_STRING);
        SUMMA_TEST_ASSERT(summa_yaml_map_get(&v, "y12_on")->type == SUMMA_YAML_STRING);
        SUMMA_TEST_ASSERT(summa_yaml_map_get(&v, "y12_off")->type == SUMMA_YAML_STRING);

        SUMMA_TEST_ASSERT_EQ_INT(-42, (int)summa_yaml_map_get(&v, "dec")->as.i);
        SUMMA_TEST_ASSERT_EQ_INT(42, (int)summa_yaml_map_get(&v, "hex")->as.i);
        SUMMA_TEST_ASSERT_EQ_INT(42, (int)summa_yaml_map_get(&v, "oct")->as.i);
        SUMMA_TEST_ASSERT(summa_yaml_map_get(&v, "flt")->as.f > 3.13 && summa_yaml_map_get(&v, "flt")->as.f < 3.15);
        SUMMA_TEST_ASSERT(summa_yaml_map_get(&v, "sci")->as.f > 149.9 && summa_yaml_map_get(&v, "sci")->as.f < 150.1);
        SUMMA_TEST_ASSERT(summa_yaml_map_get(&v, "pinf")->as.f > 1e308);
        SUMMA_TEST_ASSERT(summa_yaml_map_get(&v, "ninf")->as.f < -1e308);
        SUMMA_TEST_ASSERT(summa_yaml_map_get(&v, "nanv")->as.f != summa_yaml_map_get(&v, "nanv")->as.f);

        SUMMA_TEST_ASSERT_EQ_STR("it's 123", summa_yaml_map_get(&v, "sq")->as.str.data);
        SUMMA_TEST_ASSERT_EQ_STR("hi\n\xc3\xa9\xf0\x9f\x98\x80", summa_yaml_map_get(&v, "dq")->as.str.data);
    }
}

void test_yaml_block_and_flow_collections(void) {
    static const char DOC[] = "# comment\n"
                              "server:\n"
                              "  host: localhost\n"
                              "  ports:\n"
                              "  - 80\n"
                              "  - 443\n"
                              "items:\n"
                              "  - name: first\n"
                              "    count: 1\n"
                              "  - name: second\n"
                              "    count: 2\n"
                              "flow_json: {\"a\": [1, 2, true], \"b\": null}\n";

    SCOPED_YAML_VAL(v) {
        SUMMA_TEST_ASSERT(summa_yaml_parse(DOC, strlen(DOC), nullptr, &v, nullptr) == SUMMA_YAML_OK);
        const SummaYamlValue* srv = summa_yaml_map_get(&v, "server");
        SUMMA_TEST_ASSERT(srv && srv->type == SUMMA_YAML_MAP);
        SUMMA_TEST_ASSERT_EQ_STR("localhost", summa_yaml_map_get(srv, "host")->as.str.data);
        const SummaYamlValue* ports = summa_yaml_map_get(srv, "ports");
        SUMMA_TEST_ASSERT(ports && ports->as.seq.len == 2u && ports->as.seq.items[1].as.i == 443);

        const SummaYamlValue* items = summa_yaml_map_get(&v, "items");
        SUMMA_TEST_ASSERT(items && items->as.seq.len == 2u);
        SUMMA_TEST_ASSERT_EQ_STR("second", summa_yaml_map_get(&items->as.seq.items[1], "name")->as.str.data);

        const SummaYamlValue* fj = summa_yaml_map_get(&v, "flow_json");
        SUMMA_TEST_ASSERT(fj && summa_yaml_map_get(fj, "a")->as.seq.len == 3u);
        SUMMA_TEST_ASSERT(summa_yaml_map_get(fj, "b")->type == SUMMA_YAML_NULL);
    }
}

void test_yaml_block_scalars(void) {
    static const char DOC[] = "lit: |\n"
                              "  line1\n"
                              "  line2\n"
                              "strip: |-\n"
                              "  hello\n"
                              "keep: |+\n"
                              "  end\n"
                              "\n"
                              "fold: >\n"
                              "  alpha\n"
                              "  beta\n"
                              "\n"
                              "  gamma\n"
                              "exp: |2\n"
                              "    indented\n";

    SCOPED_YAML_VAL(v) {
        SUMMA_TEST_ASSERT(summa_yaml_parse(DOC, strlen(DOC), nullptr, &v, nullptr) == SUMMA_YAML_OK);
        SUMMA_TEST_ASSERT_EQ_STR("line1\nline2\n", summa_yaml_map_get(&v, "lit")->as.str.data);
        SUMMA_TEST_ASSERT_EQ_STR("hello", summa_yaml_map_get(&v, "strip")->as.str.data);
        SUMMA_TEST_ASSERT_EQ_STR("end\n\n", summa_yaml_map_get(&v, "keep")->as.str.data);
        SUMMA_TEST_ASSERT_EQ_STR("alpha beta\ngamma\n", summa_yaml_map_get(&v, "fold")->as.str.data);
        SUMMA_TEST_ASSERT_EQ_STR("  indented\n", summa_yaml_map_get(&v, "exp")->as.str.data);
    }
}

void test_yaml_anchors_aliases_merge_and_multidoc(void) {
    static const char DOC[] = "%YAML 1.2\n"
                              "---\n"
                              "base: &b\n"
                              "  host: 127.0.0.1\n"
                              "  port: 8080\n"
                              "extra: &e\n"
                              "  tls: true\n"
                              "  port: 9090\n"
                              "svc:\n"
                              "  <<: [*b, *e]\n"
                              "  port: 8443\n"
                              "ref: *b\n"
                              "...\n"
                              "---\n"
                              "- doc2_a\n"
                              "- doc2_b\n";

    SCOPED_YAML_STREAM(st)
    SCOPED_YAML_BUF(emitted)
    SCOPED_YAML_STREAM(rt) {
        SUMMA_TEST_ASSERT(summa_yaml_parse_all(DOC, strlen(DOC), nullptr, &st, nullptr) == SUMMA_YAML_OK);
        SUMMA_TEST_ASSERT_EQ_INT(2, (int)st.count);

        const SummaYamlValue* svc = summa_yaml_map_get(&st.docs[0], "svc");
        SUMMA_TEST_ASSERT(svc != nullptr);
        SUMMA_TEST_ASSERT_EQ_STR("127.0.0.1", summa_yaml_map_get(svc, "host")->as.str.data);
        SUMMA_TEST_ASSERT(summa_yaml_map_get(svc, "tls")->as.b == true);
        SUMMA_TEST_ASSERT_EQ_INT(8443, (int)summa_yaml_map_get(svc, "port")->as.i);

        const SummaYamlValue* ref = summa_yaml_map_get(&st.docs[0], "ref");
        SUMMA_TEST_ASSERT_EQ_INT(8080, (int)summa_yaml_map_get(ref, "port")->as.i);
        SUMMA_TEST_ASSERT(st.docs[1].type == SUMMA_YAML_SEQ && st.docs[1].as.seq.len == 2u);

        SummaYamlEmitOptions eopts = summa_yaml_emit_options_default();
        eopts.explicit_doc_markers = true;
        SUMMA_TEST_ASSERT(summa_yaml_emit_all(&st, &eopts, &emitted) == SUMMA_YAML_OK);
        SUMMA_TEST_ASSERT(summa_yaml_parse_all(emitted.data, emitted.len, nullptr, &rt, nullptr) == SUMMA_YAML_OK);
        SUMMA_TEST_ASSERT_EQ_INT(2, (int)rt.count);
        SUMMA_TEST_ASSERT(summa_yaml_value_equal(&st.docs[0], &rt.docs[0]));
        SUMMA_TEST_ASSERT(summa_yaml_value_equal(&st.docs[1], &rt.docs[1]));
    }
}

void test_yaml_emit_roundtrip_and_errors(void) {
    static const char SRC[] = "title: \"true\"\n"
                              "empty: \"\"\n"
                              "colon: \"a: b\"\n"
                              "yes_str: yes\n"
                              "nums: [1, 2.5, .inf, -.inf, .nan]\n"
                              "nested:\n"
                              "  empty_map: {}\n"
                              "  empty_seq: []\n";

    SCOPED_YAML_VAL(v1)
    SCOPED_YAML_VAL(v2)
    SCOPED_YAML_VAL(v3)
    SCOPED_YAML_BUF(blk)
    SCOPED_YAML_BUF(flw) {
        SUMMA_TEST_ASSERT(summa_yaml_parse(SRC, strlen(SRC), nullptr, &v1, nullptr) == SUMMA_YAML_OK);

        SUMMA_TEST_ASSERT(summa_yaml_emit(&v1, nullptr, &blk) == SUMMA_YAML_OK);
        SUMMA_TEST_ASSERT(summa_yaml_parse(blk.data, blk.len, nullptr, &v2, nullptr) == SUMMA_YAML_OK);
        SUMMA_TEST_ASSERT(summa_yaml_value_equal(&v1, &v2));

        SummaYamlEmitOptions fopts = summa_yaml_emit_options_default();
        fopts.flow_style           = true;
        SUMMA_TEST_ASSERT(summa_yaml_emit(&v1, &fopts, &flw) == SUMMA_YAML_OK);
        SUMMA_TEST_ASSERT(summa_yaml_parse(flw.data, flw.len, nullptr, &v3, nullptr) == SUMMA_YAML_OK);
        SUMMA_TEST_ASSERT(summa_yaml_value_equal(&v1, &v3));

        /* Tab indentation rejected */
        SCOPED_YAML_VAL(v_err) {
            static const char TAB[] = "a:\n\tb: 1\n";
            SUMMA_TEST_ASSERT(summa_yaml_parse(TAB, strlen(TAB), nullptr, &v_err, nullptr) == SUMMA_YAML_ERR_SYNTAX);

            /* Unresolved alias */
            static const char UNRES[] = "x: *nope\n";
            SUMMA_TEST_ASSERT(summa_yaml_parse(UNRES, strlen(UNRES), nullptr, &v_err, nullptr) ==
                              SUMMA_YAML_ERR_UNRESOLVED_ALIAS);

            /* Billion-laughs alias bomb stopped safely */
            static const char     BOMB[] = "a: &a [x, x, x, x]\n"
                                           "b: &b [*a, *a, *a, *a]\n"
                                           "c: &c [*b, *b, *b, *b]\n"
                                           "d: &d [*c, *c, *c, *c]\n"
                                           "e: &e [*d, *d, *d, *d]\n";
            SummaYamlParseOptions bopts  = summa_yaml_parse_options_default();
            bopts.max_alias_expansions   = 64u;
            SUMMA_TEST_ASSERT(summa_yaml_parse(BOMB, strlen(BOMB), &bopts, &v_err, nullptr) ==
                              SUMMA_YAML_ERR_ALIAS_LIMIT);

            /* Duplicate key rejected when configured */
            static const char     DUP[] = "k: 1\nk: 2\n";
            SummaYamlParseOptions dopts = summa_yaml_parse_options_default();
            dopts.allow_duplicate_keys  = false;
            SUMMA_TEST_ASSERT(summa_yaml_parse(DUP, strlen(DUP), &dopts, &v_err, nullptr) ==
                              SUMMA_YAML_ERR_DUPLICATE_KEY);

            /* Depth limit */
            static const char     DEEP[] = "[[[[[1]]]]]\n";
            SummaYamlParseOptions lopts  = summa_yaml_parse_options_default();
            lopts.max_depth              = 3u;
            SUMMA_TEST_ASSERT(summa_yaml_parse(DEEP, strlen(DEEP), &lopts, &v_err, nullptr) ==
                              SUMMA_YAML_ERR_DEPTH_LIMIT);
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("yaml", argc, argv);
    SUMMA_TEST_RUN(test_yaml_core_schema_scalars);
    SUMMA_TEST_RUN(test_yaml_block_and_flow_collections);
    SUMMA_TEST_RUN(test_yaml_block_scalars);
    SUMMA_TEST_RUN(test_yaml_anchors_aliases_merge_and_multidoc);
    SUMMA_TEST_RUN(test_yaml_emit_roundtrip_and_errors);
    return summa_test_end();
}
