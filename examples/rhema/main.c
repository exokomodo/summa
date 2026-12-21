#define SUMMA_DRON_IMPLEMENTATION
#define SUMMA_HASH_MAP_IMPLEMENTATION
#define SUMMA_RHEMA_IMPLEMENTATION
#include <summa/rhema/rhema.h>

#include <stdio.h>

static bool check(SummaRhemaStatus status) {
    if (status != SUMMA_RHEMA_OK) {
        fprintf(stderr, "rhema: %s\n", summa_rhema_status_str(status));
    }
    return status == SUMMA_RHEMA_OK;
}

static bool show(SummaRhema* r, const char* label, const char* pattern) {
    SummaDron facts;
    if (!check(summa_rhema_query_cstr(r, pattern, &facts))) {
        return false;
    }
    SummaDronBytesResult text = summa_dron_format_text(&facts, false);
    printf("%-12s %s => %.*s\n", label, pattern, (int)text.buffer.len, (const char*)text.buffer.data);
    summa_dron_buffer_free(&text.buffer);
    summa_dron_free(&facts);
    return true;
}

int main(void) {
    SummaRhema* r = summa_rhema_make();
    if (!r) {
        return 1;
    }
    /* Which quests can the player reach, and which are dead ends? */
    bool ok = check(summa_rhema_assert_cstr(r, "(unlocks intro forest)", nullptr)) &&
              check(summa_rhema_assert_cstr(r, "(unlocks forest castle)", nullptr)) &&
              check(summa_rhema_add_rule_cstr(r, "((reach ?a ?b) (unlocks ?a ?b))")) &&
              check(summa_rhema_add_rule_cstr(r, "((reach ?a ?c) (reach ?a ?b) (unlocks ?b ?c))")) &&
              check(summa_rhema_add_rule_cstr(r, "((ending ?q) (unlocks ?_ ?q) (not (unlocks ?q ?_)))")) &&
              show(r, "start", "(reach intro ?quest)") && show(r, "start", "(ending ?quest)");

    /* Try a change, look at the consequences, and take it back. */
    ok = ok && check(summa_rhema_begin(r)) && check(summa_rhema_assert_cstr(r, "(unlocks castle dragon)", nullptr)) &&
         show(r, "what-if", "(ending ?quest)") && check(summa_rhema_rollback(r)) &&
         show(r, "rolled back", "(ending ?quest)");

    summa_rhema_free(r);
    return ok ? 0 : 1;
}
