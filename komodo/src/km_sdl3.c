#include <SDL3/SDL.h>
#include <komodo/km_audio.h>
#include <komodo/km_font.h>
#include <komodo/km_jobs.h>
#include <komodo/km_mcp.h>
#include <komodo/km_sdl3.h>
#include <komodo/km_texture.h>
#include <komodo/km_ttf.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/spirv/spirv.h>

#if defined(__APPLE__)
#include <objc/message.h>
#include <objc/runtime.h>
#endif

typedef struct {
    float x, y;
    float u, v;
    float r, g, b, a;
} KmGpuVertex;

typedef struct {
    float x, y, w, h;
    float u0, v0, u1, v1;
    float r, g, b, a;
    float cos_r, sin_r, pad0, pad1;
} KmGpuInstance;

typedef struct {
    size_t      first;
    size_t      count;
    bool        has_clip;
    bool        instanced;
    KmRect      clip;
    KmTextureId texture_id;
} KmGpuBatch;

typedef struct {
    KmGpuVertex*   verts;
    size_t         vert_count;
    size_t         vert_cap;
    KmGpuInstance* instances;
    size_t         inst_count;
    size_t         inst_cap;
    KmGpuBatch*    batches;
    size_t         batch_count;
    size_t         batch_cap;
} KmTessellator;

typedef struct {
    SDL_GPUTexture* gpu_tex;
    uint32_t        width;
    uint32_t        height;
    uint64_t        version;
} KmGpuTexEntry;

enum {
    KM_DEFAULT_FONT_CACHE_CAP = 16,
};

/* A macro, not an enum: ISO C before C23 caps enumerators at INT_MAX. */
#define KM_GPU_TEX_DEFAULT_BASE ((KmTextureId)0x80000000u)

typedef struct {
    bool            in_use;
    uint32_t        scale_q;
    uint32_t        dpr_q;
    float           scale;
    float           dpr;
    float           cap_height;
    float           ascent;
    uint32_t        atlas_w;
    uint32_t        atlas_h;
    KmGlyph         glyphs[96];
    uint8_t*        pending_rgba;
    SDL_GPUTexture* gpu_tex;
    uint64_t        last_used_frame;
} KmDefaultFontSlot;

typedef struct {
    SDL_GPUBuffer* vertices;
    SDL_GPUBuffer* indices;
    Uint32         vertex_cap_bytes;
    Uint32         index_cap_bytes;
    uint64_t       version;
} KmGpuMesh;

/* Everything the 3D scene needs. The pipelines and depth texture are made by the first frame that draws a mesh. */
typedef struct {
    SDL_GPUGraphicsPipeline* solid_pipeline;
    SDL_GPUGraphicsPipeline* see_through_pipeline;
    SDL_GPUTexture*          depth_tex;
    SDL_GPUTextureFormat     depth_format;
    Uint32                   depth_w;
    Uint32                   depth_h;
    SDL_GPUSampler*          nearest_repeat;
    SDL_GPUSampler*          linear_repeat;
    KmGpuMesh*               meshes; /* one per slot of the engine's mesh store */
    size_t                   mesh_count;
    SDL_GPUBuffer*           instance_buf;
    SDL_GPUTransferBuffer*   instance_transfer_buf;
    Uint32                   instance_cap_bytes;
    KmSceneFrame             frame;
} KmGpuScene;

struct KmWindow {
    SDL_Window*              window;
    SDL_GPUDevice*           gpu;
    SDL_GPUGraphicsPipeline* pipeline;
    SDL_GPUGraphicsPipeline* instanced_pipeline;
    SDL_GPUBuffer*           vertex_buf;
    Uint32                   vertex_buf_cap_bytes;
    SDL_GPUTransferBuffer*   transfer_buf;
    Uint32                   transfer_buf_cap_bytes;
    SDL_GPUBuffer*           unit_quad_buf;
    bool                     unit_quad_uploaded;
    SDL_GPUBuffer*           instance_buf;
    Uint32                   instance_buf_cap_bytes;
    SDL_GPUTransferBuffer*   instance_transfer_buf;
    Uint32                   instance_transfer_cap_bytes;
    SDL_GPUTransferBuffer*   tex_transfer_buf;
    Uint32                   tex_transfer_cap_bytes;
    SDL_GPUTexture*          white_tex;
    bool                     white_uploaded;
    SDL_GPUSampler*          nearest_sampler;
    SDL_GPUSampler*          linear_sampler;
    KmGpuTexEntry            gpu_textures[KM_MAX_TEXTURES];
    bool                     frag_has_uniforms;
    bool                     frag_has_samplers;
    bool                     mouse_captured;
    SDL_AudioStream*         audio_stream;
    KmTessellator            tess;
    KmGpuScene               scene;
    float                    pixel_scale;
    uint64_t                 present_frame;
    uint8_t*                 default_ttf_bytes;
    size_t                   default_ttf_len;
    KmDefaultFontSlot        default_fonts[KM_DEFAULT_FONT_CACHE_CAP];
};

static const char* KM_DEFAULT_VERT_SCM = "(shader :vertex\n"
                                         "  (uniforms (0 :mat4 mvp))\n"
                                         "  (inputs (0 :vec2 pos) (1 :vec2 uv) (2 :vec4 color))\n"
                                         "  (outputs (0 :vec2 v-uv) (1 :vec4 v-color))\n"
                                         "  (body\n"
                                         "    (set! gl-position (* mvp (vec4 pos 0.0 1.0)))\n"
                                         "    (set! v-uv uv)\n"
                                         "    (set! v-color color)))";

static const char* KM_DEFAULT_FRAG_SCM = "(shader :fragment\n"
                                         "  (samplers (0 tex))\n"
                                         "  (inputs (0 :vec2 v-uv) (1 :vec4 v-color))\n"
                                         "  (outputs (0 :vec4 frag-color))\n"
                                         "  (body\n"
                                         "    (set! frag-color (* (sample tex v-uv) v-color))))";

static const char* const KM_SYS_MONO_FONT_PATHS[] = {
    "/System/Library/Fonts/SFNSMono.ttf",
    "/System/Library/Fonts/Monaco.ttf",
    "/System/Library/Fonts/Supplemental/Andale Mono.ttf",
    "/System/Library/Fonts/Menlo.ttc",
    "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
    "/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf",
    "/usr/share/fonts/truetype/noto/NotoSansMono-Regular.ttf",
    "/usr/share/fonts/TTF/DejaVuSansMono.ttf",
    "/usr/share/fonts/liberation-mono/LiberationMono-Regular.ttf",
    "/usr/share/fonts/noto/NotoSansMono-Regular.ttf",
};

static void km_sdl_set_err(char* err_buf, size_t err_cap, const char* msg) {
    if (err_buf && err_cap > 0)
        snprintf(err_buf, err_cap, "%s", msg ? msg : "SDL3 error");
}

static float km_snap_px(float v, float dpr) {
    return floorf(v * dpr + 0.5f) / dpr;
}

static KmFontId km_load_system_mono_font(KmEngine* eng, float pixel_height) {
    return km_font_load_default_mono(&eng->fonts, &eng->textures, pixel_height, nullptr, 0u);
}

static void km_window_load_default_ttf(KmWindow* win) {
    if (!win)
        return;
    for (size_t i = 0; i < sizeof(KM_SYS_MONO_FONT_PATHS) / sizeof(KM_SYS_MONO_FONT_PATHS[0]); ++i) {
        FILE* f = fopen(KM_SYS_MONO_FONT_PATHS[i], "rb");
        if (!f)
            continue;
        if (fseek(f, 0, SEEK_END) != 0) {
            fclose(f);
            continue;
        }
        long sz = ftell(f);
        if (sz <= 12 || sz > 32L * 1024L * 1024L || fseek(f, 0, SEEK_SET) != 0) {
            fclose(f);
            continue;
        }
        uint8_t* bytes = malloc((size_t)sz);
        if (!bytes) {
            fclose(f);
            continue;
        }
        size_t n = fread(bytes, 1u, (size_t)sz, f);
        fclose(f);
        if (n != (size_t)sz) {
            free(bytes);
            continue;
        }
        win->default_ttf_bytes = bytes;
        win->default_ttf_len   = n;
        break;
    }
}

static int km_window_get_default_font(KmWindow* win, float scale, float dpr) {
    if (!win || !win->gpu || !win->default_ttf_bytes || win->default_ttf_len == 0u)
        return -1;
    if (!(scale >= 0.25f && scale <= 16.0f) || !(dpr >= 0.5f && dpr <= 4.0f) || !isfinite(scale) || !isfinite(dpr))
        return -1;
    uint32_t sq = (uint32_t)floorf(scale * 16.0f + 0.5f);
    uint32_t dq = (uint32_t)floorf(dpr * 16.0f + 0.5f);
    if (sq == 0u || dq == 0u)
        return -1;

    int      free_idx     = -1;
    int      evict_idx    = -1;
    uint64_t oldest_frame = UINT64_MAX;
    for (int i = 0; i < KM_DEFAULT_FONT_CACHE_CAP; ++i) {
        KmDefaultFontSlot* s = &win->default_fonts[i];
        if (s->in_use) {
            if (s->scale_q == sq && s->dpr_q == dq) {
                s->last_used_frame = win->present_frame;
                return i;
            }
            if (s->last_used_frame < win->present_frame && s->last_used_frame < oldest_frame) {
                oldest_frame = s->last_used_frame;
                evict_idx    = i;
            }
        } else if (free_idx < 0) {
            free_idx = i;
        }
    }
    int idx = free_idx >= 0 ? free_idx : evict_idx;
    if (idx < 0)
        return -1;

    float    q_scale    = (float)sq / 16.0f;
    float    q_dpr      = (float)dq / 16.0f;
    uint8_t* rgba       = nullptr;
    uint32_t aw         = 0u;
    uint32_t ah         = 0u;
    float    asc        = 0.0f;
    KmGlyph  glyphs[96] = {0};
    float    phys_h     = 10.25f * q_scale * q_dpr;
    if (!km_ttf_bake_ascii_rgba(
            win->default_ttf_bytes, win->default_ttf_len, phys_h, &rgba, &aw, &ah, &asc, nullptr, nullptr, glyphs)) {
        return -1;
    }

    float adv_m  = glyphs['M' - 32].xadvance / q_dpr;
    float cap_h0 = -(glyphs['H' - 32].yoff / q_dpr);
    float shrink = 1.0f;
    if (adv_m > 5.95f * q_scale) {
        float s_w = (5.85f * q_scale) / adv_m;
        if (s_w < shrink)
            shrink = s_w;
    }
    if (cap_h0 > 6.95f * q_scale) {
        float s_h = (6.65f * q_scale) / cap_h0;
        if (s_h < shrink)
            shrink = s_h;
    }
    if (shrink < 1.0f) {
        phys_h *= shrink;
        free(rgba);
        rgba = nullptr;
        if (!km_ttf_bake_ascii_rgba(win->default_ttf_bytes,
                                    win->default_ttf_len,
                                    phys_h,
                                    &rgba,
                                    &aw,
                                    &ah,
                                    &asc,
                                    nullptr,
                                    nullptr,
                                    glyphs)) {
            return -1;
        }
    }

    SDL_GPUTexture* gpu_tex = SDL_CreateGPUTexture(win->gpu,
                                                   &(SDL_GPUTextureCreateInfo){
                                                       .type                 = SDL_GPU_TEXTURETYPE_2D,
                                                       .format               = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
                                                       .usage                = SDL_GPU_TEXTUREUSAGE_SAMPLER,
                                                       .width                = aw,
                                                       .height               = ah,
                                                       .layer_count_or_depth = 1,
                                                       .num_levels           = 1,
                                                       .sample_count         = SDL_GPU_SAMPLECOUNT_1,
                                                   });
    if (!gpu_tex) {
        free(rgba);
        return -1;
    }

    KmDefaultFontSlot* slot = &win->default_fonts[idx];
    if (slot->in_use) {
        if (slot->gpu_tex)
            SDL_ReleaseGPUTexture(win->gpu, slot->gpu_tex);
        free(slot->pending_rgba);
        memset(slot, 0, sizeof(*slot));
    }

    float inv = 1.0f / q_dpr;
    for (int i = 0; i < 96; ++i) {
        glyphs[i].xoff *= inv;
        glyphs[i].yoff *= inv;
        glyphs[i].xadvance *= inv;
    }
    float cap_h = -glyphs['H' - 32].yoff;
    if (!(cap_h > 0.0f))
        cap_h = (asc * inv) * 0.72f;

    slot->in_use     = true;
    slot->scale_q    = sq;
    slot->dpr_q      = dq;
    slot->scale      = q_scale;
    slot->dpr        = q_dpr;
    slot->cap_height = cap_h;
    slot->ascent     = asc * inv;
    slot->atlas_w    = aw;
    slot->atlas_h    = ah;
    memcpy(slot->glyphs, glyphs, sizeof(slot->glyphs));
    slot->pending_rgba    = rgba;
    slot->gpu_tex         = gpu_tex;
    slot->last_used_frame = win->present_frame;
    return idx;
}

static bool km_tess_push_tri(KmTessellator* t, KmGpuVertex a, KmGpuVertex b, KmGpuVertex c) {
    if (t->vert_count + 3u > t->vert_cap) {
        size_t next = t->vert_cap ? t->vert_cap * 2u : 1024u;
        while (next < t->vert_count + 3u)
            next *= 2u;
        KmGpuVertex* grown = realloc(t->verts, next * sizeof(KmGpuVertex));
        if (!grown)
            return false;
        t->verts    = grown;
        t->vert_cap = next;
    }
    t->verts[t->vert_count++] = a;
    t->verts[t->vert_count++] = b;
    t->verts[t->vert_count++] = c;
    return true;
}

static void km_tess_push_quad_uv(KmTessellator* t,
                                 float          x0,
                                 float          y0,
                                 float          x1,
                                 float          y1,
                                 float          u0,
                                 float          v0,
                                 float          u1,
                                 float          v1,
                                 float          r,
                                 float          g,
                                 float          b,
                                 float          a) {
    KmGpuVertex p0 = {x0, y0, u0, v0, r, g, b, a};
    KmGpuVertex p1 = {x1, y0, u1, v0, r, g, b, a};
    KmGpuVertex p2 = {x1, y1, u1, v1, r, g, b, a};
    KmGpuVertex p3 = {x0, y1, u0, v1, r, g, b, a};
    km_tess_push_tri(t, p0, p1, p2);
    km_tess_push_tri(t, p0, p2, p3);
}

