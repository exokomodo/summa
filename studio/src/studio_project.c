#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <studio/studio_project.h>
#include <summa/dron/dron.h>
#include <sys/stat.h>

bool studio_mkdir_p(const char* path) {
    if (!path || !*path)
        return false;
    char   tmp[1024];
    size_t n = strlen(path);
    if (n >= sizeof(tmp))
        return false;
    memcpy(tmp, path, n + 1u);
    while (n > 1u && tmp[n - 1u] == '/')
        tmp[--n] = '\0';

    for (char* p = tmp + 1; *p; ++p) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(tmp, 0755) != 0 && errno != EEXIST)
                return false;
            *p = '/';
        }
    }
    if (mkdir(tmp, 0755) != 0 && errno != EEXIST)
        return false;
    return true;
}

static bool studio_file_exists(const char* path) {
    struct stat st = {0};
    return path && stat(path, &st) == 0;
}

void studio_project_init(StudioProject* proj, const char* name, const char* root_dir) {
    if (!proj)
        return;
    memset(proj, 0, sizeof(*proj));
    snprintf(proj->name, sizeof(proj->name), "%.127s", (name && *name) ? name : "SummaApp");
    snprintf(proj->root_dir, sizeof(proj->root_dir), "%.511s", (root_dir && *root_dir) ? root_dir : ".");
    snprintf(proj->entry_script, sizeof(proj->entry_script), "main.scm");
    snprintf(proj->scene_file, sizeof(proj->scene_file), "scene.dron");
    snprintf(proj->default_layout, sizeof(proj->default_layout), "starter");
}

void studio_project_free(StudioProject* proj) {
    if (!proj)
        return;
    memset(proj, 0, sizeof(*proj));
}

bool studio_project_register_asset(
    StudioProject* proj, const char* kind, const char* name, const char* rel_path, uint64_t version) {
    if (!proj || !kind || !name || !rel_path)
        return false;
    for (size_t i = 0; i < proj->asset_count; ++i) {
        StudioProjectAsset* a = &proj->assets[i];
        if (strcmp(a->kind, kind) == 0 && strcmp(a->name, name) == 0) {
            snprintf(a->path, sizeof(a->path), "%.255s", rel_path);
            a->version = version > a->version ? version : (a->version + 1u);
            a->active  = true;
            return true;
        }
    }
    if (proj->asset_count >= STUDIO_PROJECT_MAX_ASSETS)
        return false;
    StudioProjectAsset* a = &proj->assets[proj->asset_count++];
    memset(a, 0, sizeof(*a));
    a->active  = true;
    a->version = version ? version : 1u;
    snprintf(a->kind, sizeof(a->kind), "%.31s", kind);
    snprintf(a->name, sizeof(a->name), "%.127s", name);
    snprintf(a->path, sizeof(a->path), "%.255s", rel_path);
    return true;
}

static bool studio_write_file_if_missing(const char* path, const char* content) {
    if (studio_file_exists(path))
        return true;
    FILE* f = fopen(path, "wb");
    if (!f)
        return false;
    size_t len = strlen(content);
    bool   ok  = fwrite(content, 1u, len, f) == len;
    fclose(f);
    return ok;
}

