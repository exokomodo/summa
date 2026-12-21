#include <bred/bred_dbg.h>
#include <bred/bred_dbg_scheme.h>
#include <bred/bred_dbg_sourcemap.h>
#include <bred/bred_kernel.h>
#include <bred/bred_process.h>
#include <bred/bred_scheme.h>
#include <bred/bred_timer.h>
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
    (void)bred_process_poll(&st->editor); /* `bred --mcp` has no update loop, so callbacks run between calls */
    bred_timer_poll(&st->editor);
    bool ok = bred_editor_eval_cstr(&st->editor, expr, out, cap);
    bred_scheme_run_pending_hooks(&st->editor);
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

static bool bred_mcp_dbg_launch(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    BredKernelState* st   = ud;
    const char*      prog = km_mcp_arg_str(args, "program");
    if (!prog || !prog[0]) {
        *is_err = true;
        snprintf(out, cap, "requires 'program'");
        return true;
    }
    BredDbgLaunchConfig cfg = {.backend = BRED_DBG_BACKEND_AUTO};
    snprintf(cfg.program, sizeof(cfg.program), "%.511s", prog);
    const char* a = km_mcp_arg_str(args, "args");
    if (a)
        snprintf(cfg.args, sizeof(cfg.args), "%.511s", a);
    const char* cwd = km_mcp_arg_str(args, "cwd");
    if (cwd)
        snprintf(cfg.cwd, sizeof(cfg.cwd), "%.511s", cwd);
    const char* be = km_mcp_arg_str(args, "backend");
    if (be && be[0])
        (void)bred_dbg_backend_from_name(be, &cfg.backend);
    bool soe = false;
    if (km_mcp_arg_bool(args, "stop_on_entry", &soe))
        cfg.stop_on_entry = soe;
    if (cfg.backend == BRED_DBG_BACKEND_MOCK)
        bred_dbg_use_mock_backend(&st->editor);
    bool ok = bred_dbg_launch(&st->editor, &cfg);
    *is_err = !ok;
    snprintf(out,
             cap,
             ok ? "launched %s (%s)" : "launch failed: %s",
             ok ? prog : (st->editor.dbg ? st->editor.dbg->last_error : "error"),
             ok && st->editor.dbg ? bred_dbg_state_name(st->editor.dbg->state) : "");
    return true;
}

static bool bred_mcp_dbg_stop(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    (void)args;
    BredKernelState* st = ud;
    bool             ok = bred_dbg_stop(&st->editor);
    *is_err             = !ok;
    snprintf(out, cap, ok ? "stopped" : "no active debug session");
    return true;
}

static bool bred_mcp_dbg_step(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    BredKernelState* st   = ud;
    const char*      mode = km_mcp_arg_str(args, "mode");
    bool             ok   = false;
    if (!mode || strcmp(mode, "over") == 0)
        ok = bred_dbg_step_over(&st->editor);
    else if (strcmp(mode, "into") == 0)
        ok = bred_dbg_step_into(&st->editor);
    else if (strcmp(mode, "out") == 0)
        ok = bred_dbg_step_out(&st->editor);
    *is_err = !ok;
    if (ok && st->editor.dbg && st->editor.dbg->frame_count > 0) {
        const BredDbgFrame* f = &st->editor.dbg->frames[st->editor.dbg->active_frame_idx];
        snprintf(
            out, cap, "stepped to %s:%zu (%s)", f->mapped_file[0] ? f->mapped_file : f->raw_file, f->line, f->func);
    } else {
        snprintf(out, cap, ok ? "stepped" : "step failed");
    }
    return true;
}

static bool bred_mcp_dbg_continue(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    (void)args;
    BredKernelState* st = ud;
    bool             ok = bred_dbg_continue(&st->editor);
    *is_err             = !ok;
    snprintf(out,
             cap,
             ok ? "state=%s" : "continue failed",
             st->editor.dbg ? bred_dbg_state_name(st->editor.dbg->state) : "idle");
    return true;
}

static bool bred_mcp_dbg_toggle_bp(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    BredKernelState* st   = ud;
    const char*      file = km_mcp_arg_str(args, "file");
    int64_t          line = 0;
    if (!file || !file[0] || !km_mcp_arg_i64(args, "line", &line) || line <= 0) {
        *is_err = true;
        snprintf(out, cap, "requires 'file' and positive 'line'");
        return true;
    }
    bool ok = bred_dbg_toggle_breakpoint(&st->editor, file, (size_t)line);
    *is_err = !ok;
    snprintf(out, cap, ok ? "toggled bp %s:%lld" : "toggle failed", file, (long long)line);
    return true;
}

