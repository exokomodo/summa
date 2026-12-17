#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <studio/studio_project.h>
#include <studio/studio_settings.h>
#include <summa/dron/dron.h>

void studio_settings_init_defaults(StudioUserSettings* s) {
    if (!s)
        return;
    memset(s, 0, sizeof(*s));
    s->version          = 1u;
    s->window_width     = 1440u;
    s->window_height    = 900u;
    s->show_perf_hud    = false;
    s->snap_grid        = false;
    s->auto_save_layout = true;
    s->font_size        = 14.0f;
    snprintf(s->theme, sizeof(s->theme), "midnight");
}

bool studio_settings_default_path(char* out, size_t cap) {
    if (!out || cap == 0u)
        return false;
    out[0] = '\0';

    const char* override_p = getenv("SUMMA_STUDIO_SETTINGS_PATH");
    if (override_p && *override_p) {
        snprintf(out, cap, "%s", override_p);
        return strlen(out) > 0u;
    }

    const char* xdg = getenv("XDG_CONFIG_HOME");
    if (xdg && *xdg) {
        snprintf(out, cap, "%s/exokomodo/studio/settings.dron", xdg);
        return strlen(out) > 0u;
    }

    const char* home = getenv("HOME");
    if (home && *home) {
        snprintf(out, cap, "%s/.config/exokomodo/studio/settings.dron", home);
        return strlen(out) > 0u;
    }

    snprintf(out, cap, "settings.dron");
    return true;
}

void studio_settings_add_recent_project(StudioUserSettings* s, const char* dir_path) {
    if (!s || !dir_path || !*dir_path)
        return;
    size_t existing = s->recent_project_count;
    for (size_t i = 0u; i < s->recent_project_count; ++i) {
        if (strcmp(s->recent_projects[i], dir_path) == 0) {
            existing = i;
            break;
        }
    }
    char saved[512];
    snprintf(saved, sizeof(saved), "%.511s", dir_path);
    if (existing < s->recent_project_count) {
        for (size_t i = existing; i > 0u; --i)
            memcpy(s->recent_projects[i], s->recent_projects[i - 1u], sizeof(s->recent_projects[0]));
        memcpy(s->recent_projects[0], saved, sizeof(s->recent_projects[0]));
        return;
    }
    size_t n = s->recent_project_count < STUDIO_SETTINGS_MAX_RECENT ? s->recent_project_count + 1u
                                                                    : (size_t)STUDIO_SETTINGS_MAX_RECENT;
    for (size_t i = n - 1u; i > 0u; --i)
        memcpy(s->recent_projects[i], s->recent_projects[i - 1u], sizeof(s->recent_projects[0]));
    memcpy(s->recent_projects[0], saved, sizeof(s->recent_projects[0]));
    s->recent_project_count = n;
}

static bool settings_serialize_dock_node(const StudioDockTree* dock, int idx, SummaDron* out_node, int depth) {
    if (!dock || !out_node || idx < 0 || idx >= STUDIO_DOCK_MAX_NODES || depth > STUDIO_DOCK_MAX_NODES)
        return false;
    const StudioDockNode* n = &dock->nodes[idx];
    if (n->kind == STUDIO_DOCK_LEAF) {
        SummaDron m    = summa_dron_make_map();
        SummaDron tabs = summa_dron_make_list();
        for (size_t t = 0u; t < n->tab_count; ++t) {
            summa_dron_list_push(&tabs, summa_dron_make_string(studio_workspace_key_name(n->tabs[t])));
        }
        summa_dron_map_set(&m, summa_dron_make_keyword("tabs"), tabs);
        summa_dron_map_set(&m, summa_dron_make_keyword("active"), summa_dron_make_int((int64_t)n->active_tab));
        *out_node = summa_dron_make_tagged("DockLeaf", m);
        return true;
    }
    if (n->kind == STUDIO_DOCK_SPLIT_H || n->kind == STUDIO_DOCK_SPLIT_V) {
        SummaDron left_d  = summa_dron_make_nil();
        SummaDron right_d = summa_dron_make_nil();
        if (!settings_serialize_dock_node(dock, n->left, &left_d, depth + 1) ||
            !settings_serialize_dock_node(dock, n->right, &right_d, depth + 1)) {
            summa_dron_free(&left_d);
            summa_dron_free(&right_d);
            return false;
        }
        SummaDron m = summa_dron_make_map();
        summa_dron_map_set(
            &m, summa_dron_make_keyword("dir"), summa_dron_make_string(n->kind == STUDIO_DOCK_SPLIT_H ? "h" : "v"));
        summa_dron_map_set(&m, summa_dron_make_keyword("ratio"), summa_dron_make_float((double)n->ratio));
        summa_dron_map_set(&m, summa_dron_make_keyword("left"), left_d);
        summa_dron_map_set(&m, summa_dron_make_keyword("right"), right_d);
        *out_node = summa_dron_make_tagged("DockSplit", m);
        return true;
    }
    return false;
}

