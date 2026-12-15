#ifndef SUMMA_HASH_MAP_H
#define SUMMA_HASH_MAP_H

/*
 * summa/hash_map/hash_map.h — open-addressing hash map with byte-verified keys
 * No external dependencies. C23.
 */

#include <stdbool.h>
#include <stddef.h>
#include <summa/hash_set/hash_set.h>

#pragma region Hash maps

typedef struct summa_hash_map_t* SummaHashMap;

/* Callback for summa_hash_map_for_each; return false to stop iteration early. */
typedef bool (*SummaHashMapIterFn)(const void* key, size_t key_size, void* value, void* user_data);

/* Fixed-size key API (uses key_size passed at creation).
 * Passing key_size == 0 creates a variable-length map intended for the `_n` API. */
SummaHashMap summa_hash_map_make_empty(size_t key_size);
SummaHashMap summa_hash_map_make_with_capacity(size_t key_size, size_t initial_capacity);
size_t       summa_hash_map_length(const SummaHashMap map);
bool         summa_hash_map_contains(SummaHashMap map, const void* key);
bool         summa_hash_map_get(SummaHashMap map, const void* key, void** out_value);
bool         summa_hash_map_put(SummaHashMap map, const void* key, void* value);
bool         summa_hash_map_remove(SummaHashMap map, const void* key);

/* Variable-length key API (explicit byte length per call). */
bool summa_hash_map_contains_n(SummaHashMap map, const void* key, size_t key_size);
bool summa_hash_map_get_n(SummaHashMap map, const void* key, size_t key_size, void** out_value);
bool summa_hash_map_put_n(SummaHashMap map, const void* key, size_t key_size, void* value);
bool summa_hash_map_remove_n(SummaHashMap map, const void* key, size_t key_size);

void summa_hash_map_clear(SummaHashMap map);
void summa_hash_map_copy(SummaHashMap dest, SummaHashMap src);
void summa_hash_map_free(SummaHashMap map);
void summa_hash_map_for_each(const SummaHashMap map, SummaHashMapIterFn fn, void* user_data);

#pragma endregion Hash maps

#endif /* SUMMA_HASH_MAP_H */

#ifdef SUMMA_HASH_MAP_IMPLEMENTATION
#ifndef SUMMA_HASH_MAP_IMPLEMENTATION_ONCE
#define SUMMA_HASH_MAP_IMPLEMENTATION_ONCE

#define SUMMA_HASH_SET_IMPLEMENTATION
#include <summa/hash_set/hash_set.h>

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#pragma region Hash maps

#define SUMMA_HASH_MAP_DEFAULT_CAPACITY 16u
#define SUMMA_HASH_MAP_INLINE_KEY_MAX 16u

enum {
    SUMMA_HASH_MAP_SLOT_EMPTY     = 0,
    SUMMA_HASH_MAP_SLOT_OCCUPIED  = 1,
    SUMMA_HASH_MAP_SLOT_TOMBSTONE = 2,
};

typedef struct {
    SummaHashCode hash;
    size_t        key_size;
    void*         value;
    uint8_t*      heap_key;
    uint8_t       inline_key[SUMMA_HASH_MAP_INLINE_KEY_MAX];
    uint8_t       state;
} summa_hash_map_slot_t;

struct summa_hash_map_t {
    summa_hash_map_slot_t* slots;
    size_t                 capacity;
    size_t                 length;
    size_t                 tombstones;
    size_t                 key_size;
};

static const uint8_t* summa_hash_map_slot_key(const summa_hash_map_slot_t* slot) {
    return slot->key_size <= SUMMA_HASH_MAP_INLINE_KEY_MAX ? slot->inline_key : slot->heap_key;
}

static size_t summa_hash_map_max_load(size_t capacity) {
    return (capacity / 10u) * 7u + ((capacity % 10u) * 7u) / 10u;
}

static size_t summa_hash_map_capacity_for(size_t min_entries) {
    size_t cap = SUMMA_HASH_MAP_DEFAULT_CAPACITY;
    while (cap <= SIZE_MAX / 2u && min_entries > summa_hash_map_max_load(cap)) {
        cap *= 2u;
    }
    return cap;
}

static bool
summa_hash_map_slot_matches(const summa_hash_map_slot_t* slot, SummaHashCode hash, const void* key, size_t key_size) {
    if (slot->hash != hash || slot->key_size != key_size) {
        return false;
    }
    if (key_size == 0u) {
        return true;
    }
    return memcmp(summa_hash_map_slot_key(slot), key, key_size) == 0;
}

