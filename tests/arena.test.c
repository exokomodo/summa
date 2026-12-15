#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <summa/arena/arena.h>
#define SUMMA_ARENA_IMPLEMENTATION
#include <summa/arena/arena.h>
#include <summa/arena/arena.h> /* verify include guard and implementation-once guard */

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef SummaArena* TestArenaPtr;
typedef SummaPool*  TestPoolPtr;

static void dispose_stack_arena(SummaArena* arena) {
    summa_arena_dispose(arena);
}

#define SCOPED_ARENA(var, init) SUMMA_TEST_SCOPED_VALUE(TestArenaPtr, var, init, summa_arena_free)
#define SCOPED_POOL(var, init) SUMMA_TEST_SCOPED_VALUE(TestPoolPtr, var, init, summa_pool_free)
#define SCOPED_STACK_ARENA(var, block_size)                                                            \
    SummaArena var = {};                                                                               \
    for (bool _summa_arena_once = (summa_arena_init(&(var), (block_size)) || true); _summa_arena_once; \
         dispose_stack_arena(&(var)), _summa_arena_once = false)

static bool is_aligned(const void* ptr, size_t align) {
    return ((uintptr_t)ptr % (uintptr_t)align) == 0u;
}

static char* format_via_va_list(SummaArena* arena, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    char* res = summa_arena_vsprintf(arena, fmt, args);
    va_end(args);
    return res;
}

void test_arena_create_default_and_null_safety(void) {
    SCOPED_ARENA(arena, summa_arena_create(0u)) {
        SUMMA_TEST_ASSERT_NOT_NULL(arena);
        SUMMA_TEST_ASSERT_EQ(SUMMA_ARENA_DEFAULT_BLOCK_SIZE, arena->default_block_size);
        SUMMA_TEST_ASSERT_EQ(0u, summa_arena_used_bytes(arena));
        SUMMA_TEST_ASSERT_EQ(0u, summa_arena_capacity_bytes(arena));
        SUMMA_TEST_ASSERT_EQ(0u, summa_arena_block_count(arena));
    }

    SUMMA_TEST_ASSERT_NULL(summa_arena_alloc(nullptr, 16u));
    SUMMA_TEST_ASSERT_NULL(summa_arena_alloc_aligned(nullptr, 16u, 8u));
    SUMMA_TEST_ASSERT_NULL(summa_arena_calloc(nullptr, 4u, 8u));
    SUMMA_TEST_ASSERT_NULL(summa_arena_push_array(nullptr, 4u, 8u));
    SUMMA_TEST_ASSERT_NULL(summa_arena_memdup(nullptr, "abc", 3u));
    SUMMA_TEST_ASSERT_NULL(summa_arena_strdup(nullptr, "abc"));
    SUMMA_TEST_ASSERT_NULL(summa_arena_strndup(nullptr, "abc", 2u));
    SUMMA_TEST_ASSERT_NULL(summa_arena_sprintf(nullptr, "%d", 1));
    SUMMA_TEST_ASSERT_EQ(0u, summa_arena_used_bytes(nullptr));
    SUMMA_TEST_ASSERT_EQ(0u, summa_arena_capacity_bytes(nullptr));
    SUMMA_TEST_ASSERT_EQ(0u, summa_arena_block_count(nullptr));

    SummaArenaMark null_mark = summa_arena_mark(nullptr);
    SUMMA_TEST_ASSERT_NULL(null_mark.block);
    SUMMA_TEST_ASSERT_EQ(0u, null_mark.offset);
    SUMMA_TEST_ASSERT_NULL(null_mark.oversized_head);
    summa_arena_rewind(nullptr, null_mark);
    summa_arena_reset(nullptr);
    summa_arena_reset_and_trim(nullptr);
    summa_arena_free(nullptr);
    summa_arena_dispose(nullptr);
    SUMMA_TEST_ASSERT(!summa_arena_init(nullptr, 64u));
}