bool studio_settings_serialize_dron(const StudioUserSettings* s,
                                    const StudioDockTree*     dock,
                                    char**                    out_text,
                                    size_t*                   out_len) {
    if (!s || !out_text)
        return false;
    SummaDron root = summa_dron_make_map();
    summa_dron_map_set(
        &root, summa_dron_make_keyword("version"), summa_dron_make_int((int64_t)(s->version ? s->version : 1u)));

    SummaDron win_m = summa_dron_make_map();
    summa_dron_map_set(&win_m, summa_dron_make_keyword("width"), summa_dron_make_int((int64_t)s->window_width));
    summa_dron_map_set(&win_m, summa_dron_make_keyword("height"), summa_dron_make_int((int64_t)s->window_height));
    summa_dron_map_set(&root, summa_dron_make_keyword("window"), win_m);

    SummaDron ui_m = summa_dron_make_map();
    summa_dron_map_set(&ui_m, summa_dron_make_keyword("show-perf-hud"), summa_dron_make_bool(s->show_perf_hud));
    summa_dron_map_set(&ui_m, summa_dron_make_keyword("snap-grid"), summa_dron_make_bool(s->snap_grid));
    summa_dron_map_set(&ui_m, summa_dron_make_keyword("auto-save-layout"), summa_dron_make_bool(s->auto_save_layout));
    summa_dron_map_set(&ui_m, summa_dron_make_keyword("font-size"), summa_dron_make_float((double)s->font_size));
    summa_dron_map_set(
        &ui_m, summa_dron_make_keyword("theme"), summa_dron_make_string(s->theme[0] ? s->theme : "midnight"));
    summa_dron_map_set(&root, summa_dron_make_keyword("ui"), ui_m);

    SummaDron recents = summa_dron_make_list();
    for (size_t i = 0u; i < s->recent_project_count && i < STUDIO_SETTINGS_MAX_RECENT; ++i) {
        if (s->recent_projects[i][0])
            summa_dron_list_push(&recents, summa_dron_make_string(s->recent_projects[i]));
    }
    summa_dron_map_set(&root, summa_dron_make_keyword("recent-projects"), recents);

    if (dock && dock->root_node >= 0) {
        SummaDron tree_d = summa_dron_make_nil();
        if (settings_serialize_dock_node(dock, dock->root_node, &tree_d, 0)) {
            SummaDron dock_m = summa_dron_make_map();
            summa_dron_map_set(&dock_m,
                               summa_dron_make_keyword("layout-name"),
                               summa_dron_make_string(dock->current_layout[0] ? dock->current_layout : "engine"));
            int f_ws = studio_dock_leaf_active_ws(dock, dock->focused_leaf);
            int m_ws = studio_dock_leaf_active_ws(dock, dock->maximized_leaf);
            if (f_ws >= 0) {
                summa_dron_map_set(&dock_m,
                                   summa_dron_make_keyword("focused-ws"),
                                   summa_dron_make_string(studio_workspace_key_name(f_ws)));
            }
            if (m_ws >= 0) {
                summa_dron_map_set(&dock_m,
                                   summa_dron_make_keyword("maximized-ws"),
                                   summa_dron_make_string(studio_workspace_key_name(m_ws)));
            }
            summa_dron_map_set(&dock_m, summa_dron_make_keyword("tree"), tree_d);
            summa_dron_map_set(&root, summa_dron_make_keyword("dock"), dock_m);
        } else {
            summa_dron_free(&tree_d);
        }
    }

    SummaDron            tagged = summa_dron_make_tagged("StudioSettings", root);
    SummaDronBytesResult res    = summa_dron_format_text(&tagged, true);
    summa_dron_free(&tagged);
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

static void settings_copy_str(const SummaDron* map, const char* key, char* dst, size_t cap) {
    if (!map || !dst || cap == 0u)
        return;
    const SummaDron* v = summa_dron_map_get_keyword(map, key);
    if (v && v->type == SummaDronString && v->as.slice.len > 0u) {
        size_t n = v->as.slice.len < (cap - 1u) ? v->as.slice.len : (cap - 1u);
        memcpy(dst, v->as.slice.data, n);
        dst[n] = '\0';
    }
}

static int64_t settings_int_or(const SummaDron* map, const char* key, int64_t def_v) {
    const SummaDron* v = map ? summa_dron_map_get_keyword(map, key) : nullptr;
    return (v && v->type == SummaDronInt) ? v->as.integer : def_v;
}

static double settings_float_or(const SummaDron* map, const char* key, double def_v) {
    const SummaDron* v = map ? summa_dron_map_get_keyword(map, key) : nullptr;
    if (!v)
        return def_v;
    if (v->type == SummaDronFloat)
        return v->as.floating;
    if (v->type == SummaDronInt)
        return (double)v->as.integer;
    return def_v;
}

static bool settings_bool_or(const SummaDron* map, const char* key, bool def_v) {
    const SummaDron* v = map ? summa_dron_map_get_keyword(map, key) : nullptr;
    return (v && v->type == SummaDronBool) ? v->as.boolean : def_v;
}

static int settings_alloc_node(StudioDockTree* tree) {
    for (int i = 0; i < STUDIO_DOCK_MAX_NODES; ++i) {
        if (tree->nodes[i].kind == STUDIO_DOCK_EMPTY) {
            memset(&tree->nodes[i], 0, sizeof(tree->nodes[i]));
            tree->nodes[i].parent = -1;
            tree->nodes[i].left   = -1;
            tree->nodes[i].right  = -1;
            tree->nodes[i].ratio  = 0.5f;
            return i;
        }
    }
    return -1;
}

static int settings_deserialize_dock_node(StudioDockTree* tree, const SummaDron* node, int parent, int depth) {
    if (!tree || !node || depth > STUDIO_DOCK_MAX_NODES)
        return -1;
    const char*      tag  = nullptr;
    size_t           tlen = 0u;
    const SummaDron* m    = node;
    if (node->type == SummaDronTagged && node->as.tagged.inner) {
        tag  = node->as.tagged.tag;
        tlen = node->as.tagged.tag_len;
        m    = node->as.tagged.inner;
    }
    if (!m || m->type != SummaDronMap)
        return -1;

    bool is_split =
        (tag && tlen == 9u && memcmp(tag, "DockSplit", 9u) == 0) ||
        (summa_dron_map_get_keyword(m, "dir") != nullptr && summa_dron_map_get_keyword(m, "left") != nullptr &&
         summa_dron_map_get_keyword(m, "right") != nullptr);
    bool is_leaf =
        (tag && tlen == 8u && memcmp(tag, "DockLeaf", 8u) == 0) || (summa_dron_map_get_keyword(m, "tabs") != nullptr);

    if (is_leaf && !is_split) {
        const SummaDron* tabs_v = summa_dron_map_get_keyword(m, "tabs");
        if (!tabs_v || tabs_v->type != SummaDronList || tabs_v->as.list.len == 0u)
            return -1;
        int idx = settings_alloc_node(tree);
        if (idx < 0)
            return -1;
        StudioDockNode* lf = &tree->nodes[idx];
        lf->kind           = STUDIO_DOCK_LEAF;
        lf->parent         = parent;
        lf->tab_count      = 0u;
        for (size_t i = 0u; i < tabs_v->as.list.len && lf->tab_count < STUDIO_DOCK_MAX_TABS; ++i) {
            const SummaDron* item = &tabs_v->as.list.items[i];
            if (item->type != SummaDronString || item->as.slice.len == 0u)
                continue;
            char   key[64];
            size_t kn = item->as.slice.len < (sizeof(key) - 1u) ? item->as.slice.len : (sizeof(key) - 1u);
            memcpy(key, item->as.slice.data, kn);
            key[kn] = '\0';
            int ws  = studio_workspace_from_name(key);
            if (ws < 0)
                continue;
            bool dup = false;
            for (size_t j = 0u; j < lf->tab_count; ++j) {
                if (lf->tabs[j] == ws) {
                    dup = true;
                    break;
                }
            }
            if (!dup)
                lf->tabs[lf->tab_count++] = ws;
        }
        if (lf->tab_count == 0u) {
            lf->kind = STUDIO_DOCK_EMPTY;
            return -1;
        }
        int64_t act    = settings_int_or(m, "active", 0);
        lf->active_tab = (act >= 0 && (size_t)act < lf->tab_count) ? (size_t)act : 0u;
        return idx;
    }

    if (is_split) {
        char dir_s[16] = "h";
        settings_copy_str(m, "dir", dir_s, sizeof(dir_s));
        StudioDockNodeKind kind = (dir_s[0] == 'v' || dir_s[0] == 'V') ? STUDIO_DOCK_SPLIT_V : STUDIO_DOCK_SPLIT_H;
        double             r    = settings_float_or(m, "ratio", 0.5);
        if (r < 0.15)
            r = 0.15;
        if (r > 0.85)
            r = 0.85;
        int idx = settings_alloc_node(tree);
        if (idx < 0)
            return -1;
        tree->nodes[idx].kind   = kind;
        tree->nodes[idx].parent = parent;
        tree->nodes[idx].ratio  = (float)r;

        int l  = settings_deserialize_dock_node(tree, summa_dron_map_get_keyword(m, "left"), idx, depth + 1);
        int ri = settings_deserialize_dock_node(tree, summa_dron_map_get_keyword(m, "right"), idx, depth + 1);
        if (l < 0 || ri < 0) {
            tree->nodes[idx].kind = STUDIO_DOCK_EMPTY;
            return -1;
        }
        tree->nodes[idx].left  = l;
        tree->nodes[idx].right = ri;
        return idx;
    }

    return -1;
}

bool studio_settings_deserialize_dron(
    const char* text, StudioUserSettings* out_s, StudioDockTree* out_dock_or_null, char* err_buf, size_t err_cap) {
    if (!text || !out_s)
        return false;
    SummaDronResult parsed = summa_dron_parse_text(text, strlen(text));
    if (!parsed.ok) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "settings parse: %.180s", parsed.error.message);
        summa_dron_free(&parsed.value);
        return false;
    }

    const SummaDron* m = &parsed.value;
    if (m->type == SummaDronTagged && m->as.tagged.inner)
        m = m->as.tagged.inner;
    if (!m || m->type != SummaDronMap) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "expected ^StudioSettings map");
        summa_dron_free(&parsed.value);
        return false;
    }

    StudioUserSettings tmp;
    studio_settings_init_defaults(&tmp);
    int64_t ver = settings_int_or(m, "version", 1);
    tmp.version = (ver > 0) ? (uint32_t)ver : 1u;

    const SummaDron* win_m = summa_dron_map_get_keyword(m, "window");
    if (win_m && win_m->type == SummaDronMap) {
        int64_t w = settings_int_or(win_m, "width", 1440);
        int64_t h = settings_int_or(win_m, "height", 900);
        if (w >= 640 && w <= 7680)
            tmp.window_width = (uint32_t)w;
        if (h >= 400 && h <= 4320)
            tmp.window_height = (uint32_t)h;
    }

    const SummaDron* ui_m = summa_dron_map_get_keyword(m, "ui");
    if (ui_m && ui_m->type == SummaDronMap) {
        tmp.show_perf_hud    = settings_bool_or(ui_m, "show-perf-hud", false);
        tmp.snap_grid        = settings_bool_or(ui_m, "snap-grid", false);
        tmp.auto_save_layout = settings_bool_or(ui_m, "auto-save-layout", true);
        double fs            = settings_float_or(ui_m, "font-size", 14.0);
        if (fs >= 8.0 && fs <= 36.0)
            tmp.font_size = (float)fs;
        settings_copy_str(ui_m, "theme", tmp.theme, sizeof(tmp.theme));
    }

    const SummaDron* rec = summa_dron_map_get_keyword(m, "recent-projects");
    if (rec && rec->type == SummaDronList) {
        for (size_t i = 0u; i < rec->as.list.len && tmp.recent_project_count < STUDIO_SETTINGS_MAX_RECENT; ++i) {
            const SummaDron* item = &rec->as.list.items[i];
            if (item->type == SummaDronString && item->as.slice.len > 0u) {
                size_t n = item->as.slice.len < 511u ? item->as.slice.len : 511u;
                memcpy(tmp.recent_projects[tmp.recent_project_count], item->as.slice.data, n);
                tmp.recent_projects[tmp.recent_project_count][n] = '\0';
                tmp.recent_project_count++;
            }
        }
    }

    if (out_dock_or_null) {
        const SummaDron* dock_m = summa_dron_map_get_keyword(m, "dock");
        if (dock_m && dock_m->type == SummaDronMap) {
            StudioDockTree dt;
            memset(&dt, 0, sizeof(dt));
            dt.root_node        = -1;
            dt.focused_leaf     = -1;
            dt.maximized_leaf   = -1;
            dt.drag_split_node  = -1;
            dt.capture_leaf     = -1;
            dt.drag_src_leaf    = -1;
            dt.drag_ws_id       = -1;
            dt.drop_target_leaf = -1;
            snprintf(dt.current_layout, sizeof(dt.current_layout), "custom");
            settings_copy_str(dock_m, "layout-name", dt.current_layout, sizeof(dt.current_layout));

            const SummaDron* tree_d = summa_dron_map_get_keyword(dock_m, "tree");
            int              root   = settings_deserialize_dock_node(&dt, tree_d, -1, 0);
            if (root >= 0) {
                dt.root_node   = root;
                char f_str[64] = {0};
                char m_str[64] = {0};
                settings_copy_str(dock_m, "focused-ws", f_str, sizeof(f_str));
                settings_copy_str(dock_m, "maximized-ws", m_str, sizeof(m_str));

                int f_ws = studio_workspace_from_name(f_str);
                int f_lf = -1;
                if (f_ws >= 0)
                    studio_dock_find_ws_location(&dt, f_ws, &f_lf, nullptr);
                if (f_lf < 0) {
                    int leaves[STUDIO_DOCK_MAX_NODES];
                    int n = studio_dock_visible_leaves(&dt, leaves, STUDIO_DOCK_MAX_NODES);
                    if (n > 0)
                        f_lf = leaves[0];
                }
                dt.focused_leaf = f_lf;

                int m_ws = studio_workspace_from_name(m_str);
                if (m_ws >= 0) {
                    int m_lf = -1;
                    if (studio_dock_find_ws_location(&dt, m_ws, &m_lf, nullptr))
                        dt.maximized_leaf = m_lf;
                }

                dt.work_area      = out_dock_or_null->work_area;
                dt.layout_dirty   = false;
                *out_dock_or_null = dt;
                if (out_dock_or_null->work_area.w > 1.0f && out_dock_or_null->work_area.h > 1.0f)
                    studio_dock_layout(out_dock_or_null, out_dock_or_null->work_area);
            }
        }
    }

    *out_s = tmp;
    summa_dron_free(&parsed.value);
    return true;
}

