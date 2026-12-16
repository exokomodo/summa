#define SUMMA_DRON_IMPLEMENTATION
#define SUMMA_TEXTURE_IMPLEMENTATION
#define SUMMA_TEST_IMPLEMENTATION
#include <stdlib.h>
#include <string.h>
#include <summa/test/test.h>
#include <summa/texture/texture.h>

typedef SummaTexGraph* TexGraphPtr;
static TexGraphPtr     make_graph_val(void) {
    TexGraphPtr g = calloc(1u, sizeof(*g));
    if (g)
        summa_texture_graph_init(g);
    return g;
}
static void free_graph_val(TexGraphPtr g) {
    if (!g)
        return;
    summa_texture_graph_free(g);
    free(g);
}
static TexGraphPtr make_graph_from_dron(const char* txt, char* err, size_t cap) {
    TexGraphPtr g = calloc(1u, sizeof(*g));
    if (g && !summa_texture_from_dron_text(txt, g, err, cap)) {
        free(g);
        return nullptr;
    }
    return g;
}
#define SCOPED_GRAPH(var) SUMMA_TEST_SCOPED_VALUE(TexGraphPtr, var, make_graph_val(), free_graph_val)
#define SCOPED_GRAPH_DRON(var, txt, err, cap) \
    SUMMA_TEST_SCOPED_VALUE(TexGraphPtr, var, make_graph_from_dron((txt), (err), (cap)), free_graph_val)

typedef SummaTexBakeResult* TexBakePtr;
static TexBakePtr           make_bake_val(SummaTexGraph* g, uint32_t w, uint32_t h, SummaTexCancelFn cfn, void* cud) {
    TexBakePtr b = calloc(1u, sizeof(*b));
    if (b && !summa_texture_bake(g, w, h, b, cfn, cud)) {
        free(b);
        return nullptr;
    }
    return b;
}
static void free_bake_val(TexBakePtr b) {
    if (!b)
        return;
    summa_texture_bake_free(b);
    free(b);
}
#define SCOPED_BAKE(var, g, w, h, cfn, cud) \
    SUMMA_TEST_SCOPED_VALUE(TexBakePtr, var, make_bake_val((g), (w), (h), (cfn), (cud)), free_bake_val)

typedef char* TexStrPtr;
static void   free_tex_str(TexStrPtr p) {
    summa_texture_free_ptr(p);
}
#define SCOPED_STR(var, init) SUMMA_TEST_SCOPED_VALUE(TexStrPtr, var, init, free_tex_str)

typedef uint8_t* TexU8Ptr;
static void      free_tex_u8(TexU8Ptr p) {
    free(p);
}
#define SCOPED_U8(var, init) SUMMA_TEST_SCOPED_VALUE(TexU8Ptr, var, init, free_tex_u8)

static bool cancel_after_one(void* ud) {
    int* cnt = ud;
    (*cnt)++;
    return *cnt > 1;
}

static void test_texture_procedural_bake_seamless_paint_and_dron(void) {
    SCOPED_GRAPH(g) {
        summa_texture_load_preset_stone(g);
        /* Seamless wrap-around dab right on seam u=0, v=0.5 */
        summa_texture_paint_dab(g, 0.0f, 0.5f, 0.08f, 255u, 40u, 20u, 255u, false);

        SCOPED_BAKE(b1, g, 64u, 64u, nullptr, nullptr) {
            SUMMA_TEST_ASSERT(b1->channels[SUMMA_TEX_CH_ALBEDO] != nullptr);
            SUMMA_TEST_ASSERT(b1->channels[SUMMA_TEX_CH_NORMAL] != nullptr);
            SUMMA_TEST_ASSERT(b1->channels[SUMMA_TEX_CH_AO] != nullptr);

            /* Lazy cache should keep non-dirty node cached */
            SUMMA_TEST_ASSERT(!g->nodes[0].dirty);

            /* Check painted seam affected left and right wrap edges */
            const uint8_t* alb = b1->channels[SUMMA_TEX_CH_ALBEDO];
            SUMMA_TEST_ASSERT(alb[((size_t)32u * 64u + 0u) * 4u + 0u] > 180u);
            SUMMA_TEST_ASSERT(alb[((size_t)32u * 64u + 63u) * 4u + 0u] > 120u);

            SCOPED_U8(t3x3, malloc(192u * 192u * 4u)) {
                SUMMA_TEST_ASSERT(t3x3 != nullptr);
                SUMMA_TEST_ASSERT(summa_texture_render_3x3(b1, SUMMA_TEX_CH_ALBEDO, t3x3));
            }
            SCOPED_U8(lit, malloc(64u * 64u * 4u)) {
                SUMMA_TEST_ASSERT(lit != nullptr);
                SUMMA_TEST_ASSERT(
                    summa_texture_render_lit_preview(b1, SUMMA_TEX_PRIM_SPHERE, 0.4f, 0.2f, 64u, 64u, lit));
                SUMMA_TEST_ASSERT(lit[(32u * 64u + 32u) * 4u + 3u] == 255u);
            }
        }

        /* Cooperative cancellation test */
        int                ticks    = 0;
        SummaTexBakeResult canceled = {0};
        summa_texture_mark_dirty(g, 0);
        SUMMA_TEST_ASSERT(!summa_texture_bake(g, 128u, 128u, &canceled, cancel_after_one, &ticks));
        summa_texture_bake_free(&canceled);

        /* .tex.dron roundtrip */
        SCOPED_STR(dron, nullptr) {
            SUMMA_TEST_ASSERT(summa_texture_to_dron_text(g, true, &dron, nullptr));
            SUMMA_TEST_ASSERT(strstr(dron, "^TextureGraph") != nullptr);
            char err[128] = {0};
            SCOPED_GRAPH_DRON(loaded, dron, err, sizeof(err)) {
                SUMMA_TEST_ASSERT(loaded != nullptr);
                SUMMA_TEST_ASSERT_EQ(g->node_count, loaded->node_count);
                SCOPED_BAKE(b2, loaded, 32u, 32u, nullptr, nullptr) {
                    SUMMA_TEST_ASSERT(b2->channels[SUMMA_TEX_CH_NORMAL] != nullptr);
                }
            }
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("texture", argc, argv);
    SUMMA_TEST_RUN(test_texture_procedural_bake_seamless_paint_and_dron);
    return summa_test_end();
}