void test_arena_basic_alloc_and_block_growth(void) {
    SCOPED_ARENA(arena, summa_arena_create(128u)) {
        SUMMA_TEST_ASSERT_NOT_NULL(arena);
        void* p1 = summa_arena_alloc(arena, 64u);
        SUMMA_TEST_ASSERT_NOT_NULL(p1);
        memset(p1, 0x11, 64u);
        SUMMA_TEST_ASSERT_EQ(1u, summa_arena_block_count(arena));
        SUMMA_TEST_ASSERT_EQ(128u, summa_arena_capacity_bytes(arena));
        SUMMA_TEST_ASSERT_EQ(64u, summa_arena_used_bytes(arena));

        void* p2 = summa_arena_alloc(arena, 64u);
        SUMMA_TEST_ASSERT_NOT_NULL(p2);
        memset(p2, 0x22, 64u);
        SUMMA_TEST_ASSERT_EQ(1u, summa_arena_block_count(arena));
        SUMMA_TEST_ASSERT_EQ(128u, summa_arena_used_bytes(arena));

        /* Next allocation forces a second normal block (256 bytes via 2x growth). */
        void* p3 = summa_arena_alloc(arena, 64u);
        SUMMA_TEST_ASSERT_NOT_NULL(p3);
        memset(p3, 0x33, 64u);
        SUMMA_TEST_ASSERT_EQ(2u, summa_arena_block_count(arena));
        SUMMA_TEST_ASSERT_EQ(384u, summa_arena_capacity_bytes(arena));
        SUMMA_TEST_ASSERT_EQ(192u, summa_arena_used_bytes(arena));

        /* Zero-sized allocation returns a valid non-null aligned pointer. */
        void* p0 = summa_arena_alloc(arena, 0u);
        SUMMA_TEST_ASSERT_NOT_NULL(p0);
        SUMMA_TEST_ASSERT(is_aligned(p0, alignof(max_align_t)));
    }
}

void test_arena_alignment_and_invalid_alignment(void) {
    static const size_t valid_aligns[]   = {1u, 2u, 4u, 8u, 16u, 32u, 64u, 128u, 256u};
    static const size_t invalid_aligns[] = {0u, 3u, 5u, 6u, 12u, 15u, 63u, 65u, SIZE_MAX};

    SCOPED_ARENA(arena, summa_arena_create(128u)) {
        for (size_t i = 0u; i < sizeof(valid_aligns) / sizeof(valid_aligns[0]); i++) {
            const size_t align = valid_aligns[i];
            void*        pad   = summa_arena_alloc_aligned(arena, 1u, 1u);
            void*        ptr   = summa_arena_alloc_aligned(arena, 17u, align);
            SUMMA_TEST_ASSERT_NOT_NULL(pad);
            SUMMA_TEST_ASSERT_NOT_NULL(ptr);
            SUMMA_TEST_ASSERT(is_aligned(ptr, align));
            memset(ptr, (int)(0xA0u + i), 17u);
        }

        const size_t used_before = summa_arena_used_bytes(arena);
        for (size_t i = 0u; i < sizeof(invalid_aligns) / sizeof(invalid_aligns[0]); i++) {
            SUMMA_TEST_ASSERT_NULL(summa_arena_alloc_aligned(arena, 16u, invalid_aligns[i]));
        }
        SUMMA_TEST_ASSERT_EQ(used_before, summa_arena_used_bytes(arena));
    }
}

