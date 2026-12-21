#include <bred/bred_dbg.h>
#include <bred/bred_dbg_sourcemap.h>
#include <bred/bred_extension.h>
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
    char path[1024] = {0};
    if (km_font_find_default_mono_path(path, sizeof(path)) && bred_editor_load_font(ed, engine, path, font_size)) {
        km_font_attach_default_fallbacks(&engine->fonts, ed->font_id, path);
        return true;
    }
    KmFontId fid = km_font_load_default_mono(&engine->fonts, &engine->textures, font_size, path, sizeof(path));
    if (fid == 0u)
        return false;
    if (ed->font_id != 0u)
        km_font_destroy(&engine->fonts, &engine->textures, ed->font_id);
    ed->font_id        = fid;
    ed->font_size      = font_size;
    ed->base_font_size = font_size;
    ed->font_scale     = 2.0f;
    snprintf(ed->font_path, sizeof(ed->font_path), "%.511s", path);
    bred_editor_ensure_layout(ed);
    return true;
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
    if (st->editor.dbg) {
        const BredDbgState* dbg = st->editor.dbg;
        SummaDron           dm  = summa_dron_make_map();
        summa_dron_map_set(
            &dm, summa_dron_make_keyword("sidebar_visible"), summa_dron_make_bool(dbg->sidebar_visible));
        summa_dron_map_set(&dm, summa_dron_make_keyword("sidebar_ratio"), summa_dron_make_float(dbg->sidebar_ratio));
        summa_dron_map_set(
            &dm, summa_dron_make_keyword("sidebar_dock_left"), summa_dron_make_bool(dbg->sidebar_dock_left));

        SummaDron bps = summa_dron_make_list();
        for (size_t i = 0; i < dbg->bp_count; ++i) {
            const BredDbgBreakpoint* bp = &dbg->bps[i];
            SummaDron                bm = summa_dron_make_map();
            summa_dron_map_set(&bm, summa_dron_make_keyword("file"), summa_dron_make_string(bp->file));
            summa_dron_map_set(&bm, summa_dron_make_keyword("line"), summa_dron_make_int((int64_t)bp->line));
            summa_dron_map_set(&bm, summa_dron_make_keyword("condition"), summa_dron_make_string(bp->condition));
            summa_dron_map_set(&bm, summa_dron_make_keyword("scheme"), summa_dron_make_bool(bp->is_scheme_cond));
            summa_dron_map_set(&bm, summa_dron_make_keyword("enabled"), summa_dron_make_bool(bp->enabled));
            summa_dron_list_push(&bps, bm);
        }
        summa_dron_map_set(&dm, summa_dron_make_keyword("breakpoints"), bps);

        SummaDron ws = summa_dron_make_list();
        for (size_t i = 0; i < dbg->watch_count; ++i) {
            const BredDbgWatch* w  = &dbg->watches[i];
            SummaDron           wm = summa_dron_make_map();
            summa_dron_map_set(&wm,
                               summa_dron_make_keyword("kind"),
                               summa_dron_make_string(w->kind == BRED_DBG_WATCH_SCHEME ? "scheme" : "native"));
            summa_dron_map_set(&wm, summa_dron_make_keyword("expr"), summa_dron_make_string(w->expr));
            summa_dron_list_push(&ws, wm);
        }
        summa_dron_map_set(&dm, summa_dron_make_keyword("watches"), ws);

        SummaDron sms = summa_dron_make_list();
        for (size_t i = 0; i < dbg->source_map_count; ++i) {
            const BredDbgSourceMapRule* r  = &dbg->source_maps[i];
            SummaDron                   sm = summa_dron_make_map();
            summa_dron_map_set(&sm, summa_dron_make_keyword("target"), summa_dron_make_string(r->target));
            summa_dron_map_set(&sm, summa_dron_make_keyword("local"), summa_dron_make_string(r->local));
            summa_dron_list_push(&sms, sm);
        }
        summa_dron_map_set(&dm, summa_dron_make_keyword("source_maps"), sms);
        summa_dron_map_set(
            &dm, summa_dron_make_keyword("array_page_size"), summa_dron_make_int((int64_t)bred_dbg_page_size(dbg)));
        SummaDron pairs = summa_dron_make_list();
        for (size_t i = 0; i < dbg->array_assoc_count; ++i) {
            const BredDbgArrayAssoc* a  = &dbg->array_assocs[i];
            SummaDron                am = summa_dron_make_map();
            summa_dron_map_set(&am,
                               summa_dron_make_keyword("kind"),
                               summa_dron_make_string(a->kind == BRED_DBG_ARRAY_ASSOC_TYPE ? "type" : "expr"));
            summa_dron_map_set(&am, summa_dron_make_keyword("parent_type"), summa_dron_make_string(a->parent_type));
            summa_dron_map_set(&am, summa_dron_make_keyword("ptr"), summa_dron_make_string(a->ptr_name));
            summa_dron_map_set(&am, summa_dron_make_keyword("len"), summa_dron_make_string(a->len_name));
            summa_dron_map_set(&am, summa_dron_make_keyword("scope_func"), summa_dron_make_string(a->scope_func));
            summa_dron_list_push(&pairs, am);
        }
        summa_dron_map_set(&dm, summa_dron_make_keyword("array_pairs"), pairs);
        summa_dron_map_set(&root, summa_dron_make_keyword("debugger"), dm);
    }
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

