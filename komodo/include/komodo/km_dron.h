#ifndef KM_DRON_H
#define KM_DRON_H

/* komodo/km_dron.h — the `komodo dron` command, which converts between DRON text and binary. */

#include <stdio.h>

/* `argv` holds only what follows `dron`. Returns the process exit code. */
int km_dron_command(int argc, const char* const* argv, FILE* out, FILE* err);

#endif /* KM_DRON_H */
