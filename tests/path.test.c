#define SUMMA_PATH_IMPLEMENTATION
#include <summa/path/path.h>
#include <summa/path/path.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <string.h>

static void destroy_buf(SummaPathBuffer b) {
    summa_path_buffer_free(&b);
}
#define SCOPED_BUF(var) SUMMA_TEST_SCOPED_VALUE(SummaPathBuffer, var, (SummaPathBuffer){0}, destroy_buf)

static void destroy_parts(SummaPathParts p) {
    summa_path_parts_free(&p);
}
#define SCOPED_PARTS(var) SUMMA_TEST_SCOPED_VALUE(SummaPathParts, var, (SummaPathParts){0}, destroy_parts)

static void assert_view_eq(const char* expected, SummaPathView v) {
    SUMMA_TEST_ASSERT(strlen(expected) == v.len && (v.len == 0u || memcmp(expected, v.ptr, v.len) == 0));
}

void test_path_views_and_classification(void) {
    SUMMA_TEST_ASSERT(summa_path_is_abs("/usr/bin", 8u, SUMMA_PATH_POSIX));
    SUMMA_TEST_ASSERT(!summa_path_is_abs("rel/path", 8u, SUMMA_PATH_POSIX));
    SUMMA_TEST_ASSERT(summa_path_is_abs("C:\\Users", 8u, SUMMA_PATH_WINDOWS));
    SUMMA_TEST_ASSERT(summa_path_is_abs("\\\\srv\\share\\f", 13u, SUMMA_PATH_WINDOWS));
    SUMMA_TEST_ASSERT(!summa_path_is_abs("C:rel", 5u, SUMMA_PATH_WINDOWS));

    assert_view_eq("/usr", summa_path_dirname("/usr/bin/", 9u, SUMMA_PATH_POSIX));
    assert_view_eq("bin", summa_path_basename("/usr/bin/", 9u, SUMMA_PATH_POSIX));
    assert_view_eq("/", summa_path_dirname("/foo", 4u, SUMMA_PATH_POSIX));
    assert_view_eq(".", summa_path_dirname("foo.txt", 7u, SUMMA_PATH_POSIX));
    assert_view_eq(".txt", summa_path_ext("foo.txt", 7u, SUMMA_PATH_POSIX));
    assert_view_eq("foo", summa_path_stem("foo.txt", 7u, SUMMA_PATH_POSIX));
    assert_view_eq("", summa_path_ext(".bashrc", 7u, SUMMA_PATH_POSIX));
    assert_view_eq(".bashrc", summa_path_stem(".bashrc", 7u, SUMMA_PATH_POSIX));
    assert_view_eq(".json", summa_path_ext(".config.json", 12u, SUMMA_PATH_POSIX));
    assert_view_eq(".gz", summa_path_ext("foo.tar.gz", 10u, SUMMA_PATH_POSIX));
}

