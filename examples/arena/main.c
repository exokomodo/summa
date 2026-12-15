#define SUMMA_ARENA_IMPLEMENTATION
#include <summa/arena/arena.h>

#include <stdint.h>
#include <stdio.h>

typedef struct {
    float x;
    float y;
    float z;
} Vec3;

typedef struct {
    uint64_t id;
    double   hp;
} Entity;

int main(void) {
    SummaArena* arena = summa_arena_create(4096u);
    if (arena == nullptr) {
        fprintf(stderr, "failed to create arena\n");
        return 1;
    }

    char*          title   = summa_arena_strdup(arena, "Sector 1");
    Vec3*          points  = (Vec3*)summa_arena_push_array(arena, 4u, sizeof(Vec3));
    uint64_t*      zeroed  = (uint64_t*)summa_arena_calloc(arena, 4u, sizeof(uint64_t));
    uint8_t*       simd    = (uint8_t*)summa_arena_alloc_aligned(arena, 64u, 64u);
    const uint32_t seed[2] = {1337u, 2026u};
    uint32_t*      copied  = (uint32_t*)summa_arena_memdup(arena, seed, sizeof(seed));

    if (title == nullptr || points == nullptr || zeroed == nullptr || simd == nullptr || copied == nullptr) {
        fprintf(stderr, "arena allocation failed\n");
        summa_arena_free(arena);
        return 1;
    }

    for (size_t i = 0u; i < 4u; i++) {
        points[i] = (Vec3){.x = (float)i, .y = (float)i * 2.0f, .z = (float)i * 3.0f};
    }

    const SummaArenaMark scratch = summa_arena_mark(arena);
    char*                banner  = summa_arena_sprintf(arena,
                                                       "%s: point[3]=(%.1f, %.1f, %.1f) seed=%u",
                                                       title,
                                                       (double)points[3].x,
                                                       (double)points[3].y,
                                                       (double)points[3].z,
                                                       copied[0]);
    if (banner != nullptr) {
        printf("%s\n", banner);
    }
    printf("With scratch: used=%zu capacity=%zu blocks=%zu\n",
           summa_arena_used_bytes(arena),
           summa_arena_capacity_bytes(arena),
           summa_arena_block_count(arena));

    summa_arena_rewind(arena, scratch);
    printf("After rewind: used=%zu capacity=%zu blocks=%zu\n",
           summa_arena_used_bytes(arena),
           summa_arena_capacity_bytes(arena),
           summa_arena_block_count(arena));

    summa_arena_reset(arena);
    printf("After reset:  used=%zu capacity=%zu blocks=%zu\n",
           summa_arena_used_bytes(arena),
           summa_arena_capacity_bytes(arena),
           summa_arena_block_count(arena));

    SummaPool* pool = summa_pool_create(sizeof(Entity), alignof(Entity), 16u);
    if (pool == nullptr) {
        fprintf(stderr, "failed to create pool\n");
        summa_arena_free(arena);
        return 1;
    }

    Entity* e1 = (Entity*)summa_pool_alloc(pool);
    Entity* e2 = (Entity*)summa_pool_alloc(pool);
    *e1        = (Entity){.id = 1u, .hp = 100.0};
    *e2        = (Entity){.id = 2u, .hp = 250.0};
    summa_pool_release(pool, e1);
    Entity* e3 = (Entity*)summa_pool_alloc(pool);
    e3->id     = 3u;
    printf("Pool active=%zu capacity=%zu reused_slot=%s\n",
           summa_pool_active_count(pool),
           summa_pool_capacity_count(pool),
           (e3 == e1) ? "yes" : "no");

    summa_pool_free(pool);
    summa_arena_free(arena);
    return 0;
}