void test_arena_oversized_alloc_preserves_small_block_reuse(void) {
    /* First allocation is oversized on a lazy arena. */
    SCOPED_ARENA(first_big, summa_arena_create(128u)) {
        uint8_t* big = (uint8_t*)summa_arena_alloc(first_big, 1024u);
        SUMMA_TEST_ASSERT_NOT_NULL(big);
        memset(big, 0x5A, 1024u);
        SUMMA_TEST_ASSERT_EQ(1u, summa_arena_block_count(first_big));

        uint8_t* small = (uint8_t*)summa_arena_alloc(first_big, 32u);
        SUMMA_TEST_ASSERT_NOT_NULL(small);
        SUMMA_TEST_ASSERT_EQ(2u, summa_arena_block_count(first_big));
    }

    /* Mid-block oversized allocation must not retire the active small block. */
    SCOPED_ARENA(arena, summa_arena_create(256u)) {
        uint8_t* s1 = (uint8_t*)summa_arena_alloc(arena, 32u);
        SUMMA_TEST_ASSERT_NOT_NULL(s1);
        SUMMA_TEST_ASSERT_EQ(1u, summa_arena_block_count(arena));

        SummaArenaBlock* active_before = arena->current;
        uint8_t*         big           = (uint8_t*)summa_arena_alloc_aligned(arena, 1024u, 64u);
        SUMMA_TEST_ASSERT_NOT_NULL(big);
        SUMMA_TEST_ASSERT(is_aligned(big, 64u));
        memset(big, 0x7E, 1024u);
        SUMMA_TEST_ASSERT_EQ(2u, summa_arena_block_count(arena));
        SUMMA_TEST_ASSERT_EQ(active_before, arena->current);

        /* Subsequent small allocation still lands in the original active block. */
        uint8_t* s2 = (uint8_t*)summa_arena_alloc(arena, 32u);
        SUMMA_TEST_ASSERT_NOT_NULL(s2);
        SUMMA_TEST_ASSERT_EQ(2u, summa_arena_block_count(arena));
        SUMMA_TEST_ASSERT_EQ(active_before, arena->current);
        SUMMA_TEST_ASSERT_EQ(32u, (size_t)(s2 - s1));
    }
}

void test_arena_calloc_zeroes_dirty_reused_memory(void) {
    SCOPED_ARENA(arena, summa_arena_create(256u)) {
        uint8_t* dirty = (uint8_t*)summa_arena_alloc(arena, 128u);
        SUMMA_TEST_ASSERT_NOT_NULL(dirty);
        memset(dirty, 0xFF, 128u);

        summa_arena_reset(arena);
        uint8_t* clean = (uint8_t*)summa_arena_calloc(arena, 128u, sizeof(uint8_t));
        SUMMA_TEST_ASSERT_NOT_NULL(clean);
        SUMMA_TEST_ASSERT_EQ(dirty, clean);
        for (size_t i = 0u; i < 128u; i++) {
            SUMMA_TEST_ASSERT_EQ(0u, clean[i]);
        }

        void* zero_count = summa_arena_calloc(arena, 0u, sizeof(uint64_t));
        SUMMA_TEST_ASSERT_NOT_NULL(zero_count);
    }
}

void test_arena_push_array_and_memdup(void) {
    SCOPED_ARENA(arena, summa_arena_create(256u)) {
        int* arr = (int*)summa_arena_push_array(arena, 8u, sizeof(int));
        SUMMA_TEST_ASSERT_NOT_NULL(arr);
        SUMMA_TEST_ASSERT(is_aligned(arr, alignof(max_align_t)));
        for (int i = 0; i < 8; i++) {
            arr[i] = i * 10;
        }

        const uint8_t src[5] = {1u, 2u, 3u, 4u, 5u};
        uint8_t*      dup    = (uint8_t*)summa_arena_memdup(arena, src, sizeof(src));
        SUMMA_TEST_ASSERT_NOT_NULL(dup);
        SUMMA_TEST_ASSERT_NEQ(src, dup);
        SUMMA_TEST_ASSERT_EQ(0, memcmp(src, dup, sizeof(src)));

        SUMMA_TEST_ASSERT_NULL(summa_arena_memdup(arena, nullptr, 4u));
        SUMMA_TEST_ASSERT_NOT_NULL(summa_arena_memdup(arena, nullptr, 0u));
    }
}

