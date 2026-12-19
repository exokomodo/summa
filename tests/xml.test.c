#define SUMMA_XML_IMPLEMENTATION
#include <summa/xml/xml.h>
#include <summa/xml/xml.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdlib.h>
#include <string.h>

static void destroy_doc(SummaXmlDoc d) {
    summa_xml_doc_free(&d);
}
#define SCOPED_DOC(var, init) SUMMA_TEST_SCOPED_VALUE(SummaXmlDoc, var, init, destroy_doc)

typedef char* ScopedStr;
static void   destroy_str(ScopedStr s) {
    free(s);
}
#define SCOPED_STR(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedStr, var, init, destroy_str)

void test_xml_parse_dom_entities_cdata_and_paths(void) {
    const char* raw = "\xEF\xBB\xBF<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n"
                      "<!DOCTYPE root [<!ENTITY xxe SYSTEM \"file:///etc/passwd\">]>\r\n"
                      "<!-- leading comment -->\r\n"
                      "<catalog z=\"1\" a='hello &amp; &quot;world&quot;'>\r\n"
                      "  <?target sample-pi?>\r\n"
                      "  <!-- inner -->\r\n"
                      "  <book id=\"b1\">\r\n"
                      "    <title>C23 &lt;Summa&gt; &#65; &#x1F600;</title>\r\n"
                      "    <raw><![CDATA[<not>&xml;]]></raw>\r\n"
                      "  </book>\r\n"
                      "</catalog>\r\n";

    SummaXmlParseOptions opts = summa_xml_parse_options_default();
    opts.preserve_comments    = true;
    opts.preserve_pi          = true;

    SummaXmlParseResult pr = summa_xml_parse(raw, strlen(raw), &opts);
    SCOPED_DOC(doc, pr.doc) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_XML_OK, pr.status);
        SUMMA_TEST_ASSERT_EQ_STR("1.0", doc.version);
        SUMMA_TEST_ASSERT_EQ_STR("UTF-8", doc.encoding);
        SUMMA_TEST_ASSERT_EQ_STR("catalog", doc.root->name);
        SUMMA_TEST_ASSERT_EQ_STR("hello & \"world\"", summa_xml_node_attr(doc.root, "a"));
        SUMMA_TEST_ASSERT_EQ_STR("1", summa_xml_node_attr(doc.root, "z"));

        const SummaXmlNode* title = summa_xml_find_path(doc.root, "book/title");
        SUMMA_TEST_ASSERT(title != nullptr);
        SCOPED_STR(tstr, summa_xml_node_text_content(title, nullptr)) {
            SUMMA_TEST_ASSERT_EQ_STR("C23 <Summa> A \xF0\x9F\x98\x80", tstr);
        }

        const SummaXmlNode* cdata = summa_xml_find_path(doc.root, "book/raw");
        SUMMA_TEST_ASSERT(cdata != nullptr);
        SCOPED_STR(cstr, summa_xml_node_text_content(cdata, nullptr)) {
            SUMMA_TEST_ASSERT_EQ_STR("<not>&xml;", cstr);
        }
    }
}

void test_xml_builder_pretty_and_canonical_serializer(void) {
    SummaXmlNode* root  = summa_xml_node_new_element("root");
    SummaXmlNode* empty = summa_xml_node_new_element("empty");
    SummaXmlNode* item  = summa_xml_node_new_element("item");
    SUMMA_TEST_ASSERT(root && empty && item);
    SUMMA_TEST_ASSERT(summa_xml_node_set_attr(root, "z", "last"));
    SUMMA_TEST_ASSERT(summa_xml_node_set_attr(root, "a", "line1\nline2\t\"q\""));
    SUMMA_TEST_ASSERT(summa_xml_node_set_attr(root, "drop", "x"));
    SUMMA_TEST_ASSERT(summa_xml_node_remove_attr(root, "drop"));
    SUMMA_TEST_ASSERT(summa_xml_node_append_child(item, summa_xml_node_new_text("a < b & c", 9u)));
    SUMMA_TEST_ASSERT(summa_xml_node_append_child(root, summa_xml_node_new_comment("omit-in-canon", 13u)));
    SUMMA_TEST_ASSERT(summa_xml_node_append_child(root, empty));
    SUMMA_TEST_ASSERT(summa_xml_node_append_child(root, item));

    SummaXmlDoc built = {.version = nullptr, .encoding = nullptr, .root = root};
    SCOPED_DOC(doc, built) {
        SummaXmlWriteOptions canon_opts = {.include_declaration = true, .canonical = true};
        char*                c_raw      = nullptr;
        size_t               c_len      = 0u;
        SUMMA_TEST_ASSERT(summa_xml_write_doc(&doc, &canon_opts, &c_raw, &c_len));
        SCOPED_STR(canon, c_raw) {
            SUMMA_TEST_ASSERT_EQ_STR("<root a=\"line1&#xA;line2&#x9;&quot;q&quot;\" z=\"last\">"
                                     "<empty></empty><item>a &lt; b &amp; c</item></root>",
                                     canon);
            SummaXmlParseResult re = summa_xml_parse(canon, c_len, nullptr);
            SCOPED_DOC(rdoc, re.doc) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_XML_OK, re.status);
                SUMMA_TEST_ASSERT_EQ_STR("line1\nline2\t\"q\"", summa_xml_node_attr(rdoc.root, "a"));
            }
        }

        SummaXmlWriteOptions pretty_opts = {.include_declaration = true, .pretty = true, .indent_spaces = 2};
        char*                p_raw       = nullptr;
        SUMMA_TEST_ASSERT(summa_xml_write_doc(&doc, &pretty_opts, &p_raw, nullptr));
        SCOPED_STR(pretty, p_raw) {
            SUMMA_TEST_ASSERT(strstr(pretty, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n") == pretty);
            SUMMA_TEST_ASSERT(strstr(pretty, "\n  <empty/>") != nullptr);
        }
    }
}

