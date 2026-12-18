/* Benchmark for summa/deflate raw DEFLATE, zlib, and gzip compress/decompress. */

#define SUMMA_DEFLATE_IMPLEMENTATION
#include <summa/deflate/deflate.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double elapsed_ms(struct timespec start, struct timespec end) {
    double s  = (double)(end.tv_sec - start.tv_sec) * 1000.0;
    double ns = (double)(end.tv_nsec - start.tv_nsec) / 1000000.0;
    return s + ns;
}

static uint8_t* build_corpus(size_t* out_len) {
    const char* tmpl = "{\"id\":%04zu,\"kind\":\"entity\",\"name\":\"summa-node-%02zu\",\"active\":true,"
                       "\"pos\":[12.5,24.25,-3.75],\"tags\":[\"render\",\"physics\",\"net\"]}\n";
    size_t      cap  = 110000u;
    uint8_t*    buf  = malloc(cap);
    if (!buf) {
        return nullptr;
    }
    size_t pos = 0u;
    for (size_t i = 0u; pos + 160u < cap; i++) {
        int n = snprintf((char*)buf + pos, cap - pos, tmpl, i, i % 16u);
        if (n <= 0) {
            break;
        }
        pos += (size_t)n;
    }
    *out_len = pos;
    return buf;
}

static void print_help(const char* argv0) {
    printf("Usage: %s [--iterations N] [--help]\n", argv0);
    printf("Benchmarks summa/deflate compress and decompress across DEFLATE, zlib, and gzip.\n");
}

int main(int argc, char** argv) {
    size_t iterations = 20u;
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

    size_t   corpus_len = 0u;
    uint8_t* corpus     = build_corpus(&corpus_len);
    if (!corpus) {
        fprintf(stderr, "failed to allocate benchmark corpus\n");
        return 1;
    }

    const int levels[] = {1, 6, 9};
    for (size_t li = 0u; li < sizeof(levels) / sizeof(levels[0]); li++) {
        int                         lvl   = levels[li];
        SummaDeflateCompressOptions copts = {.level = lvl};
        struct timespec             t0, t1;
        size_t                      out_len = 0u;

        timespec_get(&t0, TIME_UTC);
        for (size_t it = 0u; it < iterations; it++) {
            SummaDeflateResult r = summa_deflate_compress(corpus, corpus_len, &copts);
            out_len              = r.len;
            summa_deflate_result_free(&r);
        }
        timespec_get(&t1, TIME_UTC);
        double comp_ms   = elapsed_ms(t0, t1);
        double comp_mbps = ((double)corpus_len * (double)iterations) / (comp_ms * 1000.0);

        SummaDeflateResult sample = summa_deflate_compress(corpus, corpus_len, &copts);
        timespec_get(&t0, TIME_UTC);
        for (size_t it = 0u; it < iterations; it++) {
            SummaDeflateResult r = summa_deflate_decompress(sample.data, sample.len, nullptr);
            summa_deflate_result_free(&r);
        }
        timespec_get(&t1, TIME_UTC);
        summa_deflate_result_free(&sample);
        double dec_ms   = elapsed_ms(t0, t1);
        double dec_mbps = ((double)corpus_len * (double)iterations) / (dec_ms * 1000.0);

        printf("deflate_l%d_compress   corpus=%zu compressed=%zu ratio=%.3f ms=%.2f MBps=%.1f\n",
               lvl,
               corpus_len,
               out_len,
               (double)out_len / (double)corpus_len,
               comp_ms,
               comp_mbps);
        printf("deflate_l%d_decompress corpus=%zu ms=%.2f MBps=%.1f\n", lvl, corpus_len, dec_ms, dec_mbps);
    }

    {
        SummaDeflateCompressOptions copts = summa_deflate_compress_options_default();
        struct timespec             t0, t1;
        size_t                      z_len = 0u;
        size_t                      g_len = 0u;

        timespec_get(&t0, TIME_UTC);
        for (size_t it = 0u; it < iterations; it++) {
            SummaDeflateResult r = summa_zlib_compress(corpus, corpus_len, &copts);
            z_len                = r.len;
            summa_deflate_result_free(&r);
        }
        timespec_get(&t1, TIME_UTC);
        double zc_ms = elapsed_ms(t0, t1);

        SummaDeflateResult zsample = summa_zlib_compress(corpus, corpus_len, &copts);
        timespec_get(&t0, TIME_UTC);
        for (size_t it = 0u; it < iterations; it++) {
            SummaDeflateResult r = summa_zlib_decompress(zsample.data, zsample.len, nullptr);
            summa_deflate_result_free(&r);
        }
        timespec_get(&t1, TIME_UTC);
        summa_deflate_result_free(&zsample);
        double zd_ms = elapsed_ms(t0, t1);

        timespec_get(&t0, TIME_UTC);
        for (size_t it = 0u; it < iterations; it++) {
            SummaDeflateResult r = summa_gzip_compress(corpus, corpus_len, &copts);
            g_len                = r.len;
            summa_deflate_result_free(&r);
        }
        timespec_get(&t1, TIME_UTC);
        double gc_ms = elapsed_ms(t0, t1);

        SummaDeflateResult gsample = summa_gzip_compress(corpus, corpus_len, &copts);
        timespec_get(&t0, TIME_UTC);
        for (size_t it = 0u; it < iterations; it++) {
            SummaDeflateResult r = summa_gzip_decompress(gsample.data, gsample.len, nullptr);
            summa_deflate_result_free(&r);
        }
        timespec_get(&t1, TIME_UTC);
        summa_deflate_result_free(&gsample);
        double gd_ms = elapsed_ms(t0, t1);

        printf("zlib_l6_compress      corpus=%zu compressed=%zu ratio=%.3f ms=%.2f MBps=%.1f\n",
               corpus_len,
               z_len,
               (double)z_len / (double)corpus_len,
               zc_ms,
               ((double)corpus_len * (double)iterations) / (zc_ms * 1000.0));
        printf("zlib_l6_decompress    corpus=%zu ms=%.2f MBps=%.1f\n",
               corpus_len,
               zd_ms,
               ((double)corpus_len * (double)iterations) / (zd_ms * 1000.0));
        printf("gzip_l6_compress      corpus=%zu compressed=%zu ratio=%.3f ms=%.2f MBps=%.1f\n",
               corpus_len,
               g_len,
               (double)g_len / (double)corpus_len,
               gc_ms,
               ((double)corpus_len * (double)iterations) / (gc_ms * 1000.0));
        printf("gzip_l6_decompress    corpus=%zu ms=%.2f MBps=%.1f\n",
               corpus_len,
               gd_ms,
               ((double)corpus_len * (double)iterations) / (gd_ms * 1000.0));
    }

    free(corpus);
    return 0;
}