static void
km_tess_push_quad(KmTessellator* t, float x0, float y0, float x1, float y1, float r, float g, float b, float a) {
    km_tess_push_quad_uv(t, x0, y0, x1, y1, 0.5f, 0.5f, 0.5f, 0.5f, r, g, b, a);
}

static bool km_tess_push_instance(KmTessellator* t, KmGpuInstance inst) {
    if (t->inst_count + 1u > t->inst_cap) {
        size_t next = t->inst_cap ? t->inst_cap * 2u : 256u;
        while (next < t->inst_count + 1u)
            next *= 2u;
        KmGpuInstance* grown = realloc(t->instances, next * sizeof(KmGpuInstance));
        if (!grown)
            return false;
        t->instances = grown;
        t->inst_cap  = next;
    }
    t->instances[t->inst_count++] = inst;
    return true;
}

static void km_tess_begin_batch(KmTessellator* t, bool has_clip, KmRect clip, KmTextureId texture_id, bool instanced) {
    if (t->batch_count > 0) {
        KmGpuBatch* prev = &t->batches[t->batch_count - 1u];
        prev->count      = (prev->instanced ? t->inst_count : t->vert_count) - prev->first;
        if (prev->count == 0) {
            prev->has_clip   = has_clip;
            prev->clip       = clip;
            prev->texture_id = texture_id;
            prev->instanced  = instanced;
            prev->first      = instanced ? t->inst_count : t->vert_count;
            return;
        }
        if (prev->instanced == instanced && prev->has_clip == has_clip &&
            (!has_clip ||
             (prev->clip.x == clip.x && prev->clip.y == clip.y && prev->clip.w == clip.w && prev->clip.h == clip.h)) &&
            prev->texture_id == texture_id) {
            return;
        }
    }
    if (t->batch_count == t->batch_cap) {
        size_t      next  = t->batch_cap ? t->batch_cap * 2u : 16u;
        KmGpuBatch* grown = realloc(t->batches, next * sizeof(KmGpuBatch));
        if (!grown)
            return;
        t->batches   = grown;
        t->batch_cap = next;
    }
    t->batches[t->batch_count++] = (KmGpuBatch){
        .first      = instanced ? t->inst_count : t->vert_count,
        .count      = 0,
        .has_clip   = has_clip,
        .clip       = clip,
        .texture_id = texture_id,
        .instanced  = instanced,
    };
}

static void km_tess_ensure_tex(KmTessellator* t, KmTextureId texture_id) {
    if (t->batch_count == 0) {
        km_tess_begin_batch(t, false, (KmRect){0.0f, 0.0f, 0.0f, 0.0f}, texture_id, false);
        return;
    }
    KmGpuBatch* cur = &t->batches[t->batch_count - 1u];
    if (cur->instanced || cur->texture_id != texture_id) {
        km_tess_begin_batch(t, cur->has_clip, cur->clip, texture_id, false);
    }
}

static void km_tess_sprite_quad(KmTessellator*   t,
                                const KmTexture* tex,
                                KmTextureId      tex_id,
                                KmRect           src,
                                KmRect           dst,
                                float            rotation,
                                bool             flip_x,
                                bool             flip_y,
                                float            r,
                                float            g,
                                float            b,
                                float            a) {
    if (!tex || tex->width == 0u || tex->height == 0u || dst.w <= 0.0f || dst.h <= 0.0f)
        return;
    if (src.w <= 0.0f || src.h <= 0.0f) {
        src = (KmRect){0.0f, 0.0f, (float)tex->width, (float)tex->height};
    }
    km_tess_ensure_tex(t, tex_id);

    float u0 = src.x / (float)tex->width;
    float v0 = src.y / (float)tex->height;
    float u1 = (src.x + src.w) / (float)tex->width;
    float v1 = (src.y + src.h) / (float)tex->height;
    if (flip_x) {
        float tmp = u0;
        u0        = u1;
        u1        = tmp;
    }
    if (flip_y) {
        float tmp = v0;
        v0        = v1;
        v1        = tmp;
    }

    if (rotation == 0.0f) {
        km_tess_push_quad_uv(t, dst.x, dst.y, dst.x + dst.w, dst.y + dst.h, u0, v0, u1, v1, r, g, b, a);
        return;
    }

    float cx = dst.x + dst.w * 0.5f;
    float cy = dst.y + dst.h * 0.5f;
    float hw = dst.w * 0.5f;
    float hh = dst.h * 0.5f;
    float c  = cosf(rotation);
    float s  = sinf(rotation);

    float lx[4] = {-hw, hw, hw, -hw};
    float ly[4] = {-hh, -hh, hh, hh};
    float us[4] = {u0, u1, u1, u0};
    float vs[4] = {v0, v0, v1, v1};

    KmGpuVertex vtx[4];
    for (int i = 0; i < 4; ++i) {
        vtx[i] = (KmGpuVertex){
            cx + lx[i] * c - ly[i] * s,
            cy + lx[i] * s + ly[i] * c,
            us[i],
            vs[i],
            r,
            g,
            b,
            a,
        };
    }
    km_tess_push_tri(t, vtx[0], vtx[1], vtx[2]);
    km_tess_push_tri(t, vtx[0], vtx[2], vtx[3]);
}

static void km_tess_cmd(KmWindow* win, KmTessellator* t, const KmEngine* eng, const KmDrawCmd* cmd, float dpr) {
    const KmDrawList* dl = &eng->draw;
    float             r  = (float)cmd->color.r / 255.0f;
    float             g  = (float)cmd->color.g / 255.0f;
    float             b  = (float)cmd->color.b / 255.0f;
    float             a  = (float)cmd->color.a / 255.0f;
    switch (cmd->kind) {
    case KM_CMD_CLEAR:
        break;
    case KM_CMD_CLIP: {
        KmTextureId cur_tex  = t->batch_count > 0 ? t->batches[t->batch_count - 1u].texture_id : 0u;
        bool        cur_inst = t->batch_count > 0 ? t->batches[t->batch_count - 1u].instanced : false;
        km_tess_begin_batch(t, cmd->as.clip.enabled, cmd->as.clip.rect, cur_tex, cur_inst);
        break;
    }
    case KM_CMD_RECT: {
        km_tess_ensure_tex(t, 0u);
        KmRect rc = cmd->as.rect.rect;
        float  x0 = km_snap_px(rc.x, dpr);
        float  y0 = km_snap_px(rc.y, dpr);
        float  x1 = km_snap_px(rc.x + rc.w, dpr);
        float  y1 = km_snap_px(rc.y + rc.h, dpr);
        if (cmd->as.rect.filled) {
            if (rc.w > 0.0f && x1 <= x0)
                x1 = x0 + 1.0f / dpr;
            if (rc.h > 0.0f && y1 <= y0)
                y1 = y0 + 1.0f / dpr;
            km_tess_push_quad(t, x0, y0, x1, y1, r, g, b, a);
        } else {
            float th = km_snap_px(cmd->as.rect.thickness, dpr);
            if (th < 1.0f / dpr)
                th = 1.0f / dpr;
            if (x1 <= x0 || y1 <= y0)
                break;
            if (th * 2.0f >= (x1 - x0) || th * 2.0f >= (y1 - y0)) {
                km_tess_push_quad(t, x0, y0, x1, y1, r, g, b, a);
            } else {
                km_tess_push_quad(t, x0, y0, x1, y0 + th, r, g, b, a);
                km_tess_push_quad(t, x0, y1 - th, x1, y1, r, g, b, a);
                km_tess_push_quad(t, x0, y0 + th, x0 + th, y1 - th, r, g, b, a);
                km_tess_push_quad(t, x1 - th, y0 + th, x1, y1 - th, r, g, b, a);
            }
        }
        break;
    }
    case KM_CMD_LINE: {
        km_tess_ensure_tex(t, 0u);
        float dx = cmd->as.line.x1 - cmd->as.line.x0;
        float dy = cmd->as.line.y1 - cmd->as.line.y0;
        if (fabsf(dy) < 1e-4f && fabsf(dx) >= 1e-4f) {
            float x0 = km_snap_px(cmd->as.line.x0 < cmd->as.line.x1 ? cmd->as.line.x0 : cmd->as.line.x1, dpr);
            float x1 = km_snap_px(cmd->as.line.x0 > cmd->as.line.x1 ? cmd->as.line.x0 : cmd->as.line.x1, dpr);
            float th = km_snap_px(cmd->as.line.thickness, dpr);
            if (th < 1.0f / dpr)
                th = 1.0f / dpr;
            float y0 = km_snap_px(cmd->as.line.y0 - th * 0.5f, dpr);
            km_tess_push_quad(t, x0, y0, x1, y0 + th, r, g, b, a);
            break;
        }
        if (fabsf(dx) < 1e-4f && fabsf(dy) >= 1e-4f) {
            float y0 = km_snap_px(cmd->as.line.y0 < cmd->as.line.y1 ? cmd->as.line.y0 : cmd->as.line.y1, dpr);
            float y1 = km_snap_px(cmd->as.line.y0 > cmd->as.line.y1 ? cmd->as.line.y0 : cmd->as.line.y1, dpr);
            float th = km_snap_px(cmd->as.line.thickness, dpr);
            if (th < 1.0f / dpr)
                th = 1.0f / dpr;
            float x0 = km_snap_px(cmd->as.line.x0 - th * 0.5f, dpr);
            km_tess_push_quad(t, x0, y0, x0 + th, y1, r, g, b, a);
            break;
        }
        float len = sqrtf(dx * dx + dy * dy);
        if (len < 1e-4f)
            break;
        float       nx = (-dy / len) * (cmd->as.line.thickness * 0.5f);
        float       ny = (dx / len) * (cmd->as.line.thickness * 0.5f);
        KmGpuVertex v0 = {cmd->as.line.x0 + nx, cmd->as.line.y0 + ny, 0.5f, 0.5f, r, g, b, a};
        KmGpuVertex v1 = {cmd->as.line.x1 + nx, cmd->as.line.y1 + ny, 0.5f, 0.5f, r, g, b, a};
        KmGpuVertex v2 = {cmd->as.line.x1 - nx, cmd->as.line.y1 - ny, 0.5f, 0.5f, r, g, b, a};
        KmGpuVertex v3 = {cmd->as.line.x0 - nx, cmd->as.line.y0 - ny, 0.5f, 0.5f, r, g, b, a};
        km_tess_push_tri(t, v0, v1, v2);
        km_tess_push_tri(t, v0, v2, v3);
        break;
    }
    case KM_CMD_CIRCLE: {
        km_tess_ensure_tex(t, 0u);
        int   segs  = 24;
        float cx    = cmd->as.circle.cx;
        float cy    = cmd->as.circle.cy;
        float rad   = cmd->as.circle.radius;
        float inner = cmd->as.circle.filled ? 0.0f : (rad - cmd->as.circle.thickness);
        if (inner < 0.0f)
            inner = 0.0f;
        float step = 6.28318530718f / (float)segs;
        for (int i = 0; i < segs; ++i) {
            float a0 = (float)i * step;
            float a1 = (float)(i + 1) * step;
            float c0 = cosf(a0), s0 = sinf(a0);
            float c1 = cosf(a1), s1 = sinf(a1);
            if (cmd->as.circle.filled) {
                km_tess_push_tri(t,
                                 (KmGpuVertex){cx, cy, 0.5f, 0.5f, r, g, b, a},
                                 (KmGpuVertex){cx + c0 * rad, cy + s0 * rad, 0.5f, 0.5f, r, g, b, a},
                                 (KmGpuVertex){cx + c1 * rad, cy + s1 * rad, 0.5f, 0.5f, r, g, b, a});
            } else {
                KmGpuVertex o0 = {cx + c0 * rad, cy + s0 * rad, 0.5f, 0.5f, r, g, b, a};
                KmGpuVertex o1 = {cx + c1 * rad, cy + s1 * rad, 0.5f, 0.5f, r, g, b, a};
                KmGpuVertex i0 = {cx + c0 * inner, cy + s0 * inner, 0.5f, 0.5f, r, g, b, a};
                KmGpuVertex i1 = {cx + c1 * inner, cy + s1 * inner, 0.5f, 0.5f, r, g, b, a};
                km_tess_push_tri(t, o0, o1, i1);
                km_tess_push_tri(t, o0, i1, i0);
            }
        }
        break;
    }
    case KM_CMD_TRIANGLE: {
        km_tess_ensure_tex(t, 0u);
        KmGpuVertex v0 = {cmd->as.triangle.x0, cmd->as.triangle.y0, 0.5f, 0.5f, r, g, b, a};
        KmGpuVertex v1 = {cmd->as.triangle.x1, cmd->as.triangle.y1, 0.5f, 0.5f, r, g, b, a};
        KmGpuVertex v2 = {cmd->as.triangle.x2, cmd->as.triangle.y2, 0.5f, 0.5f, r, g, b, a};
        km_tess_push_tri(t, v0, v1, v2);
        break;
    }
    case KM_CMD_SPRITE: {
        const KmTexture* tex = km_texture_get(&eng->textures, cmd->as.sprite.texture);
        km_tess_sprite_quad(t,
                            tex,
                            cmd->as.sprite.texture,
                            cmd->as.sprite.src,
                            cmd->as.sprite.dst,
                            cmd->as.sprite.rotation,
                            cmd->as.sprite.flip_x,
                            cmd->as.sprite.flip_y,
                            r,
                            g,
                            b,
                            a);
        break;
    }
    case KM_CMD_TEXT: {
        const char* s = km_draw_cmd_text_ptr(dl, cmd);
        if (cmd->as.text.font != 0u) {
            const KmFont*    f     = km_font_get(&eng->fonts, cmd->as.text.font);
            const KmTexture* atlas = f ? km_texture_get(&eng->textures, f->atlas_tex) : nullptr;
            if (!f || !atlas)
                break;
            float  px = cmd->as.text.x;
            float  by = cmd->as.text.y + f->ascent;
            size_t i  = 0u;
            while (i < cmd->as.text.len) {
                uint32_t cp = km_utf8_next_codepoint(s, cmd->as.text.len, &i);
                if (cp == '\n') {
                    px = cmd->as.text.x;
                    by += f->line_height;
                    continue;
                }
                if (cp == 0u)
                    continue;
                if (cp == '\t')
                    cp = ' ';
                bool           found = false;
                const KmGlyph* gl    = km_font_lookup_glyph(f, cp, &found);
                if (!found) {
                    char          fb_ch = km_utf8_fallback_ascii(cp);
                    unsigned char uc    = (unsigned char)fb_ch;
                    gl                  = (uc >= 32u && uc <= 126u) ? &f->glyphs[uc - 32u] : &f->glyphs[95];
                }
                KmRect src = {0};
                KmRect dst = {0};
                if (km_font_layout_glyph_quad(f, gl, px, by, cmd->as.text.max_w, &src, &dst)) {
                    dst.x = km_snap_px(dst.x, dpr);
                    dst.y = km_snap_px(dst.y, dpr);
                    km_tess_sprite_quad(t, atlas, f->atlas_tex, src, dst, 0.0f, false, false, r, g, b, a);
                }
                px += gl->xadvance;
            }
        } else {
            if (win->frag_has_samplers && win->default_ttf_bytes) {
                int slot_idx = km_window_get_default_font(win, cmd->as.text.scale, dpr);
                if (slot_idx >= 0) {
                    const KmDefaultFontSlot* df           = &win->default_fonts[slot_idx];
                    KmTextureId              batch_tex    = KM_GPU_TEX_DEFAULT_BASE + (KmTextureId)slot_idx;
                    float                    scale        = cmd->as.text.scale;
                    float                    cell_w       = 6.0f * scale;
                    float                    line_step    = 9.0f * scale;
                    float                    baseline_off = (7.0f * scale + df->cap_height) * 0.5f;
                    float                    inv_dpr      = 1.0f / df->dpr;
                    float                    cx           = cmd->as.text.x;
                    float                    by           = cmd->as.text.y + baseline_off;
                    size_t                   i            = 0u;
                    while (i < cmd->as.text.len) {
                        int gi = km_utf8_next_glyph_index(s, cmd->as.text.len, &i);
                        if (gi == -2) {
                            cx = cmd->as.text.x;
                            by += line_step;
                            continue;
                        }
                        if (gi < 0)
                            continue;
                        const KmGlyph* gl = &df->glyphs[gi];
                        float          gw = gl->x1 - gl->x0;
                        float          gh = gl->y1 - gl->y0;
                        if (gw > 0.0f && gh > 0.0f) {
                            float x_pad = (5.0f * scale - gl->xadvance) * 0.5f;
                            float gx    = km_snap_px(cx + x_pad + gl->xoff, dpr);
                            float gy    = km_snap_px(by + gl->yoff, dpr);
                            float dw    = gw * inv_dpr;
                            float dh    = gh * inv_dpr;
                            km_tess_ensure_tex(t, batch_tex);
                            km_tess_push_quad_uv(t,
                                                 gx,
                                                 gy,
                                                 gx + dw,
                                                 gy + dh,
                                                 gl->x0 / (float)df->atlas_w,
                                                 gl->y0 / (float)df->atlas_h,
                                                 gl->x1 / (float)df->atlas_w,
                                                 gl->y1 / (float)df->atlas_h,
                                                 r,
                                                 g,
                                                 b,
                                                 a);
                        }
                        cx += cell_w;
                    }
                    break;
                }
            }
            km_tess_ensure_tex(t, 0u);
            float  scale = cmd->as.text.scale;
            float  cx    = km_snap_px(cmd->as.text.x, dpr);
            float  cy    = km_snap_px(cmd->as.text.y, dpr);
            float  x0    = cx;
            size_t i     = 0u;
            while (i < cmd->as.text.len) {
                char ch = km_utf8_next_ascii(s, cmd->as.text.len, &i);
                if (ch == '\n') {
                    cx = x0;
                    cy = km_snap_px(cy + 9.0f * scale, dpr);
                    continue;
                }
                for (int row = 0; row < 7; ++row) {
                    for (int col = 0; col < 5; ++col) {
                        if (km_font_pixel(ch, col, row)) {
                            float px0 = km_snap_px(cx + (float)col * scale, dpr);
                            float py0 = km_snap_px(cy + (float)row * scale, dpr);
                            float px1 = km_snap_px(cx + (float)(col + 1) * scale, dpr);
                            float py1 = km_snap_px(cy + (float)(row + 1) * scale, dpr);
                            km_tess_push_quad(t, px0, py0, px1, py1, r, g, b, a);
                        }
                    }
                }
                cx = km_snap_px(cx + 6.0f * scale, dpr);
            }
        }
        break;
    }
    case KM_CMD_INSTANCES: {
        size_t off   = cmd->as.instances.offset;
        size_t count = cmd->as.instances.count;
        if (off > dl->instance_count || count > dl->instance_count - off || count == 0u)
            break;
        KmTextureId      tex_id = cmd->as.instances.texture;
        const KmTexture* tex    = tex_id != 0u ? km_texture_get(&eng->textures, tex_id) : nullptr;
        if (tex_id != 0u && (!tex || tex->width == 0u || tex->height == 0u))
            break;
        bool   has_clip = t->batch_count > 0 ? t->batches[t->batch_count - 1u].has_clip : false;
        KmRect clip     = t->batch_count > 0 ? t->batches[t->batch_count - 1u].clip : (KmRect){0.0f, 0.0f, 0.0f, 0.0f};
        if (win->instanced_pipeline && win->unit_quad_buf) {
            km_tess_begin_batch(t, has_clip, clip, tex_id, true);
            for (size_t i = 0u; i < count; ++i) {
                const KmDrawInstance* inst = &dl->instances[off + i];
                if (inst->dst.w <= 0.0f || inst->dst.h <= 0.0f)
                    continue;
                float ir = (float)inst->color.r / 255.0f;
                float ig = (float)inst->color.g / 255.0f;
                float ib = (float)inst->color.b / 255.0f;
                float ia = (float)inst->color.a / 255.0f;
                float dx = inst->dst.x;
                float dy = inst->dst.y;
                float dw = inst->dst.w;
                float dh = inst->dst.h;
                if (tex_id == 0u && inst->rotation == 0.0f) {
                    float x0 = km_snap_px(dx, dpr);
                    float y0 = km_snap_px(dy, dpr);
                    float x1 = km_snap_px(dx + dw, dpr);
                    float y1 = km_snap_px(dy + dh, dpr);
                    if (dw > 0.0f && x1 <= x0)
                        x1 = x0 + 1.0f / dpr;
                    if (dh > 0.0f && y1 <= y0)
                        y1 = y0 + 1.0f / dpr;
                    dx = x0;
                    dy = y0;
                    dw = x1 - x0;
                    dh = y1 - y0;
                }
                float u0 = 0.5f, v0 = 0.5f, u1 = 0.5f, v1 = 0.5f;
                if (tex != nullptr) {
                    KmRect src = inst->src;
                    if (!cmd->as.instances.use_src_uv || src.w <= 0.0f || src.h <= 0.0f) {
                        src = (KmRect){0.0f, 0.0f, (float)tex->width, (float)tex->height};
                    }
                    u0 = src.x / (float)tex->width;
                    v0 = src.y / (float)tex->height;
                    u1 = (src.x + src.w) / (float)tex->width;
                    v1 = (src.y + src.h) / (float)tex->height;
                    if (inst->flags & KM_INSTANCE_FLIP_X) {
                        float tmp = u0;
                        u0        = u1;
                        u1        = tmp;
                    }
                    if (inst->flags & KM_INSTANCE_FLIP_Y) {
                        float tmp = v0;
                        v0        = v1;
                        v1        = tmp;
                    }
                }
                float c = inst->rotation == 0.0f ? 1.0f : cosf(inst->rotation);
                float s = inst->rotation == 0.0f ? 0.0f : sinf(inst->rotation);
                km_tess_push_instance(
                    t, (KmGpuInstance){dx, dy, dw, dh, u0, v0, u1, v1, ir, ig, ib, ia, c, s, 0.0f, 0.0f});
            }
        } else {
            km_tess_ensure_tex(t, tex_id);
            for (size_t i = 0u; i < count; ++i) {
                const KmDrawInstance* inst = &dl->instances[off + i];
                if (inst->dst.w <= 0.0f || inst->dst.h <= 0.0f)
                    continue;
                float ir = (float)inst->color.r / 255.0f;
                float ig = (float)inst->color.g / 255.0f;
                float ib = (float)inst->color.b / 255.0f;
                float ia = (float)inst->color.a / 255.0f;
                if (tex != nullptr) {
                    KmRect src = cmd->as.instances.use_src_uv ? inst->src : (KmRect){0.0f, 0.0f, 0.0f, 0.0f};
                    km_tess_sprite_quad(t,
                                        tex,
                                        tex_id,
                                        src,
                                        inst->dst,
                                        inst->rotation,
                                        (inst->flags & KM_INSTANCE_FLIP_X) != 0u,
                                        (inst->flags & KM_INSTANCE_FLIP_Y) != 0u,
                                        ir,
                                        ig,
                                        ib,
                                        ia);
                } else {
                    float x0 = km_snap_px(inst->dst.x, dpr);
                    float y0 = km_snap_px(inst->dst.y, dpr);
                    float x1 = km_snap_px(inst->dst.x + inst->dst.w, dpr);
                    float y1 = km_snap_px(inst->dst.y + inst->dst.h, dpr);
                    km_tess_push_quad(t, x0, y0, x1, y1, ir, ig, ib, ia);
                }
            }
        }
        break;
    }
    }
}

