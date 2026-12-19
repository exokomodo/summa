#define SUMMA_TEMPLATE_IMPLEMENTATION
#include <summa/template/template.h>
#include <summa/template/template.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <string.h>

static void destroy_tpl_val(SummaTplValue v) {
    summa_tpl_value_free(&v);
}
#define SCOPED_TPL_VAL(var, init) SUMMA_TEST_SCOPED_VALUE(SummaTplValue, var, init, destroy_tpl_val)

static void destroy_tpl_buf(SummaTplBuffer b) {
    summa_tpl_buffer_free(&b);
}
#define SCOPED_TPL_BUF(var) SUMMA_TEST_SCOPED_VALUE(SummaTplBuffer, var, ((SummaTplBuffer){0}), destroy_tpl_buf)

typedef SummaTpl* ScopedTpl;
static void       destroy_tpl(ScopedTpl t) {
    summa_tpl_free(t);
}
#define SCOPED_TPL(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedTpl, var, init, destroy_tpl)

static void destroy_partials(SummaTplPartials p) {
    summa_tpl_partials_free(&p);
}
#define SCOPED_PARTIALS(var) SUMMA_TEST_SCOPED_VALUE(SummaTplPartials, var, ((SummaTplPartials){0}), destroy_partials)

static bool reverse_filter(const char*                  in,
                           size_t                       in_len,
                           [[maybe_unused]] const char* arg,
                           [[maybe_unused]] size_t      arg_len,
                           SummaTplBuffer*              out,
                           [[maybe_unused]] void*       userdata) {
    for (size_t i = in_len; i > 0u; --i) {
        if (!summa_tpl__buf_append_ch(out, in[i - 1u])) {
            return false;
        }
    }
    return true;
}

void test_tpl_interpolation_escape_and_comments(void) {
    SCOPED_TPL_VAL(root, summa_tpl_map()) {
        SUMMA_TEST_ASSERT(summa_tpl_map_set_cstr(&root, "html", summa_tpl_cstr("<b>\"a & b'</b>")));
        SUMMA_TEST_ASSERT(summa_tpl_map_set_cstr(&root, "n", summa_tpl_int(42)));
        SUMMA_TEST_ASSERT(summa_tpl_map_set_cstr(&root, "pi", summa_tpl_float(3.5)));
        SUMMA_TEST_ASSERT(summa_tpl_map_set_cstr(&root, "ok", summa_tpl_bool(true)));

        const char* src =
            "Esc: {{html}}\nRaw3: {{{html}}}\nRawAmp: {{& html}}\n{{! secret comment }}\n{{n}}/{{pi}}/{{ok}}\n";
        SCOPED_TPL_BUF(out) {
            SUMMA_TEST_ASSERT(summa_tpl_render_str(src, strlen(src), &root, nullptr, nullptr, &out, nullptr) ==
                              SUMMA_TPL_OK);
            SUMMA_TEST_ASSERT_EQ_STR("Esc: &lt;b&gt;&quot;a &amp; b&#39;&lt;/b&gt;\n"
                                     "Raw3: <b>\"a & b'</b>\n"
                                     "RawAmp: <b>\"a & b'</b>\n"
                                     "42/3.5/true\n",
                                     out.data);
        }

        SCOPED_TPL_BUF(no_esc) {
            SummaTplRenderOptions ropts = summa_tpl_render_options_default();
            ropts.auto_escape           = false;
            const char* s               = "{{html}}";
            SUMMA_TEST_ASSERT(summa_tpl_render_str(s, strlen(s), &root, nullptr, &ropts, &no_esc, nullptr) ==
                              SUMMA_TPL_OK);
            SUMMA_TEST_ASSERT_EQ_STR("<b>\"a & b'</b>", no_esc.data);
        }
    }
}