static bool bred_dron_copy_str(const SummaDron* val, char* out, size_t cap) {
    if (!val || !out || cap == 0u || val->type != SummaDronString || !val->as.slice.data)
        return false;
    size_t n = val->as.slice.len;
    if (n >= cap)
        n = cap - 1u;
    memcpy(out, val->as.slice.data, n);
    out[n] = '\0';
    return true;
}

static bool bred_k_deserialize(void* ptr, const char* text, char* err_buf, size_t err_cap) {
    BredKernelState* st = ptr;
    if (!st || !text)
        return false;
    SummaDronResult res = summa_dron_parse_cstr(text);
    if (!res.ok) {
        if (err_buf && err_cap > 0u)
            snprintf(err_buf, err_cap, "%.120s", res.error.message);
        return false;
    }
    const SummaDron* root = &res.value;
    if (root->type == SummaDronTagged && root->as.tagged.inner) {
        root = root->as.tagged.inner;
    }
    if (root->type == SummaDronMap) {
        const SummaDron* dm = summa_dron_map_get_keyword(root, "debugger");
        if (dm && dm->type == SummaDronMap) {
            BredDbgState* dbg = bred_dbg_ensure(&st->editor);
            if (dbg) {
                const SummaDron* sv = summa_dron_map_get_keyword(dm, "sidebar_visible");
                if (sv && sv->type == SummaDronBool)
                    dbg->sidebar_visible = sv->as.boolean;
                const SummaDron* sr = summa_dron_map_get_keyword(dm, "sidebar_ratio");
                if (sr && sr->type == SummaDronFloat)
                    dbg->sidebar_ratio = (float)sr->as.floating;
                const SummaDron* sl = summa_dron_map_get_keyword(dm, "sidebar_dock_left");
                if (sl && sl->type == SummaDronBool)
                    dbg->sidebar_dock_left = sl->as.boolean;

                const SummaDron* bps = summa_dron_map_get_keyword(dm, "breakpoints");
                if (bps && bps->type == SummaDronList) {
                    for (size_t i = 0; i < bps->as.list.len; ++i) {
                        const SummaDron* bm = &bps->as.list.items[i];
                        if (bm->type != SummaDronMap)
                            continue;
                        char             file[BRED_PATH_CAP]      = {0};
                        char             cond[BRED_DBG_VALUE_CAP] = {0};
                        const SummaDron* fv                       = summa_dron_map_get_keyword(bm, "file");
                        const SummaDron* lv                       = summa_dron_map_get_keyword(bm, "line");
                        const SummaDron* cv                       = summa_dron_map_get_keyword(bm, "condition");
                        const SummaDron* scv                      = summa_dron_map_get_keyword(bm, "scheme");
                        const SummaDron* env                      = summa_dron_map_get_keyword(bm, "enabled");
                        if (!bred_dron_copy_str(fv, file, sizeof(file)) || !lv || lv->type != SummaDronInt ||
                            lv->as.integer <= 0)
                            continue;
                        (void)bred_dron_copy_str(cv, cond, sizeof(cond));
                        uint32_t id = bred_dbg_add_breakpoint(&st->editor, file, (size_t)lv->as.integer, nullptr);
                        if (id != 0u) {
                            if (cond[0])
                                (void)bred_dbg_set_breakpoint_condition(
                                    &st->editor, id, cond, scv && scv->type == SummaDronBool && scv->as.boolean);
                            if (env && env->type == SummaDronBool)
                                (void)bred_dbg_set_breakpoint_enabled(&st->editor, id, env->as.boolean);
                        }
                    }
                }

                const SummaDron* ws = summa_dron_map_get_keyword(dm, "watches");
                if (ws && ws->type == SummaDronList) {
                    for (size_t i = 0; i < ws->as.list.len; ++i) {
                        const SummaDron* wm = &ws->as.list.items[i];
                        if (wm->type != SummaDronMap)
                            continue;
                        char kind[32]            = {0};
                        char expr[BRED_PATH_CAP] = {0};
                        (void)bred_dron_copy_str(summa_dron_map_get_keyword(wm, "kind"), kind, sizeof(kind));
                        if (!bred_dron_copy_str(summa_dron_map_get_keyword(wm, "expr"), expr, sizeof(expr)) ||
                            !expr[0])
                            continue;
                        BredDbgWatchKind wk =
                            (strcmp(kind, "scheme") == 0) ? BRED_DBG_WATCH_SCHEME : BRED_DBG_WATCH_NATIVE;
                        (void)bred_dbg_add_watch(&st->editor, wk, expr);
                    }
                }

                const SummaDron* sms = summa_dron_map_get_keyword(dm, "source_maps");
                if (sms && sms->type == SummaDronList) {
                    for (size_t i = 0; i < sms->as.list.len; ++i) {
                        const SummaDron* sm = &sms->as.list.items[i];
                        if (sm->type != SummaDronMap)
                            continue;
                        char target[BRED_PATH_CAP] = {0};
                        char local[BRED_PATH_CAP]  = {0};
                        if (bred_dron_copy_str(summa_dron_map_get_keyword(sm, "target"), target, sizeof(target)) &&
                            bred_dron_copy_str(summa_dron_map_get_keyword(sm, "local"), local, sizeof(local))) {
                            (void)bred_dbg_sourcemap_add(&st->editor, target, local);
                        }
                    }
                }

                const SummaDron* ps = summa_dron_map_get_keyword(dm, "array_page_size");
                if (ps && ps->type == SummaDronInt && ps->as.integer >= 4 && ps->as.integer <= 256) {
                    bred_dbg_set_page_size(&st->editor, (size_t)ps->as.integer);
                }

                const SummaDron* ap = summa_dron_map_get_keyword(dm, "array_pairs");
                if (ap && ap->type == SummaDronList) {
                    for (size_t i = 0; i < ap->as.list.len; ++i) {
                        const SummaDron* am = &ap->as.list.items[i];
                        if (am->type != SummaDronMap)
                            continue;
                        char kind[16]                  = {0};
                        char ptype[BRED_DBG_SHORT_CAP] = {0};
                        char ptr[BRED_DBG_VALUE_CAP]   = {0};
                        char len[BRED_DBG_VALUE_CAP]   = {0};
                        char scope[BRED_DBG_SHORT_CAP] = {0};
                        (void)bred_dron_copy_str(summa_dron_map_get_keyword(am, "kind"), kind, sizeof(kind));
                        (void)bred_dron_copy_str(summa_dron_map_get_keyword(am, "parent_type"), ptype, sizeof(ptype));
                        if (!bred_dron_copy_str(summa_dron_map_get_keyword(am, "ptr"), ptr, sizeof(ptr)) ||
                            !bred_dron_copy_str(summa_dron_map_get_keyword(am, "len"), len, sizeof(len)))
                            continue;
                        (void)bred_dron_copy_str(summa_dron_map_get_keyword(am, "scope_func"), scope, sizeof(scope));
                        if (strcmp(kind, "type") == 0 && ptype[0])
                            (void)bred_dbg_pair_array_fields(&st->editor, ptype, ptr, len);
                        else
                            (void)bred_dbg_pair_array_expr(&st->editor, ptr, len, scope);
                    }
                }
            }
        }
    }
    summa_dron_free(&res.value);
    return true;
}

