#include <stdint.h>

uint32_t    mod_abi_version(void);
int         mod_step(int* acc, int delta);
const char* mod_name(void);
int         mod_extra(void);

uint32_t mod_abi_version(void) {
    return 1u;
}

int mod_step(int* acc, int delta) {
    *acc += delta + 1;
    return *acc;
}

const char* mod_name(void) {
    return "v1";
}

int mod_extra(void) {
    return 10;
}
