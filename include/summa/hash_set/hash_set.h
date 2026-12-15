#ifndef SUMMA_HASH_SET_H
#define SUMMA_HASH_SET_H

/*
 * summa/hash_set/hash_set.h — djb2 hashing and open-addressing hash set
 * No external dependencies. C23.
 */

#include <stdbool.h>
#include <stddef.h>

#pragma region Hash codes

typedef unsigned long        SummaHashCodeMutable;
typedef SummaHashCodeMutable SummaHashCode;

SummaHashCode summa_hash(const void* value, const size_t size);

#pragma endregion Hash codes

#pragma region Hash sets

typedef struct summa_hash_set_t* SummaHashSet;

/* Callback for summa_hash_set_for_each; return false to stop iteration early. */
typedef bool (*SummaHashSetIterFn)(const void* element, size_t element_size, void* user_data);

/* Fixed-size element API (uses element_size passed at creation).
 * Passing element_size == 0 creates a variable-length set intended for the `_n` API. */
SummaHashSet summa_hash_set_make(void** values, size_t num_elements, size_t element_size);
SummaHashSet summa_hash_set_make_empty(size_t element_size);
SummaHashSet summa_hash_set_make_with_capacity(size_t element_size, size_t initial_capacity);
size_t       summa_hash_set_length(const SummaHashSet set);
bool         summa_hash_set_contains(SummaHashSet set, const void* element);
bool         summa_hash_set_add(SummaHashSet set, const void* element);
bool         summa_hash_set_remove(SummaHashSet set, const void* element);

/* Variable-length element API (explicit byte length per call). */
bool summa_hash_set_contains_n(SummaHashSet set, const void* element, size_t element_size);
bool summa_hash_set_add_n(SummaHashSet set, const void* element, size_t element_size);
bool summa_hash_set_remove_n(SummaHashSet set, const void* element, size_t element_size);

void summa_hash_set_clear(SummaHashSet set);
void summa_hash_set_copy(SummaHashSet dest, SummaHashSet src);
void summa_hash_set_free(SummaHashSet set);
void summa_hash_set_for_each(const SummaHashSet set, SummaHashSetIterFn fn, void* user_data);

#pragma endregion Hash sets

#endif /* SUMMA_HASH_SET_H */

#ifdef SUMMA_HASH_SET_IMPLEMENTATION
#ifndef SUMMA_HASH_SET_IMPLEMENTATION_ONCE
#define SUMMA_HASH_SET_IMPLEMENTATION_ONCE

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#pragma region Hash codes

// Reference: https://www.cse.yorku.ca/~oz/hash.html

#define _SUMMA_HASH_MAGIC 5381

#define _SUMMA_HASH_IMPL(hash, c) (hash) = (((hash) << 5) + (hash)) + (c) /* hash * 33 + c */

SummaHashCode summa_hash(const void* value, const size_t size) {
    SummaHashCodeMutable hash = _SUMMA_HASH_MAGIC;

    for (size_t i = 0; i < size; i++) {
        int c = ((const char*)value)[i];
        _SUMMA_HASH_IMPL(hash, c);
    }

    return hash;
}

#pragma endregion Hash codes

#pragma region Hash sets

#define SUMMA_HASH_SET_DEFAULT_CAPACITY 16u
#define SUMMA_HASH_SET_INLINE_KEY_MAX 16u

enum {
    SUMMA_HASH_SET_SLOT_EMPTY     = 0,
    SUMMA_HASH_SET_SLOT_OCCUPIED  = 1,
    SUMMA_HASH_SET_SLOT_TOMBSTONE = 2,
};

typedef struct {
    SummaHashCode hash;
    size_t        key_size;
    uint8_t*      heap_key;
    uint8_t       inline_key[SUMMA_HASH_SET_INLINE_KEY_MAX];
    uint8_t       state;
} summa_hash_set_slot_t;

struct summa_hash_set_t {
    summa_hash_set_slot_t* slots;
    size_t                 capacity;
    size_t                 length;
    size_t                 tombstones;
    size_t                 element_size;
};

static const uint8_t* summa_hash_set_slot_key(const summa_hash_set_slot_t* slot) {
    return slot->key_size <= SUMMA_HASH_SET_INLINE_KEY_MAX ? slot->inline_key : slot->heap_key;
}

static size_t summa_hash_set_max_load(size_t capacity) {
    return (capacity / 10u) * 7u + ((capacity % 10u) * 7u) / 10u;
}

