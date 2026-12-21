#define SUMMA_DRON_IMPLEMENTATION
#define SUMMA_HASH_MAP_IMPLEMENTATION
#define SUMMA_RHEMA_IMPLEMENTATION
#include <summa/rhema/rhema.h>
#include <summa/rhema/rhema.h> /* verify include guard */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdio.h>
#include <string.h>

typedef SummaRhema* ScopedRhema;
#define SCOPED_RHEMA(var) SUMMA_TEST_SCOPED_VALUE(ScopedRhema, var, summa_rhema_make(), summa_rhema_free)

typedef struct {
    SummaRhemaStatus status;
    SummaDron        facts;
    SummaDronBuffer  text;
} QueryText;

static QueryText query_text(SummaRhema* r, const char* pattern) {
    QueryText q = {.facts = summa_dron_make_nil()};
    q.status    = summa_rhema_query_cstr(r, pattern, &q.facts);
    if (q.status == SUMMA_RHEMA_OK) {
        q.text = summa_dron_format_text(&q.facts, false).buffer;
    }
    return q;
}

static void free_query_text(QueryText q) {
    summa_dron_free(&q.facts);
    summa_dron_buffer_free(&q.text);
}

static void expect_query(SummaRhema* r, const char* pattern, const char* expected) {
    SUMMA_TEST_SCOPED_VALUE(QueryText, q, query_text(r, pattern), free_query_text) {
        SUMMA_TEST_ASSERT_EQ_STR("ok", summa_rhema_status_str(q.status));
        SUMMA_TEST_ASSERT_NOT_NULL(q.text.data);
        const size_t len = strlen(expected);
        const bool   ok  = q.text.data && q.text.len == len && memcmp(q.text.data, expected, len) == 0;
        if (!ok) {
            printf("  %s => %.*s\n", pattern, (int)q.text.len, q.text.data ? (const char*)q.text.data : "");
        }
        SUMMA_TEST_ASSERT(ok);
    }
}

static void must(SummaRhemaStatus status) {
    SUMMA_TEST_ASSERT_EQ_STR("ok", summa_rhema_status_str(status));
}

static void add_facts(SummaRhema* r, const char* const* facts, size_t count) {
    for (size_t i = 0u; i < count; ++i) {
        must(summa_rhema_assert_cstr(r, facts[i], nullptr));
    }
}
#define ADD_FACTS(r, ...)                                       \
    do {                                                        \
        const char* const facts_[] = {__VA_ARGS__};             \
        add_facts(r, facts_, sizeof(facts_) / sizeof(*facts_)); \
    } while (0)

void test_rhema_facts(void) {
    SCOPED_RHEMA(r) {
        bool changed = false;
        must(summa_rhema_assert_cstr(r, "(edge a b)", &changed));
        SUMMA_TEST_ASSERT(changed);
        must(summa_rhema_assert_cstr(r, "(edge a b)", &changed));
        SUMMA_TEST_ASSERT(!changed);
        /* Types and arities stay distinct; every DRON scalar is a term. */
        ADD_FACTS(r, "(edge a \"b\")", "(edge a 10)", "(edge a 9)", "(edge a)", "(ready)", "(edge b #t)");
        expect_query(r, "(edge a ?x)", "((edge a 9) (edge a 10) (edge a \"b\") (edge a b))");
        expect_query(r, "(edge a)", "((edge a))");
        expect_query(r, "(ready)", "((ready))");
        expect_query(r, "(missing ?x)", "()");

        must(summa_rhema_retract_cstr(r, "(edge a b)", &changed));
        SUMMA_TEST_ASSERT(changed);
        must(summa_rhema_retract_cstr(r, "(edge a b)", &changed));
        SUMMA_TEST_ASSERT(!changed);
        must(summa_rhema_retract_cstr(r, "(never seen)", &changed));
        SUMMA_TEST_ASSERT(!changed);
        expect_query(r, "(edge a b)", "()");
    }
}

void test_rhema_query_variables(void) {
    SCOPED_RHEMA(r) {
        ADD_FACTS(r, "(edge a a)", "(edge a b)", "(edge b b)");
        expect_query(r, "(edge ?x ?x)", "((edge a a) (edge b b))");
        expect_query(r, "(edge ? ?)", "((edge a a) (edge a b) (edge b b))");
        expect_query(r, "(edge ?_ b)", "((edge a b) (edge b b))");
    }
}

