#define SUMMA_GLOB_IMPLEMENTATION
#include <summa/glob/glob.h>
#include <summa/glob/glob.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <string.h>

typedef SummaGlob* ScopedGlob;
static void        destroy_glob(ScopedGlob g) {
    summa_glob_free(g);
}
#define SCOPED_GLOB(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedGlob, var, init, destroy_glob)

static void destroy_glob_list(SummaGlobList l) {
    summa_glob_list_free(&l);
}
#define SCOPED_GLOB_LIST(var) SUMMA_TEST_SCOPED_VALUE(SummaGlobList, var, ((SummaGlobList){0}), destroy_glob_list)

static void destroy_gitignore(SummaGitignore gi) {
    summa_gitignore_free(&gi);
}
#define SCOPED_GITIGNORE(var) SUMMA_TEST_SCOPED_VALUE(SummaGitignore, var, ((SummaGitignore){0}), destroy_gitignore)

void test_glob_wildcards_classes_and_flags(void) {
    SUMMA_TEST_ASSERT(summa_glob_match_cstr("*.c", "main.c", SUMMA_GLOB_DEFAULT));
    SUMMA_TEST_ASSERT(!summa_glob_match_cstr("*.c", "src/main.c", SUMMA_GLOB_DEFAULT));
    SUMMA_TEST_ASSERT(summa_glob_match_cstr("*.c", "src/main.c", SUMMA_GLOB_NONE));
    SUMMA_TEST_ASSERT(summa_glob_match_cstr("*.C", "main.c", SUMMA_GLOB_DEFAULT | SUMMA_GLOB_CASE_INSENSITIVE));
    SUMMA_TEST_ASSERT(!summa_glob_match_cstr("*.C", "main.c", SUMMA_GLOB_DEFAULT));

    SUMMA_TEST_ASSERT(summa_glob_match_cstr("file?.txt", "file1.txt", SUMMA_GLOB_DEFAULT));
    SUMMA_TEST_ASSERT(!summa_glob_match_cstr("file?.txt", "file/.txt", SUMMA_GLOB_DEFAULT));
    SUMMA_TEST_ASSERT(summa_glob_match_cstr("a\\*b", "a*b", SUMMA_GLOB_DEFAULT));
    SUMMA_TEST_ASSERT(!summa_glob_match_cstr("a\\*b", "axxxb", SUMMA_GLOB_DEFAULT));
    SUMMA_TEST_ASSERT(summa_glob_match_cstr("a\\*b", "a\\xxxb", SUMMA_GLOB_DEFAULT | SUMMA_GLOB_NOESCAPE));

    SUMMA_TEST_ASSERT(summa_glob_match_cstr("[a-z][0-9]", "k7", SUMMA_GLOB_DEFAULT));
    SUMMA_TEST_ASSERT(!summa_glob_match_cstr("[!a-z]", "m", SUMMA_GLOB_DEFAULT));
    SUMMA_TEST_ASSERT(!summa_glob_match_cstr("[^a-z]", "/", SUMMA_GLOB_DEFAULT));
    SUMMA_TEST_ASSERT(summa_glob_match_cstr("[]a]", "]", SUMMA_GLOB_DEFAULT));
    SUMMA_TEST_ASSERT(summa_glob_match_cstr("[[:alpha:]][[:xdigit:]]", "zF", SUMMA_GLOB_DEFAULT));
    SUMMA_TEST_ASSERT(summa_glob_match_cstr("[[:space:]]", "\t", SUMMA_GLOB_DEFAULT));
    SUMMA_TEST_ASSERT(!summa_glob_match_cstr("[[:digit:]]", "a", SUMMA_GLOB_DEFAULT));

    SCOPED_GLOB(bad, nullptr) {
        SUMMA_TEST_ASSERT(summa_glob_compile("[unclosed", 9u, SUMMA_GLOB_DEFAULT, &bad) == SUMMA_GLOB_ERR_SYNTAX);
    }
}