typedef struct SaxStats {
    size_t starts;
    size_t ends;
    size_t texts;
    size_t comments;
    size_t pis;
    bool   abort_on_second;
} SaxStats;

static bool sax_start(const char* name, const SummaXmlAttr* attrs, size_t ac, void* ud) {
    (void)name;
    (void)attrs;
    (void)ac;
    SaxStats* st = (SaxStats*)ud;
    st->starts++;
    return !(st->abort_on_second && st->starts == 2u);
}
static bool sax_end(const char* name, void* ud) {
    (void)name;
    ((SaxStats*)ud)->ends++;
    return true;
}
static bool sax_text(const char* txt, size_t len, bool is_cdata, void* ud) {
    (void)txt;
    (void)len;
    (void)is_cdata;
    ((SaxStats*)ud)->texts++;
    return true;
}
static bool sax_comment(const char* txt, size_t len, void* ud) {
    (void)txt;
    (void)len;
    ((SaxStats*)ud)->comments++;
    return true;
}
static bool sax_pi(const char* target, const char* data, void* ud) {
    (void)target;
    (void)data;
    ((SaxStats*)ud)->pis++;
    return true;
}

void test_xml_streaming_sax_and_early_abort(void) {
    const char*             xml = "<!--c--><?pi ok?><r><a>hi</a><b><![CDATA[yo]]></b></r>";
    SummaXmlStreamCallbacks cbs = {
        .on_start_element = sax_start,
        .on_end_element   = sax_end,
        .on_text          = sax_text,
        .on_comment       = sax_comment,
        .on_pi            = sax_pi,
    };
    SaxStats st = {0};
    SUMMA_TEST_ASSERT_EQ(SUMMA_XML_OK, summa_xml_parse_stream(xml, strlen(xml), nullptr, &cbs, &st));
    SUMMA_TEST_ASSERT_EQ(3u, st.starts);
    SUMMA_TEST_ASSERT_EQ(3u, st.ends);
    SUMMA_TEST_ASSERT_EQ(2u, st.texts);
    SUMMA_TEST_ASSERT_EQ(1u, st.comments);
    SUMMA_TEST_ASSERT_EQ(1u, st.pis);

    SaxStats st_abort = {.abort_on_second = true};
    SUMMA_TEST_ASSERT_EQ(SUMMA_XML_ERR_ABORTED, summa_xml_parse_stream(xml, strlen(xml), nullptr, &cbs, &st_abort));
    SUMMA_TEST_ASSERT_EQ(2u, st_abort.starts);
}

void test_xml_strict_malformed_and_security_rejections(void) {
    struct {
        const char*    xml;
        SummaXmlStatus want;
    } cases[] = {
        {"<a></b>", SUMMA_XML_ERR_TAG_MISMATCH},
        {"<a><b>", SUMMA_XML_ERR_UNCLOSED_TAG},
        {"<a x=\"1\" x=\"2\"/>", SUMMA_XML_ERR_DUPLICATE_ATTR},
        {"<!-- bad -- comment --><a/>", SUMMA_XML_ERR_SYNTAX},
        {"<a>bare & amp</a>", SUMMA_XML_ERR_INVALID_ENTITY},
        {"<a>&unknown;</a>", SUMMA_XML_ERR_INVALID_ENTITY},
        {"<a>&#xD800;</a>", SUMMA_XML_ERR_INVALID_CHAR},
        {"<a>&#0;</a>", SUMMA_XML_ERR_INVALID_CHAR},
        {"<a/><b/>", SUMMA_XML_ERR_MULTIPLE_ROOTS},
        {"   ", SUMMA_XML_ERR_NO_ROOT},
    };
    for (size_t i = 0u; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        SummaXmlParseResult pr = summa_xml_parse(cases[i].xml, strlen(cases[i].xml), nullptr);
        SCOPED_DOC(d, pr.doc) {
            SUMMA_TEST_ASSERT_EQ(cases[i].want, pr.status);
        }
    }

    SummaXmlParseOptions shallow = summa_xml_parse_options_default();
    shallow.max_depth            = 2u;
    const char*         deep     = "<a><b><c><d/></c></b></a>";
    SummaXmlParseResult dpr      = summa_xml_parse(deep, strlen(deep), &shallow);
    SCOPED_DOC(d, dpr.doc) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_XML_ERR_DEPTH_EXCEEDED, dpr.status);
    }
}

int main(int argc, char** argv) {
    summa_test_begin("xml", argc, argv);
    SUMMA_TEST_RUN(test_xml_parse_dom_entities_cdata_and_paths);
    SUMMA_TEST_RUN(test_xml_builder_pretty_and_canonical_serializer);
    SUMMA_TEST_RUN(test_xml_streaming_sax_and_early_abort);
    SUMMA_TEST_RUN(test_xml_strict_malformed_and_security_rejections);
    return summa_test_end();
}
