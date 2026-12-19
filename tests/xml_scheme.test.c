#define SUMMA_XML_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_XML_SCHEME_IMPLEMENTATION

#include <summa/xml/xml_scheme.h>
#include <summa/xml/xml_scheme.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdio.h>

static void destroy_env(SummaSchemeEnvironment env) {
    if (env)
        summa_scheme_environment_release(env);
    summa_scheme_collect_cycles();
}
static SummaSchemeEnvironment make_xml_env(void) {
    SummaSchemeEnvironment env = summa_scheme_environment_make_global();
    if (!env || !summa_xml_scheme_register(env)) {
        destroy_env(env);
        return nullptr;
    }
    return env;
}
#define SCOPED_ENV(var) SUMMA_TEST_SCOPED_VALUE(SummaSchemeEnvironment, var, make_xml_env(), destroy_env)

static void destroy_val(SummaSchemeValue v) {
    summa_scheme_value_free(&v);
}
#define SCOPED_VAL(var) SUMMA_TEST_SCOPED_VALUE(SummaSchemeValue, var, summa_make_scheme_unspecified(), destroy_val)

void test_xml_scheme_sxml_bindings(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        const char* code =
            "(let* ((doc (xml-parse \"<doc z='2' a='1'><item id='x'>hi &amp; bye</item><item "
            "id='y'>two</item></doc>\"))\n"
            "       (items (xml-children doc 'item))\n"
            "       (canon (xml-stringify doc '((canonical? . #t))))\n"
            "       (built (xml-stringify '(ping (@ (b \"2\") (a \"1\")) \"ok\") '((canonical? . #t)))))\n"
            "  (and (xml-valid? \"<ok/>\")\n"
            "       (not (xml-valid? \"<a></b>\"))\n"
            "       (equal? (xml-attr doc 'a) \"1\")\n"
            "       (eq? (xml-attr doc 'missing) #f)\n"
            "       (= (length items) 2)\n"
            "       (equal? (xml-text (car items)) \"hi & bye\")\n"
            "       (equal? (xml-attr (cadr items) \"id\") \"y\")\n"
            "       (equal? canon \"<doc a=\\\"1\\\" z=\\\"2\\\"><item id=\\\"x\\\">hi &amp; bye</item><item "
            "id=\\\"y\\\">two</item></doc>\")\n"
            "       (equal? built \"<ping a=\\\"1\\\" b=\\\"2\\\">ok</ping>\")))";
        SCOPED_VAL(res) {
            SummaSchemeError err = summa_scheme_eval_cstr(env, code, &res);
            if (err.had)
                fprintf(stderr, "Scheme err: %s\n", err.message ? err.message : "");
            SUMMA_TEST_ASSERT(!err.had);
            SUMMA_TEST_ASSERT(res.type == SummaSchemeBooleanType && res.value.boolean.value);
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("xml_scheme", argc, argv);
    SUMMA_TEST_RUN(test_xml_scheme_sxml_bindings);
    return summa_test_end();
}
