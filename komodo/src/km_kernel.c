#include <komodo/km_audio.h>
#include <komodo/km_kernel.h>
#include <komodo/km_texture.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char* km_surface_clip_get(void* userdata) {
    KmPaneSurface* surf = userdata;
    if (!surf)
        return nullptr;
    const char* src = surf->has_clipboard_write ? surf->clipboard_write : surf->clipboard_snapshot;
    size_t      n   = strlen(src);
    char*       out = malloc(n + 1u);
    if (out)
        memcpy(out, src, n + 1u);
    return out;
}

static bool km_surface_clip_set(const char* text, void* userdata) {
    KmPaneSurface* surf = userdata;
    if (!surf || !text)
        return false;
    km_pane_surface_set_clipboard(surf, text);
    return true;
}

static void km_surface_free_pending_tex_and_audio(KmPaneSurface* surf) {
    for (size_t i = 0; i < surf->staged_tex_count; ++i) {
        free(surf->staged_tex[i].rgba);
        surf->staged_tex[i].rgba = nullptr;
    }
    surf->staged_tex_count = 0u;
    for (size_t i = 0; i < surf->staged_audio_count; ++i) {
        free(surf->staged_audio[i].samples);
        surf->staged_audio[i].samples = nullptr;
    }
    surf->staged_audio_count = 0u;
}

void km_pane_surface_init(KmPaneSurface* surf, KmRect viewport, const KmFontStore* fonts) {
    if (!surf)
        return;
    memset(surf, 0, sizeof(*surf));
    km_draw_init(&surf->dl);
    km_ui_init(&surf->ui);
    surf->viewport     = viewport;
    surf->fonts        = fonts;
    surf->pane_focused = true;
    km_ui_begin(&surf->ui, &surf->dl, &surf->input);
    km_ui_bind_fonts(&surf->ui, fonts);
    km_ui_bind_clipboard(&surf->ui, km_surface_clip_get, km_surface_clip_set, surf);
    atomic_init(&surf->last_tick_us, 0u);
    atomic_init(&surf->last_worker_id, 0);
}

void km_pane_surface_reset_frame(KmPaneSurface*      surf,
                                 KmRect              viewport,
                                 const KmFontStore*  fonts,
                                 const KmInputState* input,
                                 float               pixel_scale,
                                 const char*         clipboard_snap) {
    if (!surf)
        return;
    km_surface_free_pending_tex_and_audio(surf);
    km_pane_surface_clear_staged_assets(surf);
    surf->has_clipboard_write  = false;
    surf->clipboard_write[0]   = '\0';
    surf->has_open_request     = false;
    surf->open_request_kind[0] = '\0';
    surf->open_request_path[0] = '\0';

    if (clipboard_snap) {
        snprintf(surf->clipboard_snapshot, sizeof(surf->clipboard_snapshot), "%.4095s", clipboard_snap);
    } else {
        surf->clipboard_snapshot[0] = '\0';
    }

    surf->viewport     = viewport;
    surf->fonts        = fonts;
    surf->pane_focused = true;
    if (input) {
        surf->input = *input;
    } else {
        memset(&surf->input, 0, sizeof(surf->input));
    }

    km_draw_reset(&surf->dl);
    km_ui_begin(&surf->ui, &surf->dl, &surf->input);
    km_ui_set_pixel_scale(&surf->ui, pixel_scale);
    km_ui_bind_fonts(&surf->ui, fonts);
    km_ui_bind_clipboard(&surf->ui, km_surface_clip_get, km_surface_clip_set, surf);
}

void km_pane_surface_clear_staged_assets(KmPaneSurface* surf) {
    if (!surf)
        return;
    for (size_t i = 0; i < surf->staged_asset_count; ++i) {
        if (surf->staged_assets[i].payload && surf->staged_assets[i].free_fn) {
            surf->staged_assets[i].free_fn(surf->staged_assets[i].payload);
        }
        surf->staged_assets[i].payload = nullptr;
    }
    surf->staged_asset_count = 0u;
}

void km_pane_surface_free(KmPaneSurface* surf, KmEngine* eng_for_cleanup) {
    if (!surf)
        return;
    km_surface_free_pending_tex_and_audio(surf);
    km_pane_surface_clear_staged_assets(surf);
    if (eng_for_cleanup) {
        for (uint32_t i = 0; i < KM_SURFACE_PREVIEW_SLOTS; ++i) {
            if (surf->preview_sounds[i] != 0u) {
                km_audio_destroy_sound(&eng_for_cleanup->audio, surf->preview_sounds[i]);
                surf->preview_sounds[i] = 0u;
            }
        }
    }
    km_draw_free(&surf->dl);
    memset(surf, 0, sizeof(*surf));
}

