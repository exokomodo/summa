#define SUMMA_URL_IMPLEMENTATION

#include <summa/url/url.h>
#include <summa/url/url.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdlib.h>
#include <string.h>

typedef char* ScopedCstr;
static void   free_scoped_cstr(ScopedCstr p) {
    free(p);
}
#define SCOPED_STR(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedCstr, var, (init), free_scoped_cstr)

typedef SummaUrl* ScopedUrlPtr;
static SummaUrl*  alloc_url_ptr(void) {
    SummaUrl* u = calloc(1u, sizeof(*u));
    if (u)
        summa_url_init(u);
    return u;
}
static void free_url_ptr(ScopedUrlPtr u) {
    if (u) {
        summa_url_free(u);
        free(u);
    }
}
#define SCOPED_URL_PTR(var) SUMMA_TEST_SCOPED_VALUE(ScopedUrlPtr, var, alloc_url_ptr(), free_url_ptr)

typedef SummaUrlQuery* ScopedQueryPtr;
static SummaUrlQuery*  alloc_query_ptr(void) {
    SummaUrlQuery* q = calloc(1u, sizeof(*q));
    if (q)
        summa_url_query_init(q);
    return q;
}
static void free_query_ptr(ScopedQueryPtr q) {
    if (q) {
        summa_url_query_free(q);
        free(q);
    }
}
#define SCOPED_QUERY_PTR(var) SUMMA_TEST_SCOPED_VALUE(ScopedQueryPtr, var, alloc_query_ptr(), free_query_ptr)

void test_url_parse_and_format_matrix(void) {
    SCOPED_URL_PTR(u)
    SCOPED_URL_PTR(cloned) {
        SUMMA_TEST_ASSERT(summa_url_parse_cstr("https://user:p%40ss@[::1]:8443/v1/items?a=1#frag", u));
        SUMMA_TEST_ASSERT_EQ_STR("https", u->scheme);
        SUMMA_TEST_ASSERT(u->has_authority);
        SUMMA_TEST_ASSERT_EQ_STR("user:p%40ss", u->userinfo);
        SUMMA_TEST_ASSERT_EQ_STR("::1", u->host);
        SUMMA_TEST_ASSERT(u->is_ipv6);
        SUMMA_TEST_ASSERT(u->has_port);
        SUMMA_TEST_ASSERT_EQ(8443u, u->port);
        SUMMA_TEST_ASSERT_EQ(8443u, summa_url_effective_port(u));
        SUMMA_TEST_ASSERT_EQ_STR("/v1/items", u->path);
        SUMMA_TEST_ASSERT(u->has_query);
        SUMMA_TEST_ASSERT_EQ_STR("a=1", u->query);
        SUMMA_TEST_ASSERT(u->has_fragment);
        SUMMA_TEST_ASSERT_EQ_STR("frag", u->fragment);

        SCOPED_STR(fmt, summa_url_format(u, nullptr)) {
            SUMMA_TEST_ASSERT_EQ_STR("https://user:p%40ss@[::1]:8443/v1/items?a=1#frag", fmt);
        }

        SUMMA_TEST_ASSERT(summa_url_clone(u, cloned));
        SUMMA_TEST_ASSERT(summa_url_equals(u, cloned));

        /* Re-parsing into an already populated SummaUrl cleanly replaces contents without leaking */
        SUMMA_TEST_ASSERT(summa_url_parse_cstr("http://[2001:db8::1]/", u));
        SUMMA_TEST_ASSERT_EQ_STR("2001:db8::1", u->host);
        SUMMA_TEST_ASSERT(u->is_ipv6);
        SUMMA_TEST_ASSERT(!u->has_port);
        SUMMA_TEST_ASSERT_EQ(80u, summa_url_effective_port(u));
        SUMMA_TEST_ASSERT(!u->has_query);
        SUMMA_TEST_ASSERT(!u->has_fragment);
        SUMMA_TEST_ASSERT(!summa_url_equals(u, cloned));

        /* file:///etc/hosts (has authority="") vs file:/etc/hosts (no authority) */
        SUMMA_TEST_ASSERT(summa_url_parse_cstr("file:///etc/hosts", u));
        SUMMA_TEST_ASSERT(u->has_authority);
        SUMMA_TEST_ASSERT_EQ_STR("", u->host);
        SUMMA_TEST_ASSERT_EQ_STR("/etc/hosts", u->path);
        SCOPED_STR(f1, summa_url_format(u, nullptr)) {
            SUMMA_TEST_ASSERT_EQ_STR("file:///etc/hosts", f1);
        }

        SUMMA_TEST_ASSERT(summa_url_parse_cstr("file:/etc/hosts", u));
        SUMMA_TEST_ASSERT(!u->has_authority);
        SUMMA_TEST_ASSERT_EQ_STR("/etc/hosts", u->path);
        SCOPED_STR(f2, summa_url_format(u, nullptr)) {
            SUMMA_TEST_ASSERT_EQ_STR("file:/etc/hosts", f2);
        }

        /* mailto & urn */
        SUMMA_TEST_ASSERT(summa_url_parse_cstr("mailto:a@b.com", u));
        SUMMA_TEST_ASSERT(!u->has_authority);
        SUMMA_TEST_ASSERT_EQ_STR("mailto", u->scheme);
        SUMMA_TEST_ASSERT_EQ_STR("a@b.com", u->path);

        SUMMA_TEST_ASSERT(summa_url_parse_cstr("urn:isbn:0451450523", u));
        SUMMA_TEST_ASSERT_EQ_STR("urn", u->scheme);
        SUMMA_TEST_ASSERT_EQ_STR("isbn:0451450523", u->path);

        /* Empty query `?` and empty fragment `#` preserve has_query / has_fragment */
        SUMMA_TEST_ASSERT(summa_url_parse_cstr("http://example.com/a?#", u));
        SUMMA_TEST_ASSERT(u->has_query && strcmp(u->query, "") == 0);
        SUMMA_TEST_ASSERT(u->has_fragment && strcmp(u->fragment, "") == 0);
        SCOPED_STR(f3, summa_url_format(u, nullptr)) {
            SUMMA_TEST_ASSERT_EQ_STR("http://example.com/a?#", f3);
        }

        /* Absent query/fragment keep has_query=false, has_fragment=false */
        SUMMA_TEST_ASSERT(summa_url_parse_cstr("http://example.com/a", u));
        SUMMA_TEST_ASSERT(!u->has_query && !u->has_fragment);

        /* Invalid inputs rejected cleanly */
        SUMMA_TEST_ASSERT(!summa_url_parse(nullptr, 1u, u));
        SUMMA_TEST_ASSERT(!summa_url_parse("http://a/b\n", 11u, u));
        SUMMA_TEST_ASSERT(!summa_url_parse("http://a\0b", 10u, u));
        SUMMA_TEST_ASSERT(!summa_url_parse_cstr("1http://a", u));
        SUMMA_TEST_ASSERT(!summa_url_parse_cstr("://a", u));
        SUMMA_TEST_ASSERT(!summa_url_parse_cstr("http://[::1", u));
        SUMMA_TEST_ASSERT(!summa_url_parse_cstr("http://[::1]junk/p", u));
        SUMMA_TEST_ASSERT(!summa_url_parse_cstr("http://example.com:65536/", u));
        SUMMA_TEST_ASSERT(!summa_url_parse_cstr("http://example.com:abc/", u));
        SUMMA_TEST_ASSERT(!summa_url_parse_cstr("http://::1/", u));
        SUMMA_TEST_ASSERT(!summa_url_parse_cstr("/path/[bad]", u));

        /* Relative accepted by parse, rejected by parse_absolute */
        SUMMA_TEST_ASSERT(summa_url_parse("/rel/path?x=1", 13u, u));
        SUMMA_TEST_ASSERT(!summa_url_parse_absolute("/rel/path?x=1", 13u, u));
        SUMMA_TEST_ASSERT(summa_url_parse_absolute("https://ok.test/x", 17u, u));
    }
}