static SDL_GPUShader* km_compile_gpu_shader(SDL_GPUDevice*     gpu,
                                            SDL_GPUShaderStage stage,
                                            const char*        scm_src,
                                            Uint32             num_uniforms,
                                            Uint32             num_samplers,
                                            char*              err_buf,
                                            size_t             err_cap) {
    SDL_GPUShaderFormat     formats = SDL_GetGPUShaderFormats(gpu);
    SDL_GPUShaderCreateInfo info    = {0};
    info.stage                      = stage;
    info.num_uniform_buffers        = num_uniforms;
    info.num_samplers               = num_samplers;

    if (formats & SDL_GPU_SHADERFORMAT_SPIRV) {
        SummaSpirvResult spv = summa_spirv_compile(scm_src);
        if (!spv.ok) {
            km_sdl_set_err(err_buf, err_cap, spv.error.message);
            summa_spirv_free(&spv);
            return nullptr;
        }
        info.code         = (const Uint8*)spv.words;
        info.code_size    = spv.word_count * sizeof(uint32_t);
        info.entrypoint   = "main";
        info.format       = SDL_GPU_SHADERFORMAT_SPIRV;
        SDL_GPUShader* sh = SDL_CreateGPUShader(gpu, &info);
        if (!sh)
            km_sdl_set_err(err_buf, err_cap, SDL_GetError());
        summa_spirv_free(&spv);
        return sh;
    }

    if (formats & SDL_GPU_SHADERFORMAT_MSL) {
        SummaSpirvTextResult msl = summa_spirv_compile_msl(scm_src);
        if (!msl.ok) {
            km_sdl_set_err(err_buf, err_cap, msl.error.message);
            summa_spirv_text_free(&msl);
            return nullptr;
        }
        info.code         = (const Uint8*)msl.source;
        info.code_size    = msl.len;
        info.entrypoint   = "main0";
        info.format       = SDL_GPU_SHADERFORMAT_MSL;
        SDL_GPUShader* sh = SDL_CreateGPUShader(gpu, &info);
        if (!sh)
            km_sdl_set_err(err_buf, err_cap, SDL_GetError());
        summa_spirv_text_free(&msl);
        return sh;
    }

    km_sdl_set_err(err_buf, err_cap, "no supported GPU shader format (need SPIR-V or MSL)");
    return nullptr;
}

/* ── 3D scene ── */

static void km_gpu_mesh_release(SDL_GPUDevice* gpu, KmGpuMesh* m) {
    if (m->vertices)
        SDL_ReleaseGPUBuffer(gpu, m->vertices);
    if (m->indices)
        SDL_ReleaseGPUBuffer(gpu, m->indices);
    *m = (KmGpuMesh){0};
}

static void km_gpu_scene_release(SDL_GPUDevice* gpu, KmGpuScene* s) {
    for (size_t i = 0; i < s->mesh_count; ++i)
        km_gpu_mesh_release(gpu, &s->meshes[i]);
    if (s->instance_buf)
        SDL_ReleaseGPUBuffer(gpu, s->instance_buf);
    if (s->instance_transfer_buf)
        SDL_ReleaseGPUTransferBuffer(gpu, s->instance_transfer_buf);
    if (s->depth_tex)
        SDL_ReleaseGPUTexture(gpu, s->depth_tex);
    if (s->nearest_repeat)
        SDL_ReleaseGPUSampler(gpu, s->nearest_repeat);
    if (s->linear_repeat)
        SDL_ReleaseGPUSampler(gpu, s->linear_repeat);
    if (s->solid_pipeline)
        SDL_ReleaseGPUGraphicsPipeline(gpu, s->solid_pipeline);
    if (s->see_through_pipeline)
        SDL_ReleaseGPUGraphicsPipeline(gpu, s->see_through_pipeline);
}

static SDL_GPUGraphicsPipeline*
km_create_mesh_pipeline(KmWindow* win, SDL_GPUShader* vs, SDL_GPUShader* fs, bool see_through) {
    const SDL_GPUVertexBufferDescription buffers[2] = {
        {.slot = 0, .pitch = (Uint32)sizeof(KmMeshVertex), .input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX},
        {.slot = 1, .pitch = (Uint32)sizeof(KmMeshInstance), .input_rate = SDL_GPU_VERTEXINPUTRATE_INSTANCE},
    };
    const SDL_GPUVertexElementFormat f2        = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2;
    const SDL_GPUVertexElementFormat f3        = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3;
    const SDL_GPUVertexElementFormat f4        = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4;
    const SDL_GPUVertexElementFormat u4        = SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM;
    const Uint32                     row_bytes = (Uint32)(sizeof(float) * 4u);
    const Uint32                     rows      = (Uint32)offsetof(KmMeshInstance, rows);
    const SDL_GPUVertexAttribute     attrs[8]  = {
        {.location = 0, .buffer_slot = 0, .format = f3, .offset = (Uint32)offsetof(KmMeshVertex, position)},
        {.location = 1, .buffer_slot = 0, .format = f3, .offset = (Uint32)offsetof(KmMeshVertex, normal)},
        {.location = 2, .buffer_slot = 0, .format = f2, .offset = (Uint32)offsetof(KmMeshVertex, uv)},
        {.location = 3, .buffer_slot = 0, .format = u4, .offset = (Uint32)offsetof(KmMeshVertex, color)},
        {.location = 4, .buffer_slot = 1, .format = f4, .offset = rows},
        {.location = 5, .buffer_slot = 1, .format = f4, .offset = rows + row_bytes},
        {.location = 6, .buffer_slot = 1, .format = f4, .offset = rows + row_bytes * 2u},
        {.location = 7, .buffer_slot = 1, .format = u4, .offset = (Uint32)offsetof(KmMeshInstance, tint)},
    };
    const SDL_GPUColorTargetDescription target = {
        .format = SDL_GetGPUSwapchainTextureFormat(win->gpu, win->window),
        .blend_state =
            {
                .enable_blend          = see_through,
                .src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA,
                .dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
                .color_blend_op        = SDL_GPU_BLENDOP_ADD,
                .src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE,
                .dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
                .alpha_blend_op        = SDL_GPU_BLENDOP_ADD,
            },
    };
    const SDL_GPUGraphicsPipelineCreateInfo info = {
        .vertex_shader   = vs,
        .fragment_shader = fs,
        .primitive_type  = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST,
        .vertex_input_state =
            {
                .vertex_buffer_descriptions = buffers,
                .num_vertex_buffers         = 2,
                .vertex_attributes          = attrs,
                .num_vertex_attributes      = 8,
            },
        .rasterizer_state = {.fill_mode = SDL_GPU_FILLMODE_FILL, .cull_mode = SDL_GPU_CULLMODE_NONE},
        .depth_stencil_state =
            {
                .compare_op         = SDL_GPU_COMPAREOP_GREATER, /* nearer is larger; see KM_CAMERA_NEAR */
                .enable_depth_test  = true,
                .enable_depth_write = !see_through,
            },
        .target_info =
            {
                .color_target_descriptions = &target,
                .num_color_targets         = 1,
                .depth_stencil_format      = win->scene.depth_format,
                .has_depth_stencil_target  = true,
            },
    };
    return SDL_CreateGPUGraphicsPipeline(win->gpu, &info);
}