KmTextureId km_pane_surface_stage_texture_rgba8(KmPaneSurface*  surf,
                                                KmTextureId*    persistent_id,
                                                uint32_t        width,
                                                uint32_t        height,
                                                KmTextureFilter filter,
                                                const uint8_t*  rgba) {
    if (!surf || width == 0u || height == 0u || !rgba)
        return persistent_id ? *persistent_id : 0u;
    if (surf->staged_tex_count >= KM_SURFACE_MAX_TEX_OPS)
        return persistent_id ? *persistent_id : 0u;

    size_t sz = (size_t)width * (size_t)height * 4u;
    if (sz == 0u)
        return persistent_id ? *persistent_id : 0u;

    /* Coalesce updates to same target pointer within one frame */
    size_t slot = surf->staged_tex_count;
    for (size_t i = 0; i < surf->staged_tex_count; ++i) {
        if (!surf->staged_tex[i].destroy && surf->staged_tex[i].id_ptr == persistent_id && persistent_id != nullptr) {
            free(surf->staged_tex[i].rgba);
            surf->staged_tex[i].rgba = nullptr;
            slot                     = i;
            break;
        }
    }

    uint8_t* copy = malloc(sz);
    if (!copy)
        return persistent_id ? *persistent_id : 0u;
    memcpy(copy, rgba, sz);

    KmTextureId cur_id   = persistent_id ? *persistent_id : 0u;
    KmTextureId sentinel = (cur_id == 0u) ? (KmTextureId)(0x80000000u | (uint32_t)slot) : cur_id;

    surf->staged_tex[slot] = (KmStagedTexOp){
        .id_ptr   = persistent_id,
        .sentinel = sentinel,
        .width    = width,
        .height   = height,
        .filter   = filter,
        .rgba     = copy,
        .destroy  = false,
    };
    if (slot == surf->staged_tex_count)
        surf->staged_tex_count++;
    return sentinel;
}

void km_pane_surface_stage_texture_destroy(KmPaneSurface* surf, KmTextureId id) {
    if (!surf || id == 0u || surf->staged_tex_count >= KM_SURFACE_MAX_TEX_OPS)
        return;
    surf->staged_tex[surf->staged_tex_count++] = (KmStagedTexOp){
        .destroy    = true,
        .destroy_id = id,
    };
}

bool km_pane_surface_stage_audio_play(KmPaneSurface* surf,
                                      const float*   samples,
                                      uint32_t       frame_count,
                                      uint32_t       channels,
                                      uint32_t       sample_rate,
                                      float          volume,
                                      float          pan) {
    if (!surf || !samples || frame_count == 0u || (channels != 1u && channels != 2u))
        return false;
    if (surf->staged_audio_count >= KM_SURFACE_MAX_AUDIO_OPS)
        return false;
    size_t total = (size_t)frame_count * (size_t)channels;
    float* copy  = malloc(total * sizeof(float));
    if (!copy)
        return false;
    memcpy(copy, samples, total * sizeof(float));
    surf->staged_audio[surf->staged_audio_count++] = (KmStagedAudioOp){
        .samples     = copy,
        .frame_count = frame_count,
        .channels    = channels,
        .sample_rate = sample_rate ? sample_rate : KM_AUDIO_SAMPLE_RATE,
        .volume      = volume,
        .pan         = pan,
    };
    return true;
}

bool km_pane_surface_stage_asset_publish(KmPaneSurface*       surf,
                                         const char*          kind,
                                         const char*          name,
                                         uint64_t             version,
                                         void*                owned_payload,
                                         size_t               payload_size,
                                         KmAssetPayloadFreeFn free_fn) {
    if (!surf || !kind || !name || surf->staged_asset_count >= KM_SURFACE_MAX_ASSETS) {
        if (owned_payload && free_fn)
            free_fn(owned_payload);
        return false;
    }
    KmStagedAssetEvent* ev = &surf->staged_assets[surf->staged_asset_count++];
    memset(ev, 0, sizeof(*ev));
    snprintf(ev->kind, sizeof(ev->kind), "%.31s", kind);
    snprintf(ev->name, sizeof(ev->name), "%.127s", name);
    ev->version      = version;
    ev->payload      = owned_payload;
    ev->payload_size = payload_size;
    ev->free_fn      = free_fn;
    return true;
}

void km_pane_surface_set_clipboard(KmPaneSurface* surf, const char* text) {
    if (!surf || !text)
        return;
    snprintf(surf->clipboard_write, sizeof(surf->clipboard_write), "%.4095s", text);
    surf->has_clipboard_write = true;
}

