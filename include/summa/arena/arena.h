#ifndef SUMMA_ARENA_H
#define SUMMA_ARENA_H

/*
 * summa/arena/arena.h — chained bump/arena allocator, scratch checkpoints, and O(1) fixed-size pool
 * No external dependencies. C23.
 */

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ── Constants ──────────────────────────────────────────────────────────── */

#ifndef SUMMA_ARENA_DEFAULT_BLOCK_SIZE
#define SUMMA_ARENA_DEFAULT_BLOCK_SIZE ((size_t)65536u)
#endif

#ifndef SUMMA_ARENA_MAX_GROWTH_BLOCK_SIZE
#define SUMMA_ARENA_MAX_GROWTH_BLOCK_SIZE ((size_t)4u * 1024u * 1024u)
#endif

#ifndef SUMMA_POOL_DEFAULT_SLAB_COUNT
#define SUMMA_POOL_DEFAULT_SLAB_COUNT ((size_t)64u)
#endif

/* ── Types ──────────────────────────────────────────────────────────────── */

typedef struct SummaArenaBlock SummaArenaBlock;

typedef struct SummaArena {
    SummaArenaBlock* first;
    SummaArenaBlock* current;
    SummaArenaBlock* tail;
    SummaArenaBlock* oversized;
    size_t           default_block_size;
    size_t           block_count;
    size_t           capacity_bytes;
    size_t           used_bytes;
} SummaArena;

typedef struct SummaArenaMark {
    SummaArenaBlock* block;
    size_t           offset;
    SummaArenaBlock* oversized_head;
} SummaArenaMark;

typedef struct SummaPoolSlab SummaPoolSlab;

typedef struct SummaPool {
    SummaPoolSlab* first_slab;
    SummaPoolSlab* current_slab;
    SummaPoolSlab* tail_slab;
    void*          free_head;
    size_t         elem_size;
    size_t         slot_align;
    size_t         slot_stride;
    size_t         slab_count;
    size_t         active_count;
    size_t         capacity_count;
} SummaPool;

/* ── Arena API ──────────────────────────────────────────────────────────── */

/* Initializes a caller-owned arena without allocating a backing block until the
 * first allocation. Passing 0 uses SUMMA_ARENA_DEFAULT_BLOCK_SIZE. */
bool        summa_arena_init(SummaArena* arena, size_t default_block_size);
void        summa_arena_dispose(SummaArena* arena);
SummaArena* summa_arena_create(size_t default_block_size);
void        summa_arena_free(SummaArena* arena);

void* summa_arena_alloc_aligned(SummaArena* arena, size_t size, size_t align);
void* summa_arena_alloc(SummaArena* arena, size_t size);
void* summa_arena_calloc(SummaArena* arena, size_t count, size_t elem_size);
void* summa_arena_push_array(SummaArena* arena, size_t count, size_t elem_size);
void* summa_arena_memdup(SummaArena* arena, const void* src, size_t size);
char* summa_arena_strdup(SummaArena* arena, const char* str);
char* summa_arena_strndup(SummaArena* arena, const char* str, size_t max_len);
char* summa_arena_vsprintf(SummaArena* arena, const char* fmt, va_list args);
char* summa_arena_sprintf(SummaArena* arena, const char* fmt, ...);

/* Scratch checkpoints and reuse. `reset` rewinds to the first block while
 * retaining normal blocks so subsequent frames avoid malloc/free overhead. */
SummaArenaMark summa_arena_mark(const SummaArena* arena);
void           summa_arena_rewind(SummaArena* arena, SummaArenaMark mark);
void           summa_arena_reset(SummaArena* arena);
void           summa_arena_reset_and_trim(SummaArena* arena);

size_t summa_arena_used_bytes(const SummaArena* arena);
size_t summa_arena_capacity_bytes(const SummaArena* arena);
size_t summa_arena_block_count(const SummaArena* arena);

/* ── Pool API ───────────────────────────────────────────────────────────── */

/* Creates an O(1) fixed-size slot pool over growing slabs. Passing 0 for
 * elem_align uses alignof(max_align_t); passing 0 for slab_count uses
 * SUMMA_POOL_DEFAULT_SLAB_COUNT. */
SummaPool* summa_pool_create(size_t elem_size, size_t elem_align, size_t slab_count);
void       summa_pool_free(SummaPool* pool);
void*      summa_pool_alloc(SummaPool* pool);
void       summa_pool_release(SummaPool* pool, void* ptr);
void       summa_pool_reset(SummaPool* pool);
size_t     summa_pool_active_count(const SummaPool* pool);
size_t     summa_pool_capacity_count(const SummaPool* pool);