static SDL_GPUSampler* km_create_repeat_sampler(SDL_GPUDevice* gpu, SDL_GPUFilter filter) {
    return SDL_CreateGPUSampler(gpu,
                                &(SDL_GPUSamplerCreateInfo){
                                    .min_filter     = filter,
                                    .mag_filter     = filter,
                                    .mipmap_mode    = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST,
                                    .address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_REPEAT,
                                    .address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_REPEAT,
                                    .address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_REPEAT,
                                });
}

static bool km_gpu_scene_init(KmWindow* win, char* err_buf, size_t err_cap) {
    KmGpuScene* s = &win->scene;
    if (s->solid_pipeline && s->see_through_pipeline && s->nearest_repeat && s->linear_repeat)
        return true;
    /* Only float depth is precise enough at a distance; every Metal and nearly every Vulkan device has one of these.
     */
    const SDL_GPUTextureFormat formats[] = {SDL_GPU_TEXTUREFORMAT_D32_FLOAT, SDL_GPU_TEXTUREFORMAT_D32_FLOAT_S8_UINT};
    s->depth_format                      = SDL_GPU_TEXTUREFORMAT_INVALID;
    for (int i = 0; i < 2 && s->depth_format == SDL_GPU_TEXTUREFORMAT_INVALID; ++i) {
        if (SDL_GPUTextureSupportsFormat(
                win->gpu, formats[i], SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET))
            s->depth_format = formats[i];
    }
    if (s->depth_format == SDL_GPU_TEXTUREFORMAT_INVALID) {
        km_sdl_set_err(err_buf, err_cap, "this GPU has no 32-bit float depth buffer, which 3D meshes need");
        return false;
    }
    if (!s->nearest_repeat)
        s->nearest_repeat = km_create_repeat_sampler(win->gpu, SDL_GPU_FILTER_NEAREST);
    if (!s->linear_repeat)
        s->linear_repeat = km_create_repeat_sampler(win->gpu, SDL_GPU_FILTER_LINEAR);
    SDL_GPUShader* vs = km_compile_gpu_shader(
        win->gpu, SDL_GPU_SHADERSTAGE_VERTEX, km_mesh_vert_shader_scm(), 1u, 0u, err_buf, err_cap);
    SDL_GPUShader* fs = km_compile_gpu_shader(
        win->gpu, SDL_GPU_SHADERSTAGE_FRAGMENT, km_mesh_frag_shader_scm(), 1u, 1u, err_buf, err_cap);
    const bool compiled = vs && fs;
    if (compiled) {
        if (!s->solid_pipeline)
            s->solid_pipeline = km_create_mesh_pipeline(win, vs, fs, false);
        if (!s->see_through_pipeline)
            s->see_through_pipeline = km_create_mesh_pipeline(win, vs, fs, true);
    }
    const bool ok = compiled && s->solid_pipeline && s->see_through_pipeline && s->nearest_repeat && s->linear_repeat;
    if (compiled && !ok)
        km_sdl_set_err(err_buf, err_cap, SDL_GetError());
    if (vs)
        SDL_ReleaseGPUShader(win->gpu, vs);
    if (fs)
        SDL_ReleaseGPUShader(win->gpu, fs);
    return ok;
}

/* Makes `*buf` hold at least `need` bytes, dropping what it held if it has to grow. */
static bool km_gpu_buffer_reserve(
    SDL_GPUDevice* gpu, SDL_GPUBuffer** buf, Uint32* cap, SDL_GPUBufferUsageFlags usage, size_t need) {
    if (*buf && need <= *cap)
        return true;
    if (need > UINT32_MAX)
        return false;
    if (*buf)
        SDL_ReleaseGPUBuffer(gpu, *buf);
    *buf = SDL_CreateGPUBuffer(gpu, &(SDL_GPUBufferCreateInfo){.usage = usage, .size = (Uint32)need});
    *cap = *buf ? (Uint32)need : 0u;
    return *buf != nullptr;
}

static bool km_gpu_upload_mesh(SDL_GPUDevice* gpu, SDL_GPUCopyPass* copy, KmGpuMesh* dst, const KmMesh* src) {
    const size_t vertex_bytes = (size_t)src->vertex_count * sizeof(KmMeshVertex);
    const size_t index_bytes  = (size_t)src->index_count * sizeof(uint32_t);
    if (vertex_bytes + index_bytes > UINT32_MAX ||
        !km_gpu_buffer_reserve(
            gpu, &dst->vertices, &dst->vertex_cap_bytes, SDL_GPU_BUFFERUSAGE_VERTEX, vertex_bytes) ||
        !km_gpu_buffer_reserve(gpu, &dst->indices, &dst->index_cap_bytes, SDL_GPU_BUFFERUSAGE_INDEX, index_bytes))
        return false;
    SDL_GPUTransferBuffer* tb =
        SDL_CreateGPUTransferBuffer(gpu,
                                    &(SDL_GPUTransferBufferCreateInfo){.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
                                                                       .size  = (Uint32)(vertex_bytes + index_bytes)});
    Uint8* mapped = tb ? SDL_MapGPUTransferBuffer(gpu, tb, false) : nullptr;
    if (mapped) {
        memcpy(mapped, src->vertices, vertex_bytes);
        memcpy(mapped + vertex_bytes, src->indices, index_bytes);
        SDL_UnmapGPUTransferBuffer(gpu, tb);
        SDL_UploadToGPUBuffer(
            copy,
            &(SDL_GPUTransferBufferLocation){.transfer_buffer = tb, .offset = 0},
            &(SDL_GPUBufferRegion){.buffer = dst->vertices, .offset = 0, .size = (Uint32)vertex_bytes},
            true);
        SDL_UploadToGPUBuffer(copy,
                              &(SDL_GPUTransferBufferLocation){.transfer_buffer = tb, .offset = (Uint32)vertex_bytes},
                              &(SDL_GPUBufferRegion){.buffer = dst->indices, .offset = 0, .size = (Uint32)index_bytes},
                              true);
        dst->version = src->version;
    }
    if (tb)
        SDL_ReleaseGPUTransferBuffer(gpu, tb);
    return mapped != nullptr;
}

/* Frees the buffers of freed meshes and makes room for new ones. */
static bool km_gpu_scene_sync_slots(KmWindow* win, const KmMeshStore* store) {
    KmGpuScene* s = &win->scene;
    if (store->count > s->mesh_count) {
        KmGpuMesh* grown = realloc(s->meshes, store->count * sizeof(KmGpuMesh));
        if (!grown)
            return false;
        memset(grown + s->mesh_count, 0, (store->count - s->mesh_count) * sizeof(KmGpuMesh));
        s->meshes     = grown;
        s->mesh_count = store->count;
    }
    for (size_t i = 0; i < s->mesh_count; ++i) {
        if (i >= store->count || !store->slots[i].in_use)
            km_gpu_mesh_release(win->gpu, &s->meshes[i]);
    }
    return true;
}

static KmGpuMesh* km_gpu_mesh_slot(KmWindow* win, const KmMeshStore* store, const KmMesh* mesh) {
    return &win->scene.meshes[mesh - store->slots];
}

/* Fills win->scene.frame and uploads what it needs. True with an empty frame when there is nothing to draw. */
static bool km_gpu_scene_prepare(KmWindow*             win,
                                 const KmEngine*       eng,
                                 SDL_GPUCommandBuffer* cmd,
                                 Uint32                target_w,
                                 Uint32                target_h,
                                 char*                 err_buf,
                                 size_t                err_cap) {
    KmGpuScene*        s     = &win->scene;
    const KmMeshStore* store = &eng->meshes;
    if (!km_gpu_scene_sync_slots(win, store) || !km_scene_build_frame(&eng->draw.scene, store, &s->frame)) {
        km_sdl_set_err(err_buf, err_cap, "out of memory for the 3D scene");
        return false;
    }
    if (s->frame.instance_count == 0u)
        return true;
    if (!km_gpu_scene_init(win, err_buf, err_cap))
        return false;

    if (!s->depth_tex || s->depth_w != target_w || s->depth_h != target_h) {
        if (s->depth_tex)
            SDL_ReleaseGPUTexture(win->gpu, s->depth_tex);
        s->depth_tex = SDL_CreateGPUTexture(win->gpu,
                                            &(SDL_GPUTextureCreateInfo){
                                                .type                 = SDL_GPU_TEXTURETYPE_2D,
                                                .format               = s->depth_format,
                                                .usage                = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET,
                                                .width                = target_w,
                                                .height               = target_h,
                                                .layer_count_or_depth = 1,
                                                .num_levels           = 1,
                                                .sample_count         = SDL_GPU_SAMPLECOUNT_1,
                                            });
        s->depth_w   = target_w;
        s->depth_h   = target_h;
    }

    const size_t need = s->frame.instance_count * sizeof(KmMeshInstance);
    if (need > s->instance_cap_bytes && need <= UINT32_MAX / 2u) {
        if (s->instance_transfer_buf)
            SDL_ReleaseGPUTransferBuffer(win->gpu, s->instance_transfer_buf);
        const Uint32 bytes       = (Uint32)(need * 2u);
        s->instance_transfer_buf = SDL_CreateGPUTransferBuffer(
            win->gpu, &(SDL_GPUTransferBufferCreateInfo){.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = bytes});
        if (!s->instance_transfer_buf ||
            !km_gpu_buffer_reserve(
                win->gpu, &s->instance_buf, &s->instance_cap_bytes, SDL_GPU_BUFFERUSAGE_VERTEX, bytes))
            s->instance_cap_bytes = 0u;
    }
    void* mapped =
        need <= s->instance_cap_bytes ? SDL_MapGPUTransferBuffer(win->gpu, s->instance_transfer_buf, true) : nullptr;
    if (!s->depth_tex || !mapped) {
        km_sdl_set_err(err_buf, err_cap, SDL_GetError());
        return false;
    }
    memcpy(mapped, s->frame.instances, need);
    SDL_UnmapGPUTransferBuffer(win->gpu, s->instance_transfer_buf);

    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
    SDL_UploadToGPUBuffer(copy,
                          &(SDL_GPUTransferBufferLocation){.transfer_buffer = s->instance_transfer_buf, .offset = 0},
                          &(SDL_GPUBufferRegion){.buffer = s->instance_buf, .offset = 0, .size = (Uint32)need},
                          true);
    bool ok = true;
    for (size_t b = 0; ok && b < s->frame.batch_count; ++b) {
        const KmMesh* mesh = km_mesh_get(store, s->frame.batches[b].mesh);
        KmGpuMesh*    dst  = km_gpu_mesh_slot(win, store, mesh);
        ok                 = dst->version == mesh->version || km_gpu_upload_mesh(win->gpu, copy, dst, mesh);
    }
    SDL_EndGPUCopyPass(copy);
    if (!ok)
        km_sdl_set_err(err_buf, err_cap, SDL_GetError());
    return ok;
}