void test_path_clean_and_join(void) {
    SCOPED_BUF(b) {
        SUMMA_TEST_ASSERT(summa_path_clean("/a/b/../c/./d//", 15u, SUMMA_PATH_POSIX, &b) == SUMMA_PATH_OK);
        SUMMA_TEST_ASSERT_EQ_STR("/a/c/d", b.data);
        summa_path_buffer_free(&b);

        SUMMA_TEST_ASSERT(summa_path_clean("/../../x", 8u, SUMMA_PATH_POSIX, &b) == SUMMA_PATH_OK);
        SUMMA_TEST_ASSERT_EQ_STR("/x", b.data);
        summa_path_buffer_free(&b);

        SUMMA_TEST_ASSERT(summa_path_clean("../a/../b", 9u, SUMMA_PATH_POSIX, &b) == SUMMA_PATH_OK);
        SUMMA_TEST_ASSERT_EQ_STR("../b", b.data);
        summa_path_buffer_free(&b);

        SUMMA_TEST_ASSERT(summa_path_clean("", 0u, SUMMA_PATH_POSIX, &b) == SUMMA_PATH_OK);
        SUMMA_TEST_ASSERT_EQ_STR(".", b.data);
        summa_path_buffer_free(&b);

        SUMMA_TEST_ASSERT(summa_path_clean("C:/foo\\bar/../baz/", 18u, SUMMA_PATH_WINDOWS, &b) == SUMMA_PATH_OK);
        SUMMA_TEST_ASSERT_EQ_STR("C:\\foo\\baz", b.data);
        summa_path_buffer_free(&b);

        static const char* const PARTS[] = {"/var", "log", "", "app/today.log"};
        SUMMA_TEST_ASSERT(summa_path_join_many(PARTS, 4u, SUMMA_PATH_POSIX, &b) == SUMMA_PATH_OK);
        SUMMA_TEST_ASSERT_EQ_STR("/var/log/app/today.log", b.data);
        summa_path_buffer_free(&b);

        SUMMA_TEST_ASSERT(summa_path_join("/a/b", 4u, "/c/d", 4u, SUMMA_PATH_POSIX, &b) == SUMMA_PATH_OK);
        SUMMA_TEST_ASSERT_EQ_STR("/c/d", b.data);
        summa_path_buffer_free(&b);

        SUMMA_TEST_ASSERT(summa_path_with_ext("src/main.c", 10u, "o", SUMMA_PATH_POSIX, &b) == SUMMA_PATH_OK);
        SUMMA_TEST_ASSERT_EQ_STR("src/main.o", b.data);
    }
}

void test_path_relative_and_common_prefix(void) {
    SCOPED_BUF(b) {
        SUMMA_TEST_ASSERT(summa_path_relative("/a/b/c", 6u, "/a/d/e", 6u, SUMMA_PATH_POSIX, &b) == SUMMA_PATH_OK);
        SUMMA_TEST_ASSERT_EQ_STR("../../d/e", b.data);
        summa_path_buffer_free(&b);

        SUMMA_TEST_ASSERT(summa_path_relative("/a/b", 4u, "/a/b", 4u, SUMMA_PATH_POSIX, &b) == SUMMA_PATH_OK);
        SUMMA_TEST_ASSERT_EQ_STR(".", b.data);
        summa_path_buffer_free(&b);

        SUMMA_TEST_ASSERT(summa_path_relative("/a", 2u, "b", 1u, SUMMA_PATH_POSIX, &b) == SUMMA_PATH_ERR_INCOMPATIBLE);
        SUMMA_TEST_ASSERT(summa_path_relative("C:\\a", 4u, "D:\\a", 4u, SUMMA_PATH_WINDOWS, &b) ==
                          SUMMA_PATH_ERR_INCOMPATIBLE);
        SUMMA_TEST_ASSERT(summa_path_relative("c:\\A\\b", 6u, "C:\\a\\c", 6u, SUMMA_PATH_WINDOWS, &b) ==
                          SUMMA_PATH_OK);
        SUMMA_TEST_ASSERT_EQ_STR("..\\c", b.data);
        summa_path_buffer_free(&b);

        static const char* const P1[] = {"/var/log", "/var/logs", "/var/lib"};
        SUMMA_TEST_ASSERT(summa_path_common_prefix(P1, 3u, SUMMA_PATH_POSIX, &b) == SUMMA_PATH_OK);
        SUMMA_TEST_ASSERT_EQ_STR("/var", b.data);
    }
}