bool studio_project_scaffold_dir(StudioProject* proj, const char* dir_path, char* err_buf, size_t err_cap) {
    if (!proj || !dir_path || !*dir_path) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "invalid project directory");
        return false;
    }
    char assets_dir[1024];
    snprintf(assets_dir, sizeof(assets_dir), "%.900s/assets", dir_path);
    if (!studio_mkdir_p(dir_path) || !studio_mkdir_p(assets_dir)) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "failed creating directory %.200s", dir_path);
        return false;
    }
    snprintf(proj->root_dir, sizeof(proj->root_dir), "%.511s", dir_path);

    char manifest_path[1024];
    snprintf(manifest_path, sizeof(manifest_path), "%.900s/project.dron", dir_path);
    if (!studio_project_save(proj, manifest_path, err_buf, err_cap))
        return false;

    char main_path[1024];
    snprintf(main_path, sizeof(main_path), "%.750s/%.250s", dir_path, proj->entry_script);
    char default_scm[1024];
    snprintf(default_scm,
             sizeof(default_scm),
             "; Summa Studio application & game cartridge (%s)\n"
             "(define t 0.0)\n"
             "(define (km-init) (km/seed 1))\n"
             "(define (km-update dt) (set! t (+ t dt)))\n"
             "(define (km-draw)\n"
             "  (km/clear 18 22 30 255)\n"
             "  (km/rect 40.0 40.0 320.0 88.0 34 44 62 255)\n"
             "  (km/text \"%s\" 56.0 58.0 2.0 235 242 255 255)\n"
             "  (km/text \"Komodo Unified App & Game Engine\" 56.0 92.0 1.4 130 190 255 255))\n",
             proj->name,
             proj->name);
    studio_write_file_if_missing(main_path, default_scm);

    char scene_path[1024];
    snprintf(scene_path, sizeof(scene_path), "%.750s/%.250s", dir_path, proj->scene_file);
    studio_write_file_if_missing(scene_path, "^StudioScene {:version 1 :entities ()}\n");
    return true;
}

bool studio_project_serialize_dron(const StudioProject* proj, char** out_text, size_t* out_len) {
    if (!proj || !out_text)
        return false;
    SummaDron root = summa_dron_make_map();
    summa_dron_map_set(&root, summa_dron_make_keyword("version"), summa_dron_make_int(1));
    summa_dron_map_set(&root, summa_dron_make_keyword("name"), summa_dron_make_string(proj->name));
    summa_dron_map_set(&root, summa_dron_make_keyword("root-dir"), summa_dron_make_string(proj->root_dir));
    summa_dron_map_set(&root, summa_dron_make_keyword("entry-script"), summa_dron_make_string(proj->entry_script));
    summa_dron_map_set(&root, summa_dron_make_keyword("scene-file"), summa_dron_make_string(proj->scene_file));
    summa_dron_map_set(&root, summa_dron_make_keyword("layout"), summa_dron_make_string(proj->default_layout));

    SummaDron assets = summa_dron_make_list();
    for (size_t i = 0; i < proj->asset_count; ++i) {
        const StudioProjectAsset* a = &proj->assets[i];
        if (!a->active)
            continue;
        SummaDron m = summa_dron_make_map();
        summa_dron_map_set(&m, summa_dron_make_keyword("kind"), summa_dron_make_string(a->kind));
        summa_dron_map_set(&m, summa_dron_make_keyword("name"), summa_dron_make_string(a->name));
        summa_dron_map_set(&m, summa_dron_make_keyword("path"), summa_dron_make_string(a->path));
        summa_dron_map_set(&m, summa_dron_make_keyword("version"), summa_dron_make_int((int64_t)a->version));
        summa_dron_list_push(&assets, m);
    }
    summa_dron_map_set(&root, summa_dron_make_keyword("assets"), assets);

    SummaDron            tagged = summa_dron_make_tagged("StudioProject", root);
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

static void dron_copy_str(const SummaDron* map, const char* key, char* dst, size_t cap) {
    const SummaDron* v = summa_dron_map_get_keyword(map, key);
    if (v && v->type == SummaDronString && v->as.slice.len > 0u) {
        size_t n = v->as.slice.len < (cap - 1u) ? v->as.slice.len : (cap - 1u);
        memcpy(dst, v->as.slice.data, n);
        dst[n] = '\0';
    }
}

bool studio_project_deserialize_dron(StudioProject* proj, const char* text, char* err_buf, size_t err_cap) {
    if (!proj || !text)
        return false;
    SummaDronResult parsed = summa_dron_parse_text(text, strlen(text));
    if (!parsed.ok) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "project parse: %.180s", parsed.error.message);
        summa_dron_free(&parsed.value);
        return false;
    }
    const SummaDron* m = &parsed.value;
    if (m->type == SummaDronTagged && m->as.tagged.inner)
        m = m->as.tagged.inner;
    if (m->type != SummaDronMap) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "expected ^StudioProject map");
        summa_dron_free(&parsed.value);
        return false;
    }

    studio_project_init(proj, "SummaApp", ".");
    dron_copy_str(m, "name", proj->name, sizeof(proj->name));
    dron_copy_str(m, "root-dir", proj->root_dir, sizeof(proj->root_dir));
    dron_copy_str(m, "entry-script", proj->entry_script, sizeof(proj->entry_script));
    dron_copy_str(m, "scene-file", proj->scene_file, sizeof(proj->scene_file));
    dron_copy_str(m, "layout", proj->default_layout, sizeof(proj->default_layout));

    const SummaDron* assets = summa_dron_map_get_keyword(m, "assets");
    if (assets && assets->type == SummaDronList) {
        for (size_t i = 0; i < assets->as.list.len; ++i) {
            const SummaDron* am = &assets->as.list.items[i];
            if (am->type != SummaDronMap)
                continue;
            char kind[32]  = {0};
            char name[128] = {0};
            char path[256] = {0};
            dron_copy_str(am, "kind", kind, sizeof(kind));
            dron_copy_str(am, "name", name, sizeof(name));
            dron_copy_str(am, "path", path, sizeof(path));
            const SummaDron* vv = summa_dron_map_get_keyword(am, "version");
            uint64_t ver = (vv && vv->type == SummaDronInt && vv->as.integer > 0) ? (uint64_t)vv->as.integer : 1u;
            studio_project_register_asset(proj, kind, name, path, ver);
        }
    }

    summa_dron_free(&parsed.value);
    return true;
}