static size_t summa_hash_set_capacity_for(size_t min_entries) {
    size_t cap = SUMMA_HASH_SET_DEFAULT_CAPACITY;
    while (cap <= SIZE_MAX / 2u && min_entries > summa_hash_set_max_load(cap)) {
        cap *= 2u;
    }
    return cap;
}

static bool
summa_hash_set_slot_matches(const summa_hash_set_slot_t* slot, SummaHashCode hash, const void* key, size_t key_size) {
    if (slot->hash != hash || slot->key_size != key_size) {
        return false;
    }
    if (key_size == 0u) {
        return true;
    }
    return memcmp(summa_hash_set_slot_key(slot), key, key_size) == 0;
}

static bool summa_hash_set_find_slot(
    const SummaHashSet set, SummaHashCode hash, const void* key, size_t key_size, size_t* out_idx) {
    const size_t mask            = set->capacity - 1u;
    size_t       idx             = (size_t)hash & mask;
    bool         found_tombstone = false;
    size_t       first_tombstone = 0u;

    for (size_t step = 0; step < set->capacity; step++) {
        const summa_hash_set_slot_t* slot = &set->slots[idx];
        if (slot->state == SUMMA_HASH_SET_SLOT_EMPTY) {
            if (out_idx != nullptr) {
                *out_idx = found_tombstone ? first_tombstone : idx;
            }
            return false;
        }
        if (slot->state == SUMMA_HASH_SET_SLOT_TOMBSTONE) {
            if (!found_tombstone) {
                found_tombstone = true;
                first_tombstone = idx;
            }
        } else if (summa_hash_set_slot_matches(slot, hash, key, key_size)) {
            if (out_idx != nullptr) {
                *out_idx = idx;
            }
            return true;
        }
        idx = (idx + 1u) & mask;
    }

    if (out_idx != nullptr && found_tombstone) {
        *out_idx = first_tombstone;
    }
    return false;
}

static void summa_hash_set_rehash(SummaHashSet set, size_t new_capacity) {
    summa_hash_set_slot_t* new_slots = calloc(new_capacity, sizeof(summa_hash_set_slot_t));
    const size_t           mask      = new_capacity - 1u;

    for (size_t i = 0; i < set->capacity; i++) {
        summa_hash_set_slot_t* old_slot = &set->slots[i];
        if (old_slot->state != SUMMA_HASH_SET_SLOT_OCCUPIED) {
            continue;
        }
        size_t idx = (size_t)old_slot->hash & mask;
        while (new_slots[idx].state == SUMMA_HASH_SET_SLOT_OCCUPIED) {
            idx = (idx + 1u) & mask;
        }
        new_slots[idx] = *old_slot;
    }

    free(set->slots);
    set->slots      = new_slots;
    set->capacity   = new_capacity;
    set->tombstones = 0u;
}

static void summa_hash_set_ensure_capacity(SummaHashSet set) {
    if (set->length + set->tombstones + 1u <= summa_hash_set_max_load(set->capacity)) {
        return;
    }
    /* Purge tombstones in place when live occupancy is low, preventing
     * delete-heavy churn from growing memory unboundedly. */
    if ((set->length + 1u) * 2u <= set->capacity) {
        summa_hash_set_rehash(set, set->capacity);
    } else {
        summa_hash_set_rehash(set, set->capacity * 2u);
    }
}

SummaHashSet summa_hash_set_make_with_capacity(size_t element_size, size_t initial_capacity) {
    const size_t capacity = summa_hash_set_capacity_for(initial_capacity);
    SummaHashSet set      = malloc(sizeof(struct summa_hash_set_t));
    set->slots            = calloc(capacity, sizeof(summa_hash_set_slot_t));
    set->capacity         = capacity;
    set->length           = 0u;
    set->tombstones       = 0u;
    set->element_size     = element_size;
    return set;
}

SummaHashSet summa_hash_set_make_empty(size_t element_size) {
    return summa_hash_set_make_with_capacity(element_size, 0u);
}

SummaHashSet summa_hash_set_make(void** elements, size_t num_elements, size_t element_size) {
    SummaHashSet set = summa_hash_set_make_with_capacity(element_size, num_elements);
    for (size_t i = 0; i < num_elements; i++) {
        summa_hash_set_add(set, elements[i]);
    }
    return set;
}

size_t summa_hash_set_length(const SummaHashSet set) {
    return set != nullptr ? set->length : 0u;
}

bool summa_hash_set_contains_n(SummaHashSet set, const void* element, size_t element_size) {
    const SummaHashCode hash = summa_hash(element, element_size);
    return summa_hash_set_find_slot(set, hash, element, element_size, nullptr);
}