void test_path_sandbox_safety(void) {
    SUMMA_TEST_ASSERT(summa_path_is_within("/srv/app", 8u, "/srv/app/static/a.js", 20u, SUMMA_PATH_POSIX));
    SUMMA_TEST_ASSERT(summa_path_is_within("/srv/app", 8u, "/srv/app", 8u, SUMMA_PATH_POSIX));
    SUMMA_TEST_ASSERT(!summa_path_is_within("/srv/app", 8u, "/srv/app2/x", 11u, SUMMA_PATH_POSIX));
    SUMMA_TEST_ASSERT(!summa_path_is_within("/srv/app", 8u, "/srv/app/../etc", 15u, SUMMA_PATH_POSIX));
    SUMMA_TEST_ASSERT(!summa_path_is_within("/srv/app", 8u, "/srv/app/a\0b", 12u, SUMMA_PATH_POSIX));

    SCOPED_BUF(b) {
        SUMMA_TEST_ASSERT(summa_path_join_safe("/srv/app", 8u, "assets/../img/a.png", 19u, SUMMA_PATH_POSIX, &b) ==
                          SUMMA_PATH_OK);
        SUMMA_TEST_ASSERT_EQ_STR("/srv/app/img/a.png", b.data);
        summa_path_buffer_free(&b);

        SUMMA_TEST_ASSERT(summa_path_join_safe("/srv/app", 8u, "../etc/passwd", 13u, SUMMA_PATH_POSIX, &b) ==
                          SUMMA_PATH_ERR_TRAVERSAL);
        SUMMA_TEST_ASSERT(summa_path_join_safe("/srv/app", 8u, "/etc/passwd", 11u, SUMMA_PATH_POSIX, &b) ==
                          SUMMA_PATH_ERR_TRAVERSAL);
        SUMMA_TEST_ASSERT(summa_path_join_safe("/srv/app", 8u, "a/b\0c", 5u, SUMMA_PATH_POSIX, &b) ==
                          SUMMA_PATH_ERR_TRAVERSAL);
        SUMMA_TEST_ASSERT(summa_path_join_safe("C:\\srv", 6u, "D:\\evil", 7u, SUMMA_PATH_WINDOWS, &b) ==
                          SUMMA_PATH_ERR_TRAVERSAL);
        SUMMA_TEST_ASSERT(strcmp(summa_path_status_str(SUMMA_PATH_OK), "ok") == 0);
    }
}

void test_path_split_and_list(void) {
    SCOPED_PARTS(p) {
        SUMMA_TEST_ASSERT(summa_path_split("/usr/local/bin", 14u, SUMMA_PATH_POSIX, &p) == SUMMA_PATH_OK);
        SUMMA_TEST_ASSERT_EQ_INT(4, (int)p.count);
        SUMMA_TEST_ASSERT_EQ_STR("/", p.items[0]);
        SUMMA_TEST_ASSERT_EQ_STR("usr", p.items[1]);
        SUMMA_TEST_ASSERT_EQ_STR("local", p.items[2]);
        SUMMA_TEST_ASSERT_EQ_STR("bin", p.items[3]);
    }
    SCOPED_PARTS(lp) {
        SUMMA_TEST_ASSERT(summa_path_split_list("/bin::/usr/bin:", 15u, SUMMA_PATH_POSIX, &lp) == SUMMA_PATH_OK);
        SUMMA_TEST_ASSERT_EQ_INT(2, (int)lp.count);
        SUMMA_TEST_ASSERT_EQ_STR("/bin", lp.items[0]);
        SUMMA_TEST_ASSERT_EQ_STR("/usr/bin", lp.items[1]);
    }
    SCOPED_PARTS(lw) {
        SUMMA_TEST_ASSERT(summa_path_split_list("C:\\a;D:\\b;", 10u, SUMMA_PATH_WINDOWS, &lw) == SUMMA_PATH_OK);
        SUMMA_TEST_ASSERT_EQ_INT(2, (int)lw.count);
        SUMMA_TEST_ASSERT_EQ_STR("C:\\a", lw.items[0]);
        SUMMA_TEST_ASSERT_EQ_STR("D:\\b", lw.items[1]);
    }
}

int main(int argc, char** argv) {
    summa_test_begin("path", argc, argv);
    SUMMA_TEST_RUN(test_path_views_and_classification);
    SUMMA_TEST_RUN(test_path_clean_and_join);
    SUMMA_TEST_RUN(test_path_relative_and_common_prefix);
    SUMMA_TEST_RUN(test_path_sandbox_safety);
    SUMMA_TEST_RUN(test_path_split_and_list);
    return summa_test_end();
}
