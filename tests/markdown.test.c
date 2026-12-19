#define SUMMA_MARKDOWN_IMPLEMENTATION
#include <summa/markdown/markdown.h>
#include <summa/markdown/markdown.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <string.h>

typedef SummaMdNode* ScopedMdNode;
static void          destroy_md_node(ScopedMdNode n) {
    summa_md_node_free(n);
}
#define SCOPED_MD_NODE(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedMdNode, var, init, destroy_md_node)

static void destroy_md_buf(SummaMdBuffer b) {
    summa_md_buffer_free(&b);
}
#define SCOPED_MD_BUF(var) SUMMA_TEST_SCOPED_VALUE(SummaMdBuffer, var, ((SummaMdBuffer){0}), destroy_md_buf)

static void destroy_md_toc(SummaMdToc t) {
    summa_md_toc_free(&t);
}
#define SCOPED_MD_TOC(var) SUMMA_TEST_SCOPED_VALUE(SummaMdToc, var, ((SummaMdToc){0}), destroy_md_toc)

void test_md_headings_toc_and_blocks(void) {
    const char* src = "# Hello World\n"
                      "\n"
                      "Subtitle\n"
                      "--------\n"
                      "\n"
                      "### Hello World\n"
                      "\n"
                      "---\n"
                      "\n"
                      "> Quoted line\n"
                      ">\n"
                      "> > Nested quote\n"
                      "\n"
                      "```c\n"
                      "int x = 1 < 2 ? 3 : 4;\n"
                      "```\n"
                      "\n"
                      "    indented()\n"
                      "\n"
                      "First para\n"
                      "continues  \n"
                      "hard break\n";

    SCOPED_MD_NODE(doc, nullptr) {
        SUMMA_TEST_ASSERT(summa_md_parse(src, strlen(src), nullptr, &doc) == SUMMA_MD_OK);
        SUMMA_TEST_ASSERT(doc != nullptr && doc->type == SUMMA_MD_DOCUMENT);

        SCOPED_MD_TOC(toc) {
            SUMMA_TEST_ASSERT(summa_md_extract_toc(doc, &toc) == SUMMA_MD_OK);
            SUMMA_TEST_ASSERT_EQ_INT(3, (int)toc.count);
            SUMMA_TEST_ASSERT_EQ_INT(1, toc.entries[0].level);
            SUMMA_TEST_ASSERT_EQ_STR("hello-world", toc.entries[0].slug);
            SUMMA_TEST_ASSERT_EQ_INT(2, toc.entries[1].level);
            SUMMA_TEST_ASSERT_EQ_STR("subtitle", toc.entries[1].slug);
            SUMMA_TEST_ASSERT_EQ_INT(3, toc.entries[2].level);
            SUMMA_TEST_ASSERT_EQ_STR("hello-world-1", toc.entries[2].slug);
        }

        SCOPED_MD_BUF(html) {
            SUMMA_TEST_ASSERT(summa_md_render_html(doc, nullptr, &html) == SUMMA_MD_OK);
            SUMMA_TEST_ASSERT(strstr(html.data, "<h1 id=\"hello-world\">Hello World</h1>\n") != nullptr);
            SUMMA_TEST_ASSERT(strstr(html.data, "<h2 id=\"subtitle\">Subtitle</h2>\n") != nullptr);
            SUMMA_TEST_ASSERT(strstr(html.data, "<h3 id=\"hello-world-1\">Hello World</h3>\n") != nullptr);
            SUMMA_TEST_ASSERT(strstr(html.data, "<hr>\n") != nullptr);
            SUMMA_TEST_ASSERT(strstr(html.data, "<blockquote>\n<p>Quoted line</p>\n<blockquote>\n") != nullptr);
            SUMMA_TEST_ASSERT(
                strstr(html.data, "<pre><code class=\"language-c\">int x = 1 &lt; 2 ? 3 : 4;\n</code></pre>\n") !=
                nullptr);
            SUMMA_TEST_ASSERT(strstr(html.data, "<pre><code>indented()\n</code></pre>\n") != nullptr);
            SUMMA_TEST_ASSERT(strstr(html.data, "<p>First para\ncontinues<br>\nhard break</p>\n") != nullptr);
        }
    }
}