void test_glob_doublestar_and_period(void) {
    unsigned pp = SUMMA_GLOB_DEFAULT | SUMMA_GLOB_PERIOD;

    SUMMA_TEST_ASSERT(summa_glob_match_cstr("**/foo.c", "foo.c", SUMMA_GLOB_DEFAULT));
    SUMMA_TEST_ASSERT(summa_glob_match_cstr("**/foo.c", "a/b/foo.c", SUMMA_GLOB_DEFAULT));
    SUMMA_TEST_ASSERT(summa_glob_match_cstr("a/**/b", "a/b", SUMMA_GLOB_DEFAULT));
    SUMMA_TEST_ASSERT(summa_glob_match_cstr("a/**/b", "a/x/y/b", SUMMA_GLOB_DEFAULT));
    SUMMA_TEST_ASSERT(summa_glob_match_cstr("src/**", "src/a", SUMMA_GLOB_DEFAULT));
    SUMMA_TEST_ASSERT(summa_glob_match_cstr("src/**", "src/a/b", SUMMA_GLOB_DEFAULT));
    SUMMA_TEST_ASSERT(summa_glob_match_cstr("**", "a/b/c", SUMMA_GLOB_DEFAULT));

    SUMMA_TEST_ASSERT(!summa_glob_match_cstr("*", ".env", pp));
    SUMMA_TEST_ASSERT(!summa_glob_match_cstr("?", ".env", pp));
    SUMMA_TEST_ASSERT(!summa_glob_match_cstr("**/foo", ".hidden/foo", pp));
    SUMMA_TEST_ASSERT(!summa_glob_match_cstr("a/**", "a/.hidden", pp));
    SUMMA_TEST_ASSERT(!summa_glob_match_cstr("a/**", "a/sub/.hidden", pp));
    SUMMA_TEST_ASSERT(summa_glob_match_cstr("a/**", "a/sub/file.c", pp));
    SUMMA_TEST_ASSERT(summa_glob_match_cstr("**/.*", ".hidden/.env", SUMMA_GLOB_DEFAULT));
    SUMMA_TEST_ASSERT(summa_glob_match_cstr("src/**/*.{c,h}", "src/core/main.h", SUMMA_GLOB_DEFAULT));
}

void test_glob_braces_and_backtracking_bomb(void) {
    SCOPED_GLOB_LIST(l1) {
        SUMMA_TEST_ASSERT(summa_glob_expand("a/{b,c/{d,e}}.txt", 17u, 0u, &l1) == SUMMA_GLOB_OK);
        SUMMA_TEST_ASSERT_EQ_INT(3, (int)l1.count);
        SUMMA_TEST_ASSERT_EQ_STR("a/b.txt", l1.items[0]);
        SUMMA_TEST_ASSERT_EQ_STR("a/c/d.txt", l1.items[1]);
        SUMMA_TEST_ASSERT_EQ_STR("a/c/e.txt", l1.items[2]);
    }

    SCOPED_GLOB_LIST(l2) {
        SUMMA_TEST_ASSERT(summa_glob_expand("f{01..03}", 9u, 0u, &l2) == SUMMA_GLOB_OK);
        SUMMA_TEST_ASSERT_EQ_INT(3, (int)l2.count);
        SUMMA_TEST_ASSERT_EQ_STR("f01", l2.items[0]);
        SUMMA_TEST_ASSERT_EQ_STR("f02", l2.items[1]);
        SUMMA_TEST_ASSERT_EQ_STR("f03", l2.items[2]);
    }

    SCOPED_GLOB_LIST(l3) {
        SUMMA_TEST_ASSERT(summa_glob_expand("{0..10..2}", 10u, 0u, &l3) == SUMMA_GLOB_OK);
        SUMMA_TEST_ASSERT_EQ_INT(6, (int)l3.count);
        SUMMA_TEST_ASSERT_EQ_STR("0", l3.items[0]);
        SUMMA_TEST_ASSERT_EQ_STR("10", l3.items[5]);
    }

    SCOPED_GLOB_LIST(l4) {
        SUMMA_TEST_ASSERT(summa_glob_expand("{a..e..2}", 9u, 0u, &l4) == SUMMA_GLOB_OK);
        SUMMA_TEST_ASSERT_EQ_INT(3, (int)l4.count);
        SUMMA_TEST_ASSERT_EQ_STR("a", l4.items[0]);
        SUMMA_TEST_ASSERT_EQ_STR("c", l4.items[1]);
        SUMMA_TEST_ASSERT_EQ_STR("e", l4.items[2]);
    }

    SCOPED_GLOB_LIST(l5) {
        SUMMA_TEST_ASSERT(summa_glob_expand("{single}", 8u, 0u, &l5) == SUMMA_GLOB_OK);
        SUMMA_TEST_ASSERT_EQ_INT(1, (int)l5.count);
        SUMMA_TEST_ASSERT_EQ_STR("{single}", l5.items[0]);
    }

    SCOPED_GLOB_LIST(lim) {
        SUMMA_TEST_ASSERT(summa_glob_expand("{1..50}", 7u, 10u, &lim) == SUMMA_GLOB_ERR_LIMIT);
    }

    /* Pathological backtracking bomb: polynomial memoized matcher finishes instantly. */
    char a100[101];
    memset(a100, 'a', 100u);
    a100[100] = '\0';
    SUMMA_TEST_ASSERT(!summa_glob_match_cstr("a*a*a*a*a*a*a*a*a*a*b", a100, SUMMA_GLOB_DEFAULT));
}