void test_url_rfc3986_resolution_vectors(void) {
    static const struct {
        const char* rel;
        const char* expected;
    } VECTORS[] = {
        /* RFC 3986 §5.4.1 Normal Examples */
        {"g:h", "g:h"},
        {"g", "http://a/b/c/g"},
        {"./g", "http://a/b/c/g"},
        {"g/", "http://a/b/c/g/"},
        {"/g", "http://a/g"},
        {"//g", "http://g"},
        {"?y", "http://a/b/c/d;p?y"},
        {"g?y", "http://a/b/c/g?y"},
        {"#s", "http://a/b/c/d;p?q#s"},
        {"g#s", "http://a/b/c/g#s"},
        {"g?y#s", "http://a/b/c/g?y#s"},
        {";x", "http://a/b/c/;x"},
        {"g;x", "http://a/b/c/g;x"},
        {"g;x?y#s", "http://a/b/c/g;x?y#s"},
        {"", "http://a/b/c/d;p?q"},
        {".", "http://a/b/c/"},
        {"./", "http://a/b/c/"},
        {"..", "http://a/b/"},
        {"../", "http://a/b/"},
        {"../g", "http://a/b/g"},
        {"../..", "http://a/"},
        {"../../", "http://a/"},
        {"../../g", "http://a/g"},
        /* RFC 3986 §5.4.2 Abnormal Examples */
        {"../../../g", "http://a/g"},
        {"../../../../g", "http://a/g"},
        {"/./g", "http://a/g"},
        {"/../g", "http://a/g"},
        {"g.", "http://a/b/c/g."},
        {".g", "http://a/b/c/.g"},
        {"g..", "http://a/b/c/g.."},
        {"..g", "http://a/b/c/..g"},
        {"./../g", "http://a/b/g"},
        {"./g/.", "http://a/b/c/g/"},
        {"g/./h", "http://a/b/c/g/h"},
        {"g/../h", "http://a/b/c/h"},
        {"g;x=1/./y", "http://a/b/c/g;x=1/y"},
        {"g;x=1/../y", "http://a/b/c/y"},
        {"g?y/./x", "http://a/b/c/g?y/./x"},
        {"g?y/../x", "http://a/b/c/g?y/../x"},
        {"g#s/./x", "http://a/b/c/g#s/./x"},
        {"g#s/../x", "http://a/b/c/g#s/../x"},
        {"http:g", "http:g"},
    };

    const char* base = "http://a/b/c/d;p?q";
    for (size_t i = 0u; i < sizeof(VECTORS) / sizeof(VECTORS[0]); ++i) {
        SCOPED_STR(resolved, summa_url_resolve_cstr(base, VECTORS[i].rel, nullptr)) {
            SUMMA_TEST_ASSERT(resolved != nullptr);
            SUMMA_TEST_ASSERT_EQ_STR(VECTORS[i].expected, resolved);
        }
    }

    /* Empty-path base authority merge + in-place aliasing resolve(&base, &rel, &base) */
    SCOPED_URL_PTR(b)
    SCOPED_URL_PTR(r) {
        SUMMA_TEST_ASSERT(summa_url_parse_cstr("https://example.com", b));
        SUMMA_TEST_ASSERT(summa_url_parse_cstr("api/v1", r));
        SUMMA_TEST_ASSERT(summa_url_resolve(b, r, b));
        SCOPED_STR(s, summa_url_format(b, nullptr)) {
            SUMMA_TEST_ASSERT_EQ_STR("https://example.com/api/v1", s);
        }
    }
}