void test_rhema_recursion(void) {
    SCOPED_RHEMA(r) {
        ADD_FACTS(r, "(edge a b)", "(edge b c)", "(edge c a)", "(edge c d)");
        must(summa_rhema_add_rule_cstr(r, "((path ?x ?y) (edge ?x ?y))"));
        must(summa_rhema_add_rule_cstr(r, "((path ?x ?z) (path ?x ?y) (path ?y ?z))"));
        expect_query(r, "(path a ?x)", "((path a a) (path a b) (path a c) (path a d))");
        expect_query(r, "(path d ?x)", "()");
        /* Derived facts disappear with their support. */
        must(summa_rhema_retract_cstr(r, "(edge b c)", nullptr));
        expect_query(r, "(path a ?x)", "((path a b))");
        /* A derived fact is not an asserted one. */
        bool changed = true;
        must(summa_rhema_retract_cstr(r, "(path a b)", &changed));
        SUMMA_TEST_ASSERT(!changed);
        expect_query(r, "(path a ?x)", "((path a b))");
    }
}

void test_rhema_long_chain(void) {
    SCOPED_RHEMA(r) {
        for (int i = 0; i < 60; ++i) {
            char fact[64];
            snprintf(fact, sizeof(fact), "(next %d %d)", i, i + 1);
            must(summa_rhema_assert_cstr(r, fact, nullptr));
        }
        must(summa_rhema_add_rule_cstr(r, "((lt ?x ?y) (next ?x ?y))"));
        must(summa_rhema_add_rule_cstr(r, "((lt ?x ?z) (lt ?x ?y) (next ?y ?z))"));
        SUMMA_TEST_SCOPED_VALUE(QueryText, q, query_text(r, "(lt ?x ?y)"), free_query_text) {
            must(q.status);
            SUMMA_TEST_ASSERT_EQ_INT(60 * 61 / 2, (int)q.facts.as.list.len);
        }
    }
}

void test_rhema_negation_and_strata(void) {
    SCOPED_RHEMA(r) {
        ADD_FACTS(r, "(node a)", "(node b)", "(node c)", "(node lonely)", "(edge a b)", "(edge b c)");
        /* Added top stratum first: order of rules must not matter. */
        must(summa_rhema_add_rule_cstr(r, "((leaf ?x) (not (inner ?x)) (node ?x) (not (isolated ?x)))"));
        must(summa_rhema_add_rule_cstr(r, "((isolated ?x) (node ?x) (not (edge ?x ?_)) (not (edge ?_ ?x)))"));
        must(summa_rhema_add_rule_cstr(r, "((inner ?x) (edge ?x ?))"));
        expect_query(r, "(isolated ?x)", "((isolated lonely))");
        expect_query(r, "(leaf ?x)", "((leaf c))");
        must(summa_rhema_assert_cstr(r, "(edge c lonely)", nullptr));
        expect_query(r, "(isolated ?x)", "()");
        expect_query(r, "(leaf ?x)", "((leaf lonely))");
    }
}

void test_rhema_comparisons(void) {
    SCOPED_RHEMA(r) {
        ADD_FACTS(r, "(hp orc 12)", "(hp elf 30)", "(hp imp 2.5)", "(hp ghost \"none\")", "(hp zed \"zero\")");
        must(summa_rhema_add_rule_cstr(r, "((weaker ?a ?b) (hp ?a ?x) (hp ?b ?y) (< ?x ?y))"));
        must(summa_rhema_add_rule_cstr(r, "((tough ?a) (hp ?a ?x) (>= ?x 12) (!= ?a elf))"));
        expect_query(r, "(weaker ?a ?b)", "((weaker ghost zed) (weaker imp elf) (weaker imp orc) (weaker orc elf))");
        expect_query(r, "(tough ?a)", "((tough orc))");
    }
}

void test_rhema_ground_rule(void) {
    SCOPED_RHEMA(r) {
        must(summa_rhema_add_rule_cstr(r, "((axiom 1))"));
        expect_query(r, "(axiom ?x)", "((axiom 1))");
    }
}

void test_rhema_transactions(void) {
    SCOPED_RHEMA(r) {
        ADD_FACTS(r, "(edge a b)", "(edge b c)");
        must(summa_rhema_begin(r));
        must(summa_rhema_add_rule_cstr(r, "((path ?x ?y) (edge ?x ?y))"));
        must(summa_rhema_retract_cstr(r, "(edge a b)", nullptr));
        must(summa_rhema_begin(r));
        SUMMA_TEST_ASSERT_EQ_INT(2, (int)summa_rhema_transaction_depth(r));
        ADD_FACTS(r, "(edge a b)", "(edge x y)");
        expect_query(r, "(path ?a ?b)", "((path a b) (path b c) (path x y))");
        must(summa_rhema_rollback(r));
        expect_query(r, "(path ?a ?b)", "((path b c))");

        /* An inner commit folds into, and is undone with, the outer transaction. */
        must(summa_rhema_begin(r));
        ADD_FACTS(r, "(edge p q)");
        must(summa_rhema_commit(r));
        must(summa_rhema_rollback(r));
        SUMMA_TEST_ASSERT_EQ_INT(0, (int)summa_rhema_transaction_depth(r));
        expect_query(r, "(edge ?a ?b)", "((edge a b) (edge b c))");
        expect_query(r, "(path ?a ?b)", "()");

        must(summa_rhema_begin(r));
        ADD_FACTS(r, "(edge c d)");
        must(summa_rhema_commit(r));
        expect_query(r, "(edge c ?b)", "((edge c d))");
        SUMMA_TEST_ASSERT_EQ(SUMMA_RHEMA_ERR_NO_TRANSACTION, summa_rhema_commit(r));
        SUMMA_TEST_ASSERT_EQ(SUMMA_RHEMA_ERR_NO_TRANSACTION, summa_rhema_rollback(r));
    }
}