void test_gitignore_rules(void) {
    const char* rules = "# comment\n"
                        "\n"
                        "*.log\n"
                        "!important.log\n"
                        "build/\n"
                        "/root-only.txt\n"
                        "\\#hash\n"
                        "trailing\\ \n"
                        "docs/*.tmp\n";

    SCOPED_GITIGNORE(gi) {
        SUMMA_TEST_ASSERT(summa_gitignore_parse(&gi, rules, strlen(rules)) == SUMMA_GLOB_OK);
        SUMMA_TEST_ASSERT(summa_gitignore_is_ignored(&gi, "debug.log", 9u, false));
        SUMMA_TEST_ASSERT(summa_gitignore_is_ignored(&gi, "a/b/debug.log", 13u, false));
        SUMMA_TEST_ASSERT(!summa_gitignore_is_ignored(&gi, "important.log", 13u, false));
        SUMMA_TEST_ASSERT(summa_gitignore_check(&gi, "important.log", 13u, false) == SUMMA_GITIGNORE_UNIGNORED);
        SUMMA_TEST_ASSERT(summa_gitignore_is_ignored(&gi, "build", 5u, true));
        SUMMA_TEST_ASSERT(!summa_gitignore_is_ignored(&gi, "build", 5u, false));
        /* Ancestor directory pruning: descendant inside ignored dir is ignored. */
        SUMMA_TEST_ASSERT(summa_gitignore_is_ignored(&gi, "build/out/app", 13u, false));
        SUMMA_TEST_ASSERT(summa_gitignore_is_ignored(&gi, "root-only.txt", 13u, false));
        SUMMA_TEST_ASSERT(!summa_gitignore_is_ignored(&gi, "sub/root-only.txt", 17u, false));
        SUMMA_TEST_ASSERT(summa_gitignore_is_ignored(&gi, "#hash", 5u, false));
        SUMMA_TEST_ASSERT(summa_gitignore_is_ignored(&gi, "trailing ", 9u, false));
        SUMMA_TEST_ASSERT(!summa_gitignore_is_ignored(&gi, "trailing", 8u, false));
        SUMMA_TEST_ASSERT(summa_gitignore_is_ignored(&gi, "docs/a.tmp", 10u, false));
        SUMMA_TEST_ASSERT(!summa_gitignore_is_ignored(&gi, "other/docs/a.tmp", 16u, false));
    }
}

int main(int argc, char** argv) {
    summa_test_begin("glob", argc, argv);
    SUMMA_TEST_RUN(test_glob_wildcards_classes_and_flags);
    SUMMA_TEST_RUN(test_glob_doublestar_and_period);
    SUMMA_TEST_RUN(test_glob_braces_and_backtracking_bomb);
    SUMMA_TEST_RUN(test_gitignore_rules);
    return summa_test_end();
}
