#define SUMMA_INI_IMPLEMENTATION
#include <summa/ini/ini.h>
#include <summa/ini/ini.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <string.h>

static void destroy_ini_doc(SummaIniDoc doc) {
    summa_ini_free(&doc);
}
#define SCOPED_DOC(var) SUMMA_TEST_SCOPED_VALUE(SummaIniDoc, var, (SummaIniDoc){0}, destroy_ini_doc)

static void destroy_ini_buf(SummaIniBuffer buf) {
    summa_ini_buffer_free(&buf);
}
#define SCOPED_BUF(var) SUMMA_TEST_SCOPED_VALUE(SummaIniBuffer, var, (SummaIniBuffer){0}, destroy_ini_buf)

static const char* test_env_lookup(const char* name, size_t len, void* userdata) {
    (void)userdata;
    if (len == 4u && memcmp(name, "HOME", 4u) == 0) {
        return "/home/alice";
    }
    if (len == 5u && memcmp(name, "EMPTY", 5u) == 0) {
        return "";
    }
    return nullptr;
}

void test_ini_basic_sections_and_types(void) {
    static const char SRC[] = "\xef\xbb\xbf"
                              "# leading comment\r\n"
                              "; another comment\r\n"
                              "app = summa\r\n"
                              "color = #ff00aa\r\n"
                              "url = https://example.com#top  # inline note\r\n"
                              "\r\n"
                              "[server]\r\n"
                              "port = 8080\r\n"
                              "retries = -3\r\n"
                              "timeout = 2.5\r\n"
                              "enabled = yes\r\n"
                              "debug = OFF\r\n"
                              "\r\n"
                              "[remote \"origin\"]\r\n"
                              "fetch = +refs/heads/*:refs/remotes/origin/*\r\n";

    SCOPED_DOC(doc) {
        SummaIniError err = {0};
        SUMMA_TEST_ASSERT(summa_ini_parse_cstr(SRC, nullptr, &doc, &err) == SUMMA_INI_OK);
        SUMMA_TEST_ASSERT(summa_ini_has_section(&doc, ""));
        SUMMA_TEST_ASSERT(summa_ini_has_section(&doc, "server"));
        SUMMA_TEST_ASSERT(summa_ini_has_section(&doc, "remote \"origin\""));
        SUMMA_TEST_ASSERT_EQ_STR("summa", summa_ini_get(&doc, "", "app", ""));
        SUMMA_TEST_ASSERT_EQ_STR("#ff00aa", summa_ini_get(&doc, "", "color", ""));
        SUMMA_TEST_ASSERT_EQ_STR("https://example.com#top", summa_ini_get(&doc, "", "url", ""));
        SUMMA_TEST_ASSERT_EQ_STR("fallback", summa_ini_get(&doc, "missing", "k", "fallback"));

        uint64_t port = 0u;
        int64_t  ret  = 0;
        double   to   = 0.0;
        bool     en   = false;
        bool     dbg  = true;
        SUMMA_TEST_ASSERT(summa_ini_get_u64(&doc, "server", "port", &port) == SUMMA_INI_OK && port == 8080u);
        SUMMA_TEST_ASSERT(summa_ini_get_u64(&doc, "server", "retries", &port) == SUMMA_INI_ERR_TYPE);
        SUMMA_TEST_ASSERT(summa_ini_get_i64(&doc, "server", "retries", &ret) == SUMMA_INI_OK && ret == -3);
        SUMMA_TEST_ASSERT(summa_ini_get_double(&doc, "server", "timeout", &to) == SUMMA_INI_OK && to == 2.5);
        SUMMA_TEST_ASSERT(summa_ini_get_bool(&doc, "server", "enabled", &en) == SUMMA_INI_OK && en);
        SUMMA_TEST_ASSERT(summa_ini_get_bool(&doc, "server", "debug", &dbg) == SUMMA_INI_OK && !dbg);
    }
}

