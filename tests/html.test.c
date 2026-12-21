#define SUMMA_HTML_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_HTML_SCHEME_IMPLEMENTATION

#include <summa/html/html.h>
#include <summa/html/html.h> /* verify include & _ONCE guards */
#include <summa/html/html_scheme.h>
#include <summa/html/html_scheme.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdio.h>
#include <string.h>

/* ── Helpers ──────────────────────────────────────────────────────────────── */

/* Stands in for a custom port: records what arrives and in how many writes. */
typedef struct {
    char   text[1024];
    size_t length;
    size_t writes;
} Capture;

static void capture_write(void* userdata, const char* data, size_t length) {
    Capture* const capture = userdata;
    capture->writes++;
    if (length < sizeof(capture->text) - capture->length) {
        memcpy(capture->text + capture->length, data, length);
        capture->length += length;
        capture->text[capture->length] = '\0';
    }
}

static SummaSchemeEnvironment make_env(void) {
    const SummaSchemeEnvironment env = summa_scheme_environment_make_global();
    SUMMA_TEST_ASSERT(summa_html_scheme_register(env));
    return env;
}

static void destroy_env(SummaSchemeEnvironment env) {
    summa_scheme_environment_release(env);
    summa_scheme_collect_cycles();
}

static void destroy_value(SummaSchemeValue value) {
    summa_scheme_value_free(&value);
}

#define SCOPED_ENV(var) SUMMA_TEST_SCOPED_VALUE(SummaSchemeEnvironment, var, make_env(), destroy_env)
#define SCOPED_VALUE(var) \
    SUMMA_TEST_SCOPED_VALUE(SummaSchemeValue, var, summa_make_scheme_unspecified(), destroy_value)

static void assert_evals_to(SummaSchemeEnvironment env, const char* expr, const char* expected) {
    SCOPED_VALUE(result) {
        const SummaSchemeError err = summa_scheme_eval_cstr(env, expr, &result);
        if (err.had) {
            printf("  Scheme error for %s: %s\n", expr, err.message);
        }
        SUMMA_TEST_ASSERT(!err.had);
        SUMMA_TEST_ASSERT(result.type == SummaSchemeStringType);
        if (result.type == SummaSchemeStringType) {
            SUMMA_TEST_ASSERT_EQ_STR(expected, result.value.string.value->value);
        }
    }
}

/* Renders the quasiquoted `tree`. */
static void assert_html(SummaSchemeEnvironment env, const char* tree, const char* expected) {
    char expr[1024];
    snprintf(expr, sizeof(expr), "(html->string `%s)", tree);
    assert_evals_to(env, expr, expected);
}

static void assert_fails(SummaSchemeEnvironment env, const char* expr, const char* message) {
    SCOPED_VALUE(result) {
        const SummaSchemeError err = summa_scheme_eval_cstr(env, expr, &result);
        SUMMA_TEST_ASSERT(err.had);
        SUMMA_TEST_ASSERT_EQ_STR(message, err.had ? err.message : "(no error)");
    }
}

static void assert_html_fails(SummaSchemeEnvironment env, const char* tree, const char* message) {
    char expr[1024];
    char full[1024];
    snprintf(expr, sizeof(expr), "(html->string `%s)", tree);
    snprintf(full, sizeof(full), "html->string: %s", message);
    assert_fails(env, expr, full);
}

/* ── C core ───────────────────────────────────────────────────────────────── */

void test_html_c_escape(void) {
    const char* const src  = "a & b < c > \"d\"";
    Capture           text = {0};
    Capture           attr = {0};
    summa_html_escape(src, strlen(src), capture_write, &text);
    summa_html_escape_attr(src, strlen(src), capture_write, &attr);
    SUMMA_TEST_ASSERT_EQ_STR("a &amp; b &lt; c &gt; \"d\"", text.text);
    SUMMA_TEST_ASSERT_EQ_STR("a &amp; b &lt; c &gt; &quot;d&quot;", attr.text);

    Capture empty = {0};
    summa_html_escape("", 0u, capture_write, &empty);
    SUMMA_TEST_ASSERT(empty.writes == 0u);
}

