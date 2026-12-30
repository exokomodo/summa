/* Benchmark for summa/dron text & binary codecs on a 500-entity scene, and for loading a
 * 2,560x2,560 grid from a binary file into Scheme. */

#define SUMMA_DRON_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_DRON_SCHEME_IMPLEMENTATION
#include <summa/dron/dron_scheme.h>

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

#define GRID_SIDE 2560u

/* `cells` makes every character its own value. Otherwise each row is one string. */
static SummaDron build_grid(const bool cells) {
    SummaDron grid = summa_dron_make_list();
    for (size_t y = 0u; y < GRID_SIDE; y++) {
        char row[GRID_SIDE];
        for (size_t x = 0u; x < GRID_SIDE; x++) {
            row[x] = (x * 7u + y * 13u) % 5u == 0u ? '#' : '.';
        }
        SummaDron line = cells ? summa_dron_make_list() : summa_dron_make_string_len(row, sizeof(row));
        for (size_t x = 0u; cells && x < GRID_SIDE; x++) {
            summa_dron_list_push(&line, summa_dron_make_string_len(&row[x], 1u));
        }
        summa_dron_list_push(&grid, line);
    }
    return grid;
}

static bool bench_grid_load(const SummaSchemeEnvironment env, const char* const name, const bool cells) {
    static const char PATH[] = "dron_bench_grid.dronb";
    SummaDron         grid   = build_grid(cells);
    SummaDronError    err    = {};
    const bool        saved  = summa_dron_write_file(PATH, &grid, &err);
    summa_dron_free(&grid);
    if (!saved) {
        fprintf(stderr, "%s: %s\n", PATH, err.message);
        return false;
    }
    SummaSchemeValue value = summa_make_scheme_unspecified();
    struct timespec  t0, t1;
    timespec_get(&t0, TIME_UTC);
    const SummaSchemeError res = summa_scheme_eval_cstr(env, "(dron-read-file \"dron_bench_grid.dronb\")", &value);
    timespec_get(&t1, TIME_UTC);
    remove(PATH);
    summa_scheme_value_free(&value);
    if (res.had) {
        fprintf(stderr, "%s\n", res.message);
        return false;
    }
    printf("%-18s side=%u  ms=%.3f\n", name, GRID_SIDE, elapsed_ms(t0, t1));
    return true;
}

static void print_help(const char* const argv0) {
    printf("Usage: %s [--iterations N] [--help]\n", argv0);
    printf("Benchmarks DRON text parse/format and binary encode/decode on 500 entities, and loads a 2560x2560 grid "
           "into Scheme.\n");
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

    timespec_get(&t0, TIME_UTC);
    for (size_t i = 0u; i < iterations; i++) {
        SummaDronResult r = summa_dron_parse_text((const char*)text_res.buffer.data, text_res.buffer.len);
        summa_dron_free(&r.value);
    }
    timespec_get(&t1, TIME_UTC);
    const double parse_ms = elapsed_ms(t0, t1) / (double)iterations;

    timespec_get(&t0, TIME_UTC);
    for (size_t i = 0u; i < iterations; i++) {
        SummaDronBytesResult r = summa_dron_format_text(&scene, false);
        summa_dron_buffer_free(&r.buffer);
    }
    timespec_get(&t1, TIME_UTC);
    const double fmt_ms = elapsed_ms(t0, t1) / (double)iterations;

    timespec_get(&t0, TIME_UTC);
    for (size_t i = 0u; i < iterations; i++) {
        SummaDronBytesResult r = summa_dron_encode_binary(&scene);
        summa_dron_buffer_free(&r.buffer);
    }
    timespec_get(&t1, TIME_UTC);
    const double enc_ms = elapsed_ms(t0, t1) / (double)iterations;

    timespec_get(&t0, TIME_UTC);
    for (size_t i = 0u; i < iterations; i++) {
        SummaDronResult r = summa_dron_decode_binary(bin_res.buffer.data, bin_res.buffer.len);
        summa_dron_free(&r.value);
    }
    timespec_get(&t1, TIME_UTC);
    const double dec_ms = elapsed_ms(t0, t1) / (double)iterations;

    printf("dron/text_parse    bytes=%zu  ms/iter=%.3f\n", text_res.buffer.len, parse_ms);
    printf("dron/text_format   bytes=%zu  ms/iter=%.3f\n", text_res.buffer.len, fmt_ms);
    printf("dron/bin_encode    bytes=%zu  ms/iter=%.3f\n", bin_res.buffer.len, enc_ms);
    printf("dron/bin_decode    bytes=%zu  ms/iter=%.3f\n", bin_res.buffer.len, dec_ms);

    summa_dron_buffer_free(&text_res.buffer);
    summa_dron_buffer_free(&bin_res.buffer);
    summa_dron_free(&scene);

    const SummaSchemeEnvironment env = summa_scheme_environment_make_global();
    const bool ok = summa_dron_scheme_register(env) && bench_grid_load(env, "dron/grid_rows", false) &&
                    bench_grid_load(env, "dron/grid_cells", true);
    summa_scheme_environment_release(env);
    return ok ? 0 : 1;
}
