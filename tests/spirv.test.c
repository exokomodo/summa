#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#define SUMMA_SPIRV_IMPLEMENTATION
#include <summa/spirv/spirv.h>

#include <string.h>

static void free_spv(SummaSpirvResult r) {
    summa_spirv_free(&r);
}

static void free_msl(SummaSpirvTextResult r) {
    summa_spirv_text_free(&r);
}

#define SCOPED_SPV(var, init) SUMMA_TEST_SCOPED_VALUE(SummaSpirvResult, var, init, free_spv)
#define SCOPED_MSL(var, init) SUMMA_TEST_SCOPED_VALUE(SummaSpirvTextResult, var, init, free_msl)

static const char* const VERT_SRC = "(shader :vertex\n"
                                    "  (uniforms (0 :mat4 mvp) (1 :vec4 tint))\n"
                                    "  (inputs   (0 :vec2 pos) (1 :vec4 color))\n"
                                    "  (outputs  (0 :vec4 v-color))\n"
                                    "  (body\n"
                                    "    (set! gl-position (* mvp (vec4 pos 0.0 1.0)))\n"
                                    "    (set! v-color (* color tint))))\n";

static const char* const FRAG_SRC = "(shader :fragment\n"
                                    "  (uniforms (0 :float time) (1 :vec4 accent))\n"
                                    "  (inputs   (0 :vec4 v-color))\n"
                                    "  (outputs  (0 :vec4 frag-color))\n"
                                    "  (body\n"
                                    "    (let ((pulse (+ 0.5 (* 0.5 (sin time))))\n"
                                    "          (scaled (* (.rgb v-color) (clamp pulse 0.1 1.0))))\n"
                                    "      (if (> pulse 0.5)\n"
                                    "          (set! frag-color (vec4 (mix scaled (.rgb accent) 0.25) (.a v-color)))\n"
                                    "          (set! frag-color (vec4 scaled 1.0))))))\n";

void test_compile_vertex_and_fragment_spirv(void) {
    SCOPED_SPV(v, summa_spirv_compile(VERT_SRC)) {
        SUMMA_TEST_ASSERT_MSG(v.ok, v.error.message);
        SUMMA_TEST_ASSERT_NOT_NULL(v.words);
        SUMMA_TEST_ASSERT(v.word_count > 20u);
        SUMMA_TEST_ASSERT_EQ(0x07230203u, v.words[0]);
        SUMMA_TEST_ASSERT_EQ(0x00010300u, v.words[1]);
        SummaSpirvError verr = {};
        SUMMA_TEST_ASSERT_MSG(summa_spirv_validate(v.words, v.word_count, &verr), verr.message);
    }

    SCOPED_SPV(f, summa_spirv_compile(FRAG_SRC)) {
        SUMMA_TEST_ASSERT_MSG(f.ok, f.error.message);
        SUMMA_TEST_ASSERT_NOT_NULL(f.words);
        SUMMA_TEST_ASSERT(f.word_count > 20u);
        SummaSpirvError ferr = {};
        SUMMA_TEST_ASSERT_MSG(summa_spirv_validate(f.words, f.word_count, &ferr), ferr.message);
    }
}

void test_compile_msl_and_math_builtins(void) {
    SCOPED_MSL(vm, summa_spirv_compile_msl(VERT_SRC)) {
        SUMMA_TEST_ASSERT_MSG(vm.ok, vm.error.message);
        SUMMA_TEST_ASSERT_NOT_NULL(vm.source);
        SUMMA_TEST_ASSERT(strstr(vm.source, "vertex VertexOut main0(") != nullptr);
        SUMMA_TEST_ASSERT(strstr(vm.source, "float4x4 mvp;") != nullptr);
        SUMMA_TEST_ASSERT(strstr(vm.source, "[[position]]") != nullptr);
        SUMMA_TEST_ASSERT(strstr(vm.source, "[[user(locn0)]]") != nullptr);
    }

    SCOPED_MSL(fm, summa_spirv_compile_msl(FRAG_SRC)) {
        SUMMA_TEST_ASSERT_MSG(fm.ok, fm.error.message);
        SUMMA_TEST_ASSERT_NOT_NULL(fm.source);
        SUMMA_TEST_ASSERT(strstr(fm.source, "fragment FragmentOut main0(") != nullptr);
        SUMMA_TEST_ASSERT(strstr(fm.source, "uint8_t _pad0[12];") != nullptr);
        SUMMA_TEST_ASSERT(strstr(fm.source, "[[color(0)]]") != nullptr);
        SUMMA_TEST_ASSERT(strstr(fm.source, "clamp(") != nullptr);
    }

    const char* const math_src = "(shader :fragment\n"
                                 "  (inputs  (0 :vec3 n) (1 :vec2 uv))\n"
                                 "  (outputs (0 :vec4 out-col))\n"
                                 "  (body\n"
                                 "    (let ((unit-n (normalize n))\n"
                                 "          (d (dot unit-n (vec3 0.0 1.0 0.0)))\n"
                                 "          (l (length uv))\n"
                                 "          (m (smoothstep 0.0 1.0 (sqrt (abs (- l 0.25))))))\n"
                                 "      (set! out-col (vec4 (if (< d 0.0) 0.0 d) m 0.5 1.0)))))\n";
    SCOPED_SPV(ms, summa_spirv_compile(math_src)) {
        SUMMA_TEST_ASSERT_MSG(ms.ok, ms.error.message);
        SummaSpirvError err = {};
        SUMMA_TEST_ASSERT_MSG(summa_spirv_validate(ms.words, ms.word_count, &err), err.message);
    }
    SCOPED_MSL(mm, summa_spirv_compile_msl(math_src)) {
        SUMMA_TEST_ASSERT_MSG(mm.ok, mm.error.message);
    }
}