static void
bred_k_draw_text_ui(const BredEditor* ed, KmDrawList* dl, const char* text, float x, float y, KmColor col) {
    if (!ed || !dl || !text || !*text)
        return;
    if (ed->font_id != 0u)
        km_draw_text_font(dl, ed->font_id, text, x, y, col);
    else
        km_draw_text(dl, text, x, y, 1.0f, col);
}

static float bred_k_measure_ui(const BredEditor* ed, const char* text) {
    if (!ed || !text || !*text)
        return 0.0f;
    if (ed->font_id != 0u && ed->engine)
        return km_font_measure_text(&ed->engine->fonts, ed->font_id, text).x;
    return km_measure_text(text, 1.0f).x;
}

static void bred_k_handle_and_draw_tab_bar(BredEditor* ed, KmPaneSurface* surf, KmRect bar, KmInputState* ed_in) {
    km_draw_push_clip(&surf->dl, bar);
    km_draw_rect(&surf->dl, bar, km_color_rgb(24, 29, 39));
    km_draw_rect(&surf->dl, (KmRect){bar.x, bar.y + bar.h - 1.0f, bar.w, 1.0f}, km_color_rgb(52, 62, 82));

    float  btn_w        = 50.0f;
    KmRect term_r       = {bar.x + bar.w - btn_w - 4.0f, bar.y + 2.0f, btn_w, bar.h - 5.0f};
    KmRect repl_r       = {term_r.x - btn_w - 4.0f, bar.y + 2.0f, btn_w, bar.h - 5.0f};
    float  tabs_r_limit = repl_r.x - 6.0f;

    float mx      = surf->input.mouse_x;
    float my      = surf->input.mouse_y;
    bool  clicked = surf->input.mouse_pressed[KM_MOUSE_LEFT] && km_rect_contains(bar, mx, my);

    if (clicked) {
        memset(ed_in->mouse_pressed, 0, sizeof(ed_in->mouse_pressed));
        memset(ed_in->mouse_down, 0, sizeof(ed_in->mouse_down));
        if (km_rect_contains(repl_r, mx, my)) {
            bred_editor_exec_command(ed, "scheme-repl");
        } else if (km_rect_contains(term_r, mx, my)) {
            bred_editor_exec_command(ed, "term");
        }
    }

    const BredBuffer* active_buf = bred_editor_active_buffer(ed);
    float             x          = bar.x + 4.0f;
    for (size_t i = 0u; i < ed->buffer_count && x + 28.0f < tabs_r_limit; ++i) {
        const BredBuffer* b   = &ed->buffers[i];
        bool              act = (b == active_buf);
        if (!act && strcmp(b->name, "*messages*") == 0 && ed->buffer_count > 2u)
            continue;
        char lbl[80];
        snprintf(lbl, sizeof(lbl), "%s%s", b->name, b->dirty ? "*" : "");
        float tw = bred_k_measure_ui(ed, lbl) + 14.0f;
        if (tw < 44.0f)
            tw = 44.0f;
        if (x + tw > tabs_r_limit)
            tw = tabs_r_limit - x;
        if (tw < 24.0f)
            break;
        KmRect tr  = {x, bar.y + 2.0f, tw, bar.h - 4.0f};
        bool   hov = km_rect_contains(tr, mx, my);
        if (clicked && hov) {
            bred_editor_switch_to_buffer_idx(ed, i);
            act        = true;
            active_buf = b;
        }
        km_draw_rect(&surf->dl,
                     tr,
                     act ? km_color_rgb(44, 56, 78) : (hov ? km_color_rgb(36, 44, 60) : km_color_rgb(28, 34, 46)));
        if (act)
            km_draw_rect(&surf->dl, (KmRect){tr.x, tr.y, tr.w, 2.0f}, km_color_rgb(96, 184, 255));
        km_draw_push_clip(&surf->dl, (KmRect){tr.x + 4.0f, tr.y, tr.w - 8.0f, tr.h});
        bred_k_draw_text_ui(ed,
                            &surf->dl,
                            lbl,
                            tr.x + 6.0f,
                            tr.y + 2.0f,
                            act ? km_color_rgb(240, 246, 255) : km_color_rgb(160, 174, 198));
        km_draw_pop_clip(&surf->dl);
        x += tw + 3.0f;
    }

    bool rhov = km_rect_contains(repl_r, mx, my);
    bool thov = km_rect_contains(term_r, mx, my);
    km_draw_rect(&surf->dl, repl_r, rhov ? km_color_rgb(54, 72, 102) : km_color_rgb(34, 42, 58));
    km_draw_rect(&surf->dl, term_r, thov ? km_color_rgb(54, 72, 102) : km_color_rgb(34, 42, 58));
    bred_k_draw_text_ui(ed, &surf->dl, "+REPL", repl_r.x + 5.0f, repl_r.y + 2.0f, km_color_rgb(186, 218, 255));
    bred_k_draw_text_ui(ed, &surf->dl, "+Term", term_r.x + 5.0f, term_r.y + 2.0f, km_color_rgb(186, 218, 255));
    km_draw_pop_clip(&surf->dl);
}

