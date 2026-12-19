#define SUMMA_YAML_IMPLEMENTATION
#include <summa/yaml/yaml.h>

#include <stdio.h>
#include <string.h>

int main(void) {
    static const char CFG[] = "defaults: &defs\n"
                              "  host: localhost\n"
                              "  tls: true\n"
                              "service:\n"
                              "  <<: *defs\n"
                              "  port: 8443\n"
                              "  banner: |\n"
                              "    summa yaml\n"
                              "    ready\n";

    SummaYamlValue doc = summa_yaml_null();
    SummaYamlError err = summa_yaml_parse(CFG, strlen(CFG), nullptr, &doc, nullptr);
    if (err != SUMMA_YAML_OK) {
        fprintf(stderr, "parse error: %s\n", summa_yaml_error_str(err));
        return 1;
    }

    SummaYamlBuffer out = {0};
    err                 = summa_yaml_emit(&doc, nullptr, &out);
    summa_yaml_value_free(&doc);
    if (err != SUMMA_YAML_OK) {
        fprintf(stderr, "emit error: %s\n", summa_yaml_error_str(err));
        return 1;
    }
    printf("%s", out.data);
    summa_yaml_buffer_free(&out);
    return 0;
}
