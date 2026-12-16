#include <komodo/km_bundle.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <studio/studio_app.h>
#include <studio/studio_export.h>

static bool studio_write_bytes(const char* path, const void* data, size_t len, char* err_buf, size_t err_cap) {
    FILE* f = fopen(path, "wb");
    if (!f) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "cannot write %.200s", path);
        return false;
    }
    bool ok = (len == 0u || fwrite(data, 1u, len, f) == len);
    fclose(f);
    return ok;
}

static char* studio_obtain_main_scm(const StudioApp* app, size_t* out_len) {
    char* live = studio_app_copy_live_script(app);
    if (live && strstr(live, "km-draw") != nullptr) {
        if (out_len)
            *out_len = strlen(live);
        return live;
    }
    free(live);

    const StudioSceneState* sc =
        (app->workspaces[STUDIO_WS_SCENE].kernel.state) ? app->workspaces[STUDIO_WS_SCENE].kernel.state : nullptr;
    char* gen = studio_scene_generate_script(sc, app->project.name);
    if (gen && out_len)
        *out_len = strlen(gen);
    return gen;
}

static void studio_gather_workspace_assets(const StudioApp* app, StudioProject* manifest) {
    for (int i = 0; i < STUDIO_WS_COUNT; ++i) {
        const KmAppKernel* k = &app->workspaces[i].kernel;
        if (!k->vt || !k->state || i == STUDIO_WS_SCENE)
            continue;
        if (!k->vt->extension || strcmp(k->vt->extension, ".scm") == 0)
            continue;
        char rel[256];
        snprintf(rel, sizeof(rel), "assets/%.32s%.64s", k->vt->name, k->vt->extension);
        studio_project_register_asset(manifest, k->vt->name, k->vt->name, rel, 1u);
    }
}

bool studio_export_cartridge_dir(StudioApp* app, const char* dst_dir, char* err_buf, size_t err_cap) {
    if (!app || !dst_dir || !*dst_dir) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "invalid export directory");
        return false;
    }

    char assets_dir[1024];
    snprintf(assets_dir, sizeof(assets_dir), "%.900s/assets", dst_dir);
    if (!studio_mkdir_p(dst_dir) || !studio_mkdir_p(assets_dir)) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "cannot create %.200s", dst_dir);
        return false;
    }

    StudioProject manifest = app->project;
    studio_gather_workspace_assets(app, &manifest);

    char*  proj_txt = nullptr;
    size_t proj_len = 0u;
    if (!studio_project_serialize_dron(&manifest, &proj_txt, &proj_len)) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "failed serializing project.dron");
        return false;
    }
    char path[1024];
    snprintf(path, sizeof(path), "%.900s/project.dron", dst_dir);
    bool ok = studio_write_bytes(path, proj_txt, proj_len, err_buf, err_cap);
    free(proj_txt);
    if (!ok)
        return false;

    for (int i = 0; i < STUDIO_WS_COUNT; ++i) {
        const KmAppKernel* k = &app->workspaces[i].kernel;
        if (!k->vt || !k->state || !k->vt->serialize_dron)
            continue;
        char*  dtxt = nullptr;
        size_t dlen = 0u;
        if (!k->vt->serialize_dron(k->state, &dtxt, &dlen) || !dtxt)
            continue;
        if (i == STUDIO_WS_SCENE) {
            snprintf(path, sizeof(path), "%.900s/scene.dron", dst_dir);
        } else {
            snprintf(path,
                     sizeof(path),
                     "%.800s/assets/%.32s%.64s",
                     dst_dir,
                     k->vt->name,
                     k->vt->extension ? k->vt->extension : ".dron");
        }
        ok = studio_write_bytes(path, dtxt, dlen, err_buf, err_cap);
        free(dtxt);
        if (!ok)
            return false;
    }

    size_t scm_len = 0u;
    char*  scm_txt = studio_obtain_main_scm(app, &scm_len);
    if (!scm_txt)
        return false;
    snprintf(path, sizeof(path), "%.900s/main.scm", dst_dir);
    ok = studio_write_bytes(path, scm_txt, scm_len, err_buf, err_cap);
    free(scm_txt);
    return ok;
}

bool studio_export_zip_bundle(StudioApp* app, const char* zip_path, char* err_buf, size_t err_cap) {
    if (!app || !zip_path || !*zip_path) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "invalid zip path");
        return false;
    }

    KmZipWriter zw = {0};
    if (!km_zip_writer_open(&zw, zip_path)) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "cannot create %.200s", zip_path);
        return false;
    }

    StudioProject manifest = app->project;
    studio_gather_workspace_assets(app, &manifest);

    char*  proj_txt = nullptr;
    size_t proj_len = 0u;
    bool   ok       = studio_project_serialize_dron(&manifest, &proj_txt, &proj_len);
    if (ok)
        ok = km_zip_writer_add_memory(&zw, "project.dron", proj_txt, proj_len);
    free(proj_txt);

    for (int i = 0; ok && i < STUDIO_WS_COUNT; ++i) {
        const KmAppKernel* k = &app->workspaces[i].kernel;
        if (!k->vt || !k->state || !k->vt->serialize_dron)
            continue;
        char*  dtxt = nullptr;
        size_t dlen = 0u;
        if (!k->vt->serialize_dron(k->state, &dtxt, &dlen) || !dtxt)
            continue;
        char ename[256];
        if (i == STUDIO_WS_SCENE) {
            snprintf(ename, sizeof(ename), "scene.dron");
        } else {
            snprintf(
                ename, sizeof(ename), "assets/%.32s%.64s", k->vt->name, k->vt->extension ? k->vt->extension : ".dron");
        }
        ok = km_zip_writer_add_memory(&zw, ename, dtxt, dlen);
        free(dtxt);
    }

    if (ok) {
        size_t scm_len = 0u;
        char*  scm_txt = studio_obtain_main_scm(app, &scm_len);
        if (scm_txt) {
            ok = km_zip_writer_add_memory(&zw, "main.scm", scm_txt, scm_len);
            free(scm_txt);
        } else {
            ok = false;
        }
    }

    bool closed = km_zip_writer_close(&zw);
    if ((!ok || !closed) && err_buf && err_cap) {
        snprintf(err_buf, err_cap, "zip bundle write failed");
    }
    return ok && closed;
}