static void km_gpu_scene_draw(
    KmWindow* win, const KmEngine* eng, SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, float aspect) {
    const KmGpuScene*  s     = &win->scene;
    const KmScene*     scene = &eng->draw.scene;
    const KmMeshStore* store = &eng->meshes;
    struct {
        float view_proj[16];
        float sun_dir[4];
        float sun_color[4];
        float ambient[4];
    } vert_u = {
        .sun_dir   = {scene->sun_dir.x, scene->sun_dir.y, scene->sun_dir.z, 0.0f},
        .sun_color = {scene->sun_color.x, scene->sun_color.y, scene->sun_color.z, 0.0f},
        .ambient   = {scene->ambient.x, scene->ambient.y, scene->ambient.z, 0.0f},
    };
    km_camera_matrix(&scene->camera, aspect, vert_u.view_proj);
    SDL_PushGPUVertexUniformData(cmd, 0, &vert_u, sizeof(vert_u));

    int bound_see_through = -1;
    for (size_t b = 0; b < s->frame.batch_count; ++b) {
        const KmMeshBatch* batch = &s->frame.batches[b];
        const KmMesh*      mesh  = km_mesh_get(store, batch->mesh);
        const KmGpuMesh*   gm    = km_gpu_mesh_slot(win, store, mesh);
        if (bound_see_through != (int)batch->see_through) {
            bound_see_through = (int)batch->see_through;
            SDL_BindGPUGraphicsPipeline(pass, batch->see_through ? s->see_through_pipeline : s->solid_pipeline);
            const float haze_scale = scene->has_haze ? 1.0f / (scene->haze_end - scene->haze_start) : 0.0f;
            const float frag_u[8]  = {
                scene->haze_color.x,
                scene->haze_color.y,
                scene->haze_color.z,
                0.0f,
                scene->haze_start,
                haze_scale,
                batch->see_through ? 0.0f : 1.0f,
                0.0f,
            };
            SDL_PushGPUFragmentUniformData(cmd, 0, frag_u, sizeof(frag_u));
        }
        const SDL_GPUBufferBinding buffers[2] = {
            {.buffer = gm->vertices, .offset = 0},
            {.buffer = s->instance_buf, .offset = (Uint32)(batch->first * sizeof(KmMeshInstance))},
        };
        SDL_BindGPUVertexBuffers(pass, 0, buffers, 2);
        SDL_BindGPUIndexBuffer(
            pass, &(SDL_GPUBufferBinding){.buffer = gm->indices, .offset = 0}, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        const KmTexture*                   tex     = km_texture_get(&eng->textures, mesh->texture);
        SDL_GPUTexture*                    gpu_tex = tex ? win->gpu_textures[mesh->texture - 1u].gpu_tex : nullptr;
        const SDL_GPUTextureSamplerBinding binding = {
            .texture = gpu_tex ? gpu_tex : win->white_tex,
            .sampler = gpu_tex && tex->filter == KM_FILTER_LINEAR ? s->linear_repeat : s->nearest_repeat,
        };
        SDL_BindGPUFragmentSamplers(pass, 0, &binding, 1);
        SDL_DrawGPUIndexedPrimitives(pass, mesh->index_count, (Uint32)batch->count, 0, 0, 0);
    }
}

KmWindow* km_window_open(const char* title, uint32_t width, uint32_t height, char* err_buf, size_t err_cap) {
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)) {
        if (!SDL_Init(SDL_INIT_VIDEO)) {
            km_sdl_set_err(err_buf, err_cap, SDL_GetError());
            return nullptr;
        }
    }
    KmWindow* win = calloc(1, sizeof(*win));
    if (!win)
        return nullptr;

    win->window = SDL_CreateWindow(
        title ? title : "komodo", (int)width, (int)height, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!win->window) {
        km_sdl_set_err(err_buf, err_cap, SDL_GetError());
        km_window_close(win);
        return nullptr;
    }
    SDL_SetWindowMinimumSize(win->window, 640, 420);
    float density    = SDL_GetWindowPixelDensity(win->window);
    win->pixel_scale = (density > 0.0f && isfinite(density)) ? density : 1.0f;
    km_window_load_default_ttf(win);

    win->gpu = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_MSL | SDL_GPU_SHADERFORMAT_SPIRV, false, nullptr);
    if (!win->gpu) {
        km_sdl_set_err(err_buf, err_cap, SDL_GetError());
        km_window_close(win);
        return nullptr;
    }

    if (!SDL_ClaimWindowForGPUDevice(win->gpu, win->window)) {
        km_sdl_set_err(err_buf, err_cap, SDL_GetError());
        km_window_close(win);
        return nullptr;
    }

    win->white_tex       = SDL_CreateGPUTexture(win->gpu,
                                                &(SDL_GPUTextureCreateInfo){
                                                    .type                 = SDL_GPU_TEXTURETYPE_2D,
                                                    .format               = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
                                                    .usage                = SDL_GPU_TEXTUREUSAGE_SAMPLER,
                                                    .width                = 1,
                                                    .height               = 1,
                                                    .layer_count_or_depth = 1,
                                                    .num_levels           = 1,
                                                    .sample_count         = SDL_GPU_SAMPLECOUNT_1,
                                                });
    win->nearest_sampler = SDL_CreateGPUSampler(win->gpu,
                                                &(SDL_GPUSamplerCreateInfo){
                                                    .min_filter     = SDL_GPU_FILTER_NEAREST,
                                                    .mag_filter     = SDL_GPU_FILTER_NEAREST,
                                                    .mipmap_mode    = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST,
                                                    .address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
                                                    .address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
                                                    .address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
                                                });
    win->linear_sampler  = SDL_CreateGPUSampler(win->gpu,
                                                &(SDL_GPUSamplerCreateInfo){
                                                    .min_filter     = SDL_GPU_FILTER_LINEAR,
                                                    .mag_filter     = SDL_GPU_FILTER_LINEAR,
                                                    .mipmap_mode    = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR,
                                                    .address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
                                                    .address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
                                                    .address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
                                                });
    if (!win->white_tex || !win->nearest_sampler || !win->linear_sampler) {
        km_sdl_set_err(err_buf, err_cap, SDL_GetError());
        km_window_close(win);
        return nullptr;
    }

    if (!km_window_set_shaders(win, KM_DEFAULT_VERT_SCM, KM_DEFAULT_FRAG_SCM, err_buf, err_cap)) {
        km_window_close(win);
        return nullptr;
    }

    {
        SDL_GPUShader* ivs = km_compile_gpu_shader(
            win->gpu, SDL_GPU_SHADERSTAGE_VERTEX, km_draw_instanced_vert_shader_scm(), 1u, 0u, err_buf, err_cap);
        SDL_GPUShader* ifs = km_compile_gpu_shader(
            win->gpu, SDL_GPU_SHADERSTAGE_FRAGMENT, KM_DEFAULT_FRAG_SCM, 0u, 1u, err_buf, err_cap);
        if (ivs && ifs) {
            SDL_GPUVertexBufferDescription ivbd[2] = {
                {
                    .slot               = 0,
                    .pitch              = (Uint32)(sizeof(float) * 2u),
                    .input_rate         = SDL_GPU_VERTEXINPUTRATE_VERTEX,
                    .instance_step_rate = 0,
                },
                {
                    .slot               = 1,
                    .pitch              = (Uint32)sizeof(KmGpuInstance),
                    .input_rate         = SDL_GPU_VERTEXINPUTRATE_INSTANCE,
                    .instance_step_rate = 0,
                },
            };
            SDL_GPUVertexAttribute iattrs[5] = {
                {.location = 0, .buffer_slot = 0, .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, .offset = 0},
                {
                    .location    = 1,
                    .buffer_slot = 1,
                    .format      = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4,
                    .offset      = (Uint32)offsetof(KmGpuInstance, x),
                },
                {
                    .location    = 2,
                    .buffer_slot = 1,
                    .format      = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4,
                    .offset      = (Uint32)offsetof(KmGpuInstance, u0),
                },
                {
                    .location    = 3,
                    .buffer_slot = 1,
                    .format      = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4,
                    .offset      = (Uint32)offsetof(KmGpuInstance, r),
                },
                {
                    .location    = 4,
                    .buffer_slot = 1,
                    .format      = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4,
                    .offset      = (Uint32)offsetof(KmGpuInstance, cos_r),
                },
            };
            SDL_GPUColorTargetDescription itarget = {
                .format = SDL_GetGPUSwapchainTextureFormat(win->gpu, win->window),
                .blend_state =
                    {
                        .enable_blend          = true,
                        .src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA,
                        .dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
                        .color_blend_op        = SDL_GPU_BLENDOP_ADD,
                        .src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE,
                        .dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
                        .alpha_blend_op        = SDL_GPU_BLENDOP_ADD,
                    },
            };
            SDL_GPUGraphicsPipelineCreateInfo ipci             = {0};
            ipci.vertex_shader                                 = ivs;
            ipci.fragment_shader                               = ifs;
            ipci.primitive_type                                = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
            ipci.vertex_input_state.vertex_buffer_descriptions = ivbd;
            ipci.vertex_input_state.num_vertex_buffers         = 2;
            ipci.vertex_input_state.vertex_attributes          = iattrs;
            ipci.vertex_input_state.num_vertex_attributes      = 5;
            ipci.rasterizer_state.fill_mode                    = SDL_GPU_FILLMODE_FILL;
            ipci.rasterizer_state.cull_mode                    = SDL_GPU_CULLMODE_NONE;
            ipci.target_info.color_target_descriptions         = &itarget;
            ipci.target_info.num_color_targets                 = 1;
            win->instanced_pipeline                            = SDL_CreateGPUGraphicsPipeline(win->gpu, &ipci);
        }
        if (ivs)
            SDL_ReleaseGPUShader(win->gpu, ivs);
        if (ifs)
            SDL_ReleaseGPUShader(win->gpu, ifs);
        win->unit_quad_buf = SDL_CreateGPUBuffer(
            win->gpu, &(SDL_GPUBufferCreateInfo){.usage = SDL_GPU_BUFFERUSAGE_VERTEX, .size = sizeof(float) * 12u});
    }

    if (SDL_WasInit(SDL_INIT_AUDIO)) {
        SDL_AudioSpec spec = {
            .format   = SDL_AUDIO_F32,
            .channels = 2,
            .freq     = KM_AUDIO_SAMPLE_RATE,
        };
        win->audio_stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
        if (win->audio_stream)
            SDL_ResumeAudioStreamDevice(win->audio_stream);
    }

    SDL_StartTextInput(win->window);
    return win;
}

void km_window_set_title(KmWindow* win, const char* title) {
    if (win && win->window && title)
        SDL_SetWindowTitle(win->window, title);
}

#if defined(__APPLE__)
static void km_macos_unbind_menu_close_equiv(id menu, int depth) {
    if (!menu || depth >= 4)
        return;
    typedef id (*KmObjcSendId)(id, SEL);
    typedef long (*KmObjcSendCount)(id, SEL);
    typedef id (*KmObjcSendIdx)(id, SEL, long);
    typedef SEL (*KmObjcSendSel)(id, SEL);
    typedef const char* (*KmObjcSendCStr)(id, SEL);
    typedef void (*KmObjcSendSetId)(id, SEL, id);
    typedef id (*KmObjcSendClassStr)(Class, SEL, const char*);

    SEL sel_item_array    = sel_registerName("itemArray");
    SEL sel_count         = sel_registerName("count");
    SEL sel_obj_at        = sel_registerName("objectAtIndex:");
    SEL sel_action        = sel_registerName("action");
    SEL sel_perform_close = sel_registerName("performClose:");
    SEL sel_key_equiv     = sel_registerName("keyEquivalent");
    SEL sel_set_key_equiv = sel_registerName("setKeyEquivalent:");
    SEL sel_utf8          = sel_registerName("UTF8String");
    SEL sel_submenu       = sel_registerName("submenu");
    SEL sel_str_utf8      = sel_registerName("stringWithUTF8String:");

    Class ns_string_cls = objc_getClass("NSString");
    id    empty_str =
        ns_string_cls ? ((KmObjcSendClassStr)(void (*)(void))objc_msgSend)(ns_string_cls, sel_str_utf8, "") : nil;

    id items = ((KmObjcSendId)(void (*)(void))objc_msgSend)(menu, sel_item_array);
    if (!items)
        return;
    long n = ((KmObjcSendCount)(void (*)(void))objc_msgSend)(items, sel_count);
    for (long i = 0; i < n; ++i) {
        id item = ((KmObjcSendIdx)(void (*)(void))objc_msgSend)(items, sel_obj_at, i);
        if (!item)
            continue;
        SEL         act  = ((KmObjcSendSel)(void (*)(void))objc_msgSend)(item, sel_action);
        id          keq  = ((KmObjcSendId)(void (*)(void))objc_msgSend)(item, sel_key_equiv);
        const char* utf8 = keq ? ((KmObjcSendCStr)(void (*)(void))objc_msgSend)(keq, sel_utf8) : nullptr;
        if (empty_str && (act == sel_perform_close || (utf8 && strcmp(utf8, "w") == 0))) {
            ((KmObjcSendSetId)(void (*)(void))objc_msgSend)(item, sel_set_key_equiv, empty_str);
        }
        id sub = ((KmObjcSendId)(void (*)(void))objc_msgSend)(item, sel_submenu);
        if (sub) {
            km_macos_unbind_menu_close_equiv(sub, depth + 1);
        }
    }
}
#endif

void km_window_unbind_cmd_w(KmWindow* win) {
    (void)win;
#if defined(__APPLE__)
    typedef id (*KmObjcSendClass)(Class, SEL);
    typedef id (*KmObjcSendId)(id, SEL);

    Class ns_app_cls = objc_getClass("NSApplication");
    if (!ns_app_cls)
        return;
    id app = ((KmObjcSendClass)(void (*)(void))objc_msgSend)(ns_app_cls, sel_registerName("sharedApplication"));
    if (!app)
        return;
    id main_menu = ((KmObjcSendId)(void (*)(void))objc_msgSend)(app, sel_registerName("mainMenu"));
    if (main_menu) {
        km_macos_unbind_menu_close_equiv(main_menu, 0);
    }
#endif
}

void km_window_close(KmWindow* win) {
    if (!win)
        return;
    if (win->audio_stream) {
        SDL_DestroyAudioStream(win->audio_stream);
        win->audio_stream = nullptr;
    }
    if (win->gpu) {
        SDL_WaitForGPUIdle(win->gpu);
        for (int i = 0; i < KM_DEFAULT_FONT_CACHE_CAP; ++i) {
            if (win->default_fonts[i].gpu_tex) {
                SDL_ReleaseGPUTexture(win->gpu, win->default_fonts[i].gpu_tex);
                win->default_fonts[i].gpu_tex = nullptr;
            }
        }
        for (uint32_t i = 0; i < KM_MAX_TEXTURES; ++i) {
            if (win->gpu_textures[i].gpu_tex)
                SDL_ReleaseGPUTexture(win->gpu, win->gpu_textures[i].gpu_tex);
        }
        km_gpu_scene_release(win->gpu, &win->scene);
        if (win->white_tex)
            SDL_ReleaseGPUTexture(win->gpu, win->white_tex);
        if (win->nearest_sampler)
            SDL_ReleaseGPUSampler(win->gpu, win->nearest_sampler);
        if (win->linear_sampler)
            SDL_ReleaseGPUSampler(win->gpu, win->linear_sampler);
        if (win->tex_transfer_buf)
            SDL_ReleaseGPUTransferBuffer(win->gpu, win->tex_transfer_buf);
        if (win->instance_transfer_buf)
            SDL_ReleaseGPUTransferBuffer(win->gpu, win->instance_transfer_buf);
        if (win->instance_buf)
            SDL_ReleaseGPUBuffer(win->gpu, win->instance_buf);
        if (win->unit_quad_buf)
            SDL_ReleaseGPUBuffer(win->gpu, win->unit_quad_buf);
        if (win->transfer_buf)
            SDL_ReleaseGPUTransferBuffer(win->gpu, win->transfer_buf);
        if (win->vertex_buf)
            SDL_ReleaseGPUBuffer(win->gpu, win->vertex_buf);
        if (win->instanced_pipeline)
            SDL_ReleaseGPUGraphicsPipeline(win->gpu, win->instanced_pipeline);
        if (win->pipeline)
            SDL_ReleaseGPUGraphicsPipeline(win->gpu, win->pipeline);
        if (win->window)
            SDL_ReleaseWindowFromGPUDevice(win->gpu, win->window);
        SDL_DestroyGPUDevice(win->gpu);
    }
    for (int i = 0; i < KM_DEFAULT_FONT_CACHE_CAP; ++i) {
        free(win->default_fonts[i].pending_rgba);
        win->default_fonts[i].pending_rgba = nullptr;
    }
    free(win->default_ttf_bytes);
    win->default_ttf_bytes = nullptr;
    if (win->window)
        SDL_DestroyWindow(win->window);
    free(win->scene.meshes);
    km_scene_frame_free(&win->scene.frame);
    free(win->tess.verts);
    free(win->tess.instances);
    free(win->tess.batches);
    free(win);
    SDL_Quit();
}