static bool summa_hash_map_find_slot(
    const SummaHashMap map, SummaHashCode hash, const void* key, size_t key_size, size_t* out_idx) {
    const size_t mask            = map->capacity - 1u;
    size_t       idx             = (size_t)hash & mask;
    bool         found_tombstone = false;
    size_t       first_tombstone = 0u;

    for (size_t step = 0; step < map->capacity; step++) {
        const summa_hash_map_slot_t* slot = &map->slots[idx];
        if (slot->state == SUMMA_HASH_MAP_SLOT_EMPTY) {
            if (out_idx != nullptr) {
                *out_idx = found_tombstone ? first_tombstone : idx;
            }
            return false;
        }
        if (slot->state == SUMMA_HASH_MAP_SLOT_TOMBSTONE) {
            if (!found_tombstone) {
                found_tombstone = true;
                first_tombstone = idx;
            }
        } else if (summa_hash_map_slot_matches(slot, hash, key, key_size)) {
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

static void summa_hash_map_rehash(SummaHashMap map, size_t new_capacity) {
    summa_hash_map_slot_t* new_slots = calloc(new_capacity, sizeof(summa_hash_map_slot_t));
    const size_t           mask      = new_capacity - 1u;

    for (size_t i = 0; i < map->capacity; i++) {
        summa_hash_map_slot_t* old_slot = &map->slots[i];
        if (old_slot->state != SUMMA_HASH_MAP_SLOT_OCCUPIED) {
            continue;
        }
        size_t idx = (size_t)old_slot->hash & mask;
        while (new_slots[idx].state == SUMMA_HASH_MAP_SLOT_OCCUPIED) {
            idx = (idx + 1u) & mask;
        }
        new_slots[idx] = *old_slot;
    }

    free(map->slots);
    map->slots      = new_slots;
    map->capacity   = new_capacity;
    map->tombstones = 0u;
}

static void summa_hash_map_ensure_capacity(SummaHashMap map) {
    if (map->length + map->tombstones + 1u <= summa_hash_map_max_load(map->capacity)) {
        return;
    }
    if ((map->length + 1u) * 2u <= map->capacity) {
        summa_hash_map_rehash(map, map->capacity);
    } else {
        summa_hash_map_rehash(map, map->capacity * 2u);
    }
}

SummaHashMap summa_hash_map_make_with_capacity(size_t key_size, size_t initial_capacity) {
    const size_t capacity = summa_hash_map_capacity_for(initial_capacity);
    SummaHashMap map      = malloc(sizeof(struct summa_hash_map_t));
    map->slots            = calloc(capacity, sizeof(summa_hash_map_slot_t));
    map->capacity         = capacity;
    map->length           = 0u;
    map->tombstones       = 0u;
    map->key_size         = key_size;
    return map;
}

SummaHashMap summa_hash_map_make_empty(size_t key_size) {
    return summa_hash_map_make_with_capacity(key_size, 0u);
}

size_t summa_hash_map_length(const SummaHashMap map) {
    return map != nullptr ? map->length : 0u;
}

bool summa_hash_map_contains_n(SummaHashMap map, const void* key, size_t key_size) {
    const SummaHashCode hash = summa_hash(key, key_size);
    return summa_hash_map_find_slot(map, hash, key, key_size, nullptr);
}

bool summa_hash_map_contains(SummaHashMap map, const void* key) {
    return summa_hash_map_contains_n(map, key, map->key_size);
}

bool summa_hash_map_get_n(SummaHashMap map, const void* key, size_t key_size, void** out_value) {
    const SummaHashCode hash     = summa_hash(key, key_size);
    size_t              slot_idx = 0u;
    if (!summa_hash_map_find_slot(map, hash, key, key_size, &slot_idx)) {
        return false;
    }
    if (out_value != nullptr) {
        *out_value = map->slots[slot_idx].value;
    }
    return true;
}

bool summa_hash_map_get(SummaHashMap map, const void* key, void** out_value) {
    return summa_hash_map_get_n(map, key, map->key_size, out_value);
}

bool summa_hash_map_put_n(SummaHashMap map, const void* key, size_t key_size, void* value) {
    summa_hash_map_ensure_capacity(map);

    const SummaHashCode hash     = summa_hash(key, key_size);
    size_t              slot_idx = 0u;
    if (summa_hash_map_find_slot(map, hash, key, key_size, &slot_idx)) {
        map->slots[slot_idx].value = value;
        return false;
    }

    summa_hash_map_slot_t* slot = &map->slots[slot_idx];
    if (slot->state == SUMMA_HASH_MAP_SLOT_TOMBSTONE) {
        map->tombstones--;
    }

    slot->hash     = hash;
    slot->key_size = key_size;
    slot->value    = value;
    if (key_size <= SUMMA_HASH_MAP_INLINE_KEY_MAX) {
        slot->heap_key = nullptr;
        if (key_size > 0u) {
            memcpy(slot->inline_key, key, key_size);
        }
    } else {
        slot->heap_key = malloc(key_size);
        memcpy(slot->heap_key, key, key_size);
    }
    slot->state = SUMMA_HASH_MAP_SLOT_OCCUPIED;
    map->length++;
    return true;
}

bool summa_hash_map_put(SummaHashMap map, const void* key, void* value) {
    return summa_hash_map_put_n(map, key, map->key_size, value);
}

bool summa_hash_map_remove_n(SummaHashMap map, const void* key, size_t key_size) {
    const SummaHashCode hash     = summa_hash(key, key_size);
    size_t              slot_idx = 0u;
    if (!summa_hash_map_find_slot(map, hash, key, key_size, &slot_idx)) {
        return false;
    }

    summa_hash_map_slot_t* slot = &map->slots[slot_idx];
    if (slot->heap_key != nullptr) {
        free(slot->heap_key);
        slot->heap_key = nullptr;
    }
    slot->key_size = 0u;
    slot->hash     = 0u;
    slot->value    = nullptr;
    slot->state    = SUMMA_HASH_MAP_SLOT_TOMBSTONE;
    map->length--;
    map->tombstones++;
    return true;
}

bool summa_hash_map_remove(SummaHashMap map, const void* key) {
    return summa_hash_map_remove_n(map, key, map->key_size);
}

void summa_hash_map_clear(SummaHashMap map) {
    for (size_t i = 0; i < map->capacity; i++) {
        summa_hash_map_slot_t* slot = &map->slots[i];
        if (slot->state == SUMMA_HASH_MAP_SLOT_OCCUPIED && slot->heap_key != nullptr) {
            free(slot->heap_key);
        }
        slot->heap_key = nullptr;
        slot->key_size = 0u;
        slot->hash     = 0u;
        slot->value    = nullptr;
        slot->state    = SUMMA_HASH_MAP_SLOT_EMPTY;
    }
    map->length     = 0u;
    map->tombstones = 0u;
}

void summa_hash_map_copy(SummaHashMap dest, SummaHashMap src) {
    if (dest == src) {
        return;
    }
    summa_hash_map_clear(dest);
    dest->key_size = src->key_size;

    const size_t needed = summa_hash_map_capacity_for(src->length);
    if (dest->capacity < needed) {
        free(dest->slots);
        dest->slots    = calloc(needed, sizeof(summa_hash_map_slot_t));
        dest->capacity = needed;
    }

    for (size_t i = 0; i < src->capacity; i++) {
        const summa_hash_map_slot_t* slot = &src->slots[i];
        if (slot->state == SUMMA_HASH_MAP_SLOT_OCCUPIED) {
            summa_hash_map_put_n(dest, summa_hash_map_slot_key(slot), slot->key_size, slot->value);
        }
    }
}

void summa_hash_map_free(SummaHashMap map) {
    if (map == nullptr) {
        return;
    }
    summa_hash_map_clear(map);
    free(map->slots);
    map->slots = nullptr;
    free(map);
}

void summa_hash_map_for_each(const SummaHashMap map, SummaHashMapIterFn fn, void* user_data) {
    if (map == nullptr || fn == nullptr) {
        return;
    }
    for (size_t i = 0; i < map->capacity; i++) {
        const summa_hash_map_slot_t* slot = &map->slots[i];
        if (slot->state == SUMMA_HASH_MAP_SLOT_OCCUPIED) {
            if (!fn(summa_hash_map_slot_key(slot), slot->key_size, slot->value, user_data)) {
                return;
            }
        }
    }
}

#pragma endregion Hash maps

#endif /* SUMMA_HASH_MAP_IMPLEMENTATION_ONCE */
#endif /* SUMMA_HASH_MAP_IMPLEMENTATION */
