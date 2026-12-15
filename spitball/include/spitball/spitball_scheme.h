#ifndef SPITBALL_SPITBALL_SCHEME_H
#define SPITBALL_SPITBALL_SCHEME_H

/*
 * spitball/spitball_scheme.h — R7RS Scheme native physics bindings for
 * summa/spitball (3D) and summa/spitflat (2D) registered via Komodo.
 */

#include <komodo/km_cartridge.h>
#include <stdbool.h>
#include <stddef.h>

typedef struct SpitballSchemeContext SpitballSchemeContext;

SpitballSchemeContext* spitball_scheme_context_create(void);
void                   spitball_scheme_context_destroy(SpitballSchemeContext* ctx);
bool                   spitball_scheme_register(KmCartridge* cart, SpitballSchemeContext* ctx);

size_t spitball_scheme_active_3d_worlds(const SpitballSchemeContext* ctx);
size_t spitball_scheme_active_2d_worlds(const SpitballSchemeContext* ctx);

#endif /* SPITBALL_SPITBALL_SCHEME_H */
