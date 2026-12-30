#ifndef KOMODO_KM_WORLD_H
#define KOMODO_KM_WORLD_H

/*
 * km_world.h — the per-cell and per-entity loops behind (komodo world) and (komodo editor), private to
 * //komodo:scheme. A layer is a bytevector of width * height cells in rows; an entity is a vector
 * #(id kind x y z angle props). The libraries themselves are in komodo/lisp/komodo/.
 */

#include <komodo/km_engine.h>
#include <stdbool.h>
#include <summa/scheme/scheme.h>

/* Defines the natives of the (komodo internal) library. `engine` must outlive `env`. */
bool km_world_register(SummaSchemeEnvironment env, KmEngine* engine);

#endif /* KOMODO_KM_WORLD_H */