void test_url_normalize_origin_and_userinfo(void) {
    SCOPED_URL_PTR(u) {
        SUMMA_TEST_ASSERT(summa_url_parse_cstr("HTTP://Example.COM:80/%7ealice/drop/../%2f%41/bob?k=%7e1#sec%42", u));
        SUMMA_TEST_ASSERT(summa_url_normalize(u));
        SCOPED_STR(s, summa_url_format(u, nullptr)) {
            SUMMA_TEST_ASSERT_EQ_STR("http://example.com/~alice/%2FA/bob?k=~1#secB", s);
        }

        /* Default ports for https/ws/wss/http dropped; empty http path -> "/" */
        SUMMA_TEST_ASSERT(summa_url_parse_cstr("HTTPS://API.Example.org:443", u));
        SUMMA_TEST_ASSERT(summa_url_normalize(u));
        SCOPED_STR(s2, summa_url_format(u, nullptr)) {
            SUMMA_TEST_ASSERT_EQ_STR("https://api.example.org/", s2);
        }
        SCOPED_STR(o2, summa_url_origin(u, nullptr)) {
            SUMMA_TEST_ASSERT_EQ_STR("https://api.example.org", o2);
        }

        SUMMA_TEST_ASSERT(summa_url_parse_cstr("WSS://[::1]:8443/chat", u));
        SCOPED_STR(o3, summa_url_origin(u, nullptr)) {
            SUMMA_TEST_ASSERT_EQ_STR("wss://[::1]:8443", o3);
        }

        /* Non-authority URI has nullptr origin */
        SUMMA_TEST_ASSERT(summa_url_parse_cstr("mailto:x@y.com", u));
        SUMMA_TEST_ASSERT(summa_url_origin(u, nullptr) == nullptr);

        /* Userinfo splitting with percent decoding */
        SUMMA_TEST_ASSERT(summa_url_parse_cstr("https://alice%20b:s%40cret@host/p", u));
        SCOPED_STR(usr, nullptr)
        SCOPED_STR(pwd, nullptr) {
            SUMMA_TEST_ASSERT(summa_url_userinfo_split(u, &usr, &pwd));
            SUMMA_TEST_ASSERT_EQ_STR("alice b", usr);
            SUMMA_TEST_ASSERT_EQ_STR("s@cret", pwd);
        }

        SUMMA_TEST_ASSERT(summa_url_parse_cstr("https://onlyuser@host/p", u));
        SCOPED_STR(usr2, nullptr)
        SCOPED_STR(pwd2, nullptr) {
            SUMMA_TEST_ASSERT(summa_url_userinfo_split(u, &usr2, &pwd2));
            SUMMA_TEST_ASSERT_EQ_STR("onlyuser", usr2);
            SUMMA_TEST_ASSERT(pwd2 == nullptr);
        }
    }
}