bool studio_settings_save_file(
    const StudioUserSettings* s, const StudioDockTree* dock, const char* path_or_null, char* err_buf, size_t err_cap) {
    if (!s)
        return false;
    char resolved[1024];
    if (path_or_null && *path_or_null) {
        snprintf(resolved, sizeof(resolved), "%.1023s", path_or_null);
    } else if (!studio_settings_default_path(resolved, sizeof(resolved))) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "cannot resolve settings path");
        return false;
    }

    const char* slash = strrchr(resolved, '/');
    if (slash && slash > resolved) {
        char   dir[1024];
        size_t dlen = (size_t)(slash - resolved);
        if (dlen < sizeof(dir)) {
            memcpy(dir, resolved, dlen);
            dir[dlen] = '\0';
            if (!studio_mkdir_p(dir)) {
                if (err_buf && err_cap)
                    snprintf(err_buf, err_cap, "cannot create directory %.200s", dir);
                return false;
            }
        }
    }

    char*  txt = nullptr;
    size_t len = 0u;
    if (!studio_settings_serialize_dron(s, dock, &txt, &len)) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "settings serialize failed");
        return false;
    }

    char tmp_path[1040];
    snprintf(tmp_path, sizeof(tmp_path), "%.1020s.tmp", resolved);
    FILE* f = fopen(tmp_path, "wb");
    if (!f) {
        free(txt);
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "cannot open %.200s (%s)", tmp_path, strerror(errno));
        return false;
    }
    size_t wrote    = (len > 0u) ? fwrite(txt, 1u, len, f) : 0u;
    bool   write_ok = (wrote == len);
    bool   close_ok = (fclose(f) == 0);
    free(txt);
    if (!write_ok || !close_ok) {
        remove(tmp_path);
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "failed writing %.200s", tmp_path);
        return false;
    }
    if (rename(tmp_path, resolved) != 0) {
        remove(tmp_path);
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "cannot commit %.200s (%s)", resolved, strerror(errno));
        return false;
    }
    return true;
}

