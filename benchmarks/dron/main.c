/* Benchmark for summa/dron text & binary codecs on a 500-entity scene. */

#define SUMMA_DRON_IMPLEMENTATION
#include <summa/dron/dron.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double elapsed_ms(const struct timespec start, const struct timespec end) {
    const double s  = (double)(end.tv_sec - start.tv_sec) * 1000.0;
    const double ns = (double)(end.tv_nsec - start.tv_nsec) / 1000000.0;
    return s + ns;
}

static SummaDron build_scene(const size_t entity_count) {
    SummaDron root     = summa_dron_make_map();
    SummaDron entities = summa_dron_make_list();
    for (size_t i = 0u; i < entity_count; i++) {
        char id_buf[32];
        snprintf(id_buf, sizeof(id_buf), "entity/%zu", i);

        SummaDron pos = summa_dron_make_list();
        summa_dron_list_push(&pos, summa_dron_make_float((double)i * 1.5));
        summa_dron_list_push(&pos, summa_dron_make_float((double)i * 0.25));

        SummaDron entity = summa_dron_make_map();
        summa_dron_map_set(&entity, summa_dron_make_keyword("id"), summa_dron_make_ref(id_buf));
        summa_dron_map_set(&entity, summa_dron_make_keyword("kind"), summa_dron_make_symbol("enemy"));
        summa_dron_map_set(&entity, summa_dron_make_keyword("hp"), summa_dron_make_int((int64_t)(100 + i)));
        summa_dron_map_set(&entity, summa_dron_make_keyword("alive"), summa_dron_make_bool(true));
        summa_dron_map_set(&entity, summa_dron_make_keyword("pos"), summa_dron_make_tagged("Vec2", pos));
        summa_dron_map_set(&entity, summa_dron_make_keyword("label"), summa_dron_make_string("Drone"));

        summa_dron_list_push(&entities, summa_dron_make_tagged("Entity", entity));
    }
    summa_dron_map_set(&root, summa_dron_make_keyword("entities"), entities);
    return summa_dron_make_tagged("Scene", root);
}

static void print_help(const char* const argv0) {
    printf("Usage: %s [--iterations N] [--help]\n", argv0);
    printf("Benchmarks DRON text parse/format and binary encode/decode on 500 entities.\n");
}

int main(int argc, char** argv) {
    size_t iterations = 25u;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_help(argv[0]);
            return 0;
        }
        if (strcmp(argv[i], "--iterations") == 0 && i + 1 < argc) {
            iterations = (size_t)strtoull(argv[++i], nullptr, 10);
            if (iterations == 0u) {
                iterations = 1u;
            }
        }
    }

    SummaDron            scene    = build_scene(500u);
    SummaDronBytesResult text_res = summa_dron_format_text(&scene, false);
    SummaDronBytesResult bin_res  = summa_dron_encode_binary(&scene);
    if (!text_res.ok || !bin_res.ok) {
        fprintf(stderr, "setup failed\n");
        summa_dron_buffer_free(&text_res.buffer);
        summa_dron_buffer_free(&bin_res.buffer);
        summa_dron_free(&scene);
        return 1;
    }

    struct timespec t0, t1;

    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (size_t i = 0u; i < iterations; i++) {
        SummaDronResult r = summa_dron_parse_text((const char*)text_res.buffer.data, text_res.buffer.len);
        summa_dron_free(&r.value);
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    const double parse_ms = elapsed_ms(t0, t1) / (double)iterations;

    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (size_t i = 0u; i < iterations; i++) {
        SummaDronBytesResult r = summa_dron_format_text(&scene, false);
        summa_dron_buffer_free(&r.buffer);
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    const double fmt_ms = elapsed_ms(t0, t1) / (double)iterations;

    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (size_t i = 0u; i < iterations; i++) {
        SummaDronBytesResult r = summa_dron_encode_binary(&scene);
        summa_dron_buffer_free(&r.buffer);
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    const double enc_ms = elapsed_ms(t0, t1) / (double)iterations;

    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (size_t i = 0u; i < iterations; i++) {
        SummaDronResult r = summa_dron_decode_binary(bin_res.buffer.data, bin_res.buffer.len);
        summa_dron_free(&r.value);
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    const double dec_ms = elapsed_ms(t0, t1) / (double)iterations;

    printf("dron/text_parse    bytes=%zu  ms/iter=%.3f\n", text_res.buffer.len, parse_ms);
    printf("dron/text_format   bytes=%zu  ms/iter=%.3f\n", text_res.buffer.len, fmt_ms);
    printf("dron/bin_encode    bytes=%zu  ms/iter=%.3f\n", bin_res.buffer.len, enc_ms);
    printf("dron/bin_decode    bytes=%zu  ms/iter=%.3f\n", bin_res.buffer.len, dec_ms);

    summa_dron_buffer_free(&text_res.buffer);
    summa_dron_buffer_free(&bin_res.buffer);
    summa_dron_free(&scene);
    return 0;
}