void test_md_lists_tasklists_and_tables(void) {
    const char* src = "- alpha\n"
                      "- beta\n"
                      "  - nested\n"
                      "\n"
                      "3. third\n"
                      "4. fourth\n"
                      "\n"
                      "- [ ] todo\n"
                      "- [x] done\n"
                      "- [X] also done\n"
                      "\n"
                      "| Name | Score | Align |\n"
                      "| :--- | :---: | ---: |\n"
                      "| Alice | 10 | `a\\|b` |\n"
                      "| Bob | 20 | ok |\n";

    SCOPED_MD_BUF(html) {
        SUMMA_TEST_ASSERT(summa_md_to_html(src, strlen(src), nullptr, nullptr, &html) == SUMMA_MD_OK);
        SUMMA_TEST_ASSERT(
            strstr(html.data, "<ul>\n<li>alpha\n</li>\n<li>beta\n<ul>\n<li>nested\n</li>\n</ul>\n</li>\n</ul>\n") !=
            nullptr);
        SUMMA_TEST_ASSERT(strstr(html.data, "<ol start=\"3\">\n<li>third\n</li>\n<li>fourth\n</li>\n</ol>\n") !=
                          nullptr);
        SUMMA_TEST_ASSERT(strstr(html.data, "<input type=\"checkbox\" disabled> todo") != nullptr);
        SUMMA_TEST_ASSERT(strstr(html.data, "<input type=\"checkbox\" checked disabled> done") != nullptr);
        SUMMA_TEST_ASSERT(strstr(html.data, "<input type=\"checkbox\" checked disabled> also done") != nullptr);
        SUMMA_TEST_ASSERT(strstr(html.data, "<th style=\"text-align:left\">Name</th>\n") != nullptr);
        SUMMA_TEST_ASSERT(strstr(html.data, "<th style=\"text-align:center\">Score</th>\n") != nullptr);
        SUMMA_TEST_ASSERT(strstr(html.data, "<th style=\"text-align:right\">Align</th>\n") != nullptr);
        SUMMA_TEST_ASSERT(strstr(html.data, "<td style=\"text-align:left\">Alice</td>\n") != nullptr);
        SUMMA_TEST_ASSERT(strstr(html.data, "<td style=\"text-align:center\">10</td>\n") != nullptr);
    }
}

void test_md_inlines_links_and_refs(void) {
    const char* src =
        "Text *em* **strong** _u_ __uu__ ***both*** ~~gone~~ foo_bar_baz ``a `b` c`` \\*esc\\*.\n"
        "\n"
        "See [Summa][repo], [Home], <https://example.com>, <user@example.com>, and https://summa.dev/docs.\n"
        "\n"
        "![Logo](https://example.com/logo.png \"Summa Logo\")\n"
        "\n"
        "[repo]: https://github.com/exokomodo/summa \"GitHub\"\n"
        "[home]: /home\n";

    SCOPED_MD_BUF(html) {
        SUMMA_TEST_ASSERT(summa_md_to_html(src, strlen(src), nullptr, nullptr, &html) == SUMMA_MD_OK);
        SUMMA_TEST_ASSERT(strstr(html.data, "<em>em</em>") != nullptr);
        SUMMA_TEST_ASSERT(strstr(html.data, "<strong>strong</strong>") != nullptr);
        SUMMA_TEST_ASSERT(strstr(html.data, "<em>u</em>") != nullptr);
        SUMMA_TEST_ASSERT(strstr(html.data, "<strong>uu</strong>") != nullptr);
        SUMMA_TEST_ASSERT(strstr(html.data, "<strong><em>both</em></strong>") != nullptr);
        SUMMA_TEST_ASSERT(strstr(html.data, "<del>gone</del>") != nullptr);
        SUMMA_TEST_ASSERT(strstr(html.data, "foo_bar_baz") != nullptr);
        SUMMA_TEST_ASSERT(strstr(html.data, "<code>a `b` c</code>") != nullptr);
        SUMMA_TEST_ASSERT(strstr(html.data, "*esc*") != nullptr);
        SUMMA_TEST_ASSERT(
            strstr(html.data, "<a href=\"https://github.com/exokomodo/summa\" title=\"GitHub\">Summa</a>") != nullptr);
        SUMMA_TEST_ASSERT(strstr(html.data, "<a href=\"/home\">Home</a>") != nullptr);
        SUMMA_TEST_ASSERT(strstr(html.data, "<a href=\"https://example.com\">https://example.com</a>") != nullptr);
        SUMMA_TEST_ASSERT(strstr(html.data, "<a href=\"mailto:user@example.com\">user@example.com</a>") != nullptr);
        SUMMA_TEST_ASSERT(strstr(html.data, "<a href=\"https://summa.dev/docs\">https://summa.dev/docs</a>") !=
                          nullptr);
        SUMMA_TEST_ASSERT(
            strstr(html.data, "<img src=\"https://example.com/logo.png\" alt=\"Logo\" title=\"Summa Logo\">") !=
            nullptr);
    }
}