void test_arena_strdup_and_strndup(void) {
    SCOPED_ARENA(arena, summa_arena_create(128u)) {
        char* empty = summa_arena_strdup(arena, "");
        SUMMA_TEST_ASSERT_NOT_NULL(empty);
        SUMMA_TEST_ASSERT_EQ_STR("", empty);

        char* hello = summa_arena_strdup(arena, "hello arena");
        SUMMA_TEST_ASSERT_NOT_NULL(hello);
        SUMMA_TEST_ASSERT_EQ_STR("hello arena", hello);

        /* Non-NUL-terminated input verifies bounded scanning under ASan. */
        const char raw[4] = {'a', 'b', 'c', 'd'};
        char*      cut    = summa_arena_strndup(arena, raw, sizeof(raw));
        SUMMA_TEST_ASSERT_NOT_NULL(cut);
        SUMMA_TEST_ASSERT_EQ_STR("abcd", cut);

        char* zero_cut = summa_arena_strndup(arena, raw, 0u);
        SUMMA_TEST_ASSERT_NOT_NULL(zero_cut);
        SUMMA_TEST_ASSERT_EQ_STR("", zero_cut);

        char* nul_early = summa_arena_strndup(arena, "hi\0ignored", 10u);
        SUMMA_TEST_ASSERT_NOT_NULL(nul_early);
        SUMMA_TEST_ASSERT_EQ_STR("hi", nul_early);

        SUMMA_TEST_ASSERT_NULL(summa_arena_strdup(arena, nullptr));
        SUMMA_TEST_ASSERT_NULL(summa_arena_strndup(arena, nullptr, 5u));
    }
}

void test_arena_sprintf_and_vsprintf(void) {
    SCOPED_ARENA(arena, summa_arena_create(64u)) {
        char* empty = summa_arena_sprintf(arena, "%s", "");
        SUMMA_TEST_ASSERT_NOT_NULL(empty);
        SUMMA_TEST_ASSERT_EQ_STR("", empty);
        SUMMA_TEST_ASSERT_EQ(1u, summa_arena_used_bytes(arena));

        char* exact = summa_arena_sprintf(arena, "id=%d tag=%s", 42, "ok");
        SUMMA_TEST_ASSERT_NOT_NULL(exact);
        SUMMA_TEST_ASSERT_EQ_STR("id=42 tag=ok", exact);
        SUMMA_TEST_ASSERT_EQ(1u + strlen("id=42 tag=ok") + 1u, summa_arena_used_bytes(arena));

        char* via_va = format_via_va_list(arena, "%s:%u", "port", 8080u);
        SUMMA_TEST_ASSERT_NOT_NULL(via_va);
        SUMMA_TEST_ASSERT_EQ_STR("port:8080", via_va);

        /* Oversized formatted output exceeds default_block_size cleanly. */
        char* big = summa_arena_sprintf(arena, "%050d-%050d-%s", 1, 2, "0123456789abcdef0123456789abcdef");
        SUMMA_TEST_ASSERT_NOT_NULL(big);
        SUMMA_TEST_ASSERT(strlen(big) > 128u);

        SUMMA_TEST_ASSERT_NULL(summa_arena_sprintf(arena, nullptr));
    }
}

