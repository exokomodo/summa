#ifndef DAYBREAK_DB_RUNTIME_H
#define DAYBREAK_DB_RUNTIME_H

/*
 * daybreak/db_runtime.h — C23 runtime library for Daybreak programs, backed by summa headers.
 */

#include <inttypes.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <summa/array/array.h>

typedef char*       cstring;
typedef const char* ccstring;
typedef SummaArray  DbIntList;

void* db_alloc_copy(const void* src, size_t size);
void  db_free(void* p);

DbIntList db_list_new(void);
void      db_list_push(DbIntList list, int64_t value);
int64_t   db_list_get(DbIntList list, size_t index);
size_t    db_list_len(DbIntList list);
void      db_list_free(DbIntList list);

cstring db_str_concat(ccstring a, ccstring b);
size_t  db_str_len(ccstring s);
bool    db_str_eq(ccstring a, ccstring b);

bool    db_dron_valid(ccstring text);
int64_t db_dron_eval_sum(ccstring list_dron_text);

#endif /* DAYBREAK_DB_RUNTIME_H */

#ifdef DAYBREAK_RUNTIME_IMPLEMENTATION
#ifndef DAYBREAK_RUNTIME_IMPLEMENTATION_ONCE
#define DAYBREAK_RUNTIME_IMPLEMENTATION_ONCE

#define SUMMA_STRING_IMPLEMENTATION
#include <summa/string/string.h>
#define SUMMA_DRON_IMPLEMENTATION
#include <summa/dron/dron.h>

void* db_alloc_copy(const void* src, size_t size) {
    void* p = malloc(size ? size : 1u);
    if (p && src && size > 0)
        memcpy(p, src, size);
    return p;
}

void db_free(void* p) {
    free(p);
}

DbIntList db_list_new(void) {
    return summa_array_make_empty(sizeof(int64_t));
}

void db_list_push(DbIntList list, int64_t value) {
    if (!list)
        return;
    summa_array_push(list, &value);
}

int64_t db_list_get(DbIntList list, size_t index) {
    if (!list || index >= list->length)
        return 0;
    return ((const int64_t*)list->elements)[index];
}

size_t db_list_len(DbIntList list) {
    return list ? list->length : 0u;
}

void db_list_free(DbIntList list) {
    if (list)
        summa_array_free(list);
}

cstring db_str_concat(ccstring a, ccstring b) {
    SummaString s = summa_string_make(a ? a : "");
    if (b) {
        for (const char* p = b; *p; ++p) {
            summa_string_push(s, *p);
        }
    }
    cstring out = db_alloc_copy(s->value, s->length + 1u);
    summa_string_free(s);
    return out;
}

size_t db_str_len(ccstring s) {
    if (!s)
        return 0u;
    SummaString ss  = summa_string_make(s);
    size_t      len = ss->length;
    summa_string_free(ss);
    return len;
}

bool db_str_eq(ccstring a, ccstring b) {
    if (!a || !b)
        return a == b;
    SummaString sa = summa_string_make(a);
    SummaString sb = summa_string_make(b);
    bool        eq = (summa_string_cmp(sa, sb) == 0);
    summa_string_free(sa);
    summa_string_free(sb);
    return eq;
}

bool db_dron_valid(ccstring text) {
    if (!text)
        return false;
    SummaDronResult r  = summa_dron_parse_cstr(text);
    bool            ok = r.ok;
    if (r.ok)
        summa_dron_free(&r.value);
    return ok;
}

int64_t db_dron_eval_sum(ccstring list_dron_text) {
    if (!list_dron_text)
        return 0;
    SummaDronResult r = summa_dron_parse_cstr(list_dron_text);
    if (!r.ok)
        return 0;
    int64_t acc = 0;
    if (r.value.type == SummaDronList) {
        for (size_t i = 0; i < r.value.as.list.len; ++i) {
            if (r.value.as.list.items[i].type == SummaDronInt) {
                acc += r.value.as.list.items[i].as.integer;
            }
        }
    }
    summa_dron_free(&r.value);
    return acc;
}

#endif /* DAYBREAK_RUNTIME_IMPLEMENTATION_ONCE */
#endif /* DAYBREAK_RUNTIME_IMPLEMENTATION */
