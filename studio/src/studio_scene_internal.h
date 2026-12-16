#ifndef STUDIO_SCENE_INTERNAL_H
#define STUDIO_SCENE_INTERNAL_H

#include <stddef.h>
#include <studio/studio_scene.h>

void studio_scene_fmt_num(float v, char* out, size_t cap);
void studio_scene_kebab_slug(const char* name, char* out, size_t cap);
void studio_scene_entity_slug(const StudioSceneState* st, size_t idx, char* out, size_t cap);

#endif /* STUDIO_SCENE_INTERNAL_H */