void test_url_percent_codec_and_query(void) {
    const char* raw = "a b/c?d+e=1*~";
    SCOPED_STR(ec, summa_url_percent_encode(raw, strlen(raw), SUMMA_URL_ENCODE_COMPONENT, nullptr)) {
        SUMMA_TEST_ASSERT_EQ_STR("a%20b%2Fc%3Fd%2Be%3D1%2A~", ec);
    }
    SCOPED_STR(ep, summa_url_percent_encode("a /b@c:1!", 9u, SUMMA_URL_ENCODE_PATH, nullptr)) {
        SUMMA_TEST_ASSERT_EQ_STR("a%20/b@c:1!", ep);
    }
    SCOPED_STR(eq, summa_url_percent_encode("a b+c", 5u, SUMMA_URL_ENCODE_QUERY, nullptr)) {
        SUMMA_TEST_ASSERT_EQ_STR("a%20b%2Bc", eq);
    }
    SCOPED_STR(ef, summa_url_percent_encode("a b+c*", 6u, SUMMA_URL_ENCODE_QUERY_FORM, nullptr)) {
        SUMMA_TEST_ASSERT_EQ_STR("a+b%2Bc*", ef);
    }

    SCOPED_STR(d1, nullptr) {
        size_t dlen = 0u;
        SUMMA_TEST_ASSERT(summa_url_percent_decode("a+b%20c%21", 10u, false, &d1, &dlen));
        SUMMA_TEST_ASSERT_EQ_STR("a+b c!", d1);
        SUMMA_TEST_ASSERT_EQ(6u, dlen);
    }
    SCOPED_STR(d2, nullptr) {
        SUMMA_TEST_ASSERT(summa_url_percent_decode("a+b%20c%2B1", 11u, true, &d2, nullptr));
        SUMMA_TEST_ASSERT_EQ_STR("a b c+1", d2);
    }

    char* bad = nullptr;
    SUMMA_TEST_ASSERT(!summa_url_percent_decode("%2", 2u, false, &bad, nullptr) && bad == nullptr);
    SUMMA_TEST_ASSERT(!summa_url_percent_decode("%GG", 3u, false, &bad, nullptr) && bad == nullptr);

    /* Query parse, multi-value inspection, set/append/remove, and set_query round-trip */
    SCOPED_QUERY_PTR(q) {
        const char* qin = "?tag=a&name=hello+world&tag=b&flag";
        SUMMA_TEST_ASSERT(summa_url_query_parse(qin, strlen(qin), q));
        SUMMA_TEST_ASSERT_EQ(4u, q->count);
        SUMMA_TEST_ASSERT(summa_url_query_has(q, "flag"));
        SUMMA_TEST_ASSERT_EQ_STR("", summa_url_query_get(q, "flag"));
        SUMMA_TEST_ASSERT_EQ_STR("hello world", summa_url_query_get(q, "name"));
        SUMMA_TEST_ASSERT(summa_url_query_get(q, "missing") == nullptr);

        const char* tags[4] = {0};
        SUMMA_TEST_ASSERT_EQ(2u, summa_url_query_get_all(q, "tag", tags, 4u));
        SUMMA_TEST_ASSERT_EQ_STR("a", tags[0]);
        SUMMA_TEST_ASSERT_EQ_STR("b", tags[1]);

        SUMMA_TEST_ASSERT(summa_url_query_set(q, "tag", "only"));
        SUMMA_TEST_ASSERT_EQ(1u, summa_url_query_get_all(q, "tag", tags, 4u));
        SUMMA_TEST_ASSERT_EQ_STR("only", tags[0]);

        SUMMA_TEST_ASSERT(summa_url_query_append(q, "page", "2"));
        SUMMA_TEST_ASSERT_EQ(1u, summa_url_query_remove(q, "flag"));
        SUMMA_TEST_ASSERT(!summa_url_query_has(q, "flag"));

        SCOPED_URL_PTR(u) {
            SUMMA_TEST_ASSERT(summa_url_parse_cstr("https://example.com/search", u));
            SUMMA_TEST_ASSERT(summa_url_set_query(u, q));
            SCOPED_STR(formatted, summa_url_format(u, nullptr)) {
                SUMMA_TEST_ASSERT_EQ_STR("https://example.com/search?tag=only&name=hello+world&page=2", formatted);
            }
        }

        SUMMA_TEST_ASSERT(!summa_url_query_parse("bad=%ZZ", 7u, q));
    }
}

int main(int argc, char** argv) {
    summa_test_begin("url", argc, argv);
    SUMMA_TEST_RUN(test_url_parse_and_format_matrix);
    SUMMA_TEST_RUN(test_url_rfc3986_resolution_vectors);
    SUMMA_TEST_RUN(test_url_normalize_origin_and_userinfo);
    SUMMA_TEST_RUN(test_url_percent_codec_and_query);
    return summa_test_end();
}