bool km_window_set_shaders(KmWindow* win, const char* vert_scm, const char* frag_scm, char* err_buf, size_t err_cap) {
    if (!win || !win->gpu || !win->window)
        return false;
    const char* vsrc   = vert_scm ? vert_scm : KM_DEFAULT_VERT_SCM;
    const char* fsrc   = frag_scm ? frag_scm : KM_DEFAULT_FRAG_SCM;
    bool        has_uv = (strstr(vsrc, "(1 :vec2") != nullptr);
    bool        frag_u = (strstr(fsrc, "(uniforms") != nullptr);
    bool        frag_s = (strstr(fsrc, "(samplers") != nullptr);

    SDL_GPUShader* vs = km_compile_gpu_shader(win->gpu, SDL_GPU_SHADERSTAGE_VERTEX, vsrc, 1u, 0u, err_buf, err_cap);
    if (!vs)
        return false;
    SDL_GPUShader* fs = km_compile_gpu_shader(
        win->gpu, SDL_GPU_SHADERSTAGE_FRAGMENT, fsrc, frag_u ? 1u : 0u, frag_s ? 1u : 0u, err_buf, err_cap);
    if (!fs) {
        SDL_ReleaseGPUShader(win->gpu, vs);
        return false;
    }

    SDL_GPUVertexBufferDescription vbd = {
        .slot               = 0,
        .pitch              = sizeof(KmGpuVertex),
        .input_rate         = SDL_GPU_VERTEXINPUTRATE_VERTEX,
        .instance_step_rate = 0,
    };
    SDL_GPUVertexAttribute attrs[3] = {
        {.location = 0, .buffer_slot = 0, .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, .offset = 0},
        {
            .location    = 1,
            .buffer_slot = 0,
            .format      = has_uv ? SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2 : SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4,
            .offset      = has_uv ? (Uint32)offsetof(KmGpuVertex, u) : (Uint32)offsetof(KmGpuVertex, r),
        },
        {
            .location    = 2,
            .buffer_slot = 0,
            .format      = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4,
            .offset      = (Uint32)offsetof(KmGpuVertex, r),
        },
    };
    SDL_GPUColorTargetDescription target = {
        .format = SDL_GetGPUSwapchainTextureFormat(win->gpu, win->window),
        .blend_state =
            {
                .enable_blend          = true,
                .src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA,
                .dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
                .color_blend_op        = SDL_GPU_BLENDOP_ADD,
                .src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE,
                .dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
                .alpha_blend_op        = SDL_GPU_BLENDOP_ADD,
            },
    };

    SDL_GPUGraphicsPipelineCreateInfo pci             = {0};
    pci.vertex_shader                                 = vs;
    pci.fragment_shader                               = fs;
    pci.primitive_type                                = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pci.vertex_input_state.vertex_buffer_descriptions = &vbd;
    pci.vertex_input_state.num_vertex_buffers         = 1;
    pci.vertex_input_state.vertex_attributes          = attrs;
    pci.vertex_input_state.num_vertex_attributes      = has_uv ? 3u : 2u;
    pci.rasterizer_state.fill_mode                    = SDL_GPU_FILLMODE_FILL;
    pci.rasterizer_state.cull_mode                    = SDL_GPU_CULLMODE_NONE;
    pci.target_info.color_target_descriptions         = &target;
    pci.target_info.num_color_targets                 = 1;

    SDL_GPUGraphicsPipeline* pipe = SDL_CreateGPUGraphicsPipeline(win->gpu, &pci);
    SDL_ReleaseGPUShader(win->gpu, vs);
    SDL_ReleaseGPUShader(win->gpu, fs);
    if (!pipe) {
        km_sdl_set_err(err_buf, err_cap, SDL_GetError());
        return false;
    }
    if (win->pipeline)
        SDL_ReleaseGPUGraphicsPipeline(win->gpu, win->pipeline);
    win->pipeline          = pipe;
    win->frag_has_uniforms = frag_u;
    win->frag_has_samplers = frag_s;
    return true;
}

static int km_translate_sdl_key(SDL_Keycode sym) {
    if (sym >= 32 && sym < 127)
        return (int)sym;
    switch (sym) {
    case SDLK_BACKSPACE:
        return KM_KEY_BACKSPACE;
    case SDLK_TAB:
        return KM_KEY_TAB;
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
        return KM_KEY_ENTER;
    case SDLK_ESCAPE:
        return KM_KEY_ESCAPE;
    case SDLK_DELETE:
        return KM_KEY_DELETE;
    case SDLK_LEFT:
        return KM_KEY_LEFT;
    case SDLK_RIGHT:
        return KM_KEY_RIGHT;
    case SDLK_UP:
        return KM_KEY_UP;
    case SDLK_DOWN:
        return KM_KEY_DOWN;
    case SDLK_HOME:
        return KM_KEY_HOME;
    case SDLK_END:
        return KM_KEY_END;
    case SDLK_PAGEUP:
        return KM_KEY_PGUP;
    case SDLK_PAGEDOWN:
        return KM_KEY_PGDN;
    case SDLK_F1:
        return KM_KEY_F1;
    case SDLK_F2:
        return KM_KEY_F2;
    case SDLK_F3:
        return KM_KEY_F3;
    case SDLK_F4:
        return KM_KEY_F4;
    case SDLK_F5:
        return KM_KEY_F5;
    case SDLK_F6:
        return KM_KEY_F6;
    case SDLK_F7:
        return KM_KEY_F7;
    case SDLK_F8:
        return KM_KEY_F8;
    case SDLK_F9:
        return KM_KEY_F9;
    case SDLK_F10:
        return KM_KEY_F10;
    case SDLK_F11:
        return KM_KEY_F11;
    case SDLK_F12:
        return KM_KEY_F12;
    case SDLK_KP_PLUS:
        return '+';
    case SDLK_KP_MINUS:
        return '-';
    case SDLK_KP_0:
        return '0';
    default:
        return -1;
    }
}

static void km_window_sync_metrics(KmWindow* win, KmEngine* eng) {
    if (!win || !win->window || !eng)
        return;
    int lw = 0, lh = 0;
    int pw = 0, ph = 0;
    SDL_GetWindowSize(win->window, &lw, &lh);
    SDL_GetWindowSizeInPixels(win->window, &pw, &ph);
    float density = SDL_GetWindowPixelDensity(win->window);
    float scale   = (lw > 0 && lh > 0 && pw > 0 && ph > 0) ? ((float)pw / (float)lw) : density;
    if (!(scale > 0.0f && isfinite(scale))) {
        scale = (density > 0.0f && isfinite(density)) ? density : 1.0f;
    }
    if (lw > 0 && lh > 0 && ((uint32_t)lw != eng->width || (uint32_t)lh != eng->height)) {
        km_engine_resize(eng, (uint32_t)lw, (uint32_t)lh);
    }
    win->pixel_scale = scale;
    eng->pixel_scale = scale;
    km_font_store_set_pixel_scale(&eng->fonts, &eng->textures, scale);
}

static uint32_t km_translate_sdl_mods(SDL_Keymod m) {
    uint32_t out = 0;
    if (m & SDL_KMOD_SHIFT)
        out |= KM_MOD_SHIFT;
    if (m & SDL_KMOD_CTRL)
        out |= KM_MOD_CTRL;
    if (m & SDL_KMOD_ALT)
        out |= KM_MOD_ALT;
    if (m & SDL_KMOD_GUI)
        out |= KM_MOD_GUI;
    return out;
}

static void km_window_sync_mouse_capture(KmWindow* win, const KmEngine* eng) {
    if (!win || !win->window || !eng)
        return;
    if (win->mouse_captured != eng->mouse_captured) {
        if (SDL_SetWindowRelativeMouseMode(win->window, eng->mouse_captured)) {
            win->mouse_captured = eng->mouse_captured;
        }
    }
}

void km_window_poll(KmWindow* win, KmEngine* eng) {
    if (!win || !eng)
        return;
    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        switch (ev.type) {
        case SDL_EVENT_QUIT:
            eng->quit_requested = true;
            break;
        case SDL_EVENT_WINDOW_RESIZED:
            if (ev.window.data1 > 0 && ev.window.data2 > 0) {
                km_engine_resize(eng, (uint32_t)ev.window.data1, (uint32_t)ev.window.data2);
            }
            break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            memset(eng->input.keys_down, 0, sizeof(eng->input.keys_down));
            memset(eng->input.mouse_down, 0, sizeof(eng->input.mouse_down));
            eng->input.mods     = 0u;
            eng->mouse_captured = false;
            break;
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
            break;
        case SDL_EVENT_MOUSE_MOTION:
            eng->input.mouse_dx += ev.motion.xrel;
            eng->input.mouse_dy += ev.motion.yrel;
            eng->input.mouse_x = ev.motion.x;
            eng->input.mouse_y = ev.motion.y;
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP: {
            int btn = (int)ev.button.button - 1;
            if (btn >= 0 && btn < KM_MOUSE_BUTTON_COUNT) {
                bool down = (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
                if (down && !eng->input.mouse_down[btn]) {
                    eng->input.mouse_pressed[btn] = true;
                    eng->input.mouse_clicks[btn]  = ev.button.clicks;
                }
                if (!down && eng->input.mouse_down[btn])
                    eng->input.mouse_released[btn] = true;
                eng->input.mouse_down[btn] = down;
            }
            eng->input.mouse_x = ev.button.x;
            eng->input.mouse_y = ev.button.y;
            break;
        }
        case SDL_EVENT_MOUSE_WHEEL:
            eng->input.scroll_y += ev.wheel.y;
            break;
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP: {
            eng->input.mods = km_translate_sdl_mods(ev.key.mod);
            int k           = km_translate_sdl_key(ev.key.key);
            if (k >= 0 && k < KM_KEY_COUNT) {
                bool down        = (ev.type == SDL_EVENT_KEY_DOWN);
                bool repeat      = ev.key.repeat != 0;
                bool is_edit_nav = (k == KM_KEY_BACKSPACE || k == KM_KEY_DELETE || k == KM_KEY_LEFT ||
                                    k == KM_KEY_RIGHT || k == KM_KEY_UP || k == KM_KEY_DOWN || k == KM_KEY_HOME ||
                                    k == KM_KEY_END || k == KM_KEY_PGUP || k == KM_KEY_PGDN);
                bool has_mod     = (eng->input.mods & (KM_MOD_CTRL | KM_MOD_ALT)) != 0u;
                if (down && (!repeat || is_edit_nav || has_mod))
                    eng->input.keys_pressed[k] = true;
                if (!down && eng->input.keys_down[k])
                    eng->input.keys_released[k] = true;
                eng->input.keys_down[k] = down;
            }
            break;
        }
        case SDL_EVENT_TEXT_INPUT:
            eng->input.mods = km_translate_sdl_mods(SDL_GetModState());
            if (!(eng->input.mods & (KM_MOD_CTRL | KM_MOD_ALT | KM_MOD_GUI))) {
                km_input_push_text(&eng->input, ev.text.text);
            }
            break;
        default:
            break;
        }
    }

    km_window_sync_metrics(win, eng);
    km_window_sync_mouse_capture(win, eng);
    if (win->audio_stream) {
        const int target_bytes = 2048 * 2 * (int)sizeof(float);
        while (SDL_GetAudioStreamQueued(win->audio_stream) < target_bytes) {
            float mix_buf[512 * 2];
            km_audio_mix_f32(&eng->audio, mix_buf, 512u);
            if (eng->stream_ring && eng->stream_ring->channels == 2u) {
                float    ring_buf[512 * 2];
                uint32_t got = km_audio_ring_read(eng->stream_ring, ring_buf, 512u);
                for (uint32_t s = 0; s < got * 2u; ++s) {
                    float v = mix_buf[s] + ring_buf[s];
                    if (v > 1.0f)
                        v = 1.0f;
                    else if (v < -1.0f)
                        v = -1.0f;
                    mix_buf[s] = v;
                }
            }
            if (!SDL_PutAudioStreamData(win->audio_stream, mix_buf, (int)sizeof(mix_buf)))
                break;
        }
    }
}

bool km_window_set_vsync(KmWindow* win, bool on) {
    if (!win || !win->gpu || !win->window)
        return false;
    SDL_GPUPresentMode mode = SDL_GPU_PRESENTMODE_VSYNC;
    if (!on) {
        mode = SDL_WindowSupportsGPUPresentMode(win->gpu, win->window, SDL_GPU_PRESENTMODE_IMMEDIATE)
                   ? SDL_GPU_PRESENTMODE_IMMEDIATE
                   : SDL_GPU_PRESENTMODE_MAILBOX;
        if (!SDL_WindowSupportsGPUPresentMode(win->gpu, win->window, mode))
            return false;
    }
    return SDL_SetGPUSwapchainParameters(win->gpu, win->window, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, mode);
}