void test_html_c_element_tables(void) {
    static const char* const VOID_NAMES[] = {
        "area", "base", "br", "col", "embed", "hr", "img", "input", "link", "meta", "source", "track", "wbr", "BR"};
    for (size_t i = 0u; i < sizeof(VOID_NAMES) / sizeof(VOID_NAMES[0]); ++i) {
        SUMMA_TEST_ASSERT(summa_html_is_void_element(VOID_NAMES[i], strlen(VOID_NAMES[i])));
    }
    SUMMA_TEST_ASSERT(!summa_html_is_void_element("b", 1u));
    SUMMA_TEST_ASSERT(!summa_html_is_void_element("brr", 3u));
    SUMMA_TEST_ASSERT(summa_html_is_raw_text_element("script", 6u));
    SUMMA_TEST_ASSERT(summa_html_is_raw_text_element("Style", 5u));
    SUMMA_TEST_ASSERT(!summa_html_is_raw_text_element("title", 5u));
}

void test_html_c_tag_shorthand(void) {
    const char* const src = "div.card#main.wide";
    SummaHtmlTag      tag = {0};
    SUMMA_TEST_ASSERT(summa_html_tag_parse(src, strlen(src), &tag));
    SUMMA_TEST_ASSERT(tag.name_length == 3u && memcmp(tag.name, "div", 3u) == 0);
    SUMMA_TEST_ASSERT(tag.id_length == 4u && memcmp(tag.id, "main", 4u) == 0);

    size_t      cursor = 0u;
    const char* cls    = nullptr;
    size_t      length = 0u;
    SUMMA_TEST_ASSERT(summa_html_tag_next_class(&tag, &cursor, &cls, &length));
    SUMMA_TEST_ASSERT(length == 4u && memcmp(cls, "card", 4u) == 0);
    SUMMA_TEST_ASSERT(summa_html_tag_next_class(&tag, &cursor, &cls, &length));
    SUMMA_TEST_ASSERT(length == 4u && memcmp(cls, "wide", 4u) == 0);
    SUMMA_TEST_ASSERT(!summa_html_tag_next_class(&tag, &cursor, &cls, &length));

    static const char* const BAD[] = {
        "", ".card", "#id", "div.", "div#", "div..a", "div#a#b", "a b", "a>b", "1a", "@"};
    for (size_t i = 0u; i < sizeof(BAD) / sizeof(BAD[0]); ++i) {
        SUMMA_TEST_ASSERT(!summa_html_tag_parse(BAD[i], strlen(BAD[i]), &tag));
    }
}

void test_html_c_comment_safety(void) {
    static const char* const BAD[] = {">", "->x", "a-->b", "a--!>b", "a<!--b", "a<!-"};
    for (size_t i = 0u; i < sizeof(BAD) / sizeof(BAD[0]); ++i) {
        SUMMA_TEST_ASSERT(!summa_html_is_comment_text(BAD[i], strlen(BAD[i])));
    }
    SUMMA_TEST_ASSERT(summa_html_is_comment_text("", 0u));
    SUMMA_TEST_ASSERT(summa_html_is_comment_text("a -- b > c", 10u));
}

/* ── Scheme ───────────────────────────────────────────────────────────────── */

void test_html_scheme_escaping(void) {
    SCOPED_ENV(env) {
        assert_html(env, "(p \"a < b & c > \\\"d\\\"\")", "<p>a &lt; b &amp; c &gt; \"d\"</p>");
        assert_html(env, "(a (@ (title \"<\\\"&\\\">\")))", "<a title=\"&lt;&quot;&amp;&quot;&gt;\"></a>");
        assert_html(env, "(p #\\< #\\x3bb)", "<p>&lt;\xce\xbb</p>");
        assert_html(env, "\"<b>\"", "&lt;b&gt;");
        assert_evals_to(env, "(html-escape \"<\\\"&\\\">\")", "&lt;\"&amp;\"&gt;");
        assert_evals_to(env, "(html-escape-attr \"<\\\"&\\\">\")", "&lt;&quot;&amp;&quot;&gt;");
    }
}