#endif /* SUMMA_ARENA_H */

/* ── Implementation ─────────────────────────────────────────────────────── */

#ifdef SUMMA_ARENA_IMPLEMENTATION
#ifndef SUMMA_ARENA_IMPLEMENTATION_ONCE
#define SUMMA_ARENA_IMPLEMENTATION_ONCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct SummaArenaBlock {
    SummaArenaBlock* next;
    uint8_t*         data;
    size_t           capacity;
    size_t           used;
};

struct SummaPoolSlab {
    SummaPoolSlab* next;
    uint8_t*       base;
    size_t         slot_count;
    size_t         bump_index;
};

/* ── Checked Math Helpers ───────────────────────────────────────────────── */

static bool summa_arena_is_power_of_two(size_t value) {
    return value != 0u && (value & (value - 1u)) == 0u;
}

static bool summa_arena_checked_add(size_t a, size_t b, size_t* out) {
    if (a > SIZE_MAX - b) {
        return false;
    }
    *out = a + b;
    return true;
}

static bool summa_arena_checked_mul(size_t a, size_t b, size_t* out) {
    if (a != 0u && b > SIZE_MAX / a) {
        return false;
    }
    *out = a * b;
    return true;
}

static bool summa_arena_align_up_size(size_t value, size_t align, size_t* out) {
    if (!summa_arena_is_power_of_two(align)) {
        return false;
    }
    const size_t mask = align - 1u;
    if (value > SIZE_MAX - mask) {
        return false;
    }
    *out = (value + mask) & ~mask;
    return true;
}

static size_t summa_arena_block_header_size(void) {
    size_t size = 0u;
    if (!summa_arena_align_up_size(sizeof(SummaArenaBlock), alignof(max_align_t), &size)) {
        return SIZE_MAX;
    }
    return size;
}

static size_t summa_arena_max_block_capacity(void) {
    const size_t header = summa_arena_block_header_size();
    if (header >= (size_t)PTRDIFF_MAX) {
        return 0u;
    }
    return (size_t)PTRDIFF_MAX - header;
}

/* ── Arena Internals ────────────────────────────────────────────────────── */

static SummaArenaBlock* summa_arena_block_create(size_t capacity) {
    const size_t header_size = summa_arena_block_header_size();
    if (capacity == 0u || capacity > summa_arena_max_block_capacity()) {
        return nullptr;
    }
    const size_t total = header_size + capacity;
    uint8_t*     raw   = (uint8_t*)malloc(total);
    if (raw == nullptr) {
        return nullptr;
    }
    SummaArenaBlock* block = (SummaArenaBlock*)raw;
    *block                 = (SummaArenaBlock){
        .next     = nullptr,
        .data     = raw + header_size,
        .capacity = capacity,
        .used     = 0u,
    };
    return block;
}

static void summa_arena_free_block_list(SummaArenaBlock* head) {
    while (head != nullptr) {
        SummaArenaBlock* next = head->next;
        free(head);
        head = next;
    }
}

static bool
summa_arena_block_try_alloc(SummaArenaBlock* block, size_t size, size_t align, void** out_ptr, size_t* out_consumed) {
    const uintptr_t base    = (uintptr_t)block->data;
    const uintptr_t current = base + block->used;
    const size_t    mask    = align - 1u;
    const size_t    rem     = (size_t)(current & (uintptr_t)mask);
    const size_t    pad     = (rem == 0u) ? 0u : (align - rem);
    const size_t    avail   = block->capacity - block->used;

    if (pad > avail || size > avail - pad) {
        return false;
    }

    const size_t offset   = block->used + pad;
    const size_t consumed = pad + size;
    block->used += consumed;
    *out_ptr      = block->data + offset;
    *out_consumed = consumed;
    return true;
}

static size_t summa_arena_next_block_capacity(const SummaArena* arena) {
    if (arena->tail == nullptr) {
        return arena->default_block_size;
    }
    const size_t max_cap    = summa_arena_max_block_capacity();
    size_t       growth_cap = (arena->default_block_size > SUMMA_ARENA_MAX_GROWTH_BLOCK_SIZE)
                                  ? arena->default_block_size
                                  : SUMMA_ARENA_MAX_GROWTH_BLOCK_SIZE;
    if (growth_cap > max_cap) {
        growth_cap = max_cap;
    }
    const size_t cur = arena->tail->capacity;
    if (cur >= growth_cap) {
        return cur;
    }
    return (cur > growth_cap / 2u) ? growth_cap : (cur * 2u);
}