static void bred_k_tick_and_draw(void* ptr, KmPaneSurface* surf, float dt, const KmCancelToken* cancel) {
    (void)dt;
    (void)cancel;
    BredKernelState* st = ptr;
    if (!st || !surf)
        return;
    st->editor.pane_unfocused = !surf->pane_focused;

    KmRect       vp         = surf->viewport;
    KmRect       ed_vp      = vp;
    KmInputState ed_in      = surf->input;
    st->editor.show_tab_bar = false;
    if (vp.h > 110.0f) {
        KmRect bar = {vp.x, vp.y, vp.w, 22.0f};
        bred_k_handle_and_draw_tab_bar(&st->editor, surf, bar, &ed_in);
        ed_vp = (KmRect){vp.x, vp.y + 22.0f, vp.w, vp.h - 22.0f};
    }

    st->editor.has_viewport_bounds = true;
    st->editor.viewport_bounds     = ed_vp;
    bred_editor_ensure_layout(&st->editor);
    bred_editor_update(&st->editor, &ed_in);
    bred_editor_render_to_list(&st->editor, st->host_engine, &surf->dl, ed_vp);
    const BredBuffer* ab = bred_editor_active_buffer(&st->editor);
    if (bred_dbg_is_active(&st->editor)) {
        snprintf(surf->status_line,
                 sizeof(surf->status_line),
                 "bred %s | %zu buffers | dbg:%s",
                 ab ? ab->name : "*scratch*",
                 st->editor.buffer_count,
                 bred_dbg_state_name(st->editor.dbg->state));
    } else {
        snprintf(surf->status_line,
                 sizeof(surf->status_line),
                 "bred %s | %zu buffers",
                 ab ? ab->name : "*scratch*",
                 st->editor.buffer_count);
    }
}