bool km_window_present(KmWindow* win, const KmEngine* eng, char* err_buf, size_t err_cap) {
    if (!win || !win->gpu || !win->pipeline || !eng)
        return false;
    km_window_sync_mouse_capture(win, eng);

    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(win->gpu);
    if (!cmd) {
        km_sdl_set_err(err_buf, err_cap, SDL_GetError());
        return false;
    }

    SDL_GPUTexture* swapchain = nullptr;
    Uint32          swap_w = 0, swap_h = 0;
    if (!SDL_WaitAndAcquireGPUSwapchainTexture(cmd, win->window, &swapchain, &swap_w, &swap_h)) {
        km_sdl_set_err(err_buf, err_cap, SDL_GetError());
        SDL_SubmitGPUCommandBuffer(cmd);
        return false;
    }
    if (!swapchain || swap_w == 0 || swap_h == 0) {
        SDL_SubmitGPUCommandBuffer(cmd);
        return true;
    }

    win->present_frame++;
    float w       = (float)(eng->width ? eng->width : swap_w);
    float h       = (float)(eng->height ? eng->height : swap_h);
    float scale_x = (float)swap_w / w;
    float scale_y = (float)swap_h / h;
    float dpr = (scale_x > 0.0f && isfinite(scale_x)) ? scale_x : (eng->pixel_scale > 0.0f ? eng->pixel_scale : 1.0f);
    if (dpr < 0.5f || !isfinite(dpr))
        dpr = 1.0f;
    win->pixel_scale = dpr;

    win->tess.vert_count  = 0;
    win->tess.inst_count  = 0;
    win->tess.batch_count = 0;
    km_tess_begin_batch(&win->tess, false, (KmRect){0.0f, 0.0f, 0.0f, 0.0f}, 0u, false);

    SDL_FColor clear = {0.07f, 0.08f, 0.11f, 1.0f};
    for (size_t i = 0; i < eng->draw.count; ++i) {
        const KmDrawCmd* dcmd = &eng->draw.cmds[i];
        if (dcmd->kind == KM_CMD_CLEAR) {
            clear = (SDL_FColor){(float)dcmd->color.r / 255.0f,
                                 (float)dcmd->color.g / 255.0f,
                                 (float)dcmd->color.b / 255.0f,
                                 (float)dcmd->color.a / 255.0f};
        } else {
            km_tess_cmd(win, &win->tess, eng, dcmd, dpr);
        }
    }
    if (win->tess.batch_count > 0) {
        KmGpuBatch* last = &win->tess.batches[win->tess.batch_count - 1u];
        last->count      = (last->instanced ? win->tess.inst_count : win->tess.vert_count) - last->first;
    }

    /* Compute dirty textures to upload */
    Uint32 tex_upload_bytes                         = win->white_uploaded ? 0u : 4u;
    bool   dirty_slots[KM_MAX_TEXTURES]             = {0};
    bool   dirty_default[KM_DEFAULT_FONT_CACHE_CAP] = {0};
    for (uint32_t i = 0; i < KM_MAX_TEXTURES; ++i) {
        const KmTexture* src = &eng->textures.slots[i];
        KmGpuTexEntry*   dst = &win->gpu_textures[i];
        if (!src->in_use) {
            if (dst->gpu_tex) {
                SDL_ReleaseGPUTexture(win->gpu, dst->gpu_tex);
                memset(dst, 0, sizeof(*dst));
            }
            continue;
        }
        if (!dst->gpu_tex || dst->width != src->width || dst->height != src->height || dst->version != src->version) {
            if (!dst->gpu_tex || dst->width != src->width || dst->height != src->height) {
                if (dst->gpu_tex)
                    SDL_ReleaseGPUTexture(win->gpu, dst->gpu_tex);
                dst->gpu_tex = SDL_CreateGPUTexture(win->gpu,
                                                    &(SDL_GPUTextureCreateInfo){
                                                        .type                 = SDL_GPU_TEXTURETYPE_2D,
                                                        .format               = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
                                                        .usage                = SDL_GPU_TEXTUREUSAGE_SAMPLER,
                                                        .width                = src->width,
                                                        .height               = src->height,
                                                        .layer_count_or_depth = 1,
                                                        .num_levels           = 1,
                                                        .sample_count         = SDL_GPU_SAMPLECOUNT_1,
                                                    });
                dst->width   = src->width;
                dst->height  = src->height;
            }
            if (dst->gpu_tex && src->pixels) {
                dirty_slots[i] = true;
                tex_upload_bytes += src->width * src->height * 4u;
            }
        }
    }
    for (int i = 0; i < KM_DEFAULT_FONT_CACHE_CAP; ++i) {
        const KmDefaultFontSlot* df = &win->default_fonts[i];
        if (df->in_use && df->gpu_tex && df->pending_rgba) {
            dirty_default[i] = true;
            tex_upload_bytes += df->atlas_w * df->atlas_h * 4u;
        }
    }

    Uint32 need_bytes      = (Uint32)(win->tess.vert_count * sizeof(KmGpuVertex));
    Uint32 need_inst_bytes = (Uint32)(win->tess.inst_count * sizeof(KmGpuInstance));
    bool   need_quad_init  = (!win->unit_quad_uploaded && win->unit_quad_buf != nullptr);
    if (need_bytes > 0 || need_inst_bytes > 0 || need_quad_init || tex_upload_bytes > 0) {
        if (need_bytes > 0 && need_bytes > win->vertex_buf_cap_bytes) {
            Uint32 new_cap = win->vertex_buf_cap_bytes ? win->vertex_buf_cap_bytes * 2u : 65536u;
            while (new_cap < need_bytes)
                new_cap *= 2u;
            if (win->vertex_buf)
                SDL_ReleaseGPUBuffer(win->gpu, win->vertex_buf);
            if (win->transfer_buf)
                SDL_ReleaseGPUTransferBuffer(win->gpu, win->transfer_buf);
            win->vertex_buf = SDL_CreateGPUBuffer(
                win->gpu, &(SDL_GPUBufferCreateInfo){.usage = SDL_GPU_BUFFERUSAGE_VERTEX, .size = new_cap});
            win->transfer_buf = SDL_CreateGPUTransferBuffer(
                win->gpu,
                &(SDL_GPUTransferBufferCreateInfo){.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = new_cap});
            win->vertex_buf_cap_bytes   = new_cap;
            win->transfer_buf_cap_bytes = new_cap;
        }
        if (need_inst_bytes > 0 && need_inst_bytes > win->instance_buf_cap_bytes) {
            Uint32 new_cap = win->instance_buf_cap_bytes ? win->instance_buf_cap_bytes * 2u : 16384u;
            while (new_cap < need_inst_bytes)
                new_cap *= 2u;
            if (win->instance_buf)
                SDL_ReleaseGPUBuffer(win->gpu, win->instance_buf);
            if (win->instance_transfer_buf)
                SDL_ReleaseGPUTransferBuffer(win->gpu, win->instance_transfer_buf);
            win->instance_buf = SDL_CreateGPUBuffer(
                win->gpu, &(SDL_GPUBufferCreateInfo){.usage = SDL_GPU_BUFFERUSAGE_VERTEX, .size = new_cap});
            win->instance_transfer_buf = SDL_CreateGPUTransferBuffer(
                win->gpu,
                &(SDL_GPUTransferBufferCreateInfo){.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = new_cap});
            win->instance_buf_cap_bytes      = new_cap;
            win->instance_transfer_cap_bytes = new_cap;
        }
        if (tex_upload_bytes > 0 && tex_upload_bytes > win->tex_transfer_cap_bytes) {
            Uint32 new_cap = win->tex_transfer_cap_bytes ? win->tex_transfer_cap_bytes * 2u : 65536u;
            while (new_cap < tex_upload_bytes)
                new_cap *= 2u;
            if (win->tex_transfer_buf)
                SDL_ReleaseGPUTransferBuffer(win->gpu, win->tex_transfer_buf);
            win->tex_transfer_buf = SDL_CreateGPUTransferBuffer(
                win->gpu,
                &(SDL_GPUTransferBufferCreateInfo){.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = new_cap});
            win->tex_transfer_cap_bytes = new_cap;
        }

        Uint8* tex_mapped = nullptr;
        if (tex_upload_bytes > 0 && win->tex_transfer_buf) {
            tex_mapped = SDL_MapGPUTransferBuffer(win->gpu, win->tex_transfer_buf, true);
            if (tex_mapped) {
                Uint32 off = 0u;
                if (!win->white_uploaded) {
                    static const Uint8 WHITE_PX[4] = {255u, 255u, 255u, 255u};
                    memcpy(tex_mapped + off, WHITE_PX, 4u);
                    off += 4u;
                }
                for (uint32_t i = 0; i < KM_MAX_TEXTURES; ++i) {
                    if (!dirty_slots[i])
                        continue;
                    const KmTexture* src = &eng->textures.slots[i];
                    Uint32           sz  = src->width * src->height * 4u;
                    memcpy(tex_mapped + off, src->pixels, sz);
                    off += sz;
                }
                for (int i = 0; i < KM_DEFAULT_FONT_CACHE_CAP; ++i) {
                    if (!dirty_default[i])
                        continue;
                    const KmDefaultFontSlot* df = &win->default_fonts[i];
                    Uint32                   sz = df->atlas_w * df->atlas_h * 4u;
                    memcpy(tex_mapped + off, df->pending_rgba, sz);
                    off += sz;
                }
                SDL_UnmapGPUTransferBuffer(win->gpu, win->tex_transfer_buf);
            }
        }

        bool need_v_copy = false;
        if (need_bytes > 0 && win->transfer_buf && win->vertex_buf) {
            void* mapped = SDL_MapGPUTransferBuffer(win->gpu, win->transfer_buf, true);
            if (mapped) {
                memcpy(mapped, win->tess.verts, need_bytes);
                SDL_UnmapGPUTransferBuffer(win->gpu, win->transfer_buf);
                need_v_copy = true;
            }
        }

        bool need_i_copy = false;
        if (need_inst_bytes > 0 && win->instance_transfer_buf && win->instance_buf) {
            void* mapped = SDL_MapGPUTransferBuffer(win->gpu, win->instance_transfer_buf, true);
            if (mapped) {
                memcpy(mapped, win->tess.instances, need_inst_bytes);
                SDL_UnmapGPUTransferBuffer(win->gpu, win->instance_transfer_buf);
                need_i_copy = true;
            }
        }

        SDL_GPUTransferBuffer* quad_tb = nullptr;
        if (need_quad_init) {
            static const float UNIT_QUAD[12] = {
                0.0f, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 1.0f};
            quad_tb = SDL_CreateGPUTransferBuffer(
                win->gpu,
                &(SDL_GPUTransferBufferCreateInfo){.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
                                                   .size  = sizeof(UNIT_QUAD)});
            if (quad_tb) {
                void* qm = SDL_MapGPUTransferBuffer(win->gpu, quad_tb, true);
                if (qm) {
                    memcpy(qm, UNIT_QUAD, sizeof(UNIT_QUAD));
                    SDL_UnmapGPUTransferBuffer(win->gpu, quad_tb);
                } else {
                    SDL_ReleaseGPUTransferBuffer(win->gpu, quad_tb);
                    quad_tb = nullptr;
                }
            }
        }

        if (need_v_copy || need_i_copy || quad_tb || tex_mapped) {
            SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
            if (quad_tb) {
                SDL_UploadToGPUBuffer(
                    copy,
                    &(SDL_GPUTransferBufferLocation){.transfer_buffer = quad_tb, .offset = 0},
                    &(SDL_GPUBufferRegion){.buffer = win->unit_quad_buf, .offset = 0, .size = sizeof(float) * 12u},
                    true);
                win->unit_quad_uploaded = true;
            }
            if (need_v_copy) {
                SDL_UploadToGPUBuffer(
                    copy,
                    &(SDL_GPUTransferBufferLocation){.transfer_buffer = win->transfer_buf, .offset = 0},
                    &(SDL_GPUBufferRegion){.buffer = win->vertex_buf, .offset = 0, .size = need_bytes},
                    true);
            }
            if (need_i_copy) {
                SDL_UploadToGPUBuffer(
                    copy,
                    &(SDL_GPUTransferBufferLocation){.transfer_buffer = win->instance_transfer_buf, .offset = 0},
                    &(SDL_GPUBufferRegion){.buffer = win->instance_buf, .offset = 0, .size = need_inst_bytes},
                    true);
            }
            if (tex_mapped) {
                Uint32 off = 0u;
                if (!win->white_uploaded) {
                    SDL_UploadToGPUTexture(copy,
                                           &(SDL_GPUTextureTransferInfo){
                                               .transfer_buffer = win->tex_transfer_buf,
                                               .offset          = off,
                                               .pixels_per_row  = 1u,
                                               .rows_per_layer  = 1u,
                                           },
                                           &(SDL_GPUTextureRegion){
                                               .texture = win->white_tex,
                                               .w       = 1u,
                                               .h       = 1u,
                                               .d       = 1u,
                                           },
                                           true);
                    off += 4u;
                    win->white_uploaded = true;
                }
                for (uint32_t i = 0; i < KM_MAX_TEXTURES; ++i) {
                    if (!dirty_slots[i])
                        continue;
                    const KmTexture* src = &eng->textures.slots[i];
                    KmGpuTexEntry*   dst = &win->gpu_textures[i];
                    SDL_UploadToGPUTexture(copy,
                                           &(SDL_GPUTextureTransferInfo){
                                               .transfer_buffer = win->tex_transfer_buf,
                                               .offset          = off,
                                               .pixels_per_row  = src->width,
                                               .rows_per_layer  = src->height,
                                           },
                                           &(SDL_GPUTextureRegion){
                                               .texture = dst->gpu_tex,
                                               .w       = src->width,
                                               .h       = src->height,
                                               .d       = 1u,
                                           },
                                           true);
                    off += src->width * src->height * 4u;
                    dst->version = src->version;
                }
                for (int i = 0; i < KM_DEFAULT_FONT_CACHE_CAP; ++i) {
                    if (!dirty_default[i])
                        continue;
                    KmDefaultFontSlot* df = &win->default_fonts[i];
                    SDL_UploadToGPUTexture(copy,
                                           &(SDL_GPUTextureTransferInfo){
                                               .transfer_buffer = win->tex_transfer_buf,
                                               .offset          = off,
                                               .pixels_per_row  = df->atlas_w,
                                               .rows_per_layer  = df->atlas_h,
                                           },
                                           &(SDL_GPUTextureRegion){
                                               .texture = df->gpu_tex,
                                               .w       = df->atlas_w,
                                               .h       = df->atlas_h,
                                               .d       = 1u,
                                           },
                                           true);
                    off += df->atlas_w * df->atlas_h * 4u;
                    free(df->pending_rgba);
                    df->pending_rgba = nullptr;
                }
            }
            SDL_EndGPUCopyPass(copy);
        }
        if (quad_tb) {
            SDL_ReleaseGPUTransferBuffer(win->gpu, quad_tb);
        }
    }

    SDL_GPUColorTargetInfo color_target = {
        .texture     = swapchain,
        .clear_color = clear,
        .load_op     = SDL_GPU_LOADOP_CLEAR,
        .store_op    = SDL_GPU_STOREOP_STORE,
    };
    if (!km_gpu_scene_prepare(win, eng, cmd, swap_w, swap_h, err_buf, err_cap)) {
        SDL_SubmitGPUCommandBuffer(cmd);
        return false;
    }
    if (win->scene.frame.instance_count > 0u) {
        const SDL_GPUDepthStencilTargetInfo depth_target = {
            .texture          = win->scene.depth_tex,
            .clear_depth      = 0.0f,
            .load_op          = SDL_GPU_LOADOP_CLEAR,
            .store_op         = SDL_GPU_STOREOP_DONT_CARE,
            .stencil_load_op  = SDL_GPU_LOADOP_DONT_CARE,
            .stencil_store_op = SDL_GPU_STOREOP_DONT_CARE,
            .cycle            = true,
        };
        SDL_GPURenderPass* scene_pass = SDL_BeginGPURenderPass(cmd, &color_target, 1, &depth_target);
        SDL_SetGPUViewport(scene_pass, &(SDL_GPUViewport){0.0f, 0.0f, (float)swap_w, (float)swap_h, 0.0f, 1.0f});
        km_gpu_scene_draw(win, eng, cmd, scene_pass, w / h);
        SDL_EndGPURenderPass(scene_pass);
        color_target.load_op = SDL_GPU_LOADOP_LOAD; /* the 2D commands go on top */
    }
    SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd, &color_target, 1, nullptr);
    SDL_BindGPUGraphicsPipeline(pass, win->pipeline);
    SDL_SetGPUViewport(pass, &(SDL_GPUViewport){0.0f, 0.0f, (float)swap_w, (float)swap_h, 0.0f, 1.0f});

    float mvp[16] = {
        2.0f / w,
        0.0f,
        0.0f,
        0.0f,
        0.0f,
        -2.0f / h,
        0.0f,
        0.0f,
        0.0f,
        0.0f,
        1.0f,
        0.0f,
        -1.0f,
        1.0f,
        0.0f,
        1.0f,
    };
    SDL_PushGPUVertexUniformData(cmd, 0, mvp, sizeof(mvp));
    if (win->frag_has_uniforms) {
        float frag_u[8] = {
            (float)eng->elapsed,
            w,
            h,
            eng->input.mouse_x,
            eng->input.mouse_y,
            (float)eng->frame,
            0.0f,
            0.0f,
        };
        SDL_PushGPUFragmentUniformData(cmd, 0, frag_u, sizeof(frag_u));
    }

    bool has_vert_draws = (need_bytes > 0 && win->vertex_buf);
    bool has_inst_draws = (need_inst_bytes > 0 && win->instance_buf && win->instanced_pipeline && win->unit_quad_buf);
    if (has_vert_draws || has_inst_draws) {
        SDL_GPUGraphicsPipeline* bound_pipe = win->pipeline;
        if (has_vert_draws) {
            SDL_BindGPUVertexBuffers(pass, 0, &(SDL_GPUBufferBinding){.buffer = win->vertex_buf, .offset = 0}, 1);
        }
        for (size_t b = 0; b < win->tess.batch_count; ++b) {
            const KmGpuBatch* batch = &win->tess.batches[b];
            if (batch->count == 0)
                continue;
            if (batch->instanced && !has_inst_draws)
                continue;
            if (!batch->instanced && !has_vert_draws)
                continue;
            if (batch->has_clip) {
                KmIntRect sc = {0};
                if (!km_scale_scissor_rect(batch->clip, scale_x, scale_y, swap_w, swap_h, &sc))
                    continue;
                SDL_SetGPUScissor(pass, &(SDL_Rect){sc.x, sc.y, sc.w, sc.h});
            } else {
                SDL_SetGPUScissor(pass, &(SDL_Rect){0, 0, (int)swap_w, (int)swap_h});
            }
            if (batch->instanced) {
                if (bound_pipe != win->instanced_pipeline) {
                    SDL_BindGPUGraphicsPipeline(pass, win->instanced_pipeline);
                    bound_pipe = win->instanced_pipeline;
                }
                SDL_GPUBufferBinding ibind[2] = {
                    {.buffer = win->unit_quad_buf, .offset = 0},
                    {.buffer = win->instance_buf, .offset = (Uint32)(batch->first * sizeof(KmGpuInstance))},
                };
                SDL_BindGPUVertexBuffers(pass, 0, ibind, 2);
            } else if (bound_pipe != win->pipeline) {
                SDL_BindGPUGraphicsPipeline(pass, win->pipeline);
                SDL_BindGPUVertexBuffers(pass, 0, &(SDL_GPUBufferBinding){.buffer = win->vertex_buf, .offset = 0}, 1);
                bound_pipe = win->pipeline;
            }
            if (batch->instanced || win->frag_has_samplers) {
                SDL_GPUTexture* bind_tex = win->white_tex;
                SDL_GPUSampler* bind_smp = win->nearest_sampler;
                if (batch->texture_id >= KM_GPU_TEX_DEFAULT_BASE) {
                    uint32_t df_idx = batch->texture_id - KM_GPU_TEX_DEFAULT_BASE;
                    if (df_idx < (uint32_t)KM_DEFAULT_FONT_CACHE_CAP && win->default_fonts[df_idx].in_use &&
                        win->default_fonts[df_idx].gpu_tex) {
                        bind_tex = win->default_fonts[df_idx].gpu_tex;
                        bind_smp = win->nearest_sampler;
                    }
                } else if (batch->texture_id > 0u && batch->texture_id <= KM_MAX_TEXTURES) {
                    const KmTexture*     src = km_texture_get(&eng->textures, batch->texture_id);
                    const KmGpuTexEntry* ent = &win->gpu_textures[batch->texture_id - 1u];
                    if (src && ent->gpu_tex) {
                        bind_tex = ent->gpu_tex;
                        bind_smp = src->filter == KM_FILTER_LINEAR ? win->linear_sampler : win->nearest_sampler;
                    }
                }
                SDL_BindGPUFragmentSamplers(
                    pass, 0, &(SDL_GPUTextureSamplerBinding){.texture = bind_tex, .sampler = bind_smp}, 1);
            }
            if (batch->instanced) {
                SDL_DrawGPUPrimitives(pass, 6u, (Uint32)batch->count, 0u, 0u);
            } else {
                SDL_DrawGPUPrimitives(pass, (Uint32)batch->count, 1, (Uint32)batch->first, 0);
            }
        }
    }

    SDL_EndGPURenderPass(pass);
    if (!SDL_SubmitGPUCommandBuffer(cmd)) {
        km_sdl_set_err(err_buf, err_cap, SDL_GetError());
        return false;
    }
    return true;
}

