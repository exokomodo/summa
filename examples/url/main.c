#define SUMMA_URL_IMPLEMENTATION
#include <summa/url/url.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void) {
    SummaUrl base = {0};
    SummaUrl rel  = {0};
    SummaUrl res  = {0};

    if (!summa_url_parse_cstr("HTTPS://Example.COM:443/v1/users/profile?tab=overview", &base) ||
        !summa_url_parse_cstr("../settings/./billing?plan=pro#cards", &rel) || !summa_url_resolve(&base, &rel, &res) ||
        !summa_url_normalize(&res)) {
        fprintf(stderr, "url operation failed\n");
        summa_url_free(&base);
        summa_url_free(&rel);
        summa_url_free(&res);
        return 1;
    }

    SummaUrlQuery q = {0};
    if (summa_url_query_parse(res.query, res.query ? strlen(res.query) : 0u, &q)) {
        summa_url_query_append(&q, "currency", "USD");
        summa_url_set_query(&res, &q);
        summa_url_query_free(&q);
    }

    char* formatted = summa_url_format(&res, nullptr);
    char* origin    = summa_url_origin(&res, nullptr);
    printf("Resolved   : %s\n", formatted ? formatted : "");
    printf("Origin     : %s\n", origin ? origin : "");

    free(formatted);
    free(origin);
    summa_url_free(&base);
    summa_url_free(&rel);
    summa_url_free(&res);
    return 0;
}
