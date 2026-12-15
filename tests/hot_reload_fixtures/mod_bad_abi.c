#include <stdint.h>

uint32_t    mod_abi_version(void);
int         mod_step(int* acc, int delta);
const char* mod_name(void);
int         mod_extra(void);

uint32_t mod_abi_version(void) {
    return 99u;
}

int mod_step(int* acc, int delta) {
    *acc += delta * 100;
    return *acc;
}

const char* mod_name(void) {
    return "bad_abi";
}

int mod_extra(void) {
    return 990;
}
