#define SUMMA_DIFF_IMPLEMENTATION
#include <summa/diff/diff.h>

#include <stdio.h>
#include <string.h>

int main(void) {
    static const char BASE[]   = "title = summa\nmode = debug\nthreads = 4\n";
    static const char OURS[]   = "title = summa\nmode = release\nthreads = 4\n";
    static const char THEIRS[] = "title = summa\nmode = debug\nthreads = 8\n";

    SummaDiffBuffer patch = {0};
    SummaDiffError  err = summa_diff_unified(BASE, strlen(BASE), OURS, strlen(OURS), "base", "ours", nullptr, &patch);
    if (err != SUMMA_DIFF_OK) {
        fprintf(stderr, "diff error: %s\n", summa_diff_error_str(err));
        return 1;
    }
    printf("Unified patch:\n%s", patch.data);

    SummaDiffBuffer applied = {0};
    err                     = summa_diff_apply_unified(BASE, strlen(BASE), patch.data, patch.len, false, &applied);
    if (err == SUMMA_DIFF_OK) {
        printf("Apply matches ours: %s\n", strcmp(applied.data, OURS) == 0 ? "yes" : "no");
    }
    summa_diff_buffer_free(&applied);
    summa_diff_buffer_free(&patch);

    SummaDiffMergeResult merged = {0};
    err = summa_diff_merge3(BASE, strlen(BASE), OURS, strlen(OURS), THEIRS, strlen(THEIRS), nullptr, &merged);
    if (err != SUMMA_DIFF_OK) {
        fprintf(stderr, "merge error: %s\n", summa_diff_error_str(err));
        return 1;
    }
    printf("3-way merge (%zu conflicts):\n%s", merged.conflict_count, merged.output.data);
    summa_diff_merge_result_free(&merged);
    return 0;
}
