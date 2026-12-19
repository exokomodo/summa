#define SUMMA_SEMVER_IMPLEMENTATION
#include <summa/semver/semver.h>

#include <stdio.h>
#include <string.h>

int main(void) {
    const char*       candidates[] = {"0.9.0", "1.2.0", "1.8.4", "2.0.0-alpha.1", "2.1.0"};
    const char*       range_str    = "^1.0.0";
    SummaSemver       vers[5]      = {0};
    SummaSemverRange* rng          = nullptr;

    for (size_t i = 0u; i < 5u; ++i) {
        if (summa_semver_parse_cstr(candidates[i], &vers[i]) != SUMMA_SEMVER_OK) {
            return 1;
        }
    }
    if (summa_semver_range_parse(range_str, strlen(range_str), &rng) != SUMMA_SEMVER_OK) {
        for (size_t i = 0u; i < 5u; ++i) {
            summa_semver_free(&vers[i]);
        }
        return 1;
    }

    size_t best = summa_semver_max_satisfying(vers, 5u, rng, false);
    if (best != SIZE_MAX) {
        SummaSemverBuffer buf = {0};
        if (summa_semver_format(&vers[best], &buf) == SUMMA_SEMVER_OK) {
            printf("max satisfying %s: %s\n", range_str, buf.data);
            summa_semver_buffer_free(&buf);
        }
    }

    summa_semver_range_free(rng);
    for (size_t i = 0u; i < 5u; ++i) {
        summa_semver_free(&vers[i]);
    }
    return 0;
}