bool studio_project_save(const StudioProject* proj, const char* path_or_null, char* err_buf, size_t err_cap) {
    if (!proj)
        return false;
    char path[1024];
    if (path_or_null && *path_or_null) {
        snprintf(path, sizeof(path), "%.1023s", path_or_null);
    } else {
        snprintf(path, sizeof(path), "%.900s/project.dron", proj->root_dir);
    }
    char*  txt = nullptr;
    size_t len = 0u;
    if (!studio_project_serialize_dron(proj, &txt, &len)) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "failed serializing project");
        return false;
    }
    FILE* f = fopen(path, "wb");
    if (!f) {
        free(txt);
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "cannot write %.200s", path);
        return false;
    }
    bool ok = fwrite(txt, 1u, len, f) == len;
    fclose(f);
    free(txt);
    return ok;
}

bool studio_project_load(StudioProject* proj, const char* dir_or_file_path, char* err_buf, size_t err_cap) {
    if (!proj || !dir_or_file_path || !*dir_or_file_path)
        return false;

    char        path[1024];
    struct stat st = {0};
    if (stat(dir_or_file_path, &st) == 0 && S_ISDIR(st.st_mode)) {
        snprintf(path, sizeof(path), "%.900s/project.dron", dir_or_file_path);
    } else {
        snprintf(path, sizeof(path), "%.1023s", dir_or_file_path);
    }

    FILE* f = fopen(path, "rb");
    if (!f) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "cannot open %.200s", path);
        return false;
    }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz < 0) {
        fclose(f);
        return false;
    }
    char* buf = malloc((size_t)sz + 1u);
    if (!buf) {
        fclose(f);
        return false;
    }
    size_t n = fread(buf, 1u, (size_t)sz, f);
    fclose(f);
    buf[n]  = '\0';
    bool ok = studio_project_deserialize_dron(proj, buf, err_buf, err_cap);
    free(buf);
    if (ok && stat(dir_or_file_path, &st) == 0 && S_ISDIR(st.st_mode)) {
        snprintf(proj->root_dir, sizeof(proj->root_dir), "%.511s", dir_or_file_path);
    }
    return ok;
}
