#define SUMMA_REGEX_IMPLEMENTATION
#include <summa/regex/regex.h>

#include <stdio.h>
#include <string.h>

int main(void) {
    const char* logs = "[INFO]  2026-12-14 server listening on port 8080\n"
                       "[WARN]  2026-12-15 cache miss ratio exceeded 25%\n"
                       "[ERROR] 2026-12-15 upstream timeout after 3000ms\n";

    SummaRegexError err = {};
    SummaRegex*     log_re =
        summa_regex_compile("^\\[([A-Z]+)\\]\\s+(\\d{4}-\\d{2}-\\d{2})\\s+(.*)$", SUMMA_REGEX_MULTILINE, &err);
    if (!log_re) {
        fprintf(stderr, "compile error at %zu: %s\n", err.offset, err.message);
        return 1;
    }

    SummaRegexMatch matches[8];
    const size_t    count = summa_regex_find_all(log_re, logs, strlen(logs), matches, 8u);
    printf("Matched %zu log lines:\n", count);
    for (size_t i = 0u; i < count && i < 8u; i++) {
        const SummaRegexCapture lvl = matches[i].groups[1];
        const SummaRegexCapture dt  = matches[i].groups[2];
        const SummaRegexCapture msg = matches[i].groups[3];
        printf("  level=%.*s date=%.*s msg=%.*s\n",
               (int)(lvl.end - lvl.start),
               logs + lvl.start,
               (int)(dt.end - dt.start),
               logs + dt.start,
               (int)(msg.end - msg.start),
               logs + msg.start);
    }

    SummaRegex* word_re = summa_regex_compile("\\btimeout\\b", SUMMA_REGEX_ICASE, &err);
    if (!word_re) {
        fprintf(stderr, "compile error at %zu: %s\n", err.offset, err.message);
        summa_regex_free(log_re);
        return 1;
    }
    printf("Contains word 'TIMEOUT' (icase): %s\n", summa_regex_is_match(word_re, logs, strlen(logs)) ? "yes" : "no");

    SummaRegex* date_re = summa_regex_compile("(\\d{4})-(\\d{2})-(\\d{2})", SUMMA_REGEX_NONE, &err);
    if (!date_re) {
        fprintf(stderr, "compile error at %zu: %s\n", err.offset, err.message);
        summa_regex_free(word_re);
        summa_regex_free(log_re);
        return 1;
    }

    bool  replace_ok = false;
    char* rewritten  = summa_regex_replace_all(date_re, logs, strlen(logs), "$2/$3/$1", &replace_ok);
    if (!replace_ok || !rewritten) {
        fprintf(stderr, "replace_all failed\n");
        summa_regex_free_string(rewritten);
        summa_regex_free(date_re);
        summa_regex_free(word_re);
        summa_regex_free(log_re);
        return 1;
    }

    printf("Rewritten dates:\n%s", rewritten);

    summa_regex_free_string(rewritten);
    summa_regex_free(date_re);
    summa_regex_free(word_re);
    summa_regex_free(log_re);
    return 0;
}
