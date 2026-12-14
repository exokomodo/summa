#include <SDL3/SDL.h>
#include <komodo/km_sdl3.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/spirv/spirv.h>

#include <komodo/km_font.h>

typedef struct {
    float x, y;
    float r, g, b, a;
} KmGpuVertex;

typedef struct {
    size_t   first;
    size_t   count;
    bool     has_clip;
    SDL_Rect clip;
} KmGpuBatch;

typedef struct {
    KmGpuVertex* verts;
    size_t       vert_count;
    size_t       vert_cap;
    KmGpuBatch*  batches;
    size_t       batch_count;
    size_t       batch_cap;
} KmTessellator;

struct KmWindow {
    SDL_Window*              window;
    SDL_GPUDevice*           gpu;
    SDL_GPUGraphicsPipeline* pipeline;
    SDL_GPUBuffer*           vertex_buf;
    Uint32                   vertex_buf_cap_bytes;
    SDL_GPUTransferBuffer*   transfer_buf;
    Uint32                   transfer_buf_cap_bytes;
    bool                     frag_has_uniforms;
    KmTessellator            tess;
};

static const char* KM_DEFAULT_VERT_SCM = "(shader :vertex\n"
                                         "  (uniforms (0 :mat4 mvp))\n"
                                         "  (inputs (0 :vec2 pos) (1 :vec4 color))\n"
                                         "  (outputs (0 :vec4 v-color))\n"
                                         "  (body\n"
                                         "    (set! gl-position (* mvp (vec4 pos 0.0 1.0)))\n"
                                         "    (set! v-color color)))";

static const char* KM_DEFAULT_FRAG_SCM = "(shader :fragment\n"
                                         "  (inputs (0 :vec4 v-color))\n"
                                         "  (outputs (0 :vec4 frag-color))\n"
                                         "  (body\n"
                                         "    (set! frag-color v-color)))";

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

static void
km_tess_push_quad(KmTessellator* t, float x0, float y0, float x1, float y1, float r, float g, float b, float a) {
    KmGpuVertex v0 = {x0, y0, r, g, b, a};
    KmGpuVertex v1 = {x1, y0, r, g, b, a};
    KmGpuVertex v2 = {x1, y1, r, g, b, a};
    KmGpuVertex v3 = {x0, y1, r, g, b, a};
    km_tess_push_tri(t, v0, v1, v2);
    km_tess_push_tri(t, v0, v2, v3);
}

static void km_tess_begin_batch(KmTessellator* t, bool has_clip, SDL_Rect clip) {
    if (t->batch_count > 0) {
        KmGpuBatch* prev = &t->batches[t->batch_count - 1u];
        prev->count      = t->vert_count - prev->first;
        if (prev->count == 0) {
            prev->has_clip = has_clip;
            prev->clip     = clip;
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
        (KmGpuBatch){.first = t->vert_count, .count = 0, .has_clip = has_clip, .clip = clip};
}

static void km_tess_cmd(KmTessellator* t, const KmDrawList* dl, const KmDrawCmd* cmd) {
    float r = (float)cmd->color.r / 255.0f;
    float g = (float)cmd->color.g / 255.0f;
    float b = (float)cmd->color.b / 255.0f;
    float a = (float)cmd->color.a / 255.0f;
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
        km_tess_begin_batch(t, cmd->as.clip.enabled, cr);
        break;
    }
    case KM_CMD_RECT: {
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
        float dx  = cmd->as.line.x1 - cmd->as.line.x0;
        float dy  = cmd->as.line.y1 - cmd->as.line.y0;
        float len = sqrtf(dx * dx + dy * dy);
        if (len < 1e-4f)
            break;
        float       nx = (-dy / len) * (cmd->as.line.thickness * 0.5f);
        float       ny = (dx / len) * (cmd->as.line.thickness * 0.5f);
        KmGpuVertex v0 = {cmd->as.line.x0 + nx, cmd->as.line.y0 + ny, r, g, b, a};
        KmGpuVertex v1 = {cmd->as.line.x1 + nx, cmd->as.line.y1 + ny, r, g, b, a};
        KmGpuVertex v2 = {cmd->as.line.x1 - nx, cmd->as.line.y1 - ny, r, g, b, a};
        KmGpuVertex v3 = {cmd->as.line.x0 - nx, cmd->as.line.y0 - ny, r, g, b, a};
        km_tess_push_tri(t, v0, v1, v2);
        km_tess_push_tri(t, v0, v2, v3);
        break;
    }
    case KM_CMD_CIRCLE: {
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
                                 (KmGpuVertex){cx, cy, r, g, b, a},
                                 (KmGpuVertex){cx + c0 * rad, cy + s0 * rad, r, g, b, a},
                                 (KmGpuVertex){cx + c1 * rad, cy + s1 * rad, r, g, b, a});
            } else {
                KmGpuVertex o0 = {cx + c0 * rad, cy + s0 * rad, r, g, b, a};
                KmGpuVertex o1 = {cx + c1 * rad, cy + s1 * rad, r, g, b, a};
                KmGpuVertex i0 = {cx + c0 * inner, cy + s0 * inner, r, g, b, a};
                KmGpuVertex i1 = {cx + c1 * inner, cy + s1 * inner, r, g, b, a};
                km_tess_push_tri(t, o0, o1, i1);
                km_tess_push_tri(t, o0, i1, i0);
            }
        }
        break;
    }
    case KM_CMD_TEXT: {
        const char* s     = km_draw_cmd_text_ptr(dl, cmd);
        float       scale = cmd->as.text.scale;
        float       cx    = cmd->as.text.x;
        float       cy    = cmd->as.text.y;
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
        break;
    }
    }
}

