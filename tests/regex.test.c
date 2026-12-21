#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <summa/regex/regex.h>
#define SUMMA_REGEX_IMPLEMENTATION
#include <summa/regex/regex.h>
#include <summa/regex/regex.h> /* verify include guard and implementation-once guard */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef SummaRegex* TestRegexPtr;
typedef char*       TestRegexStrPtr;

#define SCOPED_REGEX(var, init) SUMMA_TEST_SCOPED_VALUE(TestRegexPtr, var, init, summa_regex_free)
#define SCOPED_STRING(var, init) SUMMA_TEST_SCOPED_VALUE(TestRegexStrPtr, var, init, summa_regex_free_string)

static double elapsed_ms(const struct timespec start, const struct timespec end) {
    const double s  = (double)(end.tv_sec - start.tv_sec) * 1000.0;
    const double ns = (double)(end.tv_nsec - start.tv_nsec) / 1000000.0;
    return s + ns;
}

void test_literals_and_basic_matching(void) {
    SummaRegexError err = {};
    SCOPED_REGEX(re, summa_regex_compile("world", SUMMA_REGEX_NONE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        SUMMA_TEST_ASSERT_NOT_NULL(re);
        SUMMA_TEST_ASSERT_EQ(1u, summa_regex_group_count(re));

        const char*  text = "hello world, world!";
        const size_t len  = strlen(text);
        SUMMA_TEST_ASSERT(summa_regex_is_match(re, text, len));
        SUMMA_TEST_ASSERT(!summa_regex_is_match(re, "hello earth", 11u));
        SUMMA_TEST_ASSERT(!summa_regex_is_match(re, nullptr, 0u));
        SUMMA_TEST_ASSERT(!summa_regex_is_match(re, "world", SIZE_MAX));

        SummaRegexMatch   m       = {};
        SummaRegexCapture caps[2] = {};
        SUMMA_TEST_ASSERT(summa_regex_find(re, text, len, caps, 2u, &m));
        SUMMA_TEST_ASSERT(m.matched);
        SUMMA_TEST_ASSERT_EQ(6u, m.start);
        SUMMA_TEST_ASSERT_EQ(11u, m.end);
        SUMMA_TEST_ASSERT_EQ(1u, m.group_count);
        SUMMA_TEST_ASSERT(caps[0].matched);
        SUMMA_TEST_ASSERT_EQ(6u, caps[0].start);
        SUMMA_TEST_ASSERT_EQ(11u, caps[0].end);
        SUMMA_TEST_ASSERT(!caps[1].matched);

        SUMMA_TEST_ASSERT(summa_regex_find_at(re, text, len, 7u, caps, 2u, &m));
        SUMMA_TEST_ASSERT_EQ(13u, m.start);
        SUMMA_TEST_ASSERT_EQ(18u, m.end);

        SUMMA_TEST_ASSERT(!summa_regex_find_at(re, text, len, len + 1u, caps, 2u, &m));
        SUMMA_TEST_ASSERT(!m.matched);
        SUMMA_TEST_ASSERT(!summa_regex_full_match(re, text, len, nullptr, 0u, &m));
        SUMMA_TEST_ASSERT(summa_regex_full_match(re, "world", 5u, nullptr, 0u, &m));
        SUMMA_TEST_ASSERT_EQ(0u, m.start);
        SUMMA_TEST_ASSERT_EQ(5u, m.end);
    }

    /* Empty pattern matches empty and non-empty text, including nullptr with len=0 */
    SCOPED_REGEX(empty, summa_regex_compile("", SUMMA_REGEX_NONE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        SUMMA_TEST_ASSERT(summa_regex_is_match(empty, nullptr, 0u));
        SummaRegexMatch m = {};
        SUMMA_TEST_ASSERT(summa_regex_full_match(empty, nullptr, 0u, nullptr, 0u, &m));
        SUMMA_TEST_ASSERT_EQ(0u, m.start);
        SUMMA_TEST_ASSERT_EQ(0u, m.end);
    }

    /* Embedded NUL bytes in subject text */
    SCOPED_REGEX(nul_re, summa_regex_compile("a\\0b", SUMMA_REGEX_NONE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        const char      buf[] = {'x', 'a', '\0', 'b', 'y'};
        SummaRegexMatch m     = {};
        SUMMA_TEST_ASSERT(summa_regex_find(nul_re, buf, sizeof(buf), nullptr, 0u, &m));
        SUMMA_TEST_ASSERT_EQ(1u, m.start);
        SUMMA_TEST_ASSERT_EQ(4u, m.end);
    }

    SUMMA_TEST_ASSERT_EQ(0u, summa_regex_group_count(nullptr));
    SUMMA_TEST_ASSERT(!summa_regex_is_match(nullptr, "abc", 3u));
}

void test_groups_captures_and_alternation(void) {
    SummaRegexError err = {};
    SCOPED_REGEX(re, summa_regex_compile("(\\d{4})-(?:(\\d{2})-(\\d{2}))(?:-([a-z]+))?", SUMMA_REGEX_NONE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        SUMMA_TEST_ASSERT_EQ(5u, summa_regex_group_count(re));

        const char*       s1      = "date: 2026-12-15!";
        SummaRegexMatch   m       = {};
        SummaRegexCapture caps[2] = {};
        SUMMA_TEST_ASSERT(summa_regex_find(re, s1, strlen(s1), caps, 2u, &m));
        SUMMA_TEST_ASSERT_EQ(6u, m.start);
        SUMMA_TEST_ASSERT_EQ(16u, m.end);
        SUMMA_TEST_ASSERT_EQ(5u, m.group_count);
        /* caps array truncated to max_caps=2 */
        SUMMA_TEST_ASSERT_EQ(6u, caps[0].start);
        SUMMA_TEST_ASSERT_EQ(16u, caps[0].end);
        SUMMA_TEST_ASSERT_EQ(6u, caps[1].start);
        SUMMA_TEST_ASSERT_EQ(10u, caps[1].end);

        /* Full match struct captures all groups */
        SUMMA_TEST_ASSERT(m.groups[2].matched);
        SUMMA_TEST_ASSERT_EQ(11u, m.groups[2].start);
        SUMMA_TEST_ASSERT_EQ(13u, m.groups[2].end);
        SUMMA_TEST_ASSERT(m.groups[3].matched);
        SUMMA_TEST_ASSERT_EQ(14u, m.groups[3].start);
        SUMMA_TEST_ASSERT_EQ(16u, m.groups[3].end);
        SUMMA_TEST_ASSERT(!m.groups[4].matched);

        const char* s2 = "2026-01-02-rc";
        SUMMA_TEST_ASSERT(summa_regex_full_match(re, s2, strlen(s2), nullptr, 0u, &m));
        SUMMA_TEST_ASSERT(m.groups[4].matched);
        SUMMA_TEST_ASSERT_EQ(11u, m.groups[4].start);
        SUMMA_TEST_ASSERT_EQ(13u, m.groups[4].end);
    }

    /* Leftmost-first alternation priority vs full_match */
    SCOPED_REGEX(alt1, summa_regex_compile("a|ab", SUMMA_REGEX_NONE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        SummaRegexMatch m = {};
        SUMMA_TEST_ASSERT(summa_regex_find(alt1, "ab", 2u, nullptr, 0u, &m));
        SUMMA_TEST_ASSERT_EQ(0u, m.start);
        SUMMA_TEST_ASSERT_EQ(1u, m.end);

        SUMMA_TEST_ASSERT(summa_regex_full_match(alt1, "ab", 2u, nullptr, 0u, &m));
        SUMMA_TEST_ASSERT_EQ(0u, m.start);
        SUMMA_TEST_ASSERT_EQ(2u, m.end);
    }

    SCOPED_REGEX(alt2, summa_regex_compile("ab|a", SUMMA_REGEX_NONE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        SummaRegexMatch m = {};
        SUMMA_TEST_ASSERT(summa_regex_find(alt2, "ab", 2u, nullptr, 0u, &m));
        SUMMA_TEST_ASSERT_EQ(0u, m.start);
        SUMMA_TEST_ASSERT_EQ(2u, m.end);
    }

    SCOPED_REGEX(alt3, summa_regex_compile("ab|b", SUMMA_REGEX_NONE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        SummaRegexMatch m = {};
        SUMMA_TEST_ASSERT(summa_regex_find(alt3, "ab", 2u, nullptr, 0u, &m));
        SUMMA_TEST_ASSERT_EQ(0u, m.start);
        SUMMA_TEST_ASSERT_EQ(2u, m.end);
    }

    /* Empty branches in alternation */
    SCOPED_REGEX(emp_r, summa_regex_compile("a|", SUMMA_REGEX_NONE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        SummaRegexMatch m = {};
        SUMMA_TEST_ASSERT(summa_regex_find(emp_r, "b", 1u, nullptr, 0u, &m));
        SUMMA_TEST_ASSERT_EQ(0u, m.start);
        SUMMA_TEST_ASSERT_EQ(0u, m.end);
    }

    SCOPED_REGEX(emp_l, summa_regex_compile("|a", SUMMA_REGEX_NONE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        SummaRegexMatch m = {};
        SUMMA_TEST_ASSERT(summa_regex_find(emp_l, "a", 1u, nullptr, 0u, &m));
        SUMMA_TEST_ASSERT_EQ(0u, m.start);
        SUMMA_TEST_ASSERT_EQ(0u, m.end);
        SUMMA_TEST_ASSERT(summa_regex_full_match(emp_l, "a", 1u, nullptr, 0u, &m));
        SUMMA_TEST_ASSERT_EQ(0u, m.start);
        SUMMA_TEST_ASSERT_EQ(1u, m.end);
    }
}

void test_greedy_vs_lazy_quantifiers(void) {
    SummaRegexError err  = {};
    const char*     html = "<b>one</b> and <i>two</i>";
    const size_t    hlen = strlen(html);

    SCOPED_REGEX(greedy, summa_regex_compile("<.*>", SUMMA_REGEX_NONE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        SummaRegexMatch m = {};
        SUMMA_TEST_ASSERT(summa_regex_find(greedy, html, hlen, nullptr, 0u, &m));
        SUMMA_TEST_ASSERT_EQ(0u, m.start);
        SUMMA_TEST_ASSERT_EQ(hlen, m.end);
    }

    SCOPED_REGEX(lazy, summa_regex_compile("<.*?>", SUMMA_REGEX_NONE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        SummaRegexMatch m = {};
        SUMMA_TEST_ASSERT(summa_regex_find(lazy, html, hlen, nullptr, 0u, &m));
        SUMMA_TEST_ASSERT_EQ(0u, m.start);
        SUMMA_TEST_ASSERT_EQ(3u, m.end);
    }

    SCOPED_REGEX(plus_greedy, summa_regex_compile("a+", SUMMA_REGEX_NONE, &err))
    SCOPED_REGEX(plus_lazy, summa_regex_compile("a+?", SUMMA_REGEX_NONE, &err))
    SCOPED_REGEX(opt_greedy, summa_regex_compile("a?", SUMMA_REGEX_NONE, &err))
    SCOPED_REGEX(opt_lazy, summa_regex_compile("a??", SUMMA_REGEX_NONE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        SummaRegexMatch m = {};
        SUMMA_TEST_ASSERT(summa_regex_find(plus_greedy, "aaa", 3u, nullptr, 0u, &m));
        SUMMA_TEST_ASSERT_EQ(3u, m.end);
        SUMMA_TEST_ASSERT(summa_regex_find(plus_lazy, "aaa", 3u, nullptr, 0u, &m));
        SUMMA_TEST_ASSERT_EQ(1u, m.end);
        SUMMA_TEST_ASSERT(summa_regex_find(opt_greedy, "a", 1u, nullptr, 0u, &m));
        SUMMA_TEST_ASSERT_EQ(1u, m.end);
        SUMMA_TEST_ASSERT(summa_regex_find(opt_lazy, "a", 1u, nullptr, 0u, &m));
        SUMMA_TEST_ASSERT_EQ(0u, m.end);
    }

    SCOPED_REGEX(quoted, summa_regex_compile("\"(.*?)\"", SUMMA_REGEX_NONE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        const char*     qstr = "k=\"alpha\", v=\"beta\"";
        SummaRegexMatch m    = {};
        SUMMA_TEST_ASSERT(summa_regex_find(quoted, qstr, strlen(qstr), nullptr, 0u, &m));
        SUMMA_TEST_ASSERT_EQ(2u, m.start);
        SUMMA_TEST_ASSERT_EQ(9u, m.end);
        SUMMA_TEST_ASSERT_EQ(3u, m.groups[1].start);
        SUMMA_TEST_ASSERT_EQ(8u, m.groups[1].end);
    }

    /* Epsilon-loop safety */
    const char* eps_patterns[] = {"(a*)*", "(a?)*", "(?:)*", "(|a)*", "(\\b)*a"};
    for (size_t i = 0u; i < sizeof(eps_patterns) / sizeof(eps_patterns[0]); i++) {
        SCOPED_REGEX(ep, summa_regex_compile(eps_patterns[i], SUMMA_REGEX_NONE, &err)) {
            SUMMA_TEST_ASSERT(err.ok);
            SUMMA_TEST_ASSERT(summa_regex_is_match(ep, "aaa", 3u));
        }
    }
}

void test_counted_repetitions(void) {
    SummaRegexError err = {};

    SCOPED_REGEX(exact, summa_regex_compile("a{3}", SUMMA_REGEX_NONE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        SUMMA_TEST_ASSERT(!summa_regex_full_match(exact, "aa", 2u, nullptr, 0u, nullptr));
        SUMMA_TEST_ASSERT(summa_regex_full_match(exact, "aaa", 3u, nullptr, 0u, nullptr));
        SUMMA_TEST_ASSERT(!summa_regex_full_match(exact, "aaaa", 4u, nullptr, 0u, nullptr));
    }

    SCOPED_REGEX(range_g, summa_regex_compile("a{2,4}", SUMMA_REGEX_NONE, &err))
    SCOPED_REGEX(range_l, summa_regex_compile("a{2,4}?", SUMMA_REGEX_NONE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        SummaRegexMatch m = {};
        SUMMA_TEST_ASSERT(!summa_regex_find(range_g, "a", 1u, nullptr, 0u, &m));
        SUMMA_TEST_ASSERT(summa_regex_find(range_g, "aaaaa", 5u, nullptr, 0u, &m));
        SUMMA_TEST_ASSERT_EQ(0u, m.start);
        SUMMA_TEST_ASSERT_EQ(4u, m.end);

        SUMMA_TEST_ASSERT(summa_regex_find(range_l, "aaaaa", 5u, nullptr, 0u, &m));
        SUMMA_TEST_ASSERT_EQ(0u, m.start);
        SUMMA_TEST_ASSERT_EQ(2u, m.end);
    }

    SCOPED_REGEX(open_g, summa_regex_compile("a{2,}", SUMMA_REGEX_NONE, &err))
    SCOPED_REGEX(open_l, summa_regex_compile("a{2,}?", SUMMA_REGEX_NONE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        SummaRegexMatch m = {};
        SUMMA_TEST_ASSERT(summa_regex_find(open_g, "aaaaa", 5u, nullptr, 0u, &m));
        SUMMA_TEST_ASSERT_EQ(5u, m.end);
        SUMMA_TEST_ASSERT(summa_regex_find(open_l, "aaaaa", 5u, nullptr, 0u, &m));
        SUMMA_TEST_ASSERT_EQ(2u, m.end);
    }

    SCOPED_REGEX(zero_exact, summa_regex_compile("a{0}b", SUMMA_REGEX_NONE, &err))
    SCOPED_REGEX(zero_two_l, summa_regex_compile("a{0,2}?", SUMMA_REGEX_NONE, &err))
    SCOPED_REGEX(zero_inf_g, summa_regex_compile("a{0,}", SUMMA_REGEX_NONE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        SummaRegexMatch m = {};
        SUMMA_TEST_ASSERT(summa_regex_full_match(zero_exact, "b", 1u, nullptr, 0u, &m));
        SUMMA_TEST_ASSERT(!summa_regex_full_match(zero_exact, "ab", 2u, nullptr, 0u, &m));
        SUMMA_TEST_ASSERT(summa_regex_find(zero_two_l, "aa", 2u, nullptr, 0u, &m));
        SUMMA_TEST_ASSERT_EQ(0u, m.end);
        SUMMA_TEST_ASSERT(summa_regex_find(zero_inf_g, "aaa", 3u, nullptr, 0u, &m));
        SUMMA_TEST_ASSERT_EQ(3u, m.end);
    }

    /* Group capture updates across repeated matches */
    SCOPED_REGEX(rep_cap, summa_regex_compile("([a-z]){2,3}", SUMMA_REGEX_NONE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        SummaRegexMatch m = {};
        SUMMA_TEST_ASSERT(summa_regex_find(rep_cap, "xyz", 3u, nullptr, 0u, &m));
        SUMMA_TEST_ASSERT_EQ(0u, m.start);
        SUMMA_TEST_ASSERT_EQ(3u, m.end);
        SUMMA_TEST_ASSERT(m.groups[1].matched);
        SUMMA_TEST_ASSERT_EQ(2u, m.groups[1].start);
        SUMMA_TEST_ASSERT_EQ(3u, m.groups[1].end);
    }
}

void test_character_classes_and_escapes(void) {
    SummaRegexError err = {};

    SCOPED_REGEX(rng, summa_regex_compile("^[a-f0-9]+$", SUMMA_REGEX_NONE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        SUMMA_TEST_ASSERT(summa_regex_is_match(rng, "deadbeef09", 10u));
        SUMMA_TEST_ASSERT(!summa_regex_is_match(rng, "deadbeeg", 8u));
    }

    SCOPED_REGEX(neg, summa_regex_compile("^[^0-9]+$", SUMMA_REGEX_NONE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        SUMMA_TEST_ASSERT(summa_regex_is_match(neg, "abc!?", 5u));
        SUMMA_TEST_ASSERT(!summa_regex_is_match(neg, "ab3c", 4u));
    }

    /* Literal ']' and '-' edge positions */
    SCOPED_REGEX(edge_rbracket, summa_regex_compile("^[]a]+$", SUMMA_REGEX_NONE, &err))
    SCOPED_REGEX(edge_neg_rbracket, summa_regex_compile("^[^]a]+$", SUMMA_REGEX_NONE, &err))
    SCOPED_REGEX(edge_dash_l, summa_regex_compile("^[-a]+$", SUMMA_REGEX_NONE, &err))
    SCOPED_REGEX(edge_dash_r, summa_regex_compile("^[a-]+$", SUMMA_REGEX_NONE, &err))
    SCOPED_REGEX(edge_dash_rng, summa_regex_compile("^[--0]+$", SUMMA_REGEX_NONE, &err))
    SCOPED_REGEX(short_dash, summa_regex_compile("^[\\w-]+$", SUMMA_REGEX_NONE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        SUMMA_TEST_ASSERT(summa_regex_is_match(edge_rbracket, "]a]", 3u));
        SUMMA_TEST_ASSERT(!summa_regex_is_match(edge_neg_rbracket, "b]c", 3u));
        SUMMA_TEST_ASSERT(summa_regex_is_match(edge_neg_rbracket, "bcd", 3u));
        SUMMA_TEST_ASSERT(summa_regex_is_match(edge_dash_l, "-a-", 3u));
        SUMMA_TEST_ASSERT(summa_regex_is_match(edge_dash_r, "a-a", 3u));
        SUMMA_TEST_ASSERT(summa_regex_is_match(edge_dash_rng, "-./0", 4u));
        SUMMA_TEST_ASSERT(!summa_regex_is_match(edge_dash_rng, "1", 1u));
        SUMMA_TEST_ASSERT(summa_regex_is_match(short_dash, "foo_bar-42", 10u));
    }

    /* Shorthands and escapes */
    SCOPED_REGEX(shorthands, summa_regex_compile("^\\d+\\s+\\w+\\S+\\D+$", SUMMA_REGEX_NONE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        SUMMA_TEST_ASSERT(summa_regex_is_match(shorthands, "123 \tfoo!xyz", 12u));
        SUMMA_TEST_ASSERT(!summa_regex_is_match(shorthands, "123 foo1", 8u));
    }

    SCOPED_REGEX(neg_short, summa_regex_compile("^[\\D]$", SUMMA_REGEX_NONE, &err))
    SCOPED_REGEX(ctrls, summa_regex_compile("^\\n\\r\\t\\f\\v\\x41\\.\\\\\\*\\+\\?$", SUMMA_REGEX_NONE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        SUMMA_TEST_ASSERT(summa_regex_is_match(neg_short, "Z", 1u));
        SUMMA_TEST_ASSERT(!summa_regex_is_match(neg_short, "5", 1u));
        const char expected[] = "\n\r\t\f\vA.\\*+?";
        SUMMA_TEST_ASSERT(summa_regex_is_match(ctrls, expected, strlen(expected)));
    }
}

void test_anchors_boundaries_and_flags(void) {
    SummaRegexError err   = {};
    const char*     lines = "alpha\nbeta\ngamma";
    const size_t    llen  = strlen(lines);

    /* Non-multiline ^ and $ vs MULTILINE */
    SCOPED_REGEX(single_anchor, summa_regex_compile("^beta$", SUMMA_REGEX_NONE, &err))
    SCOPED_REGEX(multi_anchor, summa_regex_compile("^beta$", SUMMA_REGEX_MULTILINE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        SUMMA_TEST_ASSERT(!summa_regex_is_match(single_anchor, lines, llen));
        SummaRegexMatch m = {};
        SUMMA_TEST_ASSERT(summa_regex_find(multi_anchor, lines, llen, nullptr, 0u, &m));
        SUMMA_TEST_ASSERT_EQ(6u, m.start);
        SUMMA_TEST_ASSERT_EQ(10u, m.end);
    }

    /* \A and \z stay whole-text even under MULTILINE */
    SCOPED_REGEX(az_re, summa_regex_compile("\\Abeta\\z", SUMMA_REGEX_MULTILINE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        SUMMA_TEST_ASSERT(!summa_regex_is_match(az_re, lines, llen));
        SUMMA_TEST_ASSERT(summa_regex_is_match(az_re, "beta", 4u));
    }

    /* . vs SUMMA_REGEX_DOTALL */
    SCOPED_REGEX(no_dotall, summa_regex_compile("^alpha.beta$", SUMMA_REGEX_NONE, &err))
    SCOPED_REGEX(dotall, summa_regex_compile("^alpha.beta$", SUMMA_REGEX_DOTALL, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        SUMMA_TEST_ASSERT(!summa_regex_is_match(no_dotall, "alpha\nbeta", 10u));
        SUMMA_TEST_ASSERT(summa_regex_is_match(dotall, "alpha\nbeta", 10u));
    }

    /* SUMMA_REGEX_ICASE on literals, classes, and negated classes */
    SCOPED_REGEX(ic_lit, summa_regex_compile("Hello [a-c]+ [^x-z]+", SUMMA_REGEX_ICASE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        SUMMA_TEST_ASSERT(summa_regex_full_match(ic_lit, "hELLO AbC mN", 12u, nullptr, 0u, nullptr));
        SUMMA_TEST_ASSERT(!summa_regex_full_match(ic_lit, "hello abc X", 11u, nullptr, 0u, nullptr));
    }

    /* Word boundaries \b and \B */
    SCOPED_REGEX(wb, summa_regex_compile("\\bcat\\b", SUMMA_REGEX_NONE, &err))
    SCOPED_REGEX(nwb, summa_regex_compile("\\Bcat\\B", SUMMA_REGEX_NONE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        SUMMA_TEST_ASSERT(summa_regex_is_match(wb, "a cat naps", 10u));
        SUMMA_TEST_ASSERT(!summa_regex_is_match(wb, "scatter", 7u));
        SUMMA_TEST_ASSERT(summa_regex_is_match(nwb, "scatter", 7u));
        SUMMA_TEST_ASSERT(!summa_regex_is_match(nwb, "cat", 3u));

        /* find_at starting mid-word must not treat start_offset as a false word boundary */
        SummaRegexMatch m = {};
        SUMMA_TEST_ASSERT(!summa_regex_find_at(wb, "scat", 4u, 1u, nullptr, 0u, &m));
    }

    SCOPED_REGEX(wb_only, summa_regex_compile("\\b", SUMMA_REGEX_NONE, &err))
    SCOPED_REGEX(nwb_only, summa_regex_compile("\\B", SUMMA_REGEX_NONE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        SUMMA_TEST_ASSERT(!summa_regex_is_match(wb_only, "", 0u));
        SUMMA_TEST_ASSERT(summa_regex_is_match(nwb_only, "", 0u));
    }
}

void test_find_all_and_zero_width(void) {
    SummaRegexError err = {};
    SCOPED_REGEX(words, summa_regex_compile("\\w+", SUMMA_REGEX_NONE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        const char*     s   = "one, two; three";
        const size_t    len = strlen(s);
        SummaRegexMatch out[2];
        const size_t    total = summa_regex_find_all(words, s, len, out, 2u);
        SUMMA_TEST_ASSERT_EQ(3u, total);
        SUMMA_TEST_ASSERT_EQ(0u, out[0].start);
        SUMMA_TEST_ASSERT_EQ(3u, out[0].end);
        SUMMA_TEST_ASSERT_EQ(5u, out[1].start);
        SUMMA_TEST_ASSERT_EQ(8u, out[1].end);

        /* Count-only mode */
        SUMMA_TEST_ASSERT_EQ(3u, summa_regex_find_all(words, s, len, nullptr, 0u));
    }

    /* Zero-width match advancement */
    SCOPED_REGEX(empty, summa_regex_compile("", SUMMA_REGEX_NONE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        SummaRegexMatch ms[8];
        const size_t    n = summa_regex_find_all(empty, "abc", 3u, ms, 8u);
        SUMMA_TEST_ASSERT_EQ(4u, n);
        SUMMA_TEST_ASSERT_EQ(0u, ms[0].start);
        SUMMA_TEST_ASSERT_EQ(1u, ms[1].start);
        SUMMA_TEST_ASSERT_EQ(2u, ms[2].start);
        SUMMA_TEST_ASSERT_EQ(3u, ms[3].start);
    }

    SCOPED_REGEX(astar, summa_regex_compile("a*", SUMMA_REGEX_NONE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        SummaRegexMatch ms[8];
        const size_t    n = summa_regex_find_all(astar, "ab", 2u, ms, 8u);
        SUMMA_TEST_ASSERT_EQ(3u, n);
        SUMMA_TEST_ASSERT_EQ(0u, ms[0].start);
        SUMMA_TEST_ASSERT_EQ(1u, ms[0].end);
        SUMMA_TEST_ASSERT_EQ(1u, ms[1].start);
        SUMMA_TEST_ASSERT_EQ(1u, ms[1].end);
        SUMMA_TEST_ASSERT_EQ(2u, ms[2].start);
        SUMMA_TEST_ASSERT_EQ(2u, ms[2].end);
    }

    SCOPED_REGEX(ml_start, summa_regex_compile("^", SUMMA_REGEX_MULTILINE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        SummaRegexMatch ms[8];
        const size_t    n = summa_regex_find_all(ml_start, "a\nb\n", 4u, ms, 8u);
        SUMMA_TEST_ASSERT_EQ(3u, n);
        SUMMA_TEST_ASSERT_EQ(0u, ms[0].start);
        SUMMA_TEST_ASSERT_EQ(2u, ms[1].start);
        SUMMA_TEST_ASSERT_EQ(4u, ms[2].start);
        SUMMA_TEST_ASSERT_EQ(1u, summa_regex_find_all(ml_start, "", 0u, ms, 8u));
    }
}

void test_replace_all(void) {
    SummaRegexError err = {};
    bool            ok  = false;

    SCOPED_REGEX(date_re, summa_regex_compile("(\\d{4})-(\\d{2})-(\\d{2})", SUMMA_REGEX_NONE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        const char* src = "from 2025-01-09 to 2026-12-15.";
        SCOPED_STRING(res, summa_regex_replace_all(date_re, src, strlen(src), "$2/$3/$1 ($$ $&)", &ok)) {
            SUMMA_TEST_ASSERT(ok);
            SUMMA_TEST_ASSERT_NOT_NULL(res);
            SUMMA_TEST_ASSERT_EQ_STR("from 01/09/2025 ($ 2025-01-09) to 12/15/2026 ($ 2026-12-15).", res);
        }

        /* $0 and braced ${1} plus unmatched/out-of-range group and literal $x / trailing $ */
        SCOPED_STRING(res2, summa_regex_replace_all(date_re, "2026-12-15", 10u, "[$0|${1}|$9|$x|$", &ok)) {
            SUMMA_TEST_ASSERT(ok);
            SUMMA_TEST_ASSERT_EQ_STR("[2026-12-15|2026||$x|$", res2);
        }
    }

    /* Optional unmatched capture expands to empty string */
    SCOPED_REGEX(opt_cap, summa_regex_compile("(a)(b)?", SUMMA_REGEX_NONE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        SCOPED_STRING(res, summa_regex_replace_all(opt_cap, "a", 1u, "[$1:$2]", &ok)) {
            SUMMA_TEST_ASSERT(ok);
            SUMMA_TEST_ASSERT_EQ_STR("[a:]", res);
        }
    }

    /* Zero-width replace_all */
    SCOPED_REGEX(ml_prefix, summa_regex_compile("^", SUMMA_REGEX_MULTILINE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        const char* lines = "one\ntwo";
        SCOPED_STRING(res, summa_regex_replace_all(ml_prefix, lines, strlen(lines), "> ", &ok)) {
            SUMMA_TEST_ASSERT(ok);
            SUMMA_TEST_ASSERT_EQ_STR("> one\n> two", res);
        }
    }

    /* Empty input with nullptr + len=0 */
    SCOPED_REGEX(emp, summa_regex_compile("^$", SUMMA_REGEX_NONE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        SCOPED_STRING(res, summa_regex_replace_all(emp, nullptr, 0u, "empty", &ok)) {
            SUMMA_TEST_ASSERT(ok);
            SUMMA_TEST_ASSERT_EQ_STR("empty", res);
        }
    }

    /* Invalid inputs return nullptr with ok=false */
    SUMMA_TEST_ASSERT_NULL(summa_regex_replace_all(nullptr, "a", 1u, "b", &ok));
    SUMMA_TEST_ASSERT(!ok);
}

void test_compile_errors(void) {
    const struct {
        const char* pattern;
        size_t      expected_offset;
    } bad_cases[] = {
        {nullptr, 0u}, {"(abc", 0u},   {"abc)", 3u},  {"[abc", 0u},  {"[z-a]", 2u},   {"[a-\\d]", 2u}, {"*abc", 0u},
        {"(+a)", 1u},  {"a|?", 2u},    {"{2}", 0u},   {"a**", 2u},   {"a+??", 3u},    {"a{2}{3}", 4u}, {"a{}", 2u},
        {"a{,2}", 2u}, {"a{3,1}", 1u}, {"a{2", 1u},   {"a{2x}", 3u}, {"abc\\", 3u},   {"\\1", 0u},     {"\\q", 0u},
        {"[\\q]", 1u}, {"\\x4", 0u},   {"\\xzz", 0u}, {"(?=a)", 1u}, {"a{9999}", 1u},
    };

    for (size_t i = 0u; i < sizeof(bad_cases) / sizeof(bad_cases[0]); i++) {
        SummaRegexError err = {};
        SCOPED_REGEX(re, summa_regex_compile(bad_cases[i].pattern, SUMMA_REGEX_NONE, &err)) {
            SUMMA_TEST_ASSERT_NULL(re);
            SUMMA_TEST_ASSERT(!err.ok);
            SUMMA_TEST_ASSERT(err.message[0] != '\0');
            SUMMA_TEST_ASSERT_EQ(bad_cases[i].expected_offset, err.offset);
        }
    }

    /* Max capturing groups (31) succeeds, 32nd fails */
    char   many_groups[128];
    size_t pos = 0u;
    for (size_t i = 0u; i < SUMMA_REGEX_MAX_GROUPS - 1u; i++) {
        many_groups[pos++] = '(';
        many_groups[pos++] = 'a';
        many_groups[pos++] = ')';
    }
    many_groups[pos]    = '\0';
    SummaRegexError err = {};
    SCOPED_REGEX(max_g_ok, summa_regex_compile(many_groups, SUMMA_REGEX_NONE, &err)) {
        SUMMA_TEST_ASSERT_NOT_NULL(max_g_ok);
        SUMMA_TEST_ASSERT(err.ok);
        SUMMA_TEST_ASSERT_EQ(SUMMA_REGEX_MAX_GROUPS, summa_regex_group_count(max_g_ok));
        char            as31[SUMMA_REGEX_MAX_GROUPS];
        SummaRegexMatch gm = {};
        memset(as31, 'a', SUMMA_REGEX_MAX_GROUPS - 1u);
        as31[SUMMA_REGEX_MAX_GROUPS - 1u] = '\0';
        SUMMA_TEST_ASSERT(summa_regex_full_match(max_g_ok, as31, SUMMA_REGEX_MAX_GROUPS - 1u, nullptr, 0u, &gm));
        SUMMA_TEST_ASSERT_EQ(SUMMA_REGEX_MAX_GROUPS, gm.group_count);
        SUMMA_TEST_ASSERT(gm.groups[SUMMA_REGEX_MAX_GROUPS - 1u].matched);
        SUMMA_TEST_ASSERT_EQ(SUMMA_REGEX_MAX_GROUPS - 2u, gm.groups[SUMMA_REGEX_MAX_GROUPS - 1u].start);
        SUMMA_TEST_ASSERT_EQ(SUMMA_REGEX_MAX_GROUPS - 1u, gm.groups[SUMMA_REGEX_MAX_GROUPS - 1u].end);
    }

    many_groups[pos++] = '(';
    many_groups[pos++] = 'a';
    many_groups[pos++] = ')';
    many_groups[pos]   = '\0';
    SCOPED_REGEX(too_many_g, summa_regex_compile(many_groups, SUMMA_REGEX_NONE, &err)) {
        SUMMA_TEST_ASSERT_NULL(too_many_g);
        SUMMA_TEST_ASSERT(!err.ok);
        SUMMA_TEST_ASSERT_EQ((SUMMA_REGEX_MAX_GROUPS - 1u) * 3u, err.offset);
    }

    /* Exceeding max_depth (use non-capturing groups so group limit isn't hit first) */
    char   deep_pat[600];
    size_t dpos = 0u;
    for (size_t i = 0u; i < 130u; i++) {
        deep_pat[dpos++] = '(';
        deep_pat[dpos++] = '?';
        deep_pat[dpos++] = ':';
    }
    deep_pat[dpos++] = 'a';
    for (size_t i = 0u; i < 130u; i++) {
        deep_pat[dpos++] = ')';
    }
    deep_pat[dpos] = '\0';
    SCOPED_REGEX(too_deep, summa_regex_compile(deep_pat, SUMMA_REGEX_NONE, &err)) {
        SUMMA_TEST_ASSERT_NULL(too_deep);
        SUMMA_TEST_ASSERT(!err.ok);
        SUMMA_TEST_ASSERT_EQ(128u * 3u, err.offset);
    }

    /* Exceeding custom max_states */
    SummaRegexCompileOptions tiny_opts = summa_regex_default_compile_options();
    tiny_opts.max_states               = 5u;
    SCOPED_REGEX(too_many_s, summa_regex_compile_opts("abcdef", &tiny_opts, &err)) {
        SUMMA_TEST_ASSERT_NULL(too_many_s);
        SUMMA_TEST_ASSERT(!err.ok);
    }
}

void test_redos_linear_time(void) {
    /* Classic catastrophic backtracking pattern a?^n a^n on a^n (plus heap-VM size a?^45 a^45) */
    enum {
        N25 = 25,
        N45 = 45
    };
    char pat25[N25 * 2 + N25 + 1];
    char txt25[N25 + 1];
    for (int i = 0; i < N25; i++) {
        pat25[i * 2]       = 'a';
        pat25[i * 2 + 1]   = '?';
        pat25[N25 * 2 + i] = 'a';
        txt25[i]           = 'a';
    }
    pat25[N25 * 3] = '\0';
    txt25[N25]     = '\0';

    SummaRegexError err = {};
    SCOPED_REGEX(re25, summa_regex_compile(pat25, SUMMA_REGEX_NONE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        SUMMA_TEST_ASSERT_NOT_NULL(re25);

        struct timespec t0, t1;
        timespec_get(&t0, TIME_UTC);
        SummaRegexMatch m = {};
        SUMMA_TEST_ASSERT(summa_regex_full_match(re25, txt25, (size_t)N25, nullptr, 0u, &m));
        SUMMA_TEST_ASSERT_EQ(0u, m.start);
        SUMMA_TEST_ASSERT_EQ((size_t)N25, m.end);
        SUMMA_TEST_ASSERT(!summa_regex_is_match(re25, txt25, (size_t)(N25 - 1)));
        timespec_get(&t1, TIME_UTC);

        SUMMA_TEST_ASSERT(elapsed_ms(t0, t1) < 100.0);
    }

    /* Larger pattern (>128 NFA states) exercises the heap-allocated PikeVM path */
    char pat45[N45 * 2 + N45 + 1];
    char txt45[N45 + 1];
    for (int i = 0; i < N45; i++) {
        pat45[i * 2]       = 'a';
        pat45[i * 2 + 1]   = '?';
        pat45[N45 * 2 + i] = 'a';
        txt45[i]           = 'a';
    }
    pat45[N45 * 3] = '\0';
    txt45[N45]     = '\0';

    SCOPED_REGEX(re45, summa_regex_compile(pat45, SUMMA_REGEX_NONE, &err)) {
        SUMMA_TEST_ASSERT(err.ok);
        SUMMA_TEST_ASSERT_NOT_NULL(re45);

        struct timespec t0, t1;
        timespec_get(&t0, TIME_UTC);
        SummaRegexMatch m = {};
        SUMMA_TEST_ASSERT(summa_regex_full_match(re45, txt45, (size_t)N45, nullptr, 0u, &m));
        SUMMA_TEST_ASSERT_EQ((size_t)N45, m.end);
        SUMMA_TEST_ASSERT(!summa_regex_is_match(re45, txt45, (size_t)(N45 - 1)));
        timespec_get(&t1, TIME_UTC);

        SUMMA_TEST_ASSERT(elapsed_ms(t0, t1) < 100.0);
    }
}

/* Where a match can start is narrowed by its first byte; every way into a pattern has to count. */
void test_first_byte_search(void) {
    static const struct {
        const char* pattern;
        uint32_t    flags;
        const char* text;
        size_t      from;
        size_t      start; /* SIZE_MAX: no match */
    } CASES[] = {
        {"\\b(?:if|else)\\b", SUMMA_REGEX_NONE, "elif iff else if", 0u, 9u},
        {"\\b(?:if|else)\\b", SUMMA_REGEX_NONE, "elif iff else if", 10u, 14u},
        {"x*yz", SUMMA_REGEX_NONE, "x xy yz", 0u, 5u},
        {"(?:a?|b)c", SUMMA_REGEX_NONE, "..b.c", 0u, 4u},
        {"[0-9]+[a-c]", SUMMA_REGEX_NONE, "x 12 345b", 0u, 5u},
        {"[^a-z ]", SUMMA_REGEX_NONE, "abc \xc3\xa9", 0u, 4u},
        {"(?:IF|q)", SUMMA_REGEX_ICASE, "an if", 0u, 3u},
        {"k", SUMMA_REGEX_ICASE, "aK", 0u, 1u},
        {"^b", SUMMA_REGEX_MULTILINE, "ab\nb", 0u, 3u},
        {"^b", SUMMA_REGEX_NONE, "ab\nb", 0u, SIZE_MAX},
        {"(?:^|,)b", SUMMA_REGEX_NONE, "ab,b", 0u, 2u},
        {"(?:x|)", SUMMA_REGEX_NONE, "ab", 1u, 1u},
        {"$", SUMMA_REGEX_NONE, "ab", 0u, 2u},
        {"(?:x|$)", SUMMA_REGEX_NONE, "ab", 0u, 2u},
        {".b", SUMMA_REGEX_NONE, "\nb\nab", 0u, 3u},
        {"[xy]z", SUMMA_REGEX_NONE, "x y zz", 0u, SIZE_MAX},
        {"[xy]", SUMMA_REGEX_NONE, "", 0u, SIZE_MAX},
        {"(?:xa|yb){40}|z", SUMMA_REGEX_NONE, "xa yb z", 0u, 6u}, /* too big for the inline machine */
    };
    for (size_t i = 0u; i < sizeof(CASES) / sizeof(CASES[0]); i++) {
        SummaRegexError err = {};
        SCOPED_REGEX(re, summa_regex_compile(CASES[i].pattern, CASES[i].flags, &err)) {
            SUMMA_TEST_ASSERT(err.ok);
            SummaRegexMatch m = {};
            const bool      hit =
                summa_regex_find_at(re, CASES[i].text, strlen(CASES[i].text), CASES[i].from, nullptr, 0u, &m);
            SUMMA_TEST_ASSERT_EQ(CASES[i].start, hit ? m.start : SIZE_MAX);
            if (CASES[i].from == 0u)
                SUMMA_TEST_ASSERT(hit == summa_regex_is_match(re, CASES[i].text, strlen(CASES[i].text)));
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("regex", argc, argv);
    SUMMA_TEST_RUN(test_literals_and_basic_matching);
    SUMMA_TEST_RUN(test_groups_captures_and_alternation);
    SUMMA_TEST_RUN(test_greedy_vs_lazy_quantifiers);
    SUMMA_TEST_RUN(test_counted_repetitions);
    SUMMA_TEST_RUN(test_character_classes_and_escapes);
    SUMMA_TEST_RUN(test_anchors_boundaries_and_flags);
    SUMMA_TEST_RUN(test_find_all_and_zero_width);
    SUMMA_TEST_RUN(test_replace_all);
    SUMMA_TEST_RUN(test_compile_errors);
    SUMMA_TEST_RUN(test_redos_linear_time);
    SUMMA_TEST_RUN(test_first_byte_search);
    return summa_test_end();
}