void test_arena_nested_mark_and_rewind(void) {
    SCOPED_ARENA(arena, summa_arena_create(128u)) {
        const SummaArenaMark mark_empty = summa_arena_mark(arena);
        SUMMA_TEST_ASSERT_NULL(mark_empty.block);

        void* keep1 = summa_arena_alloc(arena, 32u);
        SUMMA_TEST_ASSERT_NOT_NULL(keep1);
        const size_t         used_after_keep1 = summa_arena_used_bytes(arena);
        const SummaArenaMark mark1            = summa_arena_mark(arena);

        void* temp1 = summa_arena_alloc(arena, 80u);
        void* temp2 = summa_arena_alloc(arena, 80u);  /* spills into block 2 */
        void* temp3 = summa_arena_alloc(arena, 512u); /* oversized block */
        SUMMA_TEST_ASSERT_NOT_NULL(temp1);
        SUMMA_TEST_ASSERT_NOT_NULL(temp2);
        SUMMA_TEST_ASSERT_NOT_NULL(temp3);
        SUMMA_TEST_ASSERT_EQ(3u, summa_arena_block_count(arena));

        const SummaArenaMark mark_inner = summa_arena_mark(arena);
        void*                temp4      = summa_arena_alloc(arena, 400u); /* second oversized block */
        SUMMA_TEST_ASSERT_NOT_NULL(temp4);
        SUMMA_TEST_ASSERT_EQ(4u, summa_arena_block_count(arena));

        /* Inner rewind frees temp4's oversized block while keeping mark_inner alive. */
        summa_arena_rewind(arena, mark_inner);
        SUMMA_TEST_ASSERT_EQ(3u, summa_arena_block_count(arena));

        /* Outer rewind restores used bytes and frees temp3's oversized block,
         * retaining normal blocks for future reuse without malloc. */
        summa_arena_rewind(arena, mark1);
        SUMMA_TEST_ASSERT_EQ(used_after_keep1, summa_arena_used_bytes(arena));
        SUMMA_TEST_ASSERT_EQ(2u, summa_arena_block_count(arena));

        /* Stale mark past current position or freed oversized head must be a no-op. */
        summa_arena_rewind(arena, mark_inner);
        SUMMA_TEST_ASSERT_EQ(used_after_keep1, summa_arena_used_bytes(arena));

        /* Reusing after rewind hits the exact same address inside block 1. */
        void* reused = summa_arena_alloc(arena, 80u);
        SUMMA_TEST_ASSERT_EQ(temp1, reused);

        /* Rewinding to the initial empty mark restores 0 used bytes. */
        summa_arena_rewind(arena, mark_empty);
        SUMMA_TEST_ASSERT_EQ(0u, summa_arena_used_bytes(arena));
        SUMMA_TEST_ASSERT_EQ(2u, summa_arena_block_count(arena));

        void* from_start = summa_arena_alloc(arena, 32u);
        SUMMA_TEST_ASSERT_EQ(keep1, from_start);
    }
}

void test_arena_reset_retains_blocks_and_trim_shrinks(void) {
    SCOPED_ARENA(arena, summa_arena_create(128u)) {
        void* f1_p1 = summa_arena_alloc(arena, 96u);
        void* f1_p2 = summa_arena_alloc(arena, 96u);
        void* f1_p3 = summa_arena_alloc(arena, 96u);
        void* f1_p4 = summa_arena_alloc(arena, 96u);
        void* f1_ov = summa_arena_alloc(arena, 512u);
        SUMMA_TEST_ASSERT_NOT_NULL(f1_p1);
        SUMMA_TEST_ASSERT_NOT_NULL(f1_p2);
        SUMMA_TEST_ASSERT_NOT_NULL(f1_p3);
        SUMMA_TEST_ASSERT_NOT_NULL(f1_p4);
        SUMMA_TEST_ASSERT_NOT_NULL(f1_ov);
        SUMMA_TEST_ASSERT_EQ(4u, summa_arena_block_count(arena));

        summa_arena_reset(arena);
        SUMMA_TEST_ASSERT_EQ(0u, summa_arena_used_bytes(arena));
        SUMMA_TEST_ASSERT_EQ(3u, summa_arena_block_count(arena));
        const size_t retained_cap = summa_arena_capacity_bytes(arena);
        SUMMA_TEST_ASSERT_EQ(128u + 256u + 512u, retained_cap);

        /* Warm frame 2 reuses the exact same backing blocks with zero mallocs. */
        void* f2_p1 = summa_arena_alloc(arena, 96u);
        void* f2_p2 = summa_arena_alloc(arena, 96u);
        void* f2_p3 = summa_arena_alloc(arena, 96u);
        void* f2_p4 = summa_arena_alloc(arena, 96u);
        SUMMA_TEST_ASSERT_EQ(f1_p1, f2_p1);
        SUMMA_TEST_ASSERT_EQ(f1_p2, f2_p2);
        SUMMA_TEST_ASSERT_EQ(f1_p3, f2_p3);
        SUMMA_TEST_ASSERT_EQ(f1_p4, f2_p4);
        SUMMA_TEST_ASSERT_EQ(3u, summa_arena_block_count(arena));
        SUMMA_TEST_ASSERT_EQ(retained_cap, summa_arena_capacity_bytes(arena));

        /* Trim drops everything except the first normal block. */
        summa_arena_reset_and_trim(arena);
        SUMMA_TEST_ASSERT_EQ(0u, summa_arena_used_bytes(arena));
        SUMMA_TEST_ASSERT_EQ(1u, summa_arena_block_count(arena));
        SUMMA_TEST_ASSERT_EQ(128u, summa_arena_capacity_bytes(arena));

        /* Resetting an empty arena is a clean no-op. */
        SCOPED_ARENA(empty, summa_arena_create(64u)) {
            summa_arena_reset_and_trim(empty);
            SUMMA_TEST_ASSERT_EQ(0u, summa_arena_block_count(empty));
            SUMMA_TEST_ASSERT_EQ(0u, summa_arena_capacity_bytes(empty));
        }
    }
}

