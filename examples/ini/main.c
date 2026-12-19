#define SUMMA_INI_IMPLEMENTATION
#include <summa/ini/ini.h>

#include <stdio.h>
#include <string.h>

static const char* lookup_env(const char* name, size_t len, void* userdata) {
    (void)userdata;
    if (len == 3u && memcmp(name, "ENV", 3u) == 0) {
        return "staging";
    }
    return nullptr;
}

int main(void) {
    static const char CFG[] = "[server]\n"
                              "host = 127.0.0.1\n"
                              "port = 8080\n"
                              "tls = yes\n"
                              "timeout = 1.5\n";

    static const char DOTENV[] = "export APP_ENV=${ENV:-dev}\n"
                                 "API_URL=https://${APP_ENV}.example.com/v1\n";

    SummaIniDoc   cfg = {0};
    SummaIniDoc   ov  = {0};
    SummaIniDoc   env = {0};
    SummaIniError err = {0};

    if (summa_ini_parse_cstr(CFG, nullptr, &cfg, &err) != SUMMA_INI_OK) {
        return 1;
    }
    summa_ini_init(&ov, false);
    (void)summa_ini_set(&ov, "server", "port", "9090");
    (void)summa_ini_merge(&cfg, &ov, true);

    int64_t port = 0;
    bool    tls  = false;
    double  to   = 0.0;
    (void)summa_ini_get_i64(&cfg, "server", "port", &port);
    (void)summa_ini_get_bool(&cfg, "server", "tls", &tls);
    (void)summa_ini_get_double(&cfg, "server", "timeout", &to);
    printf("server %s:%lld tls=%d timeout=%.1f\n",
           summa_ini_get(&cfg, "server", "host", ""),
           (long long)port,
           tls ? 1 : 0,
           to);

    if (summa_ini_parse_dotenv(DOTENV, strlen(DOTENV), lookup_env, nullptr, &env, &err) == SUMMA_INI_OK) {
        printf("api_url=%s\n", summa_ini_get(&env, "", "API_URL", ""));
    }

    SummaIniBuffer out = {0};
    if (summa_ini_write(&cfg, false, &out) == SUMMA_INI_OK) {
        printf("---\n%s", out.data);
        summa_ini_buffer_free(&out);
    }

    summa_ini_free(&env);
    summa_ini_free(&ov);
    summa_ini_free(&cfg);
    return 0;
}
