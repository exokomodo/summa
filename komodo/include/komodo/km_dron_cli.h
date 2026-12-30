/* The `komodo dron` command: converts DRON files between text and binary. */
#ifndef KOMODO_KM_DRON_CLI_H
#define KOMODO_KM_DRON_CLI_H

#include <stdio.h>

/*
 * Runs `komodo dron` with the arguments that follow the command name. Results go to `out`, errors to `err`.
 * Returns the exit code.
 */
int km_dron_cli(int argc, char* const* argv, FILE* out, FILE* err);

#endif /* KOMODO_KM_DRON_CLI_H */