void test_arena_overflow_guards(void) {
    SUMMA_TEST_ASSERT_NULL(summa_arena_create(SIZE_MAX));
    SUMMA_TEST_ASSERT_NULL(summa_arena_create((size_t)PTRDIFF_MAX));

    SCOPED_ARENA(arena, summa_arena_create(64u)) {
        SUMMA_TEST_ASSERT_NULL(summa_arena_alloc(arena, SIZE_MAX));
        SUMMA_TEST_ASSERT_NULL(summa_arena_alloc(arena, (size_t)PTRDIFF_MAX));
        SUMMA_TEST_ASSERT_NULL(summa_arena_alloc_aligned(arena, SIZE_MAX - 16u, 64u));
        SUMMA_TEST_ASSERT_NULL(summa_arena_calloc(arena, SIZE_MAX, 2u));
        SUMMA_TEST_ASSERT_NULL(summa_arena_calloc(arena, (SIZE_MAX / 4u) + 1u, 4u));
        SUMMA_TEST_ASSERT_NULL(summa_arena_push_array(arena, SIZE_MAX, 8u));
        SUMMA_TEST_ASSERT_NULL(summa_arena_push_array(arena, (SIZE_MAX / 8u) + 1u, 8u));
        SUMMA_TEST_ASSERT_EQ(0u, summa_arena_block_count(arena));
    }
}

void test_arena_stack_init_and_dispose(void) {
    SCOPED_STACK_ARENA(stack_arena, 128u) {
        char* msg = summa_arena_sprintf(&stack_arena, "stack=%d", 7);
        SUMMA_TEST_ASSERT_NOT_NULL(msg);
        SUMMA_TEST_ASSERT_EQ_STR("stack=7", msg);
        SUMMA_TEST_ASSERT_EQ(1u, summa_arena_block_count(&stack_arena));
    }
}