/* ── Arena Lifecycle ────────────────────────────────────────────────────── */

bool summa_arena_init(SummaArena* arena, size_t default_block_size) {
    if (arena == nullptr) {
        return false;
    }
    const size_t block_size = (default_block_size == 0u) ? SUMMA_ARENA_DEFAULT_BLOCK_SIZE : default_block_size;
    if (block_size > summa_arena_max_block_capacity()) {
        return false;
    }
    *arena = (SummaArena){
        .default_block_size = block_size,
    };
    return true;
}

void summa_arena_dispose(SummaArena* arena) {
    if (arena == nullptr) {
        return;
    }
    summa_arena_free_block_list(arena->first);
    summa_arena_free_block_list(arena->oversized);
    *arena = (SummaArena){};
}

SummaArena* summa_arena_create(size_t default_block_size) {
    SummaArena* arena = (SummaArena*)malloc(sizeof(SummaArena));
    if (arena == nullptr) {
        return nullptr;
    }
    if (!summa_arena_init(arena, default_block_size)) {
        free(arena);
        return nullptr;
    }
    return arena;
}

void summa_arena_free(SummaArena* arena) {
    if (arena == nullptr) {
        return;
    }
    summa_arena_dispose(arena);
    free(arena);
}

/* ── Arena Allocations ──────────────────────────────────────────────────── */

void* summa_arena_alloc_aligned(SummaArena* arena, size_t size, size_t align) {
    if (arena == nullptr || !summa_arena_is_power_of_two(align)) {
        return nullptr;
    }

    size_t needed = size;
    if (align > alignof(max_align_t)) {
        if (!summa_arena_checked_add(size, align - 1u, &needed)) {
            return nullptr;
        }
    }
    if (needed > summa_arena_max_block_capacity()) {
        return nullptr;
    }

    void*  ptr      = nullptr;
    size_t consumed = 0u;

    /* Route oversized requests to dedicated blocks so active normal blocks stay
     * available for subsequent small allocations. */
    if (needed > arena->default_block_size) {
        SummaArenaBlock* block = summa_arena_block_create(needed);
        if (block == nullptr) {
            return nullptr;
        }
        if (!summa_arena_block_try_alloc(block, size, align, &ptr, &consumed)) {
            free(block);
            return nullptr;
        }
        block->next      = arena->oversized;
        arena->oversized = block;
        arena->block_count++;
        arena->capacity_bytes += block->capacity;
        arena->used_bytes += consumed;
        return ptr;
    }

    SummaArenaBlock* cursor = arena->current;
    while (cursor != nullptr) {
        if (summa_arena_block_try_alloc(cursor, size, align, &ptr, &consumed)) {
            arena->current = cursor;
            arena->used_bytes += consumed;
            return ptr;
        }
        cursor = cursor->next;
    }

    const size_t     next_cap  = summa_arena_next_block_capacity(arena);
    SummaArenaBlock* new_block = summa_arena_block_create(next_cap);
    if (new_block == nullptr) {
        return nullptr;
    }
    if (!summa_arena_block_try_alloc(new_block, size, align, &ptr, &consumed)) {
        free(new_block);
        return nullptr;
    }

    if (arena->first == nullptr) {
        arena->first = new_block;
    } else {
        arena->tail->next = new_block;
    }
    arena->tail    = new_block;
    arena->current = new_block;
    arena->block_count++;
    arena->capacity_bytes += new_block->capacity;
    arena->used_bytes += consumed;
    return ptr;
}

void* summa_arena_alloc(SummaArena* arena, size_t size) {
    return summa_arena_alloc_aligned(arena, size, alignof(max_align_t));
}

void* summa_arena_calloc(SummaArena* arena, size_t count, size_t elem_size) {
    size_t total = 0u;
    if (!summa_arena_checked_mul(count, elem_size, &total)) {
        return nullptr;
    }
    void* ptr = summa_arena_alloc(arena, total);
    if (ptr != nullptr && total > 0u) {
        memset(ptr, 0, total);
    }
    return ptr;
}