static SDL_GPUShader* km_compile_gpu_shader(SDL_GPUDevice*     gpu,
                                            SDL_GPUShaderStage stage,
                                            const char*        scm_src,
                                            Uint32             num_uniforms,
                                            char*              err_buf,
                                            size_t             err_cap) {
    SDL_GPUShaderFormat     formats = SDL_GetGPUShaderFormats(gpu);
    SDL_GPUShaderCreateInfo info    = {0};
    info.stage                      = stage;
    info.num_uniform_buffers        = num_uniforms;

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
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        km_sdl_set_err(err_buf, err_cap, SDL_GetError());
        return nullptr;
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

    if (!km_window_set_shaders(win, KM_DEFAULT_VERT_SCM, KM_DEFAULT_FRAG_SCM, err_buf, err_cap)) {
        km_window_close(win);
        return nullptr;
    }

    SDL_StartTextInput(win->window);
    return win;
}

void km_window_close(KmWindow* win) {
    if (!win)
        return;
    if (win->gpu) {
        SDL_WaitForGPUIdle(win->gpu);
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
    SDL_GPUShader* vs = km_compile_gpu_shader(
        win->gpu, SDL_GPU_SHADERSTAGE_VERTEX, vert_scm ? vert_scm : KM_DEFAULT_VERT_SCM, 1, err_buf, err_cap);
    if (!vs)
        return false;
    const char*    fsrc   = frag_scm ? frag_scm : KM_DEFAULT_FRAG_SCM;
    bool           frag_u = (strstr(fsrc, "(uniforms") != nullptr);
    SDL_GPUShader* fs =
        km_compile_gpu_shader(win->gpu, SDL_GPU_SHADERSTAGE_FRAGMENT, fsrc, frag_u ? 1u : 0u, err_buf, err_cap);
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
    SDL_GPUVertexAttribute attrs[2] = {
        {.location = 0, .buffer_slot = 0, .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, .offset = 0},
        {.location = 1, .buffer_slot = 0, .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, .offset = sizeof(float) * 2u},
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
    pci.vertex_input_state.num_vertex_attributes      = 2;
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
}

bool km_window_present(KmWindow* win, const KmEngine* eng, char* err_buf, size_t err_cap) {
    if (!win || !win->gpu || !win->pipeline || !eng)
        return false;

    win->tess.vert_count  = 0;
    win->tess.batch_count = 0;
    km_tess_begin_batch(&win->tess, false, (SDL_Rect){0, 0, 0, 0});

    SDL_FColor clear = {0.07f, 0.08f, 0.11f, 1.0f};
    for (size_t i = 0; i < eng->draw.count; ++i) {
        const KmDrawCmd* cmd = &eng->draw.cmds[i];
        if (cmd->kind == KM_CMD_CLEAR) {
            clear = (SDL_FColor){(float)cmd->color.r / 255.0f,
                                 (float)cmd->color.g / 255.0f,
                                 (float)cmd->color.b / 255.0f,
                                 (float)cmd->color.a / 255.0f};
        } else {
            km_tess_cmd(&win->tess, &eng->draw, cmd);
        }
    }
    if (win->tess.batch_count > 0) {
        KmGpuBatch* last = &win->tess.batches[win->tess.batch_count - 1u];
        last->count      = win->tess.vert_count - last->first;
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
    if (need_bytes > 0) {
        if (need_bytes > win->vertex_buf_cap_bytes) {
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
        void* mapped = SDL_MapGPUTransferBuffer(win->gpu, win->transfer_buf, true);
        if (mapped) {
            memcpy(mapped, win->tess.verts, need_bytes);
            SDL_UnmapGPUTransferBuffer(win->gpu, win->transfer_buf);
            SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
            SDL_UploadToGPUBuffer(copy,
                                  &(SDL_GPUTransferBufferLocation){.transfer_buffer = win->transfer_buf, .offset = 0},
                                  &(SDL_GPUBufferRegion){.buffer = win->vertex_buf, .offset = 0, .size = need_bytes},
                                  true);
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