void km_pane_surface_request_open(KmPaneSurface* surf, const char* kind, const char* path) {
    if (!surf || !path)
        return;
    surf->has_open_request = true;
    snprintf(surf->open_request_kind, sizeof(surf->open_request_kind), "%.31s", kind ? kind : "");
    snprintf(surf->open_request_path, sizeof(surf->open_request_path), "%.511s", path);
}

static void km_surface_patch_dl_tex_id(KmDrawList* dl, KmTextureId old_id, KmTextureId new_id) {
    if (!dl || old_id == new_id)
        return;
    for (size_t i = 0; i < dl->count; ++i) {
        if (dl->cmds[i].kind == KM_CMD_SPRITE && dl->cmds[i].as.sprite.texture == old_id)
            dl->cmds[i].as.sprite.texture = new_id;
        else if (dl->cmds[i].kind == KM_CMD_INSTANCES && dl->cmds[i].as.instances.texture == old_id)
            dl->cmds[i].as.instances.texture = new_id;
    }
}

void km_pane_surface_commit_to_engine(KmPaneSurface* surf, KmEngine* eng) {
    if (!surf || !eng)
        return;

    for (size_t i = 0; i < surf->staged_tex_count; ++i) {
        KmStagedTexOp* op = &surf->staged_tex[i];
        if (op->destroy) {
            km_texture_destroy(&eng->textures, op->destroy_id);
            continue;
        }
        if (!op->rgba)
            continue;

        KmTextureId cur_id = op->id_ptr ? *op->id_ptr : 0u;
        if (cur_id != 0u && (cur_id & 0x80000000u) == 0u) {
            const KmTexture* cur = km_texture_get(&eng->textures, cur_id);
            if (cur && cur->width == op->width && cur->height == op->height) {
                km_texture_update_rgba(&eng->textures, cur_id, 0u, 0u, op->width, op->height, op->rgba);
            } else {
                km_texture_destroy(&eng->textures, cur_id);
                cur_id = km_texture_create_rgba(&eng->textures, op->width, op->height, op->rgba, op->filter);
            }
        } else {
            cur_id = km_texture_create_rgba(&eng->textures, op->width, op->height, op->rgba, op->filter);
        }
        if (op->id_ptr)
            *op->id_ptr = cur_id;
        km_surface_patch_dl_tex_id(&surf->dl, op->sentinel, cur_id);
        free(op->rgba);
        op->rgba = nullptr;
    }
    surf->staged_tex_count = 0u;

    for (size_t i = 0; i < surf->staged_audio_count; ++i) {
        KmStagedAudioOp* a    = &surf->staged_audio[i];
        uint32_t         slot = surf->preview_sound_cursor % KM_SURFACE_PREVIEW_SLOTS;
        surf->preview_sound_cursor++;
        if (surf->preview_sounds[slot] != 0u) {
            km_audio_destroy_sound(&eng->audio, surf->preview_sounds[slot]);
            surf->preview_sounds[slot] = 0u;
        }
        KmSoundId sid = km_audio_create_pcm(&eng->audio, a->samples, a->frame_count, a->channels, a->sample_rate);
        if (sid != 0u) {
            surf->preview_sounds[slot] = sid;
            km_audio_play_sound(&eng->audio, sid, a->volume, a->pan, 1.0f, false);
        }
        free(a->samples);
        a->samples = nullptr;
    }
    surf->staged_audio_count = 0u;

    if (surf->audio_stream) {
        km_engine_set_audio_ring(eng, surf->audio_stream);
    }

    if (surf->has_clipboard_write) {
        km_engine_clipboard_set(eng, surf->clipboard_write);
        surf->has_clipboard_write = false;
    }
}

bool km_app_kernel_init(KmAppKernel* out, const KmAppKernelVTable* vt, KmEngine* host_engine, KmJobSystem* jobs) {
    if (!out || !vt || !vt->create)
        return false;
    memset(out, 0, sizeof(*out));
    out->vt    = vt;
    out->state = vt->create(host_engine, jobs);
    if (!out->state)
        return false;
    km_cancel_token_init(&out->cancel);
    if (jobs) {
        out->strand = km_strand_create(jobs);
        if (!out->strand) {
            if (vt->destroy)
                vt->destroy(out->state);
            memset(out, 0, sizeof(*out));
            return false;
        }
    }
    return true;
}

void km_app_kernel_destroy(KmAppKernel* kernel) {
    if (!kernel)
        return;
    km_cancel_token_bump(&kernel->cancel);
    if (kernel->strand) {
        km_strand_destroy(kernel->strand);
        kernel->strand = nullptr;
    }
    if (kernel->vt && kernel->vt->destroy && kernel->state) {
        kernel->vt->destroy(kernel->state);
    }
    memset(kernel, 0, sizeof(*kernel));
}
