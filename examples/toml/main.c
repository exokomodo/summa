#define SUMMA_TOML_IMPLEMENTATION
#include <summa/toml/toml.h>

#include <stdio.h>

int main(void) {
    const char* input = "name = \"summa\"\n"
                        "[server]\n"
                        "host = \"127.0.0.1\"\n"
                        "port = 8080\n"
                        "[[routes]]\n"
                        "path = \"/health\"\n";

    SummaTomlResult res = summa_toml_parse_cstr(input);
    if (!res.ok) {
        fprintf(stderr, "parse error (%zu:%zu): %s\n", res.error.line, res.error.col, res.error.message);
        return 1;
    }

    const SummaTomlValue* host = summa_toml_path_get(&res.value, "server.host");
    const SummaTomlValue* port = summa_toml_path_get(&res.value, "server.port");
    printf("Server: %s:%lld\n",
           host && host->type == SUMMA_TOML_STRING ? host->as.string.data : "unknown",
           port && port->type == SUMMA_TOML_INT ? (long long)port->as.integer : 0LL);

    SummaTomlValue* server = summa_toml_table_get_mut(&res.value, "server");
    if (server) {
        summa_toml_table_set(server, "tls", summa_toml_bool(true));
    }

    SummaTomlStringResult out = summa_toml_stringify(&res.value);
    if (out.ok) {
        printf("--- Serialized TOML ---\n%s", out.data);
        summa_toml_free_string(&out);
    }

    summa_toml_free(&res.value);
    return 0;
}