void test_pool_alloc_release_and_lifo_reuse(void) {
    typedef struct {
        uint64_t id;
        double   weight;
    } PoolItem;

    SCOPED_POOL(pool, summa_pool_create(sizeof(PoolItem), alignof(PoolItem), 4u)) {
        SUMMA_TEST_ASSERT_NOT_NULL(pool);
        SUMMA_TEST_ASSERT_EQ(0u, summa_pool_active_count(pool));
        SUMMA_TEST_ASSERT_EQ(4u, summa_pool_capacity_count(pool));

        PoolItem* items[6] = {};
        for (size_t i = 0u; i < 6u; i++) {
            items[i] = (PoolItem*)summa_pool_alloc(pool);
            SUMMA_TEST_ASSERT_NOT_NULL(items[i]);
            SUMMA_TEST_ASSERT(is_aligned(items[i], alignof(PoolItem)));
            items[i]->id     = (uint64_t)i + 1u;
            items[i]->weight = (double)i * 1.5;
        }
        SUMMA_TEST_ASSERT_EQ(6u, summa_pool_active_count(pool));
        SUMMA_TEST_ASSERT_EQ(8u, summa_pool_capacity_count(pool));

        /* Release in order 1 -> 3 -> 0; LIFO freelist returns 0 -> 3 -> 1. */
        summa_pool_release(pool, items[1]);
        summa_pool_release(pool, items[3]);
        summa_pool_release(pool, items[0]);
        summa_pool_release(pool, nullptr);
        SUMMA_TEST_ASSERT_EQ(3u, summa_pool_active_count(pool));

        void* r0 = summa_pool_alloc(pool);
        void* r1 = summa_pool_alloc(pool);
        void* r2 = summa_pool_alloc(pool);
        SUMMA_TEST_ASSERT_EQ(items[0], r0);
        SUMMA_TEST_ASSERT_EQ(items[3], r1);
        SUMMA_TEST_ASSERT_EQ(items[1], r2);
        SUMMA_TEST_ASSERT_EQ(6u, summa_pool_active_count(pool));
        SUMMA_TEST_ASSERT_EQ(8u, summa_pool_capacity_count(pool));

        /* Verify remaining live objects stayed intact. */
        SUMMA_TEST_ASSERT_EQ(3u, items[2]->id);
        SUMMA_TEST_ASSERT_EQ(5u, items[4]->id);
        SUMMA_TEST_ASSERT_EQ(6u, items[5]->id);
    }
}

void test_pool_small_and_overaligned_elements(void) {
    /* 1-byte element still accommodates embedded freelist pointer cleanly. */
    SCOPED_POOL(tiny, summa_pool_create(1u, 1u, 0u)) {
        SUMMA_TEST_ASSERT_NOT_NULL(tiny);
        SUMMA_TEST_ASSERT_EQ(SUMMA_POOL_DEFAULT_SLAB_COUNT, summa_pool_capacity_count(tiny));
        uint8_t* a = (uint8_t*)summa_pool_alloc(tiny);
        uint8_t* b = (uint8_t*)summa_pool_alloc(tiny);
        SUMMA_TEST_ASSERT_NOT_NULL(a);
        SUMMA_TEST_ASSERT_NOT_NULL(b);
        *a = 0xAAu;
        *b = 0xBBu;
        summa_pool_release(tiny, a);
        uint8_t* c = (uint8_t*)summa_pool_alloc(tiny);
        SUMMA_TEST_ASSERT_EQ(a, c);
        SUMMA_TEST_ASSERT_EQ(0xBBu, *b);
    }

    /* Over-aligned 64-byte SIMD-style elements across multiple slabs. */
    SCOPED_POOL(aligned64, summa_pool_create(24u, 64u, 3u)) {
        SUMMA_TEST_ASSERT_NOT_NULL(aligned64);
        for (size_t i = 0u; i < 10u; i++) {
            void* slot = summa_pool_alloc(aligned64);
            SUMMA_TEST_ASSERT_NOT_NULL(slot);
            SUMMA_TEST_ASSERT(is_aligned(slot, 64u));
            memset(slot, (int)(0x30u + i), 24u);
        }
        SUMMA_TEST_ASSERT_EQ(10u, summa_pool_active_count(aligned64));
        SUMMA_TEST_ASSERT_EQ(12u, summa_pool_capacity_count(aligned64));
    }
}