static bool bred_mcp_dbg_locals(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    (void)args;
    BredKernelState* st  = ud;
    size_t           pos = 0u;
    out[0]               = '\0';
    *is_err              = false;
    if (!st->editor.dbg || st->editor.dbg->local_count == 0u) {
        snprintf(out, cap, "(no locals)");
        return true;
    }
    for (size_t i = 0; i < st->editor.dbg->local_count && pos + 80u < cap; ++i) {
        const BredDbgVar* v = &st->editor.dbg->locals[i];
        int               n =
            snprintf(out + pos, cap - pos, "%s%s: %s (%s)", i > 0 ? "\n" : "", v->name, v->display_val, v->type_name);
        if (n > 0)
            pos += (size_t)n;
    }
    return true;
}

static bool bred_mcp_dbg_stack(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    (void)args;
    BredKernelState* st  = ud;
    size_t           pos = 0u;
    out[0]               = '\0';
    *is_err              = false;
    if (!st->editor.dbg || st->editor.dbg->frame_count == 0u) {
        snprintf(out, cap, "(no frames)");
        return true;
    }
    for (size_t i = 0; i < st->editor.dbg->frame_count && pos + 80u < cap; ++i) {
        const BredDbgFrame* f = &st->editor.dbg->frames[i];
        int                 n = snprintf(out + pos,
                                         cap - pos,
                                         "%s#%zu %s %s:%zu",
                                         i > 0 ? "\n" : "",
                                         f->index,
                                         f->func,
                                         f->mapped_file[0] ? f->mapped_file : f->raw_file,
                                         f->line);
        if (n > 0)
            pos += (size_t)n;
    }
    return true;
}

static bool bred_mcp_dbg_watch_eval(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    BredKernelState* st   = ud;
    const char*      expr = km_mcp_arg_str(args, "expr");
    if (!expr || !expr[0]) {
        *is_err = true;
        snprintf(out, cap, "requires 'expr'");
        return true;
    }
    bool is_scheme = false;
    (void)km_mcp_arg_bool(args, "scheme", &is_scheme);
    char val[BRED_DBG_VALUE_CAP]  = {0};
    char type[BRED_DBG_SHORT_CAP] = {0};
    char err[BRED_DBG_MSG_CAP]    = {0};
    bool ok = is_scheme
                  ? bred_dbg_eval_scheme_expr(&st->editor, expr, val, sizeof(val), err, sizeof(err))
                  : bred_dbg_eval_native(&st->editor, expr, val, sizeof(val), type, sizeof(type), err, sizeof(err));
    *is_err = !ok;
    snprintf(out, cap, ok ? "%s" : "error: %s", ok ? val : (err[0] ? err : "eval failed"));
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
        {"dbg_launch",
         "Launch a debugger target inside Bred.",
         "{\"type\":\"object\",\"properties\":{\"program\":{\"type\":\"string\"},\"args\":{\"type\":\"string\"},"
         "\"backend\":{\"type\":\"string\"},\"cwd\":{\"type\":\"string\"},\"stop_on_entry\":{\"type\":\"boolean\"}}}",
         bred_mcp_dbg_launch},
        {"dbg_stop", "Stop the active debugger session.", "{\"type\":\"object\"}", bred_mcp_dbg_stop},
        {"dbg_step",
         "Step the active debugger target (over/into/out).",
         "{\"type\":\"object\",\"properties\":{\"mode\":{\"type\":\"string\"}}}",
         bred_mcp_dbg_step},
        {"dbg_continue", "Continue the paused debugger target.", "{\"type\":\"object\"}", bred_mcp_dbg_continue},
        {"dbg_toggle_breakpoint",
         "Toggle breakpoint at file:line.",
         "{\"type\":\"object\",\"properties\":{\"file\":{\"type\":\"string\"},\"line\":{\"type\":\"integer\"}}}",
         bred_mcp_dbg_toggle_bp},
        {"dbg_locals", "List locals in the active debug frame.", "{\"type\":\"object\"}", bred_mcp_dbg_locals},
        {"dbg_stack", "List call stack frames.", "{\"type\":\"object\"}", bred_mcp_dbg_stack},
        {"dbg_watch_eval",
         "Evaluate native or Scheme watch expression against current frame.",
         "{\"type\":\"object\",\"properties\":{\"expr\":{\"type\":\"string\"},\"scheme\":{\"type\":\"boolean\"}}}",
         bred_mcp_dbg_watch_eval},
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
