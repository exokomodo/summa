#define SUMMA_REF_COUNT_IMPLEMENTATION
#include <summa/ref_count/ref_count.h>

#include <stdio.h>
#include <stdlib.h>

typedef struct {
    int   id;
    char* label;
} TagRecord;

static void destroy_tag_record(void* payload) {
    TagRecord* rec = (TagRecord*)payload;
    printf("Destroying TagRecord(id=%d, label=%s)\n", rec->id, rec->label ? rec->label : "");
    free(rec->label);
}

int main(void) {
    RefCount   rc  = ref_count_make_with_destructor(TagRecord, destroy_tag_record);
    TagRecord* rec = ref_count_as(rc, TagRecord*);
    rec->id        = 7;
    rec->label     = malloc(6u);
    if (rec->label != nullptr) {
        snprintf(rec->label, 6u, "alpha");
    }

    ref_count_acquire(rc);
    printf("After acquire: count=%zu id=%d label=%s\n", rc->count, rec->id, rec->label);

    ref_count_scoped(rc, { printf("Inside ref_count_scoped: count=%zu\n", rc->count); });

    printf("After scoped block: count=%zu\n", rc->count);
    rc = ref_count_release(rc);
    rc = ref_count_release(rc);
    printf("Released: rc=%s\n", rc == nullptr ? "nullptr" : "live");
    return 0;
}
