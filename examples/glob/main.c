#define SUMMA_GLOB_IMPLEMENTATION
#include <summa/glob/glob.h>

#include <stdio.h>
#include <string.h>

int main(void) {
    const char* files[] = {"src/main.c", "src/util.h", "build/app", "important.log", "debug.log", ".hidden/main.c"};
    const char* pattern = "src/**/*.{c,h}";

    printf("=== glob-match (%s) ===\n", pattern);
    for (size_t i = 0u; i < sizeof(files) / sizeof(files[0]); ++i) {
        if (summa_glob_match_cstr(pattern, files[i], SUMMA_GLOB_DEFAULT)) {
            printf("  match: %s\n", files[i]);
        }
    }

    const char*    rules = "*.log\n!important.log\nbuild/\n";
    SummaGitignore gi;
    summa_gitignore_init(&gi);
    if (summa_gitignore_parse(&gi, rules, strlen(rules)) != SUMMA_GLOB_OK) {
        summa_gitignore_free(&gi);
        return 1;
    }

    printf("=== gitignore ===\n");
    for (size_t i = 0u; i < sizeof(files) / sizeof(files[0]); ++i) {
        bool ign = summa_gitignore_is_ignored(&gi, files[i], strlen(files[i]), false);
        printf("  %s: %s\n", ign ? "ignore" : "keep  ", files[i]);
    }
    summa_gitignore_free(&gi);
    return 0;
}