void test_tpl_sections_loops_dotpaths_and_standalone(void) {
    SCOPED_TPL_VAL(root, summa_tpl_map()) {
        SummaTplValue site = summa_tpl_map();
        SUMMA_TEST_ASSERT(summa_tpl_map_set_cstr(&site, "name", summa_tpl_cstr("Summa")));
        SUMMA_TEST_ASSERT(summa_tpl_map_set_cstr(&root, "site", site));
        SUMMA_TEST_ASSERT(summa_tpl_map_set_cstr(&root, "show", summa_tpl_bool(true)));
        SUMMA_TEST_ASSERT(summa_tpl_map_set_cstr(&root, "empty", summa_tpl_list()));

        SummaTplValue items = summa_tpl_list();
        SUMMA_TEST_ASSERT(summa_tpl_list_push(&items, summa_tpl_cstr("alpha")));
        SUMMA_TEST_ASSERT(summa_tpl_list_push(&items, summa_tpl_cstr("beta")));
        SUMMA_TEST_ASSERT(summa_tpl_list_push(&items, summa_tpl_cstr("gamma")));
        SUMMA_TEST_ASSERT(summa_tpl_map_set_cstr(&root, "items", items));

        const char* src = "{{#show}}\n"
                          "Site: {{site.name}}\r\n"
                          "{{/show}}\n"
                          "{{#items}}\n"
                          "{{@index}}:{{.}}{{^@last}},{{/@last}}\n"
                          "{{/items}}\n"
                          "{{#items}}{{#@first}}[{{this}}]{{/@first}}{{/items}}\n"
                          "{{^empty}}NONE{{/empty}}\n"
                          "{{#empty}}NEVER{{/empty}}";
        SCOPED_TPL_BUF(out) {
            SUMMA_TEST_ASSERT(summa_tpl_render_str(src, strlen(src), &root, nullptr, nullptr, &out, nullptr) ==
                              SUMMA_TPL_OK);
            SUMMA_TEST_ASSERT_EQ_STR("Site: Summa\r\n"
                                     "0:alpha,\n"
                                     "1:beta,\n"
                                     "2:gamma\n"
                                     "[alpha]\n"
                                     "NONE\n",
                                     out.data);
        }
    }
}

void test_tpl_partials_indent_and_delimiters(void) {
    SCOPED_PARTIALS(partials) {
        const char* psrc = "<p>{{name}}</p>\n<span>{{role}}</span>\n";
        SUMMA_TEST_ASSERT(summa_tpl_partials_add(&partials, "card", 4u, psrc, strlen(psrc), nullptr, nullptr) ==
                          SUMMA_TPL_OK);

        const char* rec = "{{> self}}";
        SUMMA_TEST_ASSERT(summa_tpl_partials_add(&partials, "self", 4u, rec, strlen(rec), nullptr, nullptr) ==
                          SUMMA_TPL_OK);

        SCOPED_TPL_VAL(root, summa_tpl_map()) {
            SUMMA_TEST_ASSERT(summa_tpl_map_set_cstr(&root, "name", summa_tpl_cstr("Ada")));
            SUMMA_TEST_ASSERT(summa_tpl_map_set_cstr(&root, "role", summa_tpl_cstr("eng")));

            const char*           src   = "<div>\n"
                                          "  {{> card}}\n"
                                          "</div>\n"
                                          "{{= <% %> =}}\n"
                                          "<%name%> / {{literal}}\n";
            SummaTplRenderOptions ropts = summa_tpl_render_options_default();
            ropts.partials              = &partials;
            SCOPED_TPL_BUF(out) {
                SUMMA_TEST_ASSERT(summa_tpl_render_str(src, strlen(src), &root, nullptr, &ropts, &out, nullptr) ==
                                  SUMMA_TPL_OK);
                SUMMA_TEST_ASSERT_EQ_STR("<div>\n"
                                         "  <p>Ada</p>\n"
                                         "  <span>eng</span>\n"
                                         "</div>\n"
                                         "Ada / {{literal}}\n",
                                         out.data);
            }

            SCOPED_TPL_BUF(deep_out) {
                SummaTplRenderOptions dopts = summa_tpl_render_options_default();
                dopts.partials              = &partials;
                dopts.max_depth             = 8u;
                const char* dsrc            = "{{> self}}";
                SUMMA_TEST_ASSERT(
                    summa_tpl_render_str(dsrc, strlen(dsrc), &root, nullptr, &dopts, &deep_out, nullptr) ==
                    SUMMA_TPL_ERR_DEPTH_LIMIT);
            }
        }
    }
}