void test_ini_quotes_escapes_and_multiline(void) {
    static const char SRC[] = "[vals]\n"
                              "dq = \"line1\\nline2\\t\\x41\\u00e9\\$RAW\"\n"
                              "sq = 'literal\\n$NOEXP'\n"
                              "cont = hello \\\n"
                              "    world\n"
                              "colon: ok\n"
                              "bare\n";

    SCOPED_DOC(doc) {
        SummaIniOptions opts = summa_ini_options_default();
        opts.allow_colon_sep = true;
        opts.allow_bare_keys = true;
        opts.interpolate     = true;
        SummaIniError err    = {0};
        SUMMA_TEST_ASSERT(summa_ini_parse_cstr(SRC, &opts, &doc, &err) == SUMMA_INI_OK);
        SUMMA_TEST_ASSERT_EQ_STR("line1\nline2\tA\xc3\xa9$RAW", summa_ini_get(&doc, "vals", "dq", ""));
        SUMMA_TEST_ASSERT_EQ_STR("literal\\n$NOEXP", summa_ini_get(&doc, "vals", "sq", ""));
        SUMMA_TEST_ASSERT_EQ_STR("hello world", summa_ini_get(&doc, "vals", "cont", ""));
        SUMMA_TEST_ASSERT_EQ_STR("ok", summa_ini_get(&doc, "vals", "colon", ""));
        SUMMA_TEST_ASSERT(summa_ini_has_key(&doc, "vals", "bare"));
        SUMMA_TEST_ASSERT_EQ_STR("", summa_ini_get(&doc, "vals", "bare", "x"));
    }
}

void test_ini_case_insensitive_and_duplicates(void) {
    static const char SRC[] = "[Sec]\nKey = one\nKEY = two\n";

    SCOPED_DOC(d_app) {
        SummaIniOptions opts  = summa_ini_options_default();
        opts.case_insensitive = true;
        opts.duplicate_policy = SUMMA_INI_DUP_APPEND;
        SUMMA_TEST_ASSERT(summa_ini_parse_cstr(SRC, &opts, &d_app, nullptr) == SUMMA_INI_OK);
        SUMMA_TEST_ASSERT_EQ_STR("two", summa_ini_get(&d_app, "sec", "key", ""));
        const char* vals[4] = {0};
        SUMMA_TEST_ASSERT_EQ_INT(2, (int)summa_ini_get_all(&d_app, "SEC", "Key", vals, 4u));
        SUMMA_TEST_ASSERT_EQ_STR("one", vals[0]);
        SUMMA_TEST_ASSERT_EQ_STR("two", vals[1]);
    }
    SCOPED_DOC(d_first) {
        SummaIniOptions opts  = summa_ini_options_default();
        opts.case_insensitive = true;
        opts.duplicate_policy = SUMMA_INI_DUP_KEEP_FIRST;
        SUMMA_TEST_ASSERT(summa_ini_parse_cstr(SRC, &opts, &d_first, nullptr) == SUMMA_INI_OK);
        SUMMA_TEST_ASSERT_EQ_STR("one", summa_ini_get(&d_first, "sec", "key", ""));
    }
    SCOPED_DOC(d_err) {
        SummaIniOptions opts  = summa_ini_options_default();
        opts.case_insensitive = true;
        opts.duplicate_policy = SUMMA_INI_DUP_ERROR;
        SUMMA_TEST_ASSERT(summa_ini_parse_cstr(SRC, &opts, &d_err, nullptr) == SUMMA_INI_ERR_DUPLICATE_KEY);
    }
}

