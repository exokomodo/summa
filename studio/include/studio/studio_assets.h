#ifndef STUDIO_STUDIO_ASSETS_H
#define STUDIO_STUDIO_ASSETS_H

/*
 * studio/studio_assets.h — deterministic cross-pane asset hot-reload bus (T_MAIN Phase 3).
 */

#include <komodo/km_kernel.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    STUDIO_ASSET_MAX_ENTRIES = 64,
};

typedef struct {
    bool                 active;
    char                 kind[32];
    char                 name[128];
    uint64_t             version;
    int                  source_ws;
    void*                payload;
    size_t               payload_size;
    KmAssetPayloadFreeFn free_fn;
} StudioAssetEntry;

typedef struct {
    size_t   entry_index;
    int      source_ws;
    uint64_t version;
} StudioAssetPending;

typedef struct {
    StudioAssetEntry   entries[STUDIO_ASSET_MAX_ENTRIES];
    size_t             entry_count;
    StudioAssetPending pending[STUDIO_ASSET_MAX_ENTRIES];
    size_t             pending_count;
    uint64_t           total_published;
    uint64_t           total_dispatched;
} StudioAssetBus;

void studio_asset_bus_init(StudioAssetBus* bus);
void studio_asset_bus_free(StudioAssetBus* bus);

bool studio_asset_bus_publish(StudioAssetBus*      bus,
                              int                  source_ws,
                              const char*          kind,
                              const char*          name,
                              uint64_t             version,
                              void*                owned_payload,
                              size_t               payload_size,
                              KmAssetPayloadFreeFn free_fn);

const StudioAssetEntry* studio_asset_bus_find(const StudioAssetBus* bus, const char* kind, const char* name);

void studio_asset_bus_dispatch_pending(StudioAssetBus* bus, KmAppKernel* kernels, size_t kernel_count);

#endif /* STUDIO_STUDIO_ASSETS_H */