static bool bred_k_register_scheme(KmCartridge* cart, void* state_or_null, char* err_buf, size_t err_cap) {
    (void)cart;
    (void)err_buf;
    (void)err_cap;
    return state_or_null != nullptr;
}

/* ── MCP Tools: bred namespace ────────────────────────────────────────────── */

/* No frame loop runs under `bred --mcp`, so each call first advances compiles, shells and debuggers. */
static BredEditor* bred_mcp_editor(void* ud) {
    BredKernelState* st = ud;
    bred_editor_poll(&st->editor);
    bred_scheme_run_pending_hooks(&st->editor);
    return &st->editor;
}

static bool bred_mcp_list_buffers(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    (void)args;
    (void)bred_mcp_editor(ud);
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

/* False when `key` is present but is not an integer >= `min`; leaves `out` alone when it is absent. */
static bool bred_mcp_arg_count(const SummaJsonValue* args, const char* key, int64_t min, size_t* out) {
    if (!summa_json_object_has(args, key))
        return true;
    int64_t v = 0;
    if (!km_mcp_arg_i64(args, key, &v) || v < min)
        return false;
    *out = (size_t)v;
    return true;
}

static bool bred_mcp_get_text(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    BredEditor*       ed   = bred_mcp_editor(ud);
    const char*       name = km_mcp_arg_str(args, "buffer");
    const BredBuffer* buf  = nullptr;
    if (name && *name) {
        size_t idx = bred_editor_find_buffer(ed, name);
        if (idx != BRED_INVALID_IDX)
            buf = &ed->buffers[idx];
    } else {
        buf = bred_editor_active_buffer(ed);
    }
    *is_err = true;
    if (!buf) {
        snprintf(out, cap, "buffer not found");
        return true;
    }
    size_t start = 1u;
    size_t count = SIZE_MAX;
    if (!bred_mcp_arg_count(args, "start_line", 1, &start) || !bred_mcp_arg_count(args, "line_count", 0, &count)) {
        snprintf(out, cap, "'start_line' must be an integer >= 1 and 'line_count' an integer >= 0");
        return true;
    }
    if (start > buf->line_count) {
        snprintf(out, cap, "'start_line' %zu is past the end; %.64s has %zu lines", start, buf->name, buf->line_count);
        return true;
    }
    *is_err            = false;
    out[0]             = '\0';
    const size_t avail = buf->line_count - (start - 1u);
    const size_t want  = count < avail ? count : avail;
    if (want == 0u)
        return true;
    const size_t last = start - 1u + want - 1u;
    char*        txt  = bred_buffer_get_range(buf, start - 1u, 0u, last, buf->lines[last].len, nullptr);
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
    BredEditor* ed   = bred_mcp_editor(ud);
    const char* expr = km_mcp_arg_str(args, "expr");
    if (!expr) {
        *is_err = true;
        snprintf(out, cap, "requires 'expr'");
        return true;
    }
    bool ok = bred_editor_eval_cstr(ed, expr, out, cap);
    bred_scheme_run_pending_hooks(ed);
    *is_err = !ok;
    return true;
}

static bool bred_mcp_diagnostics(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    (void)args;
    BredEditor*       ed  = bred_mcp_editor(ud);
    const BredBuffer* buf = bred_editor_active_buffer(ed);
    *is_err               = false;
    snprintf(out, cap, "diagnostics=%zu buffer=%s", ed->error_loc_count, buf ? buf->name : "(none)");
    return true;
}

/* Prints `val` as the tool result and frees it. */
static void bred_mcp_reply_json(SummaJsonValue val, char* out, size_t cap) {
    SummaJsonStringResult sr = summa_json_stringify(&val, false);
    snprintf(out, cap, "%s", sr.ok && sr.data ? sr.data : "out of memory");
    summa_json_free_string(&sr);
    summa_json_free(&val);
}

static const BredCommand*
bred_mcp_find_command(const BredEditor* ed, const SummaJsonValue* args, char* out, size_t cap, bool* is_err) {
    const char* name = km_mcp_arg_str(args, "name");
    *is_err          = true;
    if (!name || !*name) {
        snprintf(out, cap, "requires 'name'");
        return nullptr;
    }
    const BredCommand* cmd = bred_cmd_find(ed->cmds, ed->cmd_count, name);
    if (!cmd) {
        char near[400];
        bred_cmd_suggest(ed->cmds, ed->cmd_count, name, near, sizeof(near));
        snprintf(out,
                 cap,
                 "unknown command: %.64s; %s%s",
                 name,
                 near[0] ? "close matches: " : "list_commands shows what exists",
                 near);
        return nullptr;
    }
    *is_err = false;
    return cmd;
}

static SummaJsonValue bred_mcp_command_record(const BredEditor* ed, const BredCommand* cmd) {
    SummaJsonValue keys = summa_json_array();
    for (size_t i = 0; i < ed->bind_count; ++i) {
        if (strcmp(ed->binds[i].cmd_name, cmd->name) != 0)
            continue;
        char chord[96];
        bred_key_format_chord(ed->binds[i].chord, chord, sizeof(chord));
        summa_json_array_push(&keys, summa_json_string(chord));
    }
    SummaJsonValue prompts = summa_json_array();
    const char*    label   = cmd->prompt_labels ? cmd->prompt_labels : "(unspecified)";
    while (cmd->prompts && label) {
        const char* bar = strchr(label, '|');
        summa_json_array_push(&prompts,
                              bar ? summa_json_string_n(label, (size_t)(bar - label)) : summa_json_string(label));
        label = bar ? bar + 1 : nullptr;
    }
    SummaJsonValue rec = summa_json_object();
    summa_json_object_set(&rec, "name", summa_json_string(cmd->name));
    summa_json_object_set(&rec, "doc", summa_json_string(cmd->doc));
    summa_json_object_set(&rec, "category", summa_json_string(cmd->category));
    summa_json_object_set(&rec, "keys", keys);
    summa_json_object_set(&rec, "prompts", prompts);
    return rec;
}

static bool bred_mcp_list_commands(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    const BredEditor* ed       = bred_mcp_editor(ud);
    const char*       filter   = km_mcp_arg_str(args, "filter");
    SummaJsonValue    list     = summa_json_array();
    size_t            used     = 256u; /* room for the envelope */
    size_t            matched  = 0u;
    size_t            returned = 0u;
    for (size_t i = 0; i < ed->cmd_count; ++i) {
        const BredCommand* cmd = &ed->cmds[i];
        if (!bred_strstr_ci(cmd->name, filter) && !bred_strstr_ci(cmd->category, filter))
            continue;
        matched++;
        if (returned + 1u < matched)
            continue; /* already full: only count the rest */
        SummaJsonValue        rec = bred_mcp_command_record(ed, cmd);
        SummaJsonStringResult sr  = summa_json_stringify(&rec, false);
        const size_t          len = sr.ok ? sr.len + 1u : cap;
        summa_json_free_string(&sr);
        if (used + len > cap) {
            summa_json_free(&rec);
            continue;
        }
        used += len;
        returned++;
        summa_json_array_push(&list, rec);
    }
    SummaJsonValue root = summa_json_object();
    summa_json_object_set(&root, "matched", summa_json_number((double)matched));
    if (returned < matched) {
        summa_json_object_set(&root, "omitted", summa_json_number((double)(matched - returned)));
        summa_json_object_set(&root, "hint", summa_json_string("response full; narrow 'filter' to see the rest"));
    }
    summa_json_object_set(&root, "commands", list);
    *is_err = false;
    bred_mcp_reply_json(root, out, cap);
    return true;
}

static bool bred_mcp_describe_command(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    const BredEditor*  ed  = bred_mcp_editor(ud);
    const BredCommand* cmd = bred_mcp_find_command(ed, args, out, cap, is_err);
    if (!cmd)
        return true;
    char* text = bred_help_build_command(cmd, ed->binds, ed->bind_count);
    snprintf(out, cap, "%s", text ? text : "");
    free(text);
    return true;
}

static void bred_mcp_open_prompt(const BredEditor* ed, char* out, size_t cap) {
    if (ed->describe_key_mode)
        snprintf(out, cap, "Describe key:");
    else
        bred_minibuffer_prompt(ed, out, cap, nullptr);
    size_t len = strlen(out);
    while (len > 0 && out[len - 1u] == ' ')
        out[--len] = '\0';
}

static bool bred_mcp_run_command(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    BredEditor* ed = bred_mcp_editor(ud);
    if (!bred_mcp_find_command(ed, args, out, cap, is_err))
        return true;
    const char*           name        = km_mcp_arg_str(args, "name");
    const SummaJsonValue* inputs      = summa_json_object_get(args, "inputs");
    const size_t          input_count = inputs ? summa_json_array_len(inputs) : 0u;
    bool                  inputs_ok   = !inputs || inputs->type == SUMMA_JSON_ARRAY;
    for (size_t i = 0; i < input_count; ++i)
        inputs_ok = inputs_ok && summa_json_array_get(inputs, i)->type == SUMMA_JSON_STRING;
    char prompt[256] = {0};
    if (!inputs_ok) {
        *is_err = true;
        snprintf(out, cap, "'inputs' must be an array of strings");
        return true;
    }
    if (bred_minibuffer_waiting(ed) && strcmp(name, "keyboard-quit") != 0) {
        bred_mcp_open_prompt(ed, prompt, sizeof(prompt));
        *is_err = true;
        snprintf(out, cap, "the minibuffer is already open at \"%s\"; run keyboard-quit to close it", prompt);
        return true;
    }

    bred_editor_sync_buf_from_pane(ed);
    const BredPane*   pane     = bred_editor_active_pane(ed);
    const BredBuffer* buf      = bred_editor_active_buffer(ed);
    const size_t      pane_id  = pane ? pane->id : 0u;
    const size_t      buf_idx  = pane ? pane->buffer_idx : BRED_INVALID_IDX;
    const size_t      lines    = buf ? buf->line_count : 0u;
    const size_t      line     = buf ? buf->cursor_line : 0u;
    const size_t      col      = buf ? buf->cursor_col : 0u;
    const size_t      line_len = buf && line < buf->line_count ? buf->lines[line].len : 0u;

    ed->echo[0]        = '\0';
    ed->bell_triggered = false;
    bool   ok          = bred_editor_exec_command(ed, name);
    bool   too_long    = false;
    size_t used        = 0u;
    while (!too_long && used < input_count && bred_minibuffer_waiting(ed))
        too_long = !bred_minibuffer_answer(ed, summa_json_array_get(inputs, used++)->as.string.data);
    ok = ok && !ed->bell_triggered;

    char error[640] = {0};
    if (bred_minibuffer_waiting(ed)) {
        bred_mcp_open_prompt(ed, prompt, sizeof(prompt));
        bred_minibuffer_cancel(ed);
        snprintf(error,
                 sizeof(error),
                 too_long ? "canceled: input too long for prompt \"%s\"" : "canceled: no input for prompt \"%s\"",
                 prompt);
    } else if (!ok) {
        snprintf(error, sizeof(error), "%s", ed->echo[0] ? ed->echo : "command failed");
    }
    bred_editor_finish_edit_step(ed, pane_id, buf_idx, lines, line, col, line_len);

    SummaJsonValue root = summa_json_object();
    summa_json_object_set(&root, "message", summa_json_string(ed->echo));
    if (error[0])
        summa_json_object_set(&root, "error", summa_json_string(error));
    if (prompt[0])
        summa_json_object_set(&root, "unanswered_prompt", summa_json_string(prompt));
    if (used < input_count)
        summa_json_object_set(&root, "unused_inputs", summa_json_number((double)(input_count - used)));
    pane = bred_editor_active_pane(ed);
    buf  = bred_editor_active_buffer(ed);
    if (pane && buf) {
        summa_json_object_set(&root, "buffer", summa_json_string(buf->name));
        summa_json_object_set(&root, "line", summa_json_number((double)pane->cursor_line + 1.0));
        summa_json_object_set(&root, "column", summa_json_number((double)pane->cursor_col));
    }
    *is_err = error[0] != '\0';
    bred_mcp_reply_json(root, out, cap);
    return true;
}

/* Lists become arrays, and lists of (symbol . value) pairs become objects. */
static SummaJsonValue bred_mcp_json(const KmHostValue* v) {
    if (v->kind == KM_HOST_BOOL)
        return summa_json_bool(v->as.boolean);
    if (v->kind == KM_HOST_STRING)
        return summa_json_string(v->as.string ? v->as.string : "");
    if (v->kind != KM_HOST_LIST)
        return summa_json_null();
    const bool     is_alist = v->as.list.count > 0u && v->as.list.items[0].kind == KM_HOST_PAIR;
    SummaJsonValue out      = is_alist ? summa_json_object() : summa_json_array();
    for (size_t i = 0; i < v->as.list.count; ++i) {
        const KmHostValue* item = &v->as.list.items[i];
        if (is_alist)
            summa_json_object_set(&out, item->as.pair.car->as.string, bred_mcp_json(item->as.pair.cdr));
        else
            summa_json_array_push(&out, bred_mcp_json(item));
    }
    return out;
}

/* False, with an error reply, when the string argument `key` is missing or holds a NUL that would cut it short. */
static bool bred_mcp_need_str(
    const SummaJsonValue* args, const char* key, const char** text, size_t* len, char* out, size_t cap, bool* is_err) {
    const SummaJsonValue* v = summa_json_object_get(args, key);
    if (v && v->type == SUMMA_JSON_STRING && v->as.string.data && strlen(v->as.string.data) == v->as.string.len) {
        *text = v->as.string.data;
        *len  = v->as.string.len;
        return true;
    }
    *is_err = true;
    snprintf(out, cap, "requires '%s', a string without NUL characters", key);
    return false;
}

static bool bred_mcp_extension_guide(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    char* text = bred_ext_guide(bred_mcp_editor(ud), km_mcp_arg_str(args, "section"), out, cap);
    *is_err    = !text;
    if (text)
        snprintf(out, cap, "%s", text);
    free(text);
    return true;
}

static bool bred_mcp_write_extension(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    (void)bred_mcp_editor(ud);
    const char* path     = nullptr;
    const char* text     = nullptr;
    size_t      path_len = 0u;
    size_t      text_len = 0u;
    if (!bred_mcp_need_str(args, "path", &path, &path_len, out, cap, is_err) ||
        !bred_mcp_need_str(args, "text", &text, &text_len, out, cap, is_err))
        return true;
    char name[BRED_NAME_CAP];
    *is_err = !bred_ext_write(path, text, text_len, name, sizeof(name), out, cap);
    if (!*is_err)
        snprintf(out, cap, "wrote %zu bytes; load it with reload_extension \"%s\"", text_len, name);
    return true;
}

static bool bred_mcp_reload_extension(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    BredEditor* ed   = bred_mcp_editor(ud);
    const char* name = nullptr;
    size_t      len  = 0u;
    if (!bred_mcp_need_str(args, "name", &name, &len, out, cap, is_err))
        return true;
    *is_err = !bred_ext_reload(ed, name, out, cap);
    if (*is_err)
        return true;
    snprintf(out, cap, "loaded %.200s", name);
    KmHostValue list = bred_ext_list(ed);
    for (size_t i = 0; i < list.as.list.count; ++i) {
        const KmHostValue* rec = &list.as.list.items[i];
        if (strcmp(rec->as.list.items[0].as.pair.cdr->as.string, name) == 0)
            bred_mcp_reply_json(bred_mcp_json(rec), out, cap);
    }
    km_host_value_free(&list);
    return true;
}

static bool bred_mcp_list_extensions(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    (void)args;
    KmHostValue list = bred_ext_list(bred_mcp_editor(ud));
    bred_mcp_reply_json(bred_mcp_json(&list), out, cap);
    km_host_value_free(&list);
    *is_err = false;
    return true;
}

static bool bred_mcp_get_messages(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    const BredEditor* ed    = bred_mcp_editor(ud);
    size_t            count = BRED_MESSAGES_DEFAULT;
    *is_err                 = !bred_mcp_arg_count(args, "count", 1, &count);
    if (*is_err) {
        snprintf(out, cap, "'count' must be an integer >= 1");
        return true;
    }
    /* Keep the newest lines when they do not all fit. */
    for (bool fits = false; !fits; count /= 2u) {
        KmHostValue           val  = bred_editor_messages(ed, count);
        SummaJsonValue        json = bred_mcp_json(&val);
        SummaJsonStringResult sr   = summa_json_stringify(&json, false);
        fits                       = count == 0u || (sr.ok && sr.len + 256u < cap);
        if (fits)
            snprintf(out, cap, "%s", sr.ok && sr.data ? sr.data : "out of memory");
        summa_json_free_string(&sr);
        summa_json_free(&json);
        km_host_value_free(&val);
    }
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
        {"list_commands",
         "List editor commands: name, doc, category, keys, prompts. 'filter' matches name or category.",
         "{\"type\":\"object\",\"properties\":{\"filter\":{\"type\":\"string\"}}}",
         bred_mcp_list_commands},
        {"run_command",
         "Run a command as M-x would. 'inputs' answer its prompts in order; a missing one cancels it.",
         "{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\"},"
         "\"inputs\":{\"type\":\"array\",\"items\":{\"type\":\"string\"}}},\"required\":[\"name\"]}",
         bred_mcp_run_command},
        {"describe_command",
         "Show one command's full doc, keys and prompts.",
         "{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\"}},\"required\":[\"name\"]}",
         bred_mcp_describe_command},
        {"list_buffers", "List all open Bred buffers.", "{\"type\":\"object\"}", bred_mcp_list_buffers},
        {"open_file",
         "Open a file into Bred.",
         "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"}}}",
         bred_mcp_open_file},
        {"get_text",
         "Read a named or active buffer, whole or 'line_count' lines from 1-based 'start_line'.",
         "{\"type\":\"object\",\"properties\":{\"buffer\":{\"type\":\"string\"},"
         "\"start_line\":{\"type\":\"integer\"},\"line_count\":{\"type\":\"integer\"}}}",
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
        {"extension_guide",
         "Read how to extend Bred in Scheme, whole or one 'section' by heading; a wrong one lists them all.",
         "{\"type\":\"object\",\"properties\":{\"section\":{\"type\":\"string\"}}}",
         bred_mcp_extension_guide},
        {"write_extension",
         "Create or replace a file in ~/.config/bred/extensions/; 'path' is relative, like greet.scm.",
         "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"},"
         "\"text\":{\"type\":\"string\"}},\"required\":[\"path\",\"text\"]}",
         bred_mcp_write_extension},
        {"reload_extension",
         "Load or reload an extension by name. A failure says where and keeps the version that was running.",
         "{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\"}},\"required\":[\"name\"]}",
         bred_mcp_reload_extension},
        {"list_extensions",
         "List extensions: path, loaded, last error, and the commands, keys, hooks and modes each registered.",
         "{\"type\":\"object\"}",
         bred_mcp_list_extensions},
        {"get_messages",
         "Read the echo area and the last 'count' (default 50) lines of *messages*, load errors included.",
         "{\"type\":\"object\",\"properties\":{\"count\":{\"type\":\"integer\"}}}",
         bred_mcp_get_messages},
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