void test_ini_dotenv_and_interpolation(void) {
    static const char ENV_SRC[] = "export BASE=${HOST}/api\n"
                                  "HOST=https://example.com\n"
                                  "USER_DIR=$HOME/cfg\n"
                                  "DEF1=${MISSING:-fallback}\n"
                                  "DEF2=${EMPTY:-nonempty}\n"
                                  "DEF3=${EMPTY-kept_empty}\n"
                                  "ALT1=${HOST:+set}\n"
                                  "ALT2=${MISSING:+nope}\n"
                                  "NEST=${MISSING:-${EMPTY:-deep}}\n"
                                  "LIT=$$100\n"
                                  "BT=`raw $HOST`\n"
                                  "REQ=${HOST:?missing host}\n";

    SCOPED_DOC(doc) {
        SummaIniError err = {0};
        SUMMA_TEST_ASSERT(summa_ini_parse_dotenv(ENV_SRC, strlen(ENV_SRC), test_env_lookup, nullptr, &doc, &err) ==
                          SUMMA_INI_OK);
        SUMMA_TEST_ASSERT_EQ_STR("https://example.com/api", summa_ini_get(&doc, "", "BASE", ""));
        SUMMA_TEST_ASSERT_EQ_STR("/home/alice/cfg", summa_ini_get(&doc, "", "USER_DIR", ""));
        SUMMA_TEST_ASSERT_EQ_STR("fallback", summa_ini_get(&doc, "", "DEF1", ""));
        SUMMA_TEST_ASSERT_EQ_STR("nonempty", summa_ini_get(&doc, "", "DEF2", ""));
        SUMMA_TEST_ASSERT_EQ_STR("", summa_ini_get(&doc, "", "DEF3", "x"));
        SUMMA_TEST_ASSERT_EQ_STR("set", summa_ini_get(&doc, "", "ALT1", ""));
        SUMMA_TEST_ASSERT_EQ_STR("", summa_ini_get(&doc, "", "ALT2", "x"));
        SUMMA_TEST_ASSERT_EQ_STR("deep", summa_ini_get(&doc, "", "NEST", ""));
        SUMMA_TEST_ASSERT_EQ_STR("$100", summa_ini_get(&doc, "", "LIT", ""));
        SUMMA_TEST_ASSERT_EQ_STR("raw $HOST", summa_ini_get(&doc, "", "BT", ""));
        SUMMA_TEST_ASSERT_EQ_STR("https://example.com", summa_ini_get(&doc, "", "REQ", ""));

        SCOPED_BUF(exp_buf) {
            SUMMA_TEST_ASSERT(
                summa_ini_expand(&doc, "", "${BASE}?d=$DEF1", 15u, test_env_lookup, nullptr, &exp_buf, &err) ==
                SUMMA_INI_OK);
            SUMMA_TEST_ASSERT_EQ_STR("https://example.com/api?d=fallback", exp_buf.data);
        }
    }

    SCOPED_DOC(cross) {
        static const char XSRC[] = "[db]\nhost = db.local\n[app]\ndsn = pg://${db.host}/main\n";
        SummaIniOptions   opts   = summa_ini_options_default();
        opts.interpolate         = true;
        SUMMA_TEST_ASSERT(summa_ini_parse_cstr(XSRC, &opts, &cross, nullptr) == SUMMA_INI_OK);
        SUMMA_TEST_ASSERT_EQ_STR("pg://db.local/main", summa_ini_get(&cross, "app", "dsn", ""));
    }
}