void test_rhema_errors(void) {
    SCOPED_RHEMA(r) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_RHEMA_ERR_INVALID_ARG, summa_rhema_assert_cstr(nullptr, "(a)", nullptr));
        SUMMA_TEST_ASSERT_EQ(SUMMA_RHEMA_ERR_INVALID_ARG, summa_rhema_assert_cstr(r, nullptr, nullptr));
        static const char* const BAD_FACTS[] = {
            "", "(edge a", "edge", "()", "(1 2)", "(?p a)", "(edge (a b))", "(not a)", "(= a a)", "(edge a) (b)"};
        for (size_t i = 0u; i < sizeof(BAD_FACTS) / sizeof(*BAD_FACTS); ++i) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_RHEMA_ERR_SYNTAX, summa_rhema_assert_cstr(r, BAD_FACTS[i], nullptr));
        }
        SUMMA_TEST_ASSERT_EQ(SUMMA_RHEMA_ERR_NOT_GROUND, summa_rhema_assert_cstr(r, "(edge a ?x)", nullptr));
        SUMMA_TEST_ASSERT_EQ(SUMMA_RHEMA_ERR_LIMIT,
                             summa_rhema_assert_cstr(r, "(p 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17)", nullptr));

        static const char* const BAD_RULES[] = {"()",
                                                "(p a)",
                                                "((= ?x ?y) (e ?x ?y))",
                                                "((p ?x) (e ?x) (< ?x))",
                                                "((p ?x) (e ?x) (not (= ?x 1)))",
                                                "((p ?x) (e ?x) (not))"};
        for (size_t i = 0u; i < sizeof(BAD_RULES) / sizeof(*BAD_RULES); ++i) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_RHEMA_ERR_SYNTAX, summa_rhema_add_rule_cstr(r, BAD_RULES[i]));
        }
        static const char* const UNSAFE[] = {"((p ?x))",
                                             "((p ?x) (e ?y))",
                                             "((p ?_) (e ?_))",
                                             "((p ?x) (e ?x) (not (q ?y)))",
                                             "((p ?x) (e ?x) (< ?x ?y))",
                                             "((p ?x) (e ?x) (< ?x ?_))"};
        for (size_t i = 0u; i < sizeof(UNSAFE) / sizeof(*UNSAFE); ++i) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_RHEMA_ERR_UNSAFE_RULE, summa_rhema_add_rule_cstr(r, UNSAFE[i]));
        }

        /* A rejected rule leaves the store usable and unchanged. */
        must(summa_rhema_assert_cstr(r, "(e 1)", nullptr));
        must(summa_rhema_add_rule_cstr(r, "((p ?x) (e ?x) (not (q ?x)))"));
        SUMMA_TEST_ASSERT_EQ(SUMMA_RHEMA_ERR_UNSTRATIFIABLE, summa_rhema_add_rule_cstr(r, "((q ?x) (p ?x))"));
        expect_query(r, "(p ?x)", "((p 1))");
        expect_query(r, "(q ?x)", "()");
    }
    summa_rhema_free(nullptr);
}

int main(int argc, char** argv) {
    summa_test_begin("rhema", argc, argv);
    SUMMA_TEST_RUN(test_rhema_facts);
    SUMMA_TEST_RUN(test_rhema_query_variables);
    SUMMA_TEST_RUN(test_rhema_recursion);
    SUMMA_TEST_RUN(test_rhema_long_chain);
    SUMMA_TEST_RUN(test_rhema_negation_and_strata);
    SUMMA_TEST_RUN(test_rhema_comparisons);
    SUMMA_TEST_RUN(test_rhema_ground_rule);
    SUMMA_TEST_RUN(test_rhema_transactions);
    SUMMA_TEST_RUN(test_rhema_errors);
    return summa_test_end();
}