bool summa_hash_set_contains(SummaHashSet set, const void* element) {
    return summa_hash_set_contains_n(set, element, set->element_size);
}

bool summa_hash_set_add_n(SummaHashSet set, const void* element, size_t element_size) {
    summa_hash_set_ensure_capacity(set);

    const SummaHashCode hash     = summa_hash(element, element_size);
    size_t              slot_idx = 0u;
    if (summa_hash_set_find_slot(set, hash, element, element_size, &slot_idx)) {
        return false;
    }

    summa_hash_set_slot_t* slot = &set->slots[slot_idx];
    if (slot->state == SUMMA_HASH_SET_SLOT_TOMBSTONE) {
        set->tombstones--;
    }

    slot->hash     = hash;
    slot->key_size = element_size;
    if (element_size <= SUMMA_HASH_SET_INLINE_KEY_MAX) {
        slot->heap_key = nullptr;
        if (element_size > 0u) {
            memcpy(slot->inline_key, element, element_size);
        }
    } else {
        slot->heap_key = malloc(element_size);
        memcpy(slot->heap_key, element, element_size);
    }
    slot->state = SUMMA_HASH_SET_SLOT_OCCUPIED;
    set->length++;
    return true;
}

bool summa_hash_set_add(SummaHashSet set, const void* element) {
    return summa_hash_set_add_n(set, element, set->element_size);
}

bool summa_hash_set_remove_n(SummaHashSet set, const void* element, size_t element_size) {
    const SummaHashCode hash     = summa_hash(element, element_size);
    size_t              slot_idx = 0u;
    if (!summa_hash_set_find_slot(set, hash, element, element_size, &slot_idx)) {
        return false;
    }

    summa_hash_set_slot_t* slot = &set->slots[slot_idx];
    if (slot->heap_key != nullptr) {
        free(slot->heap_key);
        slot->heap_key = nullptr;
    }
    slot->key_size = 0u;
    slot->hash     = 0u;
    slot->state    = SUMMA_HASH_SET_SLOT_TOMBSTONE;
    set->length--;
    set->tombstones++;
    return true;
}

bool summa_hash_set_remove(SummaHashSet set, const void* element) {
    return summa_hash_set_remove_n(set, element, set->element_size);
}

void summa_hash_set_clear(SummaHashSet set) {
    for (size_t i = 0; i < set->capacity; i++) {
        summa_hash_set_slot_t* slot = &set->slots[i];
        if (slot->state == SUMMA_HASH_SET_SLOT_OCCUPIED && slot->heap_key != nullptr) {
            free(slot->heap_key);
        }
        slot->heap_key = nullptr;
        slot->key_size = 0u;
        slot->hash     = 0u;
        slot->state    = SUMMA_HASH_SET_SLOT_EMPTY;
    }
    set->length     = 0u;
    set->tombstones = 0u;
}

void summa_hash_set_copy(SummaHashSet dest, SummaHashSet src) {
    if (dest == src) {
        return;
    }
    summa_hash_set_clear(dest);
    dest->element_size = src->element_size;

    const size_t needed = summa_hash_set_capacity_for(src->length);
    if (dest->capacity < needed) {
        free(dest->slots);
        dest->slots    = calloc(needed, sizeof(summa_hash_set_slot_t));
        dest->capacity = needed;
    }

    for (size_t i = 0; i < src->capacity; i++) {
        const summa_hash_set_slot_t* slot = &src->slots[i];
        if (slot->state == SUMMA_HASH_SET_SLOT_OCCUPIED) {
            summa_hash_set_add_n(dest, summa_hash_set_slot_key(slot), slot->key_size);
        }
    }
}

void summa_hash_set_free(SummaHashSet set) {
    if (set == nullptr) {
        return;
    }
    summa_hash_set_clear(set);
    free(set->slots);
    set->slots = nullptr;
    free(set);
}

void summa_hash_set_for_each(const SummaHashSet set, SummaHashSetIterFn fn, void* user_data) {
    if (set == nullptr || fn == nullptr) {
        return;
    }
    for (size_t i = 0; i < set->capacity; i++) {
        const summa_hash_set_slot_t* slot = &set->slots[i];
        if (slot->state == SUMMA_HASH_SET_SLOT_OCCUPIED) {
            if (!fn(summa_hash_set_slot_key(slot), slot->key_size, user_data)) {
                return;
            }
        }
    }
}

#pragma endregion Hash sets

#endif /* SUMMA_HASH_SET_IMPLEMENTATION_ONCE */
#endif /* SUMMA_HASH_SET_IMPLEMENTATION */