void test_html_scheme_void_elements(void) {
    SCOPED_ENV(env) {
        assert_html(env, "(p (br) (hr) (img (@ (src \"a.png\"))))", "<p><br><hr><img src=\"a.png\"></p>");
        assert_html(env, "(br #f ())", "<br>");
        assert_html(env, "(p)", "<p></p>");
        assert_html_fails(
            env, "(html (body (br \"x\")))", "void element br cannot have children, at html > body > br");
        assert_fails(env,
                     "(html-write '(html (body (br \"x\"))) (open-output-string))",
                     "html-write: void element br cannot have children, at html > body > br");
    }
}

void test_html_scheme_attributes(void) {
    SCOPED_ENV(env) {
        assert_html(env,
                    "(input (@ (type \"checkbox\") (checked #t) (disabled #f) (tabindex 3)))",
                    "<input type=\"checkbox\" checked tabindex=\"3\">");
        assert_html(env, "(p (@) \"x\")", "<p>x</p>");
        assert_html(env, "(p (@ (class (\"a\" #f \"b\"))))", "<p class=\"a b\"></p>");
        assert_html(env,
                    "(p (@ (style ((color . \"red\") (margin 0) (padding . #f) (font \"\\\"X\\\"\")))))",
                    "<p style=\"color: red; margin: 0; font: &quot;X&quot;\"></p>");
        assert_html(env, "(p (@ (style \"color: red\") (class ()) (id #f)))", "<p style=\"color: red\"></p>");
    }
}

void test_html_scheme_shorthand(void) {
    SCOPED_ENV(env) {
        assert_html(env, "(h1.title#top \"Hi\")", "<h1 class=\"title\" id=\"top\">Hi</h1>");
        assert_html(env, "(div.card.wide#main)", "<div class=\"card wide\" id=\"main\"></div>");
        assert_html(env,
                    "(div.card (@ (lang \"en\") (class \"wide\") (class (\"x\" \"y\"))))",
                    "<div class=\"card wide x y\" lang=\"en\"></div>");
        assert_html(env, "(p (@ (lang \"en\") (class \"a\")))", "<p lang=\"en\" class=\"a\"></p>");
        assert_html(env, "(p#a (@ (id \"b\")))", "<p id=\"b\"></p>");
        assert_html(env, "(p#a (@ (id #f)))", "<p id=\"a\"></p>");
        assert_html(env, "(br.a)", "<br class=\"a\">");
    }
}

void test_html_scheme_children(void) {
    SCOPED_ENV(env) {
        assert_html(
            env, "(ul ,@(map (lambda (x) `(li ,x)) '(1 2.5 \"c\")))", "<ul><li>1</li><li>2.5</li><li>c</li></ul>");
        assert_html(env, "(ul ,(map (lambda (x) `(li ,x)) '(1 2)))", "<ul><li>1</li><li>2</li></ul>");
        assert_html(env, "(p #f () ,(and #f \"no\") (\"a\" (b \"c\") (#f (\"d\"))))", "<p>a<b>c</b>d</p>");
        assert_html(env, "((doctype) (html (body)))", "<!DOCTYPE html><html><body></body></html>");
        assert_evals_to(env,
                        "(define-syntax item (syntax-rules () ((_ x) '(li.a (@ (id x)) x))))"
                        "(html->string (item \"b\"))",
                        "<li class=\"a\" id=\"b\">b</li>");
    }
}

void test_html_scheme_raw_text(void) {
    SCOPED_ENV(env) {
        assert_html(env, "(script \"if (a < b && c) x(\\\"y\\\")\")", "<script>if (a < b && c) x(\"y\")</script>");
        assert_html(env, "(style \"a > b {}\" #f (\"i\" 1))", "<style>a > b {}i1</style>");
        assert_html(env, "(script \"'</style>' </scrip\")", "<script>'</style>' </scrip</script>");

        const char* const closing = "content of script contains its closing tag, at head > script";
        assert_html_fails(env, "(head (script \"x</script>\"))", closing);
        assert_html_fails(env, "(head (script \"x</SCRIPT >\"))", closing);
        assert_html_fails(env, "(head (script \"<<\" \"/scr\" #\\i \"pt>\"))", closing);
        assert_html_fails(env, "(head (script (raw \"</script>\")))", closing);
        assert_html_fails(env, "(style (b \"x\"))", "raw-text element style cannot contain elements, at style > b");
    }
}

