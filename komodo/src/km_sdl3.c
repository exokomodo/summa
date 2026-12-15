#include <SDL3/SDL.h>
#include <komodo/km_audio.h>
#include <komodo/km_font.h>
#include <komodo/km_sdl3.h>
#include <komodo/km_texture.h>
#include <komodo/km_ttf.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/spirv/spirv.h>

typedef struct {
    float x, y;
    float u, v;
    float r, g, b, a;
} KmGpuVertex;

typedef struct {
    size_t      first;
    size_t      count;
    bool        has_clip;
    SDL_Rect    clip;
    KmTextureId texture_id;
} KmGpuBatch;

typedef struct {
    KmGpuVertex* verts;
    size_t       vert_count;
    size_t       vert_cap;
    KmGpuBatch*  batches;
    size_t       batch_count;
    size_t       batch_cap;
} KmTessellator;

typedef struct {
    SDL_GPUTexture* gpu_tex;
    uint32_t        width;
    uint32_t        height;
    uint64_t        version;
} KmGpuTexEntry;

struct KmWindow {
    SDL_Window*              window;
    SDL_GPUDevice*           gpu;
    SDL_GPUGraphicsPipeline* pipeline;
    SDL_GPUBuffer*           vertex_buf;
    Uint32                   vertex_buf_cap_bytes;
    SDL_GPUTransferBuffer*   transfer_buf;
    Uint32                   transfer_buf_cap_bytes;
    SDL_GPUTransferBuffer*   tex_transfer_buf;
    Uint32                   tex_transfer_cap_bytes;
    SDL_GPUTexture*          white_tex;
    bool                     white_uploaded;
    SDL_GPUSampler*          nearest_sampler;
    SDL_GPUSampler*          linear_sampler;
    KmGpuTexEntry            gpu_textures[KM_MAX_TEXTURES];
    bool                     frag_has_uniforms;
    bool                     frag_has_samplers;
    SDL_AudioStream*         audio_stream;
    KmTessellator            tess;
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

static void km_sdl_set_err(char* err_buf, size_t err_cap, const char* msg) {
    if (err_buf && err_cap > 0)
        snprintf(err_buf, err_cap, "%s", msg ? msg : "SDL3 error");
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

static void km_tess_begin_batch(KmTessellator* t, bool has_clip, SDL_Rect clip, KmTextureId texture_id) {
    if (t->batch_count > 0) {
        KmGpuBatch* prev = &t->batches[t->batch_count - 1u];
        prev->count      = t->vert_count - prev->first;
        if (prev->count == 0) {
            prev->has_clip   = has_clip;
            prev->clip       = clip;
            prev->texture_id = texture_id;
            return;
        }
        if (prev->has_clip == has_clip &&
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
    t->batches[t->batch_count++] =
        (KmGpuBatch){.first = t->vert_count, .count = 0, .has_clip = has_clip, .clip = clip, .texture_id = texture_id};
}

static void km_tess_ensure_tex(KmTessellator* t, KmTextureId texture_id) {
    if (t->batch_count == 0) {
        km_tess_begin_batch(t, false, (SDL_Rect){0, 0, 0, 0}, texture_id);
        return;
    }
    KmGpuBatch* cur = &t->batches[t->batch_count - 1u];
    if (cur->texture_id != texture_id) {
        km_tess_begin_batch(t, cur->has_clip, cur->clip, texture_id);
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

static void km_tess_cmd(KmTessellator* t, const KmEngine* eng, const KmDrawCmd* cmd) {
    const KmDrawList* dl = &eng->draw;
    float             r  = (float)cmd->color.r / 255.0f;
    float             g  = (float)cmd->color.g / 255.0f;
    float             b  = (float)cmd->color.b / 255.0f;
    float             a  = (float)cmd->color.a / 255.0f;
    switch (cmd->kind) {
    case KM_CMD_CLEAR:
        break;
    case KM_CMD_CLIP: {
        SDL_Rect cr = {(int)floorf(cmd->as.clip.rect.x),
                       (int)floorf(cmd->as.clip.rect.y),
                       (int)ceilf(cmd->as.clip.rect.w),
                       (int)ceilf(cmd->as.clip.rect.h)};
        if (cr.w < 0)
            cr.w = 0;
        if (cr.h < 0)
            cr.h = 0;
        KmTextureId cur_tex = t->batch_count > 0 ? t->batches[t->batch_count - 1u].texture_id : 0u;
        km_tess_begin_batch(t, cmd->as.clip.enabled, cr, cur_tex);
        break;
    }
    case KM_CMD_RECT: {
        km_tess_ensure_tex(t, 0u);
        KmRect rc = cmd->as.rect.rect;
        if (cmd->as.rect.filled) {
            km_tess_push_quad(t, rc.x, rc.y, rc.x + rc.w, rc.y + rc.h, r, g, b, a);
        } else {
            float th = cmd->as.rect.thickness;
            km_tess_push_quad(t, rc.x, rc.y, rc.x + rc.w, rc.y + th, r, g, b, a);
            km_tess_push_quad(t, rc.x, rc.y + rc.h - th, rc.x + rc.w, rc.y + rc.h, r, g, b, a);
            km_tess_push_quad(t, rc.x, rc.y + th, rc.x + th, rc.y + rc.h - th, r, g, b, a);
            km_tess_push_quad(t, rc.x + rc.w - th, rc.y + th, rc.x + rc.w, rc.y + rc.h - th, r, g, b, a);
        }
        break;
    }
    case KM_CMD_LINE: {
        km_tess_ensure_tex(t, 0u);
        float dx  = cmd->as.line.x1 - cmd->as.line.x0;
        float dy  = cmd->as.line.y1 - cmd->as.line.y0;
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
            float px = cmd->as.text.x;
            float by = cmd->as.text.y + f->ascent;
            for (size_t i = 0; i < cmd->as.text.len; ++i) {
                unsigned char uc = (unsigned char)s[i];
                if (uc == '\n') {
                    px = cmd->as.text.x;
                    by += f->line_height;
                    continue;
                }
                int            gi = (uc >= 32u && uc <= 126u) ? (int)(uc - 32u) : 95;
                const KmGlyph* gl = &f->glyphs[gi];
                float          gw = gl->x1 - gl->x0;
                float          gh = gl->y1 - gl->y0;
                if (gw > 0.0f && gh > 0.0f) {
                    km_tess_sprite_quad(t,
                                        atlas,
                                        f->atlas_tex,
                                        (KmRect){gl->x0, gl->y0, gw, gh},
                                        (KmRect){px + gl->xoff, by + gl->yoff, gw, gh},
                                        0.0f,
                                        false,
                                        false,
                                        r,
                                        g,
                                        b,
                                        a);
                }
                px += gl->xadvance;
            }
        } else {
            km_tess_ensure_tex(t, 0u);
            float scale = cmd->as.text.scale;
            float cx    = cmd->as.text.x;
            float cy    = cmd->as.text.y;
            for (size_t i = 0; i < cmd->as.text.len; ++i) {
                if (s[i] == '\n') {
                    cx = cmd->as.text.x;
                    cy += 9.0f * scale;
                    continue;
                }
                for (int row = 0; row < 7; ++row) {
                    for (int col = 0; col < 5; ++col) {
                        if (km_font_pixel(s[i], col, row)) {
                            float px = cx + (float)col * scale;
                            float py = cy + (float)row * scale;
                            km_tess_push_quad(t, px, py, px + scale, py + scale, r, g, b, a);
                        }
                    }
                }
                cx += 6.0f * scale;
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

    win->window = SDL_CreateWindow(title ? title : "komodo", (int)width, (int)height, SDL_WINDOW_RESIZABLE);
    if (!win->window) {
        km_sdl_set_err(err_buf, err_cap, SDL_GetError());
        km_window_close(win);
        return nullptr;
    }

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

void km_window_close(KmWindow* win) {
    if (!win)
        return;
    if (win->audio_stream) {
        SDL_DestroyAudioStream(win->audio_stream);
        win->audio_stream = nullptr;
    }
    if (win->gpu) {
        SDL_WaitForGPUIdle(win->gpu);
        for (uint32_t i = 0; i < KM_MAX_TEXTURES; ++i) {
            if (win->gpu_textures[i].gpu_tex)
                SDL_ReleaseGPUTexture(win->gpu, win->gpu_textures[i].gpu_tex);
        }
        if (win->white_tex)
            SDL_ReleaseGPUTexture(win->gpu, win->white_tex);
        if (win->nearest_sampler)
            SDL_ReleaseGPUSampler(win->gpu, win->nearest_sampler);
        if (win->linear_sampler)
            SDL_ReleaseGPUSampler(win->gpu, win->linear_sampler);
        if (win->tex_transfer_buf)
            SDL_ReleaseGPUTransferBuffer(win->gpu, win->tex_transfer_buf);
        if (win->transfer_buf)
            SDL_ReleaseGPUTransferBuffer(win->gpu, win->transfer_buf);
        if (win->vertex_buf)
            SDL_ReleaseGPUBuffer(win->gpu, win->vertex_buf);
        if (win->pipeline)
            SDL_ReleaseGPUGraphicsPipeline(win->gpu, win->pipeline);
        if (win->window)
            SDL_ReleaseWindowFromGPUDevice(win->gpu, win->window);
        SDL_DestroyGPUDevice(win->gpu);
    }
    if (win->window)
        SDL_DestroyWindow(win->window);
    free(win->tess.verts);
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
    default:
        return -1;
    }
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
                bool down = (ev.type == SDL_EVENT_KEY_DOWN);
                if (down)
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

    if (win->audio_stream) {
        const int target_bytes = 2048 * 2 * (int)sizeof(float);
        while (SDL_GetAudioStreamQueued(win->audio_stream) < target_bytes) {
            float mix_buf[512 * 2];
            km_audio_mix_f32(&eng->audio, mix_buf, 512u);
            if (!SDL_PutAudioStreamData(win->audio_stream, mix_buf, (int)sizeof(mix_buf)))
                break;
        }
    }
}

bool km_window_present(KmWindow* win, const KmEngine* eng, char* err_buf, size_t err_cap) {
    if (!win || !win->gpu || !win->pipeline || !eng)
        return false;

    win->tess.vert_count  = 0;
    win->tess.batch_count = 0;
    km_tess_begin_batch(&win->tess, false, (SDL_Rect){0, 0, 0, 0}, 0u);

    SDL_FColor clear = {0.07f, 0.08f, 0.11f, 1.0f};
    for (size_t i = 0; i < eng->draw.count; ++i) {
        const KmDrawCmd* cmd = &eng->draw.cmds[i];
        if (cmd->kind == KM_CMD_CLEAR) {
            clear = (SDL_FColor){(float)cmd->color.r / 255.0f,
                                 (float)cmd->color.g / 255.0f,
                                 (float)cmd->color.b / 255.0f,
                                 (float)cmd->color.a / 255.0f};
        } else {
            km_tess_cmd(&win->tess, eng, cmd);
        }
    }
    if (win->tess.batch_count > 0) {
        KmGpuBatch* last = &win->tess.batches[win->tess.batch_count - 1u];
        last->count      = win->tess.vert_count - last->first;
    }

    /* Compute dirty textures to upload */
    Uint32 tex_upload_bytes             = win->white_uploaded ? 0u : 4u;
    bool   dirty_slots[KM_MAX_TEXTURES] = {0};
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

    Uint32 need_bytes = (Uint32)(win->tess.vert_count * sizeof(KmGpuVertex));
    if (need_bytes > 0 || tex_upload_bytes > 0) {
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

        if (need_v_copy || tex_mapped) {
            SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
            if (need_v_copy) {
                SDL_UploadToGPUBuffer(
                    copy,
                    &(SDL_GPUTransferBufferLocation){.transfer_buffer = win->transfer_buf, .offset = 0},
                    &(SDL_GPUBufferRegion){.buffer = win->vertex_buf, .offset = 0, .size = need_bytes},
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
            }
            SDL_EndGPUCopyPass(copy);
        }
    }

    SDL_GPUColorTargetInfo color_target = {
        .texture     = swapchain,
        .clear_color = clear,
        .load_op     = SDL_GPU_LOADOP_CLEAR,
        .store_op    = SDL_GPU_STOREOP_STORE,
    };
    SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd, &color_target, 1, nullptr);
    SDL_BindGPUGraphicsPipeline(pass, win->pipeline);

    float w       = (float)(eng->width ? eng->width : swap_w);
    float h       = (float)(eng->height ? eng->height : swap_h);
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

    if (need_bytes > 0 && win->vertex_buf) {
        SDL_BindGPUVertexBuffers(pass, 0, &(SDL_GPUBufferBinding){.buffer = win->vertex_buf, .offset = 0}, 1);
        for (size_t b = 0; b < win->tess.batch_count; ++b) {
            const KmGpuBatch* batch = &win->tess.batches[b];
            if (batch->count == 0)
                continue;
            if (batch->has_clip) {
                SDL_Rect r = batch->clip;
                if (r.x < 0) {
                    r.w += r.x;
                    r.x = 0;
                }
                if (r.y < 0) {
                    r.h += r.y;
                    r.y = 0;
                }
                if (r.w > (int)swap_w - r.x)
                    r.w = (int)swap_w - r.x;
                if (r.h > (int)swap_h - r.y)
                    r.h = (int)swap_h - r.y;
                if (r.w <= 0 || r.h <= 0)
                    continue;
                SDL_SetGPUScissor(pass, &r);
            } else {
                SDL_SetGPUScissor(pass, &(SDL_Rect){0, 0, (int)swap_w, (int)swap_h});
            }
            if (win->frag_has_samplers) {
                SDL_GPUTexture* bind_tex = win->white_tex;
                SDL_GPUSampler* bind_smp = win->nearest_sampler;
                if (batch->texture_id > 0u && batch->texture_id <= KM_MAX_TEXTURES) {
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
            SDL_DrawGPUPrimitives(pass, (Uint32)batch->count, 1, (Uint32)batch->first, 0);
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
