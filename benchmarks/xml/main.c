#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_TIME_IMPLEMENTATION
#define SUMMA_XML_IMPLEMENTATION
#include <summa/time/time.h>

#include <summa/xml/xml.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(const char* prog) {
    printf("Usage: %s [--iterations N] [--help]\n", prog);
}

static bool count_elem(const char* name, const SummaXmlAttr* attrs, size_t ac, void* ud) {
    (void)name;
    (void)attrs;
    (void)ac;
    (*(size_t*)ud)++;
    return true;
}

int main(int argc, char** argv) {
    int iterations = 2000;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage(argv[0]);
            return 0;
        }
        if (strcmp(argv[i], "--iterations") == 0 && i + 1 < argc) {
            iterations = atoi(argv[++i]);
            if (iterations <= 0) {
                fprintf(stderr, "error: --iterations must be positive\n");
                return 2;
            }
            continue;
        }
        fprintf(stderr, "unknown option: %s\n", argv[i]);
        print_usage(argv[0]);
        return 2;
    }

    const char* doc  = "<catalog version=\"1\">"
                       "<item id=\"1\" kind=\"lib\"><name>cbor</name><desc>RFC 8949 &amp; COSE</desc></item>"
                       "<item id=\"2\" kind=\"lib\"><name>dns</name><desc>RFC 1035 resolver</desc></item>"
                       "<item id=\"3\" kind=\"lib\"><name>xml</name><desc>XML 1.0 canonical</desc></item>"
                       "</catalog>";
    size_t      dlen = strlen(doc);

    volatile size_t sink = 0u;
    SummaStopwatch  sw   = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaXmlParseResult pr = summa_xml_parse(doc, dlen, nullptr);
        if (pr.status == SUMMA_XML_OK) {
            sink += pr.doc.root->child_count;
            summa_xml_doc_free(&pr.doc);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "xml-parse-dom", iterations, summa_stopwatch_elapsed_ms(&sw));

    SummaXmlStreamCallbacks cbs = {.on_start_element = count_elem};
    sw                          = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        size_t cnt = 0u;
        if (summa_xml_parse_stream(doc, dlen, nullptr, &cbs, &cnt) == SUMMA_XML_OK)
            sink += cnt;
    }
    printf("%-18s %8d iters  %8.2f ms\n", "xml-parse-stream", iterations, summa_stopwatch_elapsed_ms(&sw));

    SummaXmlParseResult  base  = summa_xml_parse(doc, dlen, nullptr);
    SummaXmlWriteOptions wopts = {.canonical = true};
    sw                         = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        char*  out = nullptr;
        size_t ol  = 0u;
        if (summa_xml_write_doc(&base.doc, &wopts, &out, &ol)) {
            sink += ol;
            free(out);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "xml-write-canon", iterations, summa_stopwatch_elapsed_ms(&sw));

    summa_xml_doc_free(&base.doc);
    (void)sink;
    return 0;
}