void* summa_arena_push_array(SummaArena* arena, size_t count, size_t elem_size) {
    size_t total = 0u;
    if (!summa_arena_checked_mul(count, elem_size, &total)) {
        return nullptr;
    }
    return summa_arena_alloc(arena, total);
}

void* summa_arena_memdup(SummaArena* arena, const void* src, size_t size) {
    if (arena == nullptr || (src == nullptr && size > 0u)) {
        return nullptr;
    }
    void* dst = summa_arena_alloc(arena, size);
    if (dst != nullptr && size > 0u) {
        memcpy(dst, src, size);
    }
    return dst;
}

char* summa_arena_strdup(SummaArena* arena, const char* str) {
    if (arena == nullptr || str == nullptr) {
        return nullptr;
    }
    const size_t len        = strlen(str);
    size_t       alloc_size = 0u;
    if (!summa_arena_checked_add(len, 1u, &alloc_size)) {
        return nullptr;
    }
    char* out = (char*)summa_arena_alloc_aligned(arena, alloc_size, 1u);
    if (out != nullptr) {
        memcpy(out, str, alloc_size);
    }
    return out;
}

char* summa_arena_strndup(SummaArena* arena, const char* str, size_t max_len) {
    if (arena == nullptr || str == nullptr) {
        return nullptr;
    }
    size_t len = 0u;
    if (max_len > 0u) {
        const char* nul = (const char*)memchr(str, '\0', max_len);
        len             = (nul != nullptr) ? (size_t)(nul - str) : max_len;
    }
    size_t alloc_size = 0u;
    if (!summa_arena_checked_add(len, 1u, &alloc_size)) {
        return nullptr;
    }
    char* out = (char*)summa_arena_alloc_aligned(arena, alloc_size, 1u);
    if (out != nullptr) {
        if (len > 0u) {
            memcpy(out, str, len);
        }
        out[len] = '\0';
    }
    return out;
}

char* summa_arena_vsprintf(SummaArena* arena, const char* fmt, va_list args) {
    if (arena == nullptr || fmt == nullptr) {
        return nullptr;
    }
    va_list copy;
    va_copy(copy, args);
    const int needed = vsnprintf(nullptr, 0u, fmt, copy);
    va_end(copy);
    if (needed < 0) {
        return nullptr;
    }

    size_t alloc_size = 0u;
    if (!summa_arena_checked_add((size_t)needed, 1u, &alloc_size)) {
        return nullptr;
    }

    const SummaArenaMark mark = summa_arena_mark(arena);
    char* const          out  = (char*)summa_arena_alloc_aligned(arena, alloc_size, 1u);
    if (out == nullptr) {
        return nullptr;
    }

    const int written = vsnprintf(out, alloc_size, fmt, args);
    if (written < 0) {
        summa_arena_rewind(arena, mark);
        return nullptr;
    }
    return out;
}

char* summa_arena_sprintf(SummaArena* arena, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    char* out = summa_arena_vsprintf(arena, fmt, args);
    va_end(args);
    return out;
}

/* ── Checkpoints, Reset & Telemetry ─────────────────────────────────────── */

SummaArenaMark summa_arena_mark(const SummaArena* arena) {
    if (arena == nullptr) {
        return (SummaArenaMark){};
    }
    return (SummaArenaMark){
        .block          = arena->current,
        .offset         = (arena->current != nullptr) ? arena->current->used : 0u,
        .oversized_head = arena->oversized,
    };
}

void summa_arena_rewind(SummaArena* arena, SummaArenaMark mark) {
    if (arena == nullptr) {
        return;
    }

    if (mark.block == nullptr) {
        if (mark.offset != 0u) {
            return;
        }
    } else {
        bool found_block = false;
        for (const SummaArenaBlock* b = arena->first; b != nullptr; b = b->next) {
            if (b == mark.block) {
                found_block = (mark.offset <= b->used);
                break;
            }
            if (b == arena->current) {
                break;
            }
        }
        if (!found_block) {
            return;
        }
    }

    if (mark.oversized_head != nullptr) {
        bool found_oversized = false;
        for (const SummaArenaBlock* b = arena->oversized; b != nullptr; b = b->next) {
            if (b == mark.oversized_head) {
                found_oversized = true;
                break;
            }
        }
        if (!found_oversized) {
            return;
        }
    }

    while (arena->oversized != mark.oversized_head) {
        SummaArenaBlock* block = arena->oversized;
        arena->oversized       = block->next;
        arena->used_bytes -= block->used;
        arena->capacity_bytes -= block->capacity;
        arena->block_count--;
        free(block);
    }

    if (mark.block == nullptr) {
        for (SummaArenaBlock* b = arena->first; b != nullptr; b = b->next) {
            arena->used_bytes -= b->used;
            b->used = 0u;
        }
        arena->current = arena->first;
        return;
    }

    arena->used_bytes -= (mark.block->used - mark.offset);
    mark.block->used = mark.offset;
    for (SummaArenaBlock* b = mark.block->next; b != nullptr; b = b->next) {
        arena->used_bytes -= b->used;
        b->used = 0u;
    }
    arena->current = mark.block;
}