void test_md_xss_and_url_safety(void) {
    SUMMA_TEST_ASSERT(summa_md_url_is_safe("/relative/path", 14u));
    SUMMA_TEST_ASSERT(summa_md_url_is_safe("#anchor", 7u));
    SUMMA_TEST_ASSERT(summa_md_url_is_safe("https://example.com", 19u));
    SUMMA_TEST_ASSERT(summa_md_url_is_safe("mailto:a@b.com", 14u));
    SUMMA_TEST_ASSERT(summa_md_url_is_safe("data:image/png;base64,AA==", 26u));
    SUMMA_TEST_ASSERT(!summa_md_url_is_safe("javascript:alert(1)", 19u));
    SUMMA_TEST_ASSERT(!summa_md_url_is_safe("JAVASCRIPT:alert(1)", 19u));
    SUMMA_TEST_ASSERT(!summa_md_url_is_safe("vbscript:msgbox(1)", 18u));
    SUMMA_TEST_ASSERT(!summa_md_url_is_safe("data:text/html,<script>", 23u));
    SUMMA_TEST_ASSERT(!summa_md_url_is_safe("https://evil.com\npath", 21u));

    const char* src = "[bad1](javascript:alert(1))\n"
                      "[bad2](vbscript:msgbox(1))\n"
                      "![bad3](data:text/html;base64,PHNjcmlwdD4=)\n"
                      "<script>alert('xss')</script>\n";

    SCOPED_MD_BUF(html) {
        SUMMA_TEST_ASSERT(summa_md_to_html(src, strlen(src), nullptr, nullptr, &html) == SUMMA_MD_OK);
        SUMMA_TEST_ASSERT(strstr(html.data, "javascript:") == nullptr);
        SUMMA_TEST_ASSERT(strstr(html.data, "vbscript:") == nullptr);
        SUMMA_TEST_ASSERT(strstr(html.data, "data:text/html") == nullptr);
        SUMMA_TEST_ASSERT(strstr(html.data, "<script>") == nullptr);
        SUMMA_TEST_ASSERT(strstr(html.data, "&lt;script&gt;") != nullptr);
        SUMMA_TEST_ASSERT(strstr(html.data, "<a>bad1</a>") != nullptr);
        SUMMA_TEST_ASSERT(strstr(html.data, "<img alt=\"bad3\">") != nullptr);
    }

    const char* raw = "Hello <b>world</b>\n";
    SCOPED_MD_BUF(unesc) {
        SummaMdHtmlOptions hopts = summa_md_html_options_default();
        hopts.escape_raw_html    = false;
        SUMMA_TEST_ASSERT(summa_md_to_html(raw, strlen(raw), nullptr, &hopts, &unesc) == SUMMA_MD_OK);
        SUMMA_TEST_ASSERT(strstr(unesc.data, "<b>world</b>") != nullptr);
    }
}

void test_md_ansi_plain_and_depth_limit(void) {
    const char* src = "# Title\n\nHello **bold** `code` [link](https://example.com) and ~~old~~.\n\n- [x] Ship\n";

    SCOPED_MD_NODE(doc, nullptr) {
        SUMMA_TEST_ASSERT(summa_md_parse(src, strlen(src), nullptr, &doc) == SUMMA_MD_OK);

        SCOPED_MD_BUF(ansi_color) {
            SummaMdAnsiOptions aopts = summa_md_ansi_options_default();
            aopts.use_color          = true;
            SUMMA_TEST_ASSERT(summa_md_render_ansi(doc, &aopts, &ansi_color) == SUMMA_MD_OK);
            SUMMA_TEST_ASSERT(strstr(ansi_color.data, "\033[1;36m# Title\033[0m") != nullptr);
            SUMMA_TEST_ASSERT(strstr(ansi_color.data, "\033[1mbold\033[0m") != nullptr);
            SUMMA_TEST_ASSERT(strstr(ansi_color.data, "(https://example.com)") != nullptr);
            SUMMA_TEST_ASSERT(strstr(ansi_color.data, "[x] Ship") != nullptr);
        }

        SCOPED_MD_BUF(ansi_plain) {
            SummaMdAnsiOptions aopts = summa_md_ansi_options_default();
            aopts.use_color          = false;
            aopts.wrap_width         = 24u;
            SUMMA_TEST_ASSERT(summa_md_render_ansi(doc, &aopts, &ansi_plain) == SUMMA_MD_OK);
            SUMMA_TEST_ASSERT(strstr(ansi_plain.data, "\033[") == nullptr);
            SUMMA_TEST_ASSERT(strstr(ansi_plain.data, "# Title") != nullptr);
        }

        SCOPED_MD_BUF(plain) {
            SUMMA_TEST_ASSERT(summa_md_render_plain(doc, &plain) == SUMMA_MD_OK);
            SUMMA_TEST_ASSERT(strstr(plain.data, "\033[") == nullptr);
            SUMMA_TEST_ASSERT(strstr(plain.data, "Title") != nullptr);
            SUMMA_TEST_ASSERT(strstr(plain.data, "https://example.com") == nullptr);
            SUMMA_TEST_ASSERT(strstr(plain.data, "link") != nullptr);
        }
    }

    const char* deep = "> > > > > hi\n";
    SCOPED_MD_NODE(dnode, nullptr) {
        SummaMdParseOptions popts = summa_md_parse_options_default();
        popts.max_depth           = 3u;
        SUMMA_TEST_ASSERT(summa_md_parse(deep, strlen(deep), &popts, &dnode) == SUMMA_MD_ERR_DEPTH_LIMIT);
    }
}

int main(int argc, char** argv) {
    summa_test_begin("markdown", argc, argv);
    SUMMA_TEST_RUN(test_md_headings_toc_and_blocks);
    SUMMA_TEST_RUN(test_md_lists_tasklists_and_tables);
    SUMMA_TEST_RUN(test_md_inlines_links_and_refs);
    SUMMA_TEST_RUN(test_md_xss_and_url_safety);
    SUMMA_TEST_RUN(test_md_ansi_plain_and_depth_limit);
    return summa_test_end();
}