void test_tpl_filters_and_errors(void) {
    SCOPED_TPL_VAL(root, summa_tpl_map()) {
        SUMMA_TEST_ASSERT(summa_tpl_map_set_cstr(&root, "s", summa_tpl_cstr("  Hello World!  ")));
        SUMMA_TEST_ASSERT(summa_tpl_map_set_cstr(&root, "empty", summa_tpl_cstr("")));
        SUMMA_TEST_ASSERT(summa_tpl_map_set_cstr(&root, "tag", summa_tpl_cstr("<em>ok</em>")));

        SummaTplValue list = summa_tpl_list();
        SUMMA_TEST_ASSERT(summa_tpl_list_push(&list, summa_tpl_int(1)));
        SUMMA_TEST_ASSERT(summa_tpl_list_push(&list, summa_tpl_int(2)));
        SUMMA_TEST_ASSERT(summa_tpl_map_set_cstr(&root, "list", list));

        const SummaTplFilter  custom[] = {{"rev", reverse_filter, nullptr}};
        SummaTplRenderOptions ropts    = summa_tpl_render_options_default();
        ropts.filters                  = custom;
        ropts.filter_count             = 1u;

        const char* src = "{{s | trim | upper}}|{{s | trim | lower}}|{{s | trim | url}}|"
                          "{{missing | default:\"a:b\"}}|{{empty | default:'fallback'}}|"
                          "{{list | length}}|{{tag | raw}}|{{s | trim | rev}}";
        SCOPED_TPL_BUF(out) {
            SUMMA_TEST_ASSERT(summa_tpl_render_str(src, strlen(src), &root, nullptr, &ropts, &out, nullptr) ==
                              SUMMA_TPL_OK);
            SUMMA_TEST_ASSERT_EQ_STR(
                "HELLO WORLD!|hello world!|Hello%20World%21|a:b|fallback|2|<em>ok</em>|!dlroW olleH", out.data);
        }

        SCOPED_TPL_BUF(strict_out) {
            SummaTplRenderOptions sopts = summa_tpl_render_options_default();
            sopts.strict_vars           = true;
            const char* msrc            = "{{nope}}";
            SUMMA_TEST_ASSERT(summa_tpl_render_str(msrc, strlen(msrc), &root, nullptr, &sopts, &strict_out, nullptr) ==
                              SUMMA_TPL_ERR_MISSING_VAR);
        }

        SCOPED_TPL_BUF(unk_out) {
            const char* usrc = "{{s | nosuchfilter}}";
            SUMMA_TEST_ASSERT(summa_tpl_render_str(usrc, strlen(usrc), &root, nullptr, nullptr, &unk_out, nullptr) ==
                              SUMMA_TPL_ERR_UNKNOWN_FILTER);
        }
    }

    SummaTplErrorInfo ei = {0};
    SCOPED_TPL(t1, nullptr) {
        const char* bad = "{{#a}}hi";
        SUMMA_TEST_ASSERT(summa_tpl_compile(bad, strlen(bad), nullptr, &t1, &ei) == SUMMA_TPL_ERR_UNCLOSED_SECTION);
        SUMMA_TEST_ASSERT(ei.line == 1u);
    }
    SCOPED_TPL(t2, nullptr) {
        const char* bad = "{{#a}}{{/b}}";
        SUMMA_TEST_ASSERT(summa_tpl_compile(bad, strlen(bad), nullptr, &t2, &ei) == SUMMA_TPL_ERR_MISMATCHED_SECTION);
    }
    SCOPED_TPL(t3, nullptr) {
        const char* bad = "{{unclosed";
        SUMMA_TEST_ASSERT(summa_tpl_compile(bad, strlen(bad), nullptr, &t3, &ei) == SUMMA_TPL_ERR_SYNTAX);
    }
}

int main(int argc, char** argv) {
    summa_test_begin("template", argc, argv);
    SUMMA_TEST_RUN(test_tpl_interpolation_escape_and_comments);
    SUMMA_TEST_RUN(test_tpl_sections_loops_dotpaths_and_standalone);
    SUMMA_TEST_RUN(test_tpl_partials_indent_and_delimiters);
    SUMMA_TEST_RUN(test_tpl_filters_and_errors);
    return summa_test_end();
}