void summa_arena_reset(SummaArena* arena) {
    if (arena == nullptr) {
        return;
    }
    while (arena->oversized != nullptr) {
        SummaArenaBlock* block = arena->oversized;
        arena->oversized       = block->next;
        arena->capacity_bytes -= block->capacity;
        arena->block_count--;
        free(block);
    }
    for (SummaArenaBlock* b = arena->first; b != nullptr; b = b->next) {
        b->used = 0u;
    }
    arena->current    = arena->first;
    arena->used_bytes = 0u;
}

void summa_arena_reset_and_trim(SummaArena* arena) {
    if (arena == nullptr) {
        return;
    }
    summa_arena_free_block_list(arena->oversized);
    arena->oversized = nullptr;

    if (arena->first != nullptr) {
        summa_arena_free_block_list(arena->first->next);
        arena->first->next    = nullptr;
        arena->first->used    = 0u;
        arena->current        = arena->first;
        arena->tail           = arena->first;
        arena->block_count    = 1u;
        arena->capacity_bytes = arena->first->capacity;
        arena->used_bytes     = 0u;
    } else {
        arena->current        = nullptr;
        arena->tail           = nullptr;
        arena->block_count    = 0u;
        arena->capacity_bytes = 0u;
        arena->used_bytes     = 0u;
    }
}

size_t summa_arena_used_bytes(const SummaArena* arena) {
    return arena != nullptr ? arena->used_bytes : 0u;
}

size_t summa_arena_capacity_bytes(const SummaArena* arena) {
    return arena != nullptr ? arena->capacity_bytes : 0u;
}

size_t summa_arena_block_count(const SummaArena* arena) {
    return arena != nullptr ? arena->block_count : 0u;
}

/* ── Pool Internals & API ───────────────────────────────────────────────── */

static bool summa_pool_calc_slab_total(size_t slot_align, size_t slot_stride, size_t slot_count, size_t* out_total) {
    size_t header_size = 0u;
    if (!summa_arena_align_up_size(sizeof(SummaPoolSlab), alignof(max_align_t), &header_size)) {
        return false;
    }
    const size_t align_slack   = (slot_align > alignof(max_align_t)) ? (slot_align - 1u) : 0u;
    size_t       payload_bytes = 0u;
    size_t       prefix        = 0u;
    size_t       total         = 0u;
    if (!summa_arena_checked_mul(slot_stride, slot_count, &payload_bytes) ||
        !summa_arena_checked_add(header_size, align_slack, &prefix) ||
        !summa_arena_checked_add(prefix, payload_bytes, &total) || total > (size_t)PTRDIFF_MAX) {
        return false;
    }
    *out_total = total;
    return true;
}

static SummaPoolSlab* summa_pool_slab_create(size_t slot_align, size_t slot_stride, size_t slot_count) {
    size_t header_size = 0u;
    size_t total       = 0u;
    if (!summa_arena_align_up_size(sizeof(SummaPoolSlab), alignof(max_align_t), &header_size) ||
        !summa_pool_calc_slab_total(slot_align, slot_stride, slot_count, &total)) {
        return nullptr;
    }

    uint8_t* raw = (uint8_t*)malloc(total);
    if (raw == nullptr) {
        return nullptr;
    }

    const uintptr_t unaligned = (uintptr_t)(raw + header_size);
    const size_t    mask      = slot_align - 1u;
    const size_t    rem       = (size_t)(unaligned & (uintptr_t)mask);
    const size_t    pad       = (rem == 0u) ? 0u : (slot_align - rem);

    SummaPoolSlab* slab = (SummaPoolSlab*)raw;
    *slab               = (SummaPoolSlab){
        .next       = nullptr,
        .base       = raw + header_size + pad,
        .slot_count = slot_count,
        .bump_index = 0u,
    };
    return slab;
}