void test_spirv_errors_and_validator(void) {
    const char* const bad_cases[] = {
        "",
        "(not-a-shader :vertex (body))",
        "(shader :compute (body))",
        "(shader :vertex (inputs (0 :vec2 p)))",
        "(shader :fragment (outputs (0 :vec4 c)) (body (set! c missing)))",
        "(shader :fragment (inputs (0 :vec2 uv)) (outputs (0 :vec4 c)) (body (set! c uv)))",
        "(shader :fragment (inputs (0 :vec2 uv)) (outputs (0 :vec4 c)) (body (set! uv (vec2 1.0 2.0))))",
        "(shader :fragment (outputs (0 :vec4 c)) (body (set! c (vec4 (.z (vec2 1.0 2.0)) 0.0 0.0 1.0))))",
    };

    for (size_t i = 0u; i < sizeof(bad_cases) / sizeof(bad_cases[0]); i++) {
        SCOPED_SPV(r, summa_spirv_compile(bad_cases[i])) {
            SUMMA_TEST_ASSERT(!r.ok);
            SUMMA_TEST_ASSERT(r.error.code != SummaSpirvOk);
        }
        SCOPED_MSL(m, summa_spirv_compile_msl(bad_cases[i])) {
            SUMMA_TEST_ASSERT(!m.ok);
        }
    }

    uint32_t bad_words[6] = {0x12345678u, 0x00010300u, 0u, 2u, 0u, 0u};
    SUMMA_TEST_ASSERT(!summa_spirv_validate(bad_words, 6u, nullptr));
    uint32_t short_words[2] = {0x07230203u, 0x00010300u};
    SUMMA_TEST_ASSERT(!summa_spirv_validate(short_words, 2u, nullptr));
}

void test_fragment_samplers_and_errors(void) {
    const char* const tex_frag = "(shader :fragment\n"
                                 "  (samplers (0 tex) (1 mask))\n"
                                 "  (inputs   (0 :vec2 v-uv) (1 :vec4 v-color))\n"
                                 "  (outputs  (0 :vec4 frag-color))\n"
                                 "  (body\n"
                                 "    (let ((c (sample tex v-uv))\n"
                                 "          (m (sample mask v-uv)))\n"
                                 "      (set! frag-color (* c (.r m) v-color)))))\n";

    SCOPED_SPV(sp, summa_spirv_compile(tex_frag)) {
        SUMMA_TEST_ASSERT_MSG(sp.ok, sp.error.message);
        SummaSpirvError err = {};
        SUMMA_TEST_ASSERT_MSG(summa_spirv_validate(sp.words, sp.word_count, &err), err.message);
    }

    SCOPED_MSL(ms, summa_spirv_compile_msl(tex_frag)) {
        SUMMA_TEST_ASSERT_MSG(ms.ok, ms.error.message);
        SUMMA_TEST_ASSERT(strstr(ms.source, "texture2d<float> tex [[texture(0)]]") != nullptr);
        SUMMA_TEST_ASSERT(strstr(ms.source, "sampler tex_smp [[sampler(0)]]") != nullptr);
        SUMMA_TEST_ASSERT(strstr(ms.source, "texture2d<float> mask [[texture(1)]]") != nullptr);
        SUMMA_TEST_ASSERT(strstr(ms.source, "tex.sample(tex_smp, in.v_uv)") != nullptr);
    }

    const char* const bad_sampler_cases[] = {
        "(shader :vertex (samplers (0 tex)) (outputs (0 :vec4 c)) (body (set! c (vec4 1.0))))",
        "(shader :fragment (samplers (0 tex) (0 mask)) (outputs (0 :vec4 c)) (body (set! c (vec4 1.0))))",
        "(shader :fragment (samplers (0 tex) (1 tex)) (outputs (0 :vec4 c)) (body (set! c (vec4 1.0))))",
        "(shader :fragment (samplers (0 tex)) (inputs (0 :vec2 uv)) (outputs (0 :vec4 c)) (body (set! c (sample "
        "missing uv))))",
        "(shader :fragment (samplers (0 tex)) (inputs (0 :vec4 col)) (outputs (0 :vec4 c)) (body (set! c (sample tex "
        "col))))",
        "(shader :vertex (inputs (0 :vec2 uv)) (outputs (0 :vec4 c)) (body (set! c (sample tex uv))))",
    };

    for (size_t i = 0u; i < sizeof(bad_sampler_cases) / sizeof(bad_sampler_cases[0]); i++) {
        SCOPED_SPV(r, summa_spirv_compile(bad_sampler_cases[i])) {
            SUMMA_TEST_ASSERT(!r.ok);
        }
        SCOPED_MSL(m, summa_spirv_compile_msl(bad_sampler_cases[i])) {
            SUMMA_TEST_ASSERT(!m.ok);
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("spirv", argc, argv);
    SUMMA_TEST_RUN(test_compile_vertex_and_fragment_spirv);
    SUMMA_TEST_RUN(test_compile_msl_and_math_builtins);
    SUMMA_TEST_RUN(test_spirv_errors_and_validator);
    SUMMA_TEST_RUN(test_fragment_samplers_and_errors);
    return summa_test_end();
}