bool studio_settings_load_file(StudioUserSettings* out_s,
                               StudioDockTree*     out_dock_or_null,
                               const char*         path_or_null,
                               char*               err_buf,
                               size_t              err_cap) {
    if (!out_s)
        return false;
    char resolved[1024];
    if (path_or_null && *path_or_null) {
        snprintf(resolved, sizeof(resolved), "%.1023s", path_or_null);
    } else if (!studio_settings_default_path(resolved, sizeof(resolved))) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "cannot resolve settings path");
        return false;
    }

    FILE* f = fopen(resolved, "rb");
    if (!f) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "cannot open %.200s", resolved);
        return false;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return false;
    }
    long sz = ftell(f);
    if (fseek(f, 0, SEEK_SET) != 0 || sz < 0 || sz > 4 * 1024 * 1024) {
        fclose(f);
        return false;
    }
    char* buf = malloc((size_t)sz + 1u);
    if (!buf) {
        fclose(f);
        return false;
    }
    size_t n = (sz > 0) ? fread(buf, 1u, (size_t)sz, f) : 0u;
    fclose(f);
    buf[n]  = '\0';
    bool ok = studio_settings_deserialize_dron(buf, out_s, out_dock_or_null, err_buf, err_cap);
    free(buf);
    return ok;
}