void test_ini_mutation_merge_and_roundtrip(void) {
    SCOPED_DOC(dst)
    SCOPED_DOC(src) {
        summa_ini_init(&dst, false);
        summa_ini_init(&src, false);
        SUMMA_TEST_ASSERT(summa_ini_set(&dst, "app", "name", "demo") == SUMMA_INI_OK);
        SUMMA_TEST_ASSERT(summa_ini_set(&dst, "app", "tricky", "  a # b\n\"$c\"  ") == SUMMA_INI_OK);
        SUMMA_TEST_ASSERT(summa_ini_set(&src, "app", "name", "override") == SUMMA_INI_OK);
        SUMMA_TEST_ASSERT(summa_ini_set(&src, "extra", "flag", "true") == SUMMA_INI_OK);
        SUMMA_TEST_ASSERT(summa_ini_merge(&dst, &src, false) == SUMMA_INI_OK);
        SUMMA_TEST_ASSERT_EQ_STR("demo", summa_ini_get(&dst, "app", "name", ""));
        SUMMA_TEST_ASSERT(summa_ini_merge(&dst, &src, true) == SUMMA_INI_OK);
        SUMMA_TEST_ASSERT_EQ_STR("override", summa_ini_get(&dst, "app", "name", ""));
        SUMMA_TEST_ASSERT(summa_ini_remove_section(&dst, "extra"));
        SUMMA_TEST_ASSERT(!summa_ini_has_section(&dst, "extra"));

        SCOPED_BUF(out) {
            SUMMA_TEST_ASSERT(summa_ini_write(&dst, false, &out) == SUMMA_INI_OK);
            SCOPED_DOC(rt) {
                SummaIniOptions opts = summa_ini_options_default();
                opts.interpolate     = true;
                SUMMA_TEST_ASSERT(summa_ini_parse(out.data, out.len, &opts, &rt, nullptr) == SUMMA_INI_OK);
                SUMMA_TEST_ASSERT_EQ_STR("override", summa_ini_get(&rt, "app", "name", ""));
                SUMMA_TEST_ASSERT_EQ_STR("  a # b\n\"$c\"  ", summa_ini_get(&rt, "app", "tricky", ""));
            }
        }
    }
}

void test_ini_errors_and_edge_cases(void) {
    SCOPED_DOC(doc) {
        SummaIniError err = {0};
        SUMMA_TEST_ASSERT(summa_ini_parse_cstr("[unclosed\na=1", nullptr, &doc, &err) ==
                          SUMMA_INI_ERR_UNTERMINATED_SECTION);
        SUMMA_TEST_ASSERT(summa_ini_parse_cstr("a=\"unclosed", nullptr, &doc, &err) ==
                          SUMMA_INI_ERR_UNTERMINATED_STRING);
        SUMMA_TEST_ASSERT(summa_ini_parse_cstr("no_eq", nullptr, &doc, &err) == SUMMA_INI_ERR_SYNTAX);
        SUMMA_TEST_ASSERT(summa_ini_parse_dotenv("[sec]\n", 6u, nullptr, nullptr, &doc, &err) == SUMMA_INI_ERR_SYNTAX);
        SUMMA_TEST_ASSERT(summa_ini_parse_dotenv("A=$B\nB=$A\n", 10u, nullptr, nullptr, &doc, &err) ==
                          SUMMA_INI_ERR_INTERP_CYCLE);
        SUMMA_TEST_ASSERT(summa_ini_parse_dotenv("X=${UNSET:?boom}\n", 17u, nullptr, nullptr, &doc, &err) ==
                          SUMMA_INI_ERR_INTERP_MISSING);
        SUMMA_TEST_ASSERT(summa_ini_parse_cstr("d = nan\ni = inf\n", nullptr, &doc, &err) == SUMMA_INI_OK);
        double dv = 0.0;
        SUMMA_TEST_ASSERT(summa_ini_get_double(&doc, "", "d", &dv) == SUMMA_INI_ERR_TYPE);
        SUMMA_TEST_ASSERT(summa_ini_get_double(&doc, "", "i", &dv) == SUMMA_INI_ERR_TYPE);
        SUMMA_TEST_ASSERT(strcmp(summa_ini_status_str(SUMMA_INI_OK), "ok") == 0);
    }
}

int main(int argc, char** argv) {
    summa_test_begin("ini", argc, argv);
    SUMMA_TEST_RUN(test_ini_basic_sections_and_types);
    SUMMA_TEST_RUN(test_ini_quotes_escapes_and_multiline);
    SUMMA_TEST_RUN(test_ini_case_insensitive_and_duplicates);
    SUMMA_TEST_RUN(test_ini_dotenv_and_interpolation);
    SUMMA_TEST_RUN(test_ini_mutation_merge_and_roundtrip);
    SUMMA_TEST_RUN(test_ini_errors_and_edge_cases);
    return summa_test_end();
}
