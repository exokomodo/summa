#ifndef STUDIO_STUDIO_HIERARCHY_H
#define STUDIO_STUDIO_HIERARCHY_H

/*
 * studio/studio_hierarchy.h — Studio Hierarchy (Scene Graph tree with expand/collapse
 * and drag-and-drop reparenting/reordering) & Entity Inspector + Scene Scheme REPL.
 */

#include <komodo/km_kernel.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <studio/studio_project.h>
#include <studio/studio_scene.h>

typedef struct {
    uint32_t entity_id;
    size_t   entity_idx;
    int      depth;
    KmRect   row_rect;
} StudioHierarchyRowHit;

typedef struct StudioHierarchyState {
    StudioSceneState* scene;
    StudioProject*    project;
    float             tree_scroll_y;
    float             insp_scroll_y;

    bool     drag_pending;
    bool     dragging;
    uint32_t drag_entity_id;
    size_t   drag_entity_idx;
    float    drag_start_x;
    float    drag_start_y;
    float    drag_cur_x;
    float    drag_cur_y;
    uint32_t drop_target_id;
    size_t   drop_target_idx;
    int      drop_mode; /* 0 = none, 1 = reparent (0=root), 2 = before, 3 = after */
    bool     drop_invalid;

    StudioHierarchyRowHit rows[STUDIO_SCENE_MAX_ENTITIES];
    size_t                row_count;
    KmRect                root_rect;
} StudioHierarchyState;

const KmAppKernelVTable* studio_hierarchy_kernel_vtable(void);
void    studio_hierarchy_bind(StudioHierarchyState* h, StudioSceneState* scene, StudioProject* project);
int32_t studio_hierarchy_hit_entity_at(const StudioHierarchyState* h, float x, float y);

#endif /* STUDIO_STUDIO_HIERARCHY_H */