void test_html_scheme_special_forms(void) {
    SCOPED_ENV(env) {
        assert_html(env, "(p (raw \"<b>&amp;</b>\"))", "<p><b>&amp;</b></p>");
        assert_html(env, "(doctype)", "<!DOCTYPE html>");
        assert_html(env, "(p (comment \" a < b \"))", "<p><!-- a < b --></p>");
        assert_html_fails(env, "(p (raw 1))", "raw expects one string, at p > raw");
        assert_html_fails(env, "(raw \"a\" \"b\")", "raw expects one string, at raw");
        assert_html_fails(env, "(comment)", "comment expects one string, at comment");
        assert_html_fails(env, "(doctype \"x\")", "doctype takes no arguments, at doctype");
        assert_html_fails(
            env, "(p (comment \"a --> b\"))", "comment text would end the comment early, at p > comment");
    }
}

void test_html_scheme_errors(void) {
    SCOPED_ENV(env) {
        assert_html_fails(env, "(html (p foo))", "symbol foo is not a valid child, at html > p");
        assert_html_fails(env, "foo", "symbol foo is not a valid child, at the root");
        assert_html_fails(env, "(p #t)", "boolean is not a valid child, at p");
        assert_html_fails(env, "(p #(1))", "vector is not a valid child, at p");
        assert_html_fails(env, "(p \"a\" . \"b\")", "expected a proper list, at p");
        assert_html_fails(env, "(p (\"a\" . \"b\"))", "expected a proper list, at p");
        assert_html_fails(env, "(p (div..a))", "invalid tag div..a, at p > div..a");
        assert_html_fails(env, "(p \"a\" (@ (id \"b\")))", "attributes must directly follow the tag, at p");
        assert_html_fails(env, "(p (@ id))", "attributes must be (name value) lists, at p");
        assert_html_fails(env, "(p (@ (id . \"b\")))", "attributes must be (name value) lists, at p");
        assert_html_fails(env, "(p (@ (id)))", "attributes must be (name value) lists, at p");
        assert_html_fails(env, "(p (@ (|a b| \"c\")))", "invalid attribute name a b, at p");
        assert_html_fails(env, "(p (@ (title foo)))", "invalid value for attribute title, at p");
        assert_html_fails(env, "(p (@ (title (\"a\"))))", "invalid value for attribute title, at p");
        assert_html_fails(env, "(p (@ (class (1))))", "invalid value for attribute class, at p");
        assert_html_fails(env, "(p (@ (class #t)))", "invalid value for attribute class, at p");
        assert_html_fails(env, "(p (@ (style (\"a\"))))", "invalid value for attribute style, at p");
        assert_html_fails(env, "(p (@ (style ((color red)))))", "invalid value for attribute style, at p");
        assert_fails(env, "(html->string '(p . #0=(\"a\" . #0#)))", "html->string: expected a proper list, at p");
        assert_fails(env,
                     "(define (nest n) (if (= n 0) \"x\" (list (nest (- n 1))))) (html->string (nest 1000))",
                     "html->string: tree is nested too deeply, at the root");
        assert_fails(env, "(html-write '(p) 1)", "html-write - argument 2 must be port, got integer");
        assert_evals_to(env,
                        "(guard (e (#t (error-object-message e))) (html->string '(p x)))",
                        "html->string: symbol x is not a valid child, at p");
    }
}

