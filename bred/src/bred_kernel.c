#include <bred/bred_kernel.h>
#include <bred/bred_scheme.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/dron/dron.h>

struct BredKernelState {
    KmEngine*  host_engine;
    KmEngine   fallback_engine;
    bool       owns_fallback;
    BredEditor editor;
    bool       font_loaded;
    char       session_path[512];
};

static bool bred_k_load_default_font(BredEditor* ed, KmEngine* engine, float font_size) {
    static const char* const SYSTEM_FONTS[] = {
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
    for (size_t i = 0; i < sizeof(SYSTEM_FONTS) / sizeof(SYSTEM_FONTS[0]); ++i) {
        if (bred_editor_load_font(ed, engine, SYSTEM_FONTS[i], font_size))
            return true;
    }
    return false;
}

static void* bred_k_create(KmEngine* host, KmJobSystem* jobs) {
    (void)jobs;
    BredKernelState* st = calloc(1u, sizeof(*st));
    if (!st)
        return nullptr;
    if (host) {
        st->host_engine = host;
    } else {
        if (!km_engine_init(&st->fallback_engine, 960u, 600u, 1u)) {
            free(st);
            return nullptr;
        }
        st->owns_fallback = true;
        st->host_engine   = &st->fallback_engine;
    }
    BredInitOptions opts = {
        .no_init = true,
    };
    if (!bred_editor_init_with_options(&st->editor, st->host_engine, &opts)) {
        if (st->owns_fallback)
            km_engine_free(&st->fallback_engine);
        free(st);
        return nullptr;
    }
    st->font_loaded = bred_k_load_default_font(&st->editor, st->host_engine, 16.0f);
    snprintf(st->session_path, sizeof(st->session_path), "session.bred.dron");
    return st;
}

static void bred_k_destroy(void* ptr) {
    BredKernelState* st = ptr;
    if (!st)
        return;
    bred_editor_free(&st->editor);
    if (st->owns_fallback)
        km_engine_free(&st->fallback_engine);
    free(st);
}

BredEditor* bred_kernel_editor(BredKernelState* st) {
    return st ? &st->editor : nullptr;
}

static bool bred_k_open_file(void* ptr, const char* path, char* err_buf, size_t err_cap) {
    BredKernelState* st = ptr;
    if (!st || !path)
        return false;
    size_t idx = bred_editor_open_file(&st->editor, path);
    if (idx == BRED_INVALID_IDX) {
        snprintf(err_buf, err_cap, "cannot open %.200s", path);
        return false;
    }
    bred_editor_switch_to_buffer_idx(&st->editor, idx);
    snprintf(st->session_path, sizeof(st->session_path), "%.511s", path);
    return true;
}

static bool bred_k_save_file(void* ptr, const char* path, char* err_buf, size_t err_cap) {
    BredKernelState* st = ptr;
    if (!st)
        return false;
    if (!bred_editor_save_active_buffer(&st->editor, path)) {
        snprintf(err_buf, err_cap, "save failed");
        return false;
    }
    return true;
}

static bool bred_k_serialize(const void* ptr, char** out_text, size_t* out_len) {
    const BredKernelState* st = ptr;
    if (!st || !out_text)
        return false;
    SummaDron root = summa_dron_make_map();
    summa_dron_map_set(&root, summa_dron_make_keyword("version"), summa_dron_make_int(1));
    SummaDron blist = summa_dron_make_list();
    for (size_t i = 0; i < st->editor.buffer_count; ++i) {
        const BredBuffer* b = &st->editor.buffers[i];
        SummaDron         m = summa_dron_make_map();
        summa_dron_map_set(&m, summa_dron_make_keyword("name"), summa_dron_make_string(b->name));
        summa_dron_map_set(&m, summa_dron_make_keyword("path"), summa_dron_make_string(b->path));
        summa_dron_list_push(&blist, m);
    }
    summa_dron_map_set(&root, summa_dron_make_keyword("buffers"), blist);
    SummaDron            t   = summa_dron_make_tagged("BredSession", root);
    SummaDronBytesResult res = summa_dron_format_text(&t, true);
    summa_dron_free(&t);
    if (!res.ok)
        return false;
    *out_text = malloc(res.buffer.len + 1u);
    if (!*out_text) {
        summa_dron_buffer_free(&res.buffer);
        return false;
    }
    memcpy(*out_text, res.buffer.data, res.buffer.len);
    (*out_text)[res.buffer.len] = '\0';
    if (out_len)
        *out_len = res.buffer.len;
    summa_dron_buffer_free(&res.buffer);
    return true;
}

static bool bred_k_deserialize(void* ptr, const char* text, char* err_buf, size_t err_cap) {
    (void)err_buf;
    (void)err_cap;
    BredKernelState* st = ptr;
    return st && text != nullptr;
}

static void bred_k_tick_and_draw(void* ptr, KmPaneSurface* surf, float dt, const KmCancelToken* cancel) {
    (void)dt;
    (void)cancel;
    BredKernelState* st = ptr;
    if (!st || !surf)
        return;
    bred_editor_update(&st->editor, &surf->input);
    bred_editor_render_to_list(&st->editor, st->host_engine, &surf->dl, surf->viewport);
    const BredBuffer* ab = bred_editor_active_buffer(&st->editor);
    snprintf(surf->status_line,
             sizeof(surf->status_line),
             "bred %s | %zu buffers",
             ab ? ab->name : "*scratch*",
             st->editor.buffer_count);
}

static bool bred_k_register_scheme(KmCartridge* cart, void* state_or_null, char* err_buf, size_t err_cap) {
    (void)cart;
    (void)err_buf;
    (void)err_cap;
    return state_or_null != nullptr;
}

/* ── MCP Tools: bred namespace ────────────────────────────────────────────── */

static bool bred_mcp_list_buffers(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    (void)args;
    BredKernelState* st  = ud;
    size_t           pos = 0u;
    out[0]               = '\0';
    for (size_t i = 0; i < st->editor.buffer_count && pos + 80u < cap; ++i) {
        const BredBuffer* b = &st->editor.buffers[i];
        int               n = snprintf(out + pos,
                                       cap - pos,
                                       "%s%s (lines=%zu%s)",
                                       i > 0u ? "\n" : "",
                                       b->name,
                                       b->line_count,
                                       b->dirty ? "*" : "");
        if (n > 0)
            pos += (size_t)n;
    }
    *is_err = false;
    return true;
}

static bool bred_mcp_open_file(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    BredKernelState* st       = ud;
    const char*      path     = km_mcp_arg_str(args, "path");
    char             err[128] = {0};
    bool             ok       = path && bred_k_open_file(st, path, err, sizeof(err));
    *is_err                   = !ok;
    snprintf(out, cap, ok ? "opened %.255s" : "%s", ok ? path : (err[0] ? err : "open failed"));
    return true;
}

static bool bred_mcp_get_text(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    BredKernelState* st   = ud;
    const char*      name = km_mcp_arg_str(args, "buffer");
    BredBuffer*      buf  = nullptr;
    if (name && *name) {
        size_t idx = bred_editor_find_buffer(&st->editor, name);
        if (idx != BRED_INVALID_IDX)
            buf = &st->editor.buffers[idx];
    } else {
        buf = bred_editor_active_buffer(&st->editor);
    }
    if (!buf) {
        *is_err = true;
        snprintf(out, cap, "buffer not found");
        return true;
    }
    size_t len = 0u;
    char*  txt = bred_buffer_to_string(buf, &len);
    *is_err    = false;
    snprintf(out, cap, "%s", txt ? txt : "");
    free(txt);
    return true;
}

static bool bred_mcp_set_text(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    BredKernelState* st   = ud;
    const char*      name = km_mcp_arg_str(args, "buffer");
    const char*      text = km_mcp_arg_str(args, "text");
    if (!text) {
        *is_err = true;
        snprintf(out, cap, "requires 'text'");
        return true;
    }
    size_t      idx = (name && *name) ? bred_editor_find_or_create_buffer(&st->editor, name) : BRED_INVALID_IDX;
    BredBuffer* buf = (idx != BRED_INVALID_IDX) ? &st->editor.buffers[idx] : bred_editor_active_buffer(&st->editor);
    if (!buf) {
        *is_err = true;
        snprintf(out, cap, "no target buffer");
        return true;
    }
    bool ok = bred_buffer_set_text(buf, text);
    if (ok && idx != BRED_INVALID_IDX)
        bred_editor_switch_to_buffer_idx(&st->editor, idx);
    *is_err = !ok;
    snprintf(out, cap, ok ? "updated %.64s (%zu lines)" : "set_text failed", buf->name, buf->line_count);
    return true;
}

static bool bred_mcp_save(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    BredKernelState* st   = ud;
    const char*      path = km_mcp_arg_str(args, "path");
    bool             ok   = bred_editor_save_active_buffer(&st->editor, path);
    *is_err               = !ok;
    const BredBuffer* ab  = bred_editor_active_buffer(&st->editor);
    snprintf(out, cap, ok ? "saved %.255s" : "save failed", (ab && ab->path[0]) ? ab->path : (path ? path : ""));
    return true;
}

static bool bred_mcp_eval_scheme(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    BredKernelState* st   = ud;
    const char*      expr = km_mcp_arg_str(args, "expr");
    if (!expr) {
        *is_err = true;
        snprintf(out, cap, "requires 'expr'");
        return true;
    }
    bool ok = bred_editor_eval_cstr(&st->editor, expr, out, cap);
    *is_err = !ok;
    return true;
}

static bool bred_mcp_diagnostics(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    (void)args;
    BredKernelState*  st  = ud;
    const BredBuffer* buf = bred_editor_active_buffer(&st->editor);
    *is_err               = false;
    snprintf(out, cap, "diagnostics=%zu buffer=%s", st->editor.error_loc_count, buf ? buf->name : "(none)");
    return true;
}

static bool bred_mcp_open_term(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    (void)args;
    BredKernelState* st = ud;
    bool             ok = bred_editor_open_term(&st->editor);
    *is_err             = !ok;
    snprintf(out, cap, ok ? "opened *terminal*" : "failed to open terminal");
    return true;
}

void bred_kernel_register_mcp(KmMcpServer* srv, void* state, const char* prefix) {
    if (!srv || !state)
        return;
    const char* pfx = (prefix && *prefix) ? prefix : "bred";
    struct {
        const char* sub;
        const char* desc;
        const char* schema;
        KmMcpToolFn fn;
    } const TOOLS[] = {
        {"list_buffers", "List all open Bred buffers.", "{\"type\":\"object\"}", bred_mcp_list_buffers},
        {"open_file",
         "Open a file into Bred.",
         "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"}}}",
         bred_mcp_open_file},
        {"get_text",
         "Read full text of a named or active buffer.",
         "{\"type\":\"object\",\"properties\":{\"buffer\":{\"type\":\"string\"}}}",
         bred_mcp_get_text},
        {"set_text",
         "Write/replace full text of a named or active buffer.",
         "{\"type\":\"object\",\"properties\":{\"buffer\":{\"type\":\"string\"},\"text\":{\"type\":\"string\"}}}",
         bred_mcp_set_text},
        {"save",
         "Save active Bred buffer to disk.",
         "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"}}}",
         bred_mcp_save},
        {"eval_scheme",
         "Evaluate R7RS Scheme inside Bred runtime.",
         "{\"type\":\"object\",\"properties\":{\"expr\":{\"type\":\"string\"}}}",
         bred_mcp_eval_scheme},
        {"diagnostics",
         "Inspect inline diagnostics count for active buffer.",
         "{\"type\":\"object\"}",
         bred_mcp_diagnostics},
        {"open_term", "Open embedded GPU *terminal* buffer inside Bred.", "{\"type\":\"object\"}", bred_mcp_open_term},
    };
    for (size_t i = 0; i < sizeof(TOOLS) / sizeof(TOOLS[0]); ++i) {
        char name[64];
        snprintf(name, sizeof(name), "%.20s/%.40s", pfx, TOOLS[i].sub);
        km_mcp_register_tool(srv, name, TOOLS[i].desc, TOOLS[i].schema, TOOLS[i].fn, state);
    }
}

static const KmAppKernelVTable BRED_VTABLE = {
    .name             = "bred",
    .display_name     = "Bred Code",
    .extension        = ".scm",
    .thread_policy    = KM_KERNEL_THREAD_MAIN_ONLY,
    .create           = bred_k_create,
    .destroy          = bred_k_destroy,
    .open_file        = bred_k_open_file,
    .save_file        = bred_k_save_file,
    .serialize_dron   = bred_k_serialize,
    .deserialize_dron = bred_k_deserialize,
    .tick_and_draw    = bred_k_tick_and_draw,
    .on_asset_event   = nullptr,
    .register_mcp     = bred_kernel_register_mcp,
    .register_scheme  = bred_k_register_scheme,
};

const KmAppKernelVTable* bred_kernel_vtable(void) {
    return &BRED_VTABLE;
}
