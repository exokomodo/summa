#include <stdint.h>

uint32_t    mod_abi_version(void);
const char* mod_name(void);

uint32_t mod_abi_version(void) {
    return 1u;
}

const char* mod_name(void) {
    return "partial";
}
