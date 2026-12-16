#ifndef STUDIO_STUDIO_EXPORT_H
#define STUDIO_STUDIO_EXPORT_H

/*
 * studio/studio_export.h — exports a Studio project to a runnable Komodo cartridge
 * directory and a self-contained PKZIP (.zip) bundle containing DRON files + assets.
 */

#include <stdbool.h>
#include <stddef.h>

struct StudioApp;

bool studio_export_cartridge_dir(struct StudioApp* app, const char* dst_dir, char* err_buf, size_t err_cap);
bool studio_export_zip_bundle(struct StudioApp* app, const char* zip_path, char* err_buf, size_t err_cap);

#endif /* STUDIO_STUDIO_EXPORT_H */
