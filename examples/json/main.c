#define SUMMA_JSON_IMPLEMENTATION
#include <summa/json/json.h>

#include <stdio.h>

int main(void) {
    const char* raw_json = "{\n"
                           "  \"service\": \"summa\",\n"
                           "  \"version\": 1,\n"
                           "  \"features\": [\"parser\", \"dom\"],\n"
                           "  \"deprecated\": true\n"
                           "}\n";

    SummaJsonResult parsed = summa_json_parse_cstr(raw_json);
    if (!parsed.ok) {
        fprintf(stderr,
                "parse error at %zu:%zu (offset %zu): %s\n",
                parsed.error.line,
                parsed.error.col,
                parsed.error.offset,
                parsed.error.message);
        return 1;
    }

    const SummaJsonValue* service = summa_json_object_get(&parsed.value, "service");
    if (service && service->type == SUMMA_JSON_STRING) {
        printf("Loaded service: %s\n", service->as.string.data);
    }

    /* Mutate the parsed DOM: update a key, add a key, append to an array, remove a key */
    if (!summa_json_object_set(&parsed.value, "version", summa_json_number(2.0)) ||
        !summa_json_object_set(&parsed.value, "rfc", summa_json_number(8259.0))) {
        fprintf(stderr, "failed to update object\n");
        summa_json_free(&parsed.value);
        return 1;
    }

    SummaJsonValue* features = summa_json_object_get_mut(&parsed.value, "features");
    if (!features || !summa_json_array_push(features, summa_json_string("serializer"))) {
        fprintf(stderr, "failed to push feature\n");
        summa_json_free(&parsed.value);
        return 1;
    }

    summa_json_object_remove(&parsed.value, "deprecated");

    SummaJsonStringResult out = summa_json_stringify(&parsed.value, true);
    if (!out.ok) {
        fprintf(stderr, "stringify failed\n");
        summa_json_free(&parsed.value);
        return 1;
    }

    printf("Mutated JSON (%zu bytes):\n%s\n", out.len, out.data);

    summa_json_free_string(&out);
    summa_json_free(&parsed.value);
    return 0;
}
