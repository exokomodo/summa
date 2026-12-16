#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <studio/studio_assets.h>

static void studio_free_payload(void* payload, KmAssetPayloadFreeFn free_fn) {
    if (!payload)
        return;
    if (free_fn)
        free_fn(payload);
    else
        free(payload);
}

void studio_asset_bus_init(StudioAssetBus* bus) {
    if (!bus)
        return;
    memset(bus, 0, sizeof(*bus));
}

void studio_asset_bus_free(StudioAssetBus* bus) {
    if (!bus)
        return;
    for (size_t i = 0; i < STUDIO_ASSET_MAX_ENTRIES; ++i) {
        if (bus->entries[i].active && bus->entries[i].payload) {
            studio_free_payload(bus->entries[i].payload, bus->entries[i].free_fn);
        }
        bus->entries[i].payload = nullptr;
        bus->entries[i].active  = false;
    }
    memset(bus, 0, sizeof(*bus));
}

bool studio_asset_bus_publish(StudioAssetBus*      bus,
                              int                  source_ws,
                              const char*          kind,
                              const char*          name,
                              uint64_t             version,
                              void*                owned_payload,
                              size_t               payload_size,
                              KmAssetPayloadFreeFn free_fn) {
    if (!bus || !kind || !*kind) {
        studio_free_payload(owned_payload, free_fn);
        return false;
    }
    const char* safe_name = (name && *name) ? name : kind;

    size_t idx   = STUDIO_ASSET_MAX_ENTRIES;
    bool   found = false;
    for (size_t i = 0; i < bus->entry_count; ++i) {
        if (bus->entries[i].active && strcmp(bus->entries[i].kind, kind) == 0 &&
            strcmp(bus->entries[i].name, safe_name) == 0) {
            idx   = i;
            found = true;
            break;
        }
    }
    if (!found) {
        if (bus->entry_count >= STUDIO_ASSET_MAX_ENTRIES) {
            studio_free_payload(owned_payload, free_fn);
            return false;
        }
        idx = bus->entry_count++;
        memset(&bus->entries[idx], 0, sizeof(bus->entries[idx]));
        snprintf(bus->entries[idx].kind, sizeof(bus->entries[idx].kind), "%.31s", kind);
        snprintf(bus->entries[idx].name, sizeof(bus->entries[idx].name), "%.127s", safe_name);
    } else if (bus->entries[idx].payload) {
        studio_free_payload(bus->entries[idx].payload, bus->entries[idx].free_fn);
    }

    StudioAssetEntry* e = &bus->entries[idx];
    e->active           = true;
    e->source_ws        = source_ws;
    e->version          = (version > e->version) ? version : (e->version + 1u);
    e->payload          = owned_payload;
    e->payload_size     = payload_size;
    e->free_fn          = free_fn;

    bus->total_published++;

    bool merged = false;
    for (size_t p = 0; p < bus->pending_count; ++p) {
        if (bus->pending[p].entry_index == idx) {
            bus->pending[p].source_ws = source_ws;
            bus->pending[p].version   = e->version;
            merged                    = true;
            break;
        }
    }
    if (!merged && bus->pending_count < STUDIO_ASSET_MAX_ENTRIES) {
        bus->pending[bus->pending_count++] = (StudioAssetPending){
            .entry_index = idx,
            .source_ws   = source_ws,
            .version     = e->version,
        };
    }
    return true;
}

const StudioAssetEntry* studio_asset_bus_find(const StudioAssetBus* bus, const char* kind, const char* name) {
    if (!bus || !kind)
        return nullptr;
    for (size_t i = 0; i < bus->entry_count; ++i) {
        const StudioAssetEntry* e = &bus->entries[i];
        if (!e->active)
            continue;
        if (strcmp(e->kind, kind) != 0)
            continue;
        if (!name || strcmp(e->name, name) == 0)
            return e;
    }
    return nullptr;
}

void studio_asset_bus_dispatch_pending(StudioAssetBus* bus, KmAppKernel* kernels, size_t kernel_count) {
    if (!bus || !kernels || bus->pending_count == 0u)
        return;

    for (size_t p = 0; p < bus->pending_count; ++p) {
        size_t idx = bus->pending[p].entry_index;
        if (idx >= bus->entry_count || !bus->entries[idx].active)
            continue;
        const StudioAssetEntry* e = &bus->entries[idx];
        for (size_t k = 0; k < kernel_count; ++k) {
            if ((int)k == bus->pending[p].source_ws)
                continue;
            if (!kernels[k].vt || !kernels[k].state || !kernels[k].vt->on_asset_event)
                continue;
            kernels[k].vt->on_asset_event(kernels[k].state, e->kind, e->name, e->version, e->payload, e->payload_size);
        }
        bus->total_dispatched++;
    }
    bus->pending_count = 0u;
}
