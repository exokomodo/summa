#ifndef SUMMA_STRING_H
#define SUMMA_STRING_H

#include <summa/array/array.h>

SUMMA_ARRAY_GENERATE_TYPE_DEF(SummaString, string, char)

/* A SummaString is a SummaArray of char with one added invariant: a null byte
 * always sits at `value[length]`, so `value` is a valid C string at any point
 * and `capacity` is never less than `length + 1`.
 *
 * That invariant is why these exist rather than the generated array functions
 * being used directly -- summa_array_push grows only enough for the element it
 * is adding, which would leave no room for the terminator. */

SummaString summa_string_make(const char* value);
SummaString summa_string_make_empty(void);
void        summa_string_clear(SummaString str);

/* The same string, in a header the caller already has -- `summa_array_init_with_capacity`
 * and `summa_array_dispose` for a type whose invariant the raw pair would not
 * maintain. `init` fills a header it did not allocate; `dispose` releases the
 * characters and leaves the header behind emptied.
 *
 * One caveat `dispose` inherits from the array: an emptied string has a null
 * `value`, so it is no longer a readable C string. That is teardown's business
 * and nobody else's -- an owner disposing a string is on its way out. */
void summa_string_init(SummaString str, const char* value);
void summa_string_init_with_capacity(SummaString str, size_t capacity);
void summa_string_dispose(SummaString str);
void summa_string_reserve(SummaString str, size_t capacity);
void summa_string_copy(SummaString dest, SummaString src);
void summa_string_copy_cstr(SummaString dest, const char* src);
void summa_string_free(SummaString str);

/* Appends one character, growing as needed. */
void summa_string_push(SummaString str, char c);

/* The SummaArray operations, taking a char by value rather than by address. */
bool summa_string_contains(SummaString str, char c);
bool summa_string_index_of(SummaString str, char c, size_t* out_index);

/* Both ignore an out-of-range index, as the array versions do. */
void summa_string_remove_at(SummaString str, size_t index);
void summa_string_set_at(SummaString str, size_t index, char c);

int summa_string_cmp(SummaString left, SummaString right);

#endif

#ifdef SUMMA_STRING_IMPLEMENTATION
#ifndef SUMMA_STRING_IMPLEMENTATION_ONCE
#define SUMMA_STRING_IMPLEMENTATION_ONCE

#ifndef SUMMA_ARRAY_IMPLEMENTATION
#define SUMMA_ARRAY_IMPLEMENTATION
#endif
#include <summa/array/array.h>

#include <stdlib.h>
#include <string.h>

SummaString summa_string_make(const char* value) {
    const size_t len = strlen(value);
    SummaString  str = malloc(sizeof(SummaString_t));
    str->value       = malloc((len + 1) * sizeof(char));
    memcpy(str->value, value, len + 1);
    str->capacity     = len + 1;
    str->length       = len;
    str->element_size = sizeof(char);
    return str;
}

SummaString summa_string_make_empty(void) {
    SummaString str = malloc(sizeof(SummaString_t));
    summa_string_init_with_capacity(str, SUMMA_ARRAY_DEFAULT_CAPACITY);
    return str;
}

void summa_string_init_with_capacity(SummaString str, size_t capacity) {
    str->value = capacity > 0 ? malloc(capacity * sizeof(char)) : nullptr;
    if (capacity > 0) {
        /* Keep every allocated string terminated even at length 0. */
        str->value[0] = '\0';
    }
    str->capacity     = capacity;
    str->length       = 0;
    str->element_size = sizeof(char);
}

/* Capacity is length + 1 rather than length, which is the string invariant: the
 * terminator has to have somewhere to live. */
void summa_string_init(SummaString str, const char* value) {
    const size_t length = strlen(value);
    summa_string_init_with_capacity(str, length + 1);
    memcpy(str->value, value, length + 1);
    str->length = length;
}

void summa_string_dispose(SummaString str) {
    free(str->value);
    str->value    = nullptr;
    str->capacity = 0;
    str->length   = 0;
}

void summa_string_reserve(SummaString str, size_t capacity) {
    if (capacity <= str->capacity) {
        return;
    }
    const bool was_unallocated = (str->capacity == 0);
    str->value                 = realloc(str->value, capacity * sizeof(char));
    if (was_unallocated) {
        str->value[0] = '\0';
    }
    str->capacity = capacity;
}

void summa_string_clear(SummaString str) {
    str->length = 0;
    /* Length alone is not enough: without this the old contents still read back
     * through `value`. */
    if (str->value != nullptr) {
        str->value[0] = '\0';
    }
}

void summa_string_copy(SummaString dest, SummaString src) {
    if (dest == src) {
        return;
    }
    const size_t len = src->length;
    if (dest->capacity < len + 1) {
        dest->value    = realloc(dest->value, (len + 1) * sizeof(char));
        dest->capacity = len + 1;
    }
    if (src->value != nullptr && len > 0) {
        memcpy(dest->value, src->value, len);
    }
    dest->value[len] = '\0';
    dest->length     = len;
}

void summa_string_copy_cstr(SummaString dest, const char* src) {
    const size_t len = strlen(src);
    if (dest->capacity < len + 1) {
        dest->value    = realloc(dest->value, (len + 1) * sizeof(char));
        dest->capacity = len + 1;
    }
    memcpy(dest->value, src, len + 1);
    dest->length = len;
}

void summa_string_free(SummaString str) {
    free(str->value);
    free(str);
}

void summa_string_push(SummaString str, char c) {
    /* Room for the character and the terminator that follows it, which is the
     * one place summa_array_push cannot be reused: it stops growing at
     * `length`, leaving the null byte nowhere to go. */
    if (str->capacity < str->length + 2) {
        size_t capacity =
            str->capacity < SUMMA_ARRAY_DEFAULT_CAPACITY ? SUMMA_ARRAY_DEFAULT_CAPACITY : str->capacity * 2;
        if (capacity < str->length + 2) {
            capacity = str->length + 2;
        }
        str->value    = realloc(str->value, capacity * sizeof(char));
        str->capacity = capacity;
    }
    str->value[str->length] = c;
    str->length++;
    str->value[str->length] = '\0';
}

bool summa_string_contains(SummaString str, char c) {
    for (size_t i = 0; i < str->length; i++) {
        if (str->value[i] == c) {
            return true;
        }
    }
    return false;
}

bool summa_string_index_of(SummaString str, char c, size_t* out_index) {
    for (size_t i = 0; i < str->length; i++) {
        if (str->value[i] == c) {
            if (out_index) {
                *out_index = i;
            }
            return true;
        }
    }
    return false;
}

void summa_string_remove_at(SummaString str, size_t index) {
    if (index >= str->length) {
        return;
    }
    const size_t tail_count = str->length - index - 1;
    if (tail_count > 0) {
        memmove(&str->value[index], &str->value[index + 1], tail_count * sizeof(char));
    }
    str->length--;
    /* The shift moved the old terminator down with the tail, so it is rewritten
     * at the length the removal left behind. */
    str->value[str->length] = '\0';
}

void summa_string_set_at(SummaString str, size_t index, char c) {
    if (index >= str->length) {
        return;
    }
    str->value[index] = c;
}

int summa_string_cmp(SummaString left, SummaString right) {
    return strcmp(left->value, right->value);
}

#endif /* SUMMA_STRING_IMPLEMENTATION_ONCE */
#endif /* SUMMA_STRING_IMPLEMENTATION */
