#define SUMMA_DEFLATE_IMPLEMENTATION
#include <summa/deflate/deflate.h>

#include <stdio.h>
#include <string.h>

int main(void) {
    const char*  sample     = "summa/deflate: zero-dependency C23 DEFLATE/zlib/gzip example! "
                              "summa/deflate: zero-dependency C23 DEFLATE/zlib/gzip example!\n";
    const size_t sample_len = strlen(sample);

    SummaDeflateCompressOptions   copts = summa_deflate_compress_options_default();
    SummaDeflateDecompressOptions dopts = summa_deflate_decompress_options_default();
    dopts.reject_trailing               = true;

    SummaDeflateResult raw = summa_deflate_compress((const uint8_t*)sample, sample_len, &copts);
    SummaDeflateResult zlb = summa_zlib_compress((const uint8_t*)sample, sample_len, &copts);
    SummaGzipHeader    hdr = {
        .filename     = "sample.txt",
        .comment      = "summa/deflate example",
        .include_hcrc = true,
    };
    SummaDeflateResult gz = summa_gzip_compress_ex((const uint8_t*)sample, sample_len, &copts, &hdr);

    if (raw.error != SUMMA_DEFLATE_OK || zlb.error != SUMMA_DEFLATE_OK || gz.error != SUMMA_DEFLATE_OK) {
        fprintf(stderr, "compression failed\n");
        summa_deflate_result_free(&raw);
        summa_deflate_result_free(&zlb);
        summa_deflate_result_free(&gz);
        return 1;
    }

    SummaDeflateResult raw_dec = summa_deflate_decompress(raw.data, raw.len, &dopts);
    SummaDeflateResult zlb_dec = summa_zlib_decompress(zlb.data, zlb.len, &dopts);
    SummaDeflateResult gz_dec  = summa_gzip_decompress(gz.data, gz.len, &dopts);

    int ok = (raw_dec.error == SUMMA_DEFLATE_OK && raw_dec.len == sample_len && zlb_dec.error == SUMMA_DEFLATE_OK &&
              zlb_dec.len == sample_len && gz_dec.error == SUMMA_DEFLATE_OK && gz_dec.len == sample_len &&
              memcmp(gz_dec.data, sample, sample_len) == 0);

    printf("Input: %zu bytes (CRC-32=0x%08X, Adler-32=0x%08X)\n",
           sample_len,
           summa_deflate_crc32(0u, (const uint8_t*)sample, sample_len),
           summa_deflate_adler32(SUMMA_DEFLATE_ADLER32_INIT, (const uint8_t*)sample, sample_len));
    printf("DEFLATE: %zu bytes -> ok=%s\n", raw.len, ok ? "true" : "false");
    printf("zlib:    %zu bytes -> ok=%s\n", zlb.len, ok ? "true" : "false");
    printf("gzip:    %zu bytes -> ok=%s\n", gz.len, ok ? "true" : "false");

    summa_deflate_result_free(&raw);
    summa_deflate_result_free(&zlb);
    summa_deflate_result_free(&gz);
    summa_deflate_result_free(&raw_dec);
    summa_deflate_result_free(&zlb_dec);
    summa_deflate_result_free(&gz_dec);
    return ok ? 0 : 1;
}