void test_pool_reset_retains_slabs(void) {
    SCOPED_POOL(pool, summa_pool_create(32u, 0u, 4u)) {
        void* first_round[6] = {};
        for (size_t i = 0u; i < 6u; i++) {
            first_round[i] = summa_pool_alloc(pool);
            SUMMA_TEST_ASSERT_NOT_NULL(first_round[i]);
        }
        SUMMA_TEST_ASSERT_EQ(6u, summa_pool_active_count(pool));
        SUMMA_TEST_ASSERT_EQ(8u, summa_pool_capacity_count(pool));

        summa_pool_reset(pool);
        SUMMA_TEST_ASSERT_EQ(0u, summa_pool_active_count(pool));
        SUMMA_TEST_ASSERT_EQ(8u, summa_pool_capacity_count(pool));

        for (size_t i = 0u; i < 6u; i++) {
            void* slot = summa_pool_alloc(pool);
            SUMMA_TEST_ASSERT_EQ(first_round[i], slot);
        }
        SUMMA_TEST_ASSERT_EQ(6u, summa_pool_active_count(pool));
        SUMMA_TEST_ASSERT_EQ(8u, summa_pool_capacity_count(pool));
    }
}

void test_pool_invalid_args_and_overflow_guards(void) {
    SUMMA_TEST_ASSERT_NULL(summa_pool_create(0u, 8u, 8u));
    SUMMA_TEST_ASSERT_NULL(summa_pool_create(16u, 3u, 8u));
    SUMMA_TEST_ASSERT_NULL(summa_pool_create(16u, 12u, 8u));
    SUMMA_TEST_ASSERT_NULL(summa_pool_create(SIZE_MAX, 16u, 4u));
    SUMMA_TEST_ASSERT_NULL(summa_pool_create((size_t)PTRDIFF_MAX, 16u, 2u));
    SUMMA_TEST_ASSERT_NULL(summa_pool_create(64u, 16u, (SIZE_MAX / 64u) + 1u));
    SUMMA_TEST_ASSERT_NULL(summa_pool_create(64u, (SIZE_MAX / 2u) + 1u, 4u));

    SUMMA_TEST_ASSERT_NULL(summa_pool_alloc(nullptr));
    summa_pool_release(nullptr, nullptr);
    summa_pool_reset(nullptr);
    summa_pool_free(nullptr);
    SUMMA_TEST_ASSERT_EQ(0u, summa_pool_active_count(nullptr));
    SUMMA_TEST_ASSERT_EQ(0u, summa_pool_capacity_count(nullptr));
}

int main(int argc, char** argv) {
    summa_test_begin("arena", argc, argv);
    SUMMA_TEST_RUN(test_arena_create_default_and_null_safety);
    SUMMA_TEST_RUN(test_arena_basic_alloc_and_block_growth);
    SUMMA_TEST_RUN(test_arena_alignment_and_invalid_alignment);
    SUMMA_TEST_RUN(test_arena_oversized_alloc_preserves_small_block_reuse);
    SUMMA_TEST_RUN(test_arena_calloc_zeroes_dirty_reused_memory);
    SUMMA_TEST_RUN(test_arena_push_array_and_memdup);
    SUMMA_TEST_RUN(test_arena_strdup_and_strndup);
    SUMMA_TEST_RUN(test_arena_sprintf_and_vsprintf);
    SUMMA_TEST_RUN(test_arena_nested_mark_and_rewind);
    SUMMA_TEST_RUN(test_arena_reset_retains_blocks_and_trim_shrinks);
    SUMMA_TEST_RUN(test_arena_overflow_guards);
    SUMMA_TEST_RUN(test_arena_stack_init_and_dispose);
    SUMMA_TEST_RUN(test_pool_alloc_release_and_lifo_reuse);
    SUMMA_TEST_RUN(test_pool_small_and_overaligned_elements);
    SUMMA_TEST_RUN(test_pool_reset_retains_slabs);
    SUMMA_TEST_RUN(test_pool_invalid_args_and_overflow_guards);
    return summa_test_end();
}