static char* km_sdl3_clip_get(void* userdata) {
    (void)userdata;
    char* sdl_txt = SDL_GetClipboardText();
    if (!sdl_txt)
        return nullptr;
    size_t len  = strlen(sdl_txt);
    char*  copy = malloc(len + 1u);
    if (copy)
        memcpy(copy, sdl_txt, len + 1u);
    SDL_free(sdl_txt);
    return copy;
}

static bool km_sdl3_clip_set(const char* text, void* userdata) {
    (void)userdata;
    return text ? SDL_SetClipboardText(text) : false;
}

void km_sdl3_attach_clipboard(KmEngine* eng) {
    if (eng)
        km_engine_set_clipboard_hooks(eng, km_sdl3_clip_get, km_sdl3_clip_set, nullptr);
}

int km_kernel_run_standalone(const KmAppKernelVTable* vt, int argc, char** argv) {
    if (!vt)
        return 1;
    bool        headless   = false;
    bool        mcp_mode   = false;
    uint64_t    max_frames = 0u;
    uint32_t    width      = 1280u;
    uint32_t    height     = 800u;
    const char* open_path  = nullptr;
    const char* font_path  = nullptr;
    float       font_size  = 14.0f;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            printf("%s — Summa/Komodo modular tool (%s)\n"
                   "Usage: %s [options]\n"
                   "  --open PATH      Open file on startup\n"
                   "  --font PATH      Optional TrueType/OpenType (.ttf/.ttc/.otf) font file\n"
                   "  --font-size F    Font height in px (default: 14)\n"
                   "  --width N        Window width (default: 1280)\n"
                   "  --height N       Window height (default: 800)\n"
                   "  --headless       Run without opening an SDL3 window\n"
                   "  --frames N       Step N frames and exit (headless default: 1)\n"
                   "  --mcp            Run stdio JSON-RPC 2.0 MCP server\n"
                   "  --help           Show this help\n",
                   vt->name ? vt->name : "app",
                   vt->display_name ? vt->display_name : "Tool",
                   argv[0]);
            return 0;
        } else if (strcmp(argv[i], "--headless") == 0) {
            headless = true;
        } else if (strcmp(argv[i], "--mcp") == 0) {
            mcp_mode = true;
        } else if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
            long long n = strtoll(argv[++i], nullptr, 10);
            if (n > 0)
                max_frames = (uint64_t)n;
        } else if (strcmp(argv[i], "--font") == 0 && i + 1 < argc) {
            font_path = argv[++i];
        } else if (strcmp(argv[i], "--font-size") == 0 && i + 1 < argc) {
            float sz = strtof(argv[++i], nullptr);
            if (sz > 1.0f && isfinite(sz))
                font_size = sz;
        } else if (strcmp(argv[i], "--width") == 0 && i + 1 < argc) {
            long w = strtol(argv[++i], nullptr, 10);
            if (w >= 64 && w <= 7680)
                width = (uint32_t)w;
        } else if (strcmp(argv[i], "--height") == 0 && i + 1 < argc) {
            long h = strtol(argv[++i], nullptr, 10);
            if (h >= 64 && h <= 4320)
                height = (uint32_t)h;
        } else if (strcmp(argv[i], "--open") == 0 && i + 1 < argc) {
            open_path = argv[++i];
        } else if (argv[i][0] != '-' && !open_path) {
            open_path = argv[i];
        }
    }
    if (headless && max_frames == 0u)
        max_frames = 1u;

    KmEngine eng = {0};
    if (!km_engine_init(&eng, width, height, 1ULL)) {
        fprintf(stderr, "Failed to initialize Komodo engine\n");
        return 1;
    }

    KmFontId ui_font = 0u;
    if (font_path && font_path[0]) {
        ui_font = km_font_load_ttf_file(&eng.fonts, &eng.textures, font_path, font_size);
        if (ui_font != 0u)
            km_font_attach_default_fallbacks(&eng.fonts, ui_font, font_path);
        else
            fprintf(stderr, "Warning: failed to load font: %s\n", font_path);
    }
    if (ui_font == 0u)
        ui_font = km_load_system_mono_font(&eng, font_size);
    eng.ui.theme.font_id = ui_font;

    KmJobSystem* jobs = km_job_system_create(mcp_mode || headless ? 0u : 2u);
    KmAppKernel  kern = {0};
    if (!km_app_kernel_init(&kern, vt, &eng, jobs)) {
        fprintf(stderr, "Failed to initialize %s kernel\n", vt->name ? vt->name : "app");
        km_job_system_destroy(jobs);
        km_engine_free(&eng);
        return 1;
    }

    char err[256] = {0};
    if (open_path && vt->open_file && !vt->open_file(kern.state, open_path, err, sizeof(err))) {
        fprintf(stderr, "Open '%s': %s\n", open_path, err[0] ? err : "failed");
    }

    if (mcp_mode) {
        KmMcpServer srv = {0};
        km_mcp_init(&srv, &eng, nullptr);
        km_mcp_set_server_name(&srv, vt->name ? vt->name : "komodo-tool");
        if (vt->register_mcp)
            vt->register_mcp(&srv, kern.state, vt->name);
        int rc = km_mcp_run_stdio(&srv);
        km_app_kernel_destroy(&kern);
        km_job_system_destroy(jobs);
        km_engine_free(&eng);
        return rc;
    }

    KmWindow* win = nullptr;
    if (!headless) {
        char title[128];
        snprintf(title, sizeof(title), "Summa — %s", vt->display_name ? vt->display_name : "Tool");
        win = km_window_open(title, width, height, err, sizeof(err));
        if (!win) {
            fprintf(stderr, "Failed to open SDL3 window: %s\n", err[0] ? err : "unknown error");
            km_app_kernel_destroy(&kern);
            km_job_system_destroy(jobs);
            km_engine_free(&eng);
            return 1;
        }
        km_sdl3_attach_clipboard(&eng);
    }

    KmPaneSurface surf = {0};
    km_pane_surface_init(&surf, (KmRect){0.0f, 0.0f, (float)eng.width, (float)eng.height}, &eng.fonts);
    surf.ui.theme.font_id = ui_font;

    uint64_t prev_ticks = win ? SDL_GetTicksNS() : 0u;
    uint64_t done       = 0u;
    while (!eng.quit_requested && (max_frames == 0u || done < max_frames)) {
        float dt = 1.0f / 60.0f;
        if (win) {
            uint64_t now = SDL_GetTicksNS();
            if (prev_ticks > 0u && now > prev_ticks) {
                double el = (double)(now - prev_ticks) / 1000000000.0;
                if (el > 0.0 && el < 0.1)
                    dt = (float)el;
            }
            prev_ticks = now;
            km_window_poll(win, &eng);
        }
        km_engine_begin_step(&eng, dt);

        float  status_h  = (eng.height > 64u) ? 22.0f : 0.0f;
        KmRect vp        = {0.0f, 0.0f, (float)eng.width, (float)eng.height - status_h};
        char*  clip_snap = km_engine_clipboard_get(&eng);
        km_pane_surface_reset_frame(&surf, vp, &eng.fonts, &eng.input, eng.pixel_scale, clip_snap);
        surf.ui.theme.font_id = ui_font;
        free(clip_snap);

        if (vt->tick_and_draw) {
            vt->tick_and_draw(kern.state, &surf, dt, &kern.cancel);
        }
        km_ui_end(&surf.ui);
        km_pane_surface_commit_to_engine(&surf, &eng);
        km_draw_list_append(&eng.draw, &surf.dl);
        if (status_h > 0.0f) {
            KmRect sr = {0.0f, (float)eng.height - status_h, (float)eng.width, status_h};
            km_draw_rect(&eng.draw, sr, km_color_rgb(18, 22, 30));
            km_draw_rect(&eng.draw, (KmRect){sr.x, sr.y, sr.w, 1.0f}, km_color_rgb(48, 58, 76));
            const char* stxt =
                surf.status_line[0] ? surf.status_line : (vt->display_name ? vt->display_name : "Ready");
            if (ui_font != 0u)
                km_draw_text_font(&eng.draw, ui_font, stxt, 8.0f, sr.y + 4.0f, km_color_rgb(176, 196, 224));
            else
                km_draw_text(&eng.draw, stxt, 8.0f, sr.y + 7.0f, 1.0f, km_color_rgb(176, 196, 224));
        }
        km_engine_end_step(&eng, headless);

        if (win && !km_window_present(win, &eng, err, sizeof(err))) {
            fprintf(stderr, "Present failed: %s\n", err[0] ? err : "unknown error");
            break;
        }
        done++;
        if (win && max_frames == 0u)
            SDL_Delay(1);
    }

    km_pane_surface_free(&surf, &eng);
    km_window_close(win);
    km_app_kernel_destroy(&kern);
    km_job_system_destroy(jobs);
    km_engine_free(&eng);
    return 0;
}