SummaPool* summa_pool_create(size_t elem_size, size_t elem_align, size_t slab_count) {
    if (elem_size == 0u) {
        return nullptr;
    }
    const size_t req_align = (elem_align == 0u) ? alignof(max_align_t) : elem_align;
    if (!summa_arena_is_power_of_two(req_align)) {
        return nullptr;
    }

    const size_t count      = (slab_count == 0u) ? SUMMA_POOL_DEFAULT_SLAB_COUNT : slab_count;
    const size_t slot_align = (req_align < alignof(void*)) ? alignof(void*) : req_align;
    const size_t min_size   = (elem_size < sizeof(void*)) ? sizeof(void*) : elem_size;

    size_t slot_stride = 0u;
    size_t slab_total  = 0u;
    if (!summa_arena_align_up_size(min_size, slot_align, &slot_stride) ||
        !summa_pool_calc_slab_total(slot_align, slot_stride, count, &slab_total)) {
        return nullptr;
    }

    SummaPool* pool = (SummaPool*)malloc(sizeof(SummaPool));
    if (pool == nullptr) {
        return nullptr;
    }

    SummaPoolSlab* first = summa_pool_slab_create(slot_align, slot_stride, count);
    if (first == nullptr) {
        free(pool);
        return nullptr;
    }

    *pool = (SummaPool){
        .first_slab     = first,
        .current_slab   = first,
        .tail_slab      = first,
        .free_head      = nullptr,
        .elem_size      = elem_size,
        .slot_align     = slot_align,
        .slot_stride    = slot_stride,
        .slab_count     = count,
        .active_count   = 0u,
        .capacity_count = count,
    };
    return pool;
}

void summa_pool_free(SummaPool* pool) {
    if (pool == nullptr) {
        return;
    }
    SummaPoolSlab* slab = pool->first_slab;
    while (slab != nullptr) {
        SummaPoolSlab* next = slab->next;
        free(slab);
        slab = next;
    }
    free(pool);
}

void* summa_pool_alloc(SummaPool* pool) {
    if (pool == nullptr) {
        return nullptr;
    }
    if (pool->free_head != nullptr) {
        void* slot = pool->free_head;
        void* next = nullptr;
        memcpy(&next, slot, sizeof(next));
        pool->free_head = next;
        pool->active_count++;
        return slot;
    }

    if (pool->current_slab != nullptr && pool->current_slab->bump_index >= pool->current_slab->slot_count) {
        if (pool->current_slab->next != nullptr) {
            pool->current_slab = pool->current_slab->next;
        } else {
            if (pool->capacity_count > SIZE_MAX - pool->slab_count) {
                return nullptr;
            }
            SummaPoolSlab* slab = summa_pool_slab_create(pool->slot_align, pool->slot_stride, pool->slab_count);
            if (slab == nullptr) {
                return nullptr;
            }
            pool->tail_slab->next = slab;
            pool->tail_slab       = slab;
            pool->current_slab    = slab;
            pool->capacity_count += pool->slab_count;
        }
    }

    SummaPoolSlab* const slab = pool->current_slab;
    if (slab == nullptr) {
        return nullptr;
    }
    void* const slot = slab->base + (slab->bump_index * pool->slot_stride);
    slab->bump_index++;
    pool->active_count++;
    return slot;
}

void summa_pool_release(SummaPool* pool, void* ptr) {
    if (pool == nullptr || ptr == nullptr) {
        return;
    }
    memcpy(ptr, &pool->free_head, sizeof(pool->free_head));
    pool->free_head = ptr;
    if (pool->active_count > 0u) {
        pool->active_count--;
    }
}

void summa_pool_reset(SummaPool* pool) {
    if (pool == nullptr) {
        return;
    }
    pool->free_head    = nullptr;
    pool->active_count = 0u;
    for (SummaPoolSlab* s = pool->first_slab; s != nullptr; s = s->next) {
        s->bump_index = 0u;
    }
    pool->current_slab = pool->first_slab;
}

size_t summa_pool_active_count(const SummaPool* pool) {
    return pool != nullptr ? pool->active_count : 0u;
}

size_t summa_pool_capacity_count(const SummaPool* pool) {
    return pool != nullptr ? pool->capacity_count : 0u;
}

#endif /* SUMMA_ARENA_IMPLEMENTATION_ONCE */
#endif /* SUMMA_ARENA_IMPLEMENTATION */
