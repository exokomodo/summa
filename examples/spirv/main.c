#define SUMMA_SPIRV_IMPLEMENTATION
#include <summa/spirv/spirv.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool write_spv_file(const char* const path, const uint32_t* const words, const size_t count) {
    FILE* f = fopen(path, "wb");
    if (!f) {
        perror(path);
        return false;
    }
    const size_t wrote = fwrite(words, sizeof(uint32_t), count, f);
    fclose(f);
    return wrote == count;
}

int main(int argc, char** argv) {
    const char* out_dir = nullptr;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--out-dir") == 0 && i + 1 < argc) {
            out_dir = argv[++i];
        }
    }

    const char* const vert_src = "(shader :vertex\n"
                                 "  (uniforms (0 :mat4 mvp) (1 :vec4 tint))\n"
                                 "  (inputs   (0 :vec2 pos) (1 :vec4 color))\n"
                                 "  (outputs  (0 :vec4 v-color))\n"
                                 "  (body\n"
                                 "    (set! gl-position (* mvp (vec4 pos 0.0 1.0)))\n"
                                 "    (set! v-color (* color tint))))\n";

    const char* const frag_src = "(shader :fragment\n"
                                 "  (inputs  (0 :vec4 v-color))\n"
                                 "  (outputs (0 :vec4 frag-color))\n"
                                 "  (body\n"
                                 "    (set! frag-color v-color)))\n";

    SummaSpirvResult     v_spv = summa_spirv_compile(vert_src);
    SummaSpirvResult     f_spv = summa_spirv_compile(frag_src);
    SummaSpirvTextResult v_msl = summa_spirv_compile_msl(vert_src);
    SummaSpirvTextResult f_msl = summa_spirv_compile_msl(frag_src);

    if (!v_spv.ok || !f_spv.ok || !v_msl.ok || !f_msl.ok) {
        fprintf(stderr, "compile failed: %s %s\n", v_spv.error.message, f_spv.error.message);
        summa_spirv_free(&v_spv);
        summa_spirv_free(&f_spv);
        summa_spirv_text_free(&v_msl);
        summa_spirv_text_free(&f_msl);
        return 1;
    }

    printf("Compiled vertex   SPIR-V: %zu words (%zu bytes)\n", v_spv.word_count, v_spv.word_count * 4u);
    printf("Compiled fragment SPIR-V: %zu words (%zu bytes)\n", f_spv.word_count, f_spv.word_count * 4u);
    printf("\n--- Vertex MSL ---\n%s\n--- Fragment MSL ---\n%s\n", v_msl.source, f_msl.source);

    int rc = 0;
    if (out_dir) {
        char vp[512], fp[512];
        snprintf(vp, sizeof(vp), "%s/vert.spv", out_dir);
        snprintf(fp, sizeof(fp), "%s/frag.spv", out_dir);
        if (!write_spv_file(vp, v_spv.words, v_spv.word_count) || !write_spv_file(fp, f_spv.words, f_spv.word_count)) {
            rc = 1;
        }
    }

    summa_spirv_free(&v_spv);
    summa_spirv_free(&f_spv);
    summa_spirv_text_free(&v_msl);
    summa_spirv_text_free(&f_msl);
    return rc;
}