void test_html_scheme_ports(void) {
    SCOPED_ENV(env) {
        assert_evals_to(env,
                        "(let ((port (open-output-string)))"
                        "  (html-write '(p \"a\") port)"
                        "  (html-write '(br) port)"
                        "  (get-output-string port))",
                        "<p>a</p><br>");
        assert_evals_to(env,
                        "(let ((port (open-output-string)))"
                        "  (parameterize ((current-output-port port)) (html-write '(p \"a\")))"
                        "  (get-output-string port))",
                        "<p>a</p>");

        SUMMA_TEST_SCOPED_FILE(capture) {
            summa_scheme_set_output(capture.file);
            SCOPED_VALUE(result) {
                const SummaSchemeError err = summa_scheme_eval_cstr(env, "(html-write '(p \"<\" (br)))", &result);
                SUMMA_TEST_ASSERT(!err.had);
            }
            summa_scheme_set_output(nullptr);
            char text[64] = {0};
            (void)summa_test_file_read(&capture, text, sizeof(text));
            SUMMA_TEST_ASSERT_EQ_STR("<p>&lt;<br></p>", text);
        }

        const char* const tmp = getenv("TEST_TMPDIR");
        char              path[512];
        char              expr[2048];
        snprintf(path, sizeof(path), "%s/summa_html_test.html", tmp ? tmp : "/tmp");
        snprintf(expr,
                 sizeof(expr),
                 "(call-with-output-file \"%s\" (lambda (port) (html-write '(p \"file\" (br)) port)))"
                 "(call-with-input-file \"%s\" read-line)",
                 path,
                 path);
        assert_evals_to(env, expr, "<p>file<br></p>");
        remove(path);
    }
}

void test_html_scheme_writes_incrementally(void) {
    SCOPED_ENV(env) {
        SCOPED_VALUE(tree) {
            SUMMA_TEST_ASSERT(!summa_scheme_eval_cstr(env, "'(ul (li \"a\") (li \"b\"))", &tree).had);
            Capture port = {0};
            SUMMA_TEST_ASSERT(!summa_html_scheme_write("test", &tree, capture_write, &port).had);
            SUMMA_TEST_ASSERT_EQ_STR("<ul><li>a</li><li>b</li></ul>", port.text);
            SUMMA_TEST_ASSERT(port.writes > 1u);
        }
        /* The first item is already in the port when the second one fails. */
        assert_evals_to(env,
                        "(let ((port (open-output-string)))"
                        "  (guard (e (#t (get-output-string port)))"
                        "    (html-write '(ul (li \"a\") (br \"b\")) port)))",
                        "<ul><li>a</li>");
    }
}

void test_html_scheme_import(void) {
    SCOPED_ENV(env) {
        assert_evals_to(env,
                        "(define-library (page)"
                        "  (import (scheme base) (summa html))"
                        "  (export page)"
                        "  (begin (define (page)"
                        "    (let ((port (open-output-string)))"
                        "      (parameterize ((current-output-port port))"
                        "        (html-write `(p ,(html-escape \"<\"))))"
                        "      (get-output-string port)))))"
                        "(import (prefix (summa html) h:) (page))"
                        "(string-append (page) (h:html->string '(br)))",
                        "<p>&amp;lt;</p><br>");
    }
    SUMMA_TEST_ASSERT(!summa_html_scheme_register(nullptr));
}

int main(int argc, char** argv) {
    summa_test_begin("html", argc, argv);
    SUMMA_TEST_RUN(test_html_c_escape);
    SUMMA_TEST_RUN(test_html_c_element_tables);
    SUMMA_TEST_RUN(test_html_c_tag_shorthand);
    SUMMA_TEST_RUN(test_html_c_comment_safety);
    SUMMA_TEST_RUN(test_html_scheme_escaping);
    SUMMA_TEST_RUN(test_html_scheme_void_elements);
    SUMMA_TEST_RUN(test_html_scheme_attributes);
    SUMMA_TEST_RUN(test_html_scheme_shorthand);
    SUMMA_TEST_RUN(test_html_scheme_children);
    SUMMA_TEST_RUN(test_html_scheme_raw_text);
    SUMMA_TEST_RUN(test_html_scheme_special_forms);
    SUMMA_TEST_RUN(test_html_scheme_errors);
    SUMMA_TEST_RUN(test_html_scheme_ports);
    SUMMA_TEST_RUN(test_html_scheme_writes_incrementally);
    SUMMA_TEST_RUN(test_html_scheme_import);
    return summa_test_end();
}
