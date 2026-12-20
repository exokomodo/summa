#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <bred/bred_bible.h>
#include <bred/bred_bible.h> /* verify include guard */
#include <bred/bred_editor.h>
#include <komodo/km_engine.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/http/http.h>
#include <summa/zip/zip.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* ── Scoped Helpers ─────────────────────────────────────────────────────────── */

typedef struct {
    KmEngine   eng;
    BredEditor ed;
    bool       eng_ok;
    bool       ed_ok;
} BibleTestEnv;

static BibleTestEnv* bible_env_create(void) {
    BibleTestEnv* env = calloc(1u, sizeof(BibleTestEnv));
    if (!env)
        return nullptr;
    env->eng_ok = km_engine_init(&env->eng, 1280u, 800u, 1u);
    if (!env->eng_ok)
        return env;
    BredInitOptions opts = {.no_init = true};
    env->ed_ok           = bred_editor_init_with_options(&env->ed, &env->eng, &opts);
    return env;
}

static void bible_env_destroy(BibleTestEnv* env) {
    if (!env)
        return;
    if (env->ed_ok)
        bred_editor_free(&env->ed);
    if (env->eng_ok)
        km_engine_free(&env->eng);
    free(env);
}

typedef BibleTestEnv* BibleTestEnvPtr;
#define SCOPED_ENV(var) SUMMA_TEST_SCOPED_VALUE(BibleTestEnvPtr, var, bible_env_create(), bible_env_destroy)

typedef char* OwnedStr;

static void rm_rf_dir(const char* path) {
    if (!path || !path[0])
        return;
    char cmd[640];
    snprintf(cmd, sizeof(cmd), "rm -rf \"%s\"", path);
    if (system(cmd) != 0) {
        /* best-effort test temp cleanup */
    }
}

static char* make_temp_dir(const char* prefix) {
    const char* base = getenv("TEST_TMPDIR");
    if (!base || !base[0])
        base = "/tmp";
    size_t cap = strlen(base) + strlen(prefix) + 32u;
    char*  dir = malloc(cap);
    if (!dir)
        return nullptr;
    snprintf(dir, cap, "%s/%s_XXXXXX", base, prefix);
    if (!mkdtemp(dir)) {
        free(dir);
        return nullptr;
    }
    return dir;
}

static void free_temp_dir(OwnedStr dir) {
    if (dir) {
        rm_rf_dir(dir);
        free(dir);
    }
}

#define SCOPED_TMPDIR(var, prefix) SUMMA_TEST_SCOPED_VALUE(OwnedStr, var, make_temp_dir(prefix), free_temp_dir)

static void destroy_draw_list(KmDrawList dl) {
    km_draw_free(&dl);
}

#define SCOPED_DRAW_LIST(var)   \
    KmDrawList var##_box = {0}; \
    km_draw_init(&var##_box);   \
    SUMMA_TEST_SCOPED_VALUE(KmDrawList, var, var##_box, destroy_draw_list)

static void write_file(const char* path, const void* data, size_t len) {
    FILE* fp = fopen(path, "wb");
    SUMMA_TEST_ASSERT(fp != nullptr);
    if (fp) {
        if (len > 0u)
            SUMMA_TEST_ASSERT_EQ(len, fwrite(data, 1u, len, fp));
        fclose(fp);
    }
}

static void send_key(BibleTestEnv* env, int key, uint32_t mods) {
    km_engine_inject_key(&env->eng, key, true);
    env->eng.input.mods = mods;
    km_engine_begin_step(&env->eng, 0.016f);
    bred_editor_update(&env->ed, &env->eng.input);
    km_engine_end_step(&env->eng, false);
    km_engine_inject_key(&env->eng, key, false);
    env->eng.input.mods = 0u;
}

static void send_char_key(BibleTestEnv* env, char ch) {
    char s[2] = {ch, '\0'};
    km_engine_inject_text(&env->eng, s);
    km_engine_begin_step(&env->eng, 0.016f);
    bred_editor_update(&env->ed, &env->eng.input);
    km_engine_end_step(&env->eng, false);
}

static void click_point(BibleTestEnv* env, float x, float y) {
    KmInputState in                 = {0};
    in.mouse_x                      = x;
    in.mouse_y                      = y;
    in.mouse_pressed[KM_MOUSE_LEFT] = true;
    in.mouse_down[KM_MOUSE_LEFT]    = true;
    bred_editor_update(&env->ed, &in);
}

static void sleep_ms(int ms) {
    struct timespec ts = {.tv_sec = ms / 1000, .tv_nsec = (long)(ms % 1000) * 1000000L};
    nanosleep(&ts, nullptr);
}

/* ── Sample USFM Zip Fixtures ───────────────────────────────────────────────── */

typedef struct {
    uint8_t* data;
    size_t   len;
} ZipBlob;

static void free_zip_blob(ZipBlob z) {
    free(z.data);
}

static bool
add_stub_chapters(SummaZipWriter* w, const char* entry, const char* code, uint16_t max_ch, const char* prefix) {
    char buf[8192];
    int  pos = snprintf(buf, sizeof(buf), "\\id %s - %s\n\\h %s\n", code, prefix, code);
    for (uint16_t c = 1u; c <= max_ch && pos + 64 < (int)sizeof(buf); ++c) {
        pos += snprintf(buf + pos,
                        sizeof(buf) - (size_t)pos,
                        "\\c %u\n\\p\n\\v 1 %s %s %u:1 opening.\n\\v 2 %s %s %u:2 second.\n",
                        (unsigned)c,
                        prefix,
                        code,
                        (unsigned)c,
                        prefix,
                        code,
                        (unsigned)c);
    }
    return summa_zip_writer_add_memory(w, entry, buf, (size_t)pos, 6) == SUMMA_ZIP_OK;
}

static bool add_gen_with_many_verses(SummaZipWriter* w, const char* entry, const char* hdr, const char* prefix) {
    char buf[8192];
    int  pos = snprintf(buf, sizeof(buf), "%s", hdr);
    for (int v = 4; v <= 32 && pos + 96 < (int)sizeof(buf); ++v) {
        pos += snprintf(
            buf + pos, sizeof(buf) - (size_t)pos, "\\p\n\\v %d %s Genesis chapter one verse %d.\n", v, prefix, v);
    }
    pos += snprintf(
        buf + pos, sizeof(buf) - (size_t)pos, "\\c 2\n\\p\n\\v 1 Thus the heavens and the earth were finished.\n");
    return summa_zip_writer_add_memory(w, entry, buf, (size_t)pos, 6) == SUMMA_ZIP_OK;
}

static ZipBlob build_fixture_zip(const char* kind) {
    ZipBlob        out = {0};
    SummaZipWriter w   = {0};
    if (summa_zip_writer_open_memory(&w) != SUMMA_ZIP_OK)
        return out;

    if (strcmp(kind, "bsb") == 0) {
        const char* gen_hdr =
            "\\id GEN - Berean Study Bible\n\\h Genesis\n\\c 1\n\\s1 The Creation\n\\p\n"
            "\\v 1 \\w In|strong=\"H8064\"\\w* the beginning God created the heavens and the earth.\n"
            "\\v 2 Now the earth was formless and void\\f + \\fr 1:2 \\ft Or, empty\\f*.\n"
            "\\v 3 And God said, \\wj \"Let there be light,\"\\wj* and there was light.\n";
        const char* jhn = "\\id JHN - Berean Study Bible\n\\h John\n\\c 3\n\\p\n"
                          "\\v 16 \\wj For God so loved the world that He gave His one and only Son.\\wj*\n";
        add_gen_with_many_verses(&w, "02-GENengbsb.usfm", gen_hdr, "BSB");
        summa_zip_writer_add_memory(&w, "73-JHNengbsb.usfm", jhn, strlen(jhn), 6);
        add_stub_chapters(&w, "16-NEHengbsb.usfm", "NEH", 13u, "BSB");
        add_stub_chapters(&w, "20-PSAengbsb.usfm", "PSA", 150u, "BSB");
    } else if (strcmp(kind, "kjv") == 0) {
        const char* gen_hdr = "\\id GEN Genesis\n\\h Genesis\n\\c 1\n\\p\n"
                              "\\v 1 In the beginning God created the heaven and the earth.\n"
                              "\\v 2 And the earth was without form, and void.\n"
                              "\\v 3 And God said, Let there be light: and there was light.\n";
        const char* jhn     = "\\id JHN John\n\\h John\n\\c 3\n\\p\n"
                              "\\v 16 For God so loved the world, that he gave his only begotten Son.\n";
        add_gen_with_many_verses(&w, "02-GENeng-kjv2006.usfm", gen_hdr, "KJV");
        summa_zip_writer_add_memory(&w, "73-JHNeng-kjv2006.usfm", jhn, strlen(jhn), 6);
        add_stub_chapters(&w, "16-NEHeng-kjv2006.usfm", "NEH", 13u, "KJV");
        add_stub_chapters(&w, "20-PSAeng-kjv2006.usfm", "PSA", 150u, "KJV");
    } else if (strcmp(kind, "brenton") == 0) {
        const char* gen_hdr = "\\id GEN - Brenton English Septuagint\n\\h Genesis\n\\c 1\n\\p\n"
                              "\\v 1 \\sc In\\sc* the beginning God made the heaven and the earth.\n"
                              "\\v 2 But the earth was unsightly and unfurnished.\n"
                              "\\v 3 And God said, Let there be light, and there was light.\n";
        add_gen_with_many_verses(&w, "02-GENeng-Brenton.usfm", gen_hdr, "LXX");
        add_stub_chapters(&w, "16-EZReng-Brenton.usfm", "EZR", 23u, "LXX");
        add_stub_chapters(&w, "20-PSAeng-Brenton.usfm", "PSA", 151u, "LXX");
    }

    (void)summa_zip_writer_finish_memory(&w, &out.data, &out.len);
    summa_zip_writer_close(&w);
    return out;
}

typedef struct {
    ZipBlob bsb;
} MockHttpCtx;

static void mock_http_handler(
    const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t worker_id, void* worker_tls, void* userdata) {
    (void)worker_id;
    (void)worker_tls;
    const MockHttpCtx* ctx = userdata;
    if (req->path && strcmp(req->path, "/bsb.zip") == 0) {
        resp->status = 200;
        summa_http_response_set_header(resp, "Content-Type", "application/zip");
        summa_http_response_set_body(resp, (const char*)ctx->bsb.data, ctx->bsb.len);
    } else {
        resp->status = 404;
        summa_http_response_set_body_cstr(resp, "not found");
    }
}

typedef SummaHttpServer* HttpServerPtr;

static void free_http_server(HttpServerPtr s) {
    if (s) {
        summa_http_server_stop(s);
        summa_http_server_destroy(s);
    }
}

/* ── Tests ──────────────────────────────────────────────────────────────────── */

static void test_bible_prompt_before_download_and_async_http_zip_cache(void) {
    SCOPED_TMPDIR(data_dir, "bred_bible_dl") {
        SUMMA_TEST_SCOPED_VALUE(ZipBlob, bsb_zip, build_fixture_zip("bsb"), free_zip_blob) {
            SUMMA_TEST_ASSERT(bsb_zip.data != nullptr && bsb_zip.len > 0u);

            MockHttpCtx           ctx = {.bsb = bsb_zip};
            SummaHttpServerConfig cfg = summa_http_server_config_default();
            cfg.host                  = "127.0.0.1";
            cfg.port                  = 0u;
            cfg.thread_count          = 2u;
            cfg.handler               = mock_http_handler;
            cfg.handler_userdata      = &ctx;
            SUMMA_TEST_SCOPED_VALUE(HttpServerPtr, srv, summa_http_server_create(&cfg), free_http_server) {
                SUMMA_TEST_ASSERT(srv != nullptr);
                SUMMA_TEST_ASSERT(summa_http_server_start(srv));
                char url[128];
                snprintf(url, sizeof(url), "http://127.0.0.1:%u/bsb.zip", (unsigned)summa_http_server_port(srv));

                SCOPED_ENV(env) {
                    SUMMA_TEST_ASSERT(env != nullptr && env->eng_ok && env->ed_ok);
                    bred_bible_set_data_dir(&env->ed, data_dir);
                    bred_bible_set_catalog_url_override(&env->ed, "bsb", url);

                    /* Must prompt — never download silently */
                    SUMMA_TEST_ASSERT(bred_bible_open(&env->ed, "bsb"));
                    SUMMA_TEST_ASSERT_EQ((int)BRED_MINI_BIBLE_CONFIRM_DOWNLOAD, (int)env->ed.mini_mode);
                    SUMMA_TEST_ASSERT(!bred_bible_is_installed(&env->ed, "bsb"));

                    /* Answering 'n' cancels cleanly */
                    send_char_key(env, 'n');
                    SUMMA_TEST_ASSERT_EQ((int)BRED_MINI_NONE, (int)env->ed.mini_mode);
                    SUMMA_TEST_ASSERT(!bred_bible_is_installed(&env->ed, "bsb"));

                    /* Re-prompt and answer 'y' -> async download + zip extract + manifest */
                    SUMMA_TEST_ASSERT(bred_bible_open(&env->ed, "bsb"));
                    SUMMA_TEST_ASSERT_EQ((int)BRED_MINI_BIBLE_CONFIRM_DOWNLOAD, (int)env->ed.mini_mode);
                    send_char_key(env, 'y');

                    bool installed = false;
                    for (int i = 0; i < 400; ++i) {
                        bred_editor_tick(&env->ed);
                        if (!bred_bible_is_downloading(&env->ed) && bred_bible_is_installed(&env->ed, "bsb")) {
                            installed = true;
                            break;
                        }
                        sleep_ms(10);
                    }
                    SUMMA_TEST_ASSERT(installed);

                    /* Verify manifest.json contains 64-hex SHA-256 */
                    char mpath[600];
                    snprintf(mpath, sizeof(mpath), "%s/bsb/manifest.json", data_dir);
                    FILE* fp = fopen(mpath, "rb");
                    SUMMA_TEST_ASSERT(fp != nullptr);
                    if (fp) {
                        char   mtxt[4096] = {0};
                        size_t mn         = fread(mtxt, 1u, sizeof(mtxt) - 1u, fp);
                        fclose(fp);
                        SUMMA_TEST_ASSERT(mn > 0u);
                        SUMMA_TEST_ASSERT(strstr(mtxt, "\"zip_sha256\"") != nullptr);
                    }

                    /* Buffer opened automatically on Genesis 1 */
                    BredBibleView* v = bred_bible_active_view(&env->ed);
                    SUMMA_TEST_ASSERT(v != nullptr);
                    SUMMA_TEST_ASSERT_EQ_STR("GEN", v->book_code);
                    SUMMA_TEST_ASSERT_EQ(1u, v->chapter);
                }
            }

            /* Server is now stopped — verify offline cache load works with zero network */
            SCOPED_ENV(env2) {
                SUMMA_TEST_ASSERT(env2 != nullptr && env2->eng_ok && env2->ed_ok);
                bred_bible_set_data_dir(&env2->ed, data_dir);
                SUMMA_TEST_ASSERT(bred_bible_is_installed(&env2->ed, "bsb"));
                SUMMA_TEST_ASSERT(bred_bible_open(&env2->ed, "bsb"));
                SUMMA_TEST_ASSERT_EQ((int)BRED_MINI_NONE, (int)env2->ed.mini_mode);
                BredBibleView* v = bred_bible_active_view(&env2->ed);
                SUMMA_TEST_ASSERT(v != nullptr);
                SUMMA_TEST_ASSERT_EQ_STR("bsb", v->translation_id);
                SUMMA_TEST_ASSERT_EQ_STR("GEN", v->book_code);
            }
        }
    }
}

static void test_bible_local_dir_zip_and_vpl_loading(void) {
    SCOPED_TMPDIR(tmp, "bred_bible_local") {
        char usfm_dir[600];
        char zip_path[600];
        char vpl_path[600];
        char gen_path[640];
        snprintf(usfm_dir, sizeof(usfm_dir), "%s/dir_src", tmp);
        snprintf(zip_path, sizeof(zip_path), "%s/kjv.zip", tmp);
        snprintf(vpl_path, sizeof(vpl_path), "%s/custom.txt", tmp);
        snprintf(gen_path, sizeof(gen_path), "%s/02-GEN.usfm", usfm_dir);
        SUMMA_TEST_ASSERT(mkdir(usfm_dir, 0755) == 0);

        const char* gen_usfm = "\\id GEN\n\\h Genesis\n\\c 1\n\\p\n\\v 1 Local dir Genesis verse.\n";
        write_file(gen_path, gen_usfm, strlen(gen_usfm));

        const char* vpl_txt = "Ge 1:1 VPL beginning.\nPsa 23:1 VPL shepherd.\n";
        write_file(vpl_path, vpl_txt, strlen(vpl_txt));

        SUMMA_TEST_SCOPED_VALUE(ZipBlob, kjv_zip, build_fixture_zip("kjv"), free_zip_blob) {
            write_file(zip_path, kjv_zip.data, kjv_zip.len);
            SCOPED_ENV(env) {
                SUMMA_TEST_ASSERT(env != nullptr && env->eng_ok && env->ed_ok);
                SUMMA_TEST_ASSERT(bred_bible_load_local(&env->ed, "ldir", usfm_dir, "Local Dir"));
                SUMMA_TEST_ASSERT_EQ_STR("ldir", bred_bible_active_view(&env->ed)->translation_id);

                SUMMA_TEST_ASSERT(bred_bible_load_local(&env->ed, "lzip", zip_path, "Local Zip"));
                SUMMA_TEST_ASSERT_EQ_STR("lzip", bred_bible_active_view(&env->ed)->translation_id);

                SUMMA_TEST_ASSERT(bred_bible_load_local(&env->ed, "lvpl", vpl_path, "Local VPL"));
                SUMMA_TEST_ASSERT_EQ_STR("lvpl", bred_bible_active_view(&env->ed)->translation_id);
                SUMMA_TEST_ASSERT(bred_bible_goto(&env->ed, "Psalm 23:1"));
                SUMMA_TEST_ASSERT_EQ_STR("PSA", bred_bible_active_view(&env->ed)->book_code);
                SUMMA_TEST_ASSERT_EQ(23u, bred_bible_active_view(&env->ed)->chapter);
            }
        }
    }
}

static void test_bible_parallel_panes_link_groups_and_versification(void) {
    SCOPED_TMPDIR(tmp, "bred_bible_par") {
        char bsb_zip_p[600], kjv_zip_p[600], lxx_zip_p[600];
        snprintf(bsb_zip_p, sizeof(bsb_zip_p), "%s/bsb.zip", tmp);
        snprintf(kjv_zip_p, sizeof(kjv_zip_p), "%s/kjv.zip", tmp);
        snprintf(lxx_zip_p, sizeof(lxx_zip_p), "%s/brenton.zip", tmp);

        SUMMA_TEST_SCOPED_VALUE(ZipBlob, zbsb, build_fixture_zip("bsb"), free_zip_blob)
        SUMMA_TEST_SCOPED_VALUE(ZipBlob, zkjv, build_fixture_zip("kjv"), free_zip_blob)
        SUMMA_TEST_SCOPED_VALUE(ZipBlob, zlxx, build_fixture_zip("brenton"), free_zip_blob) {
            write_file(bsb_zip_p, zbsb.data, zbsb.len);
            write_file(kjv_zip_p, zkjv.data, zkjv.len);
            write_file(lxx_zip_p, zlxx.data, zlxx.len);

            SCOPED_ENV(env) {
                SUMMA_TEST_ASSERT(env != nullptr && env->eng_ok && env->ed_ok);
                SUMMA_TEST_ASSERT(bred_bible_load_local(&env->ed, "bsb", bsb_zip_p, "BSB"));
                SUMMA_TEST_ASSERT(bred_bible_load_local(&env->ed, "kjv", kjv_zip_p, "KJV"));
                SUMMA_TEST_ASSERT(bred_bible_load_local(&env->ed, "brenton", lxx_zip_p, "Brenton LXX"));
                SUMMA_TEST_ASSERT_EQ(3u, env->ed.bible->view_count);

                BredBibleView* v_bsb = &env->ed.bible->views[0];
                BredBibleView* v_kjv = &env->ed.bible->views[1];
                BredBibleView* v_lxx = &env->ed.bible->views[2];

                /* Active pane is brenton; switch to bsb pane and jump */
                env->ed.active_pane = 0u;
                bred_editor_load_pane_cursor(&env->ed);

                /* Psalm 23:1 -> BSB/KJV PSA 23:1, Brenton LXX PSA 22:1 */
                SUMMA_TEST_ASSERT(bred_bible_goto(&env->ed, "Psalm 23:1"));
                SUMMA_TEST_ASSERT_EQ_STR("PSA", v_bsb->book_code);
                SUMMA_TEST_ASSERT_EQ(23u, v_bsb->chapter);
                SUMMA_TEST_ASSERT_EQ_STR("PSA", v_kjv->book_code);
                SUMMA_TEST_ASSERT_EQ(23u, v_kjv->chapter);
                SUMMA_TEST_ASSERT_EQ_STR("PSA", v_lxx->book_code);
                SUMMA_TEST_ASSERT_EQ(22u, v_lxx->chapter);

                /* Nehemiah 1:1 -> BSB/KJV NEH 1:1, Brenton combined EZR 11:1 */
                SUMMA_TEST_ASSERT(bred_bible_goto(&env->ed, "Nehemiah 1:1"));
                SUMMA_TEST_ASSERT_EQ_STR("NEH", v_bsb->book_code);
                SUMMA_TEST_ASSERT_EQ(1u, v_bsb->chapter);
                SUMMA_TEST_ASSERT_EQ_STR("EZR", v_lxx->book_code);
                SUMMA_TEST_ASSERT_EQ(11u, v_lxx->chapter);

                /* John 3:16 -> BSB/KJV JHN 3:16, Brenton shows missing notice gracefully */
                SUMMA_TEST_ASSERT(bred_bible_goto(&env->ed, "John 3:16"));
                SUMMA_TEST_ASSERT_EQ_STR("JHN", v_bsb->book_code);
                SUMMA_TEST_ASSERT_EQ_STR("JHN", v_kjv->book_code);
                SUMMA_TEST_ASSERT(v_lxx->book_missing);

                /* Jumping back to Genesis 1:1 snaps Brenton right back! */
                SUMMA_TEST_ASSERT(bred_bible_goto(&env->ed, "Genesis 1:1"));
                SUMMA_TEST_ASSERT(!v_lxx->book_missing);
                SUMMA_TEST_ASSERT_EQ_STR("GEN", v_lxx->book_code);
                SUMMA_TEST_ASSERT_EQ(1u, v_lxx->chapter);

                /* Unlink Brenton and verify wheel scroll + chapter stepping keep it independent */
                env->ed.active_pane = 2u;
                bred_editor_load_pane_cursor(&env->ed);
                SUMMA_TEST_ASSERT(bred_bible_unlink(&env->ed));

                SCOPED_DRAW_LIST(dl_par) {
                    bred_editor_render_to_list(&env->ed, &env->eng, &dl_par, (KmRect){0.0f, 0.0f, 1280.0f, 800.0f});
                }
                size_t       kjv_scr0 = env->ed.panes[1].scroll_line;
                size_t       lxx_scr0 = env->ed.panes[2].scroll_line;
                KmInputState wheel    = {0};
                wheel.mouse_x         = env->ed.panes[0].rect.x + 20.0f;
                wheel.mouse_y         = env->ed.panes[0].rect.y + 80.0f;
                wheel.scroll_y        = -1.0f;
                bred_editor_update(&env->ed, &wheel);
                SUMMA_TEST_ASSERT(env->ed.panes[0].scroll_line > 0u);
                SUMMA_TEST_ASSERT(env->ed.panes[1].scroll_line > kjv_scr0);
                SUMMA_TEST_ASSERT_EQ(lxx_scr0, env->ed.panes[2].scroll_line);

                env->ed.active_pane = 0u;
                bred_editor_load_pane_cursor(&env->ed);
                SUMMA_TEST_ASSERT(bred_bible_step_chapter(&env->ed, 1));
                SUMMA_TEST_ASSERT_EQ(2u, v_bsb->chapter);
                SUMMA_TEST_ASSERT_EQ(2u, v_kjv->chapter);
                SUMMA_TEST_ASSERT_EQ(1u, v_lxx->chapter);

                /* Two independent link groups: move Brenton to Group B alongside a 4th pane,
                 * and open a 5th pane to exercise bs->views[] realloc safely. */
                env->ed.active_pane = 2u;
                bred_editor_load_pane_cursor(&env->ed);
                SUMMA_TEST_ASSERT(bred_bible_set_link_group(&env->ed, 2u)); /* B */
                SUMMA_TEST_ASSERT(bred_bible_add_translation(&env->ed, "kjv"));
                SUMMA_TEST_ASSERT(bred_bible_add_translation(&env->ed, "bsb"));
                SUMMA_TEST_ASSERT_EQ(5u, env->ed.bible->view_count);

                /* Re-fetch view pointers after potential realloc of views[] */
                v_bsb                 = &env->ed.bible->views[0];
                v_lxx                 = &env->ed.bible->views[2];
                BredBibleView* v_kjv2 = &env->ed.bible->views[3];
                BredBibleView* v_bsb2 = &env->ed.bible->views[4];
                SUMMA_TEST_ASSERT_EQ(2u, v_kjv2->link_group);
                SUMMA_TEST_ASSERT_EQ(2u, v_bsb2->link_group);
                SUMMA_TEST_ASSERT(bred_bible_goto(&env->ed, "Psalm 10:1"));
                /* Group B moved to Ps 10 (LXX Ps 9); Group A stayed on Gen 2! */
                SUMMA_TEST_ASSERT_EQ_STR("PSA", v_bsb2->book_code);
                SUMMA_TEST_ASSERT_EQ(10u, v_bsb2->chapter);
                SUMMA_TEST_ASSERT_EQ_STR("PSA", v_kjv2->book_code);
                SUMMA_TEST_ASSERT_EQ(10u, v_kjv2->chapter);
                SUMMA_TEST_ASSERT_EQ_STR("PSA", v_lxx->book_code);
                SUMMA_TEST_ASSERT_EQ(9u, v_lxx->chapter);
                SUMMA_TEST_ASSERT_EQ_STR("GEN", v_bsb->book_code);
                SUMMA_TEST_ASSERT_EQ(2u, v_bsb->chapter);
            }
        }
    }
}

static void test_bible_reader_ui_pills_search_yank_toggles_and_scheme(void) {
    SCOPED_TMPDIR(tmp, "bred_bible_ui") {
        char bsb_zip_p[600];
        snprintf(bsb_zip_p, sizeof(bsb_zip_p), "%s/bsb.zip", tmp);
        SUMMA_TEST_SCOPED_VALUE(ZipBlob, zbsb, build_fixture_zip("bsb"), free_zip_blob) {
            write_file(bsb_zip_p, zbsb.data, zbsb.len);
            SCOPED_ENV(env) {
                SUMMA_TEST_ASSERT(env != nullptr && env->eng_ok && env->ed_ok);
                SUMMA_TEST_ASSERT(bred_bible_load_local(&env->ed, "bsb", bsb_zip_p, "BSB"));

                SCOPED_DRAW_LIST(dl) {
                    bred_editor_render_to_list(&env->ed, &env->eng, &dl, (KmRect){0.0f, 0.0f, 1280.0f, 800.0f});
                }
                BredBibleView* v = bred_bible_active_view(&env->ed);
                SUMMA_TEST_ASSERT(v != nullptr);
                SUMMA_TEST_ASSERT(v->pill_visible[BRED_BIBLE_PILL_NEXT_CH]);
                SUMMA_TEST_ASSERT(v->pill_visible[BRED_BIBLE_PILL_TOGGLE_FN]);
                SUMMA_TEST_ASSERT(v->pill_visible[BRED_BIBLE_PILL_TOGGLE_WJ]);
                SUMMA_TEST_ASSERT(v->pill_visible[BRED_BIBLE_PILL_TOGGLE_VNUM]);
                SUMMA_TEST_ASSERT(v->pill_visible[BRED_BIBLE_PILL_LINK]);

                /* Click [>] pill to step to Genesis 2 */
                KmRect rnext = v->pill_rects[BRED_BIBLE_PILL_NEXT_CH];
                click_point(env, rnext.x + rnext.w * 0.5f, rnext.y + rnext.h * 0.5f);
                SUMMA_TEST_ASSERT_EQ(2u, v->chapter);

                /* Click [<] pill back to Genesis 1 */
                KmRect rprev = v->pill_rects[BRED_BIBLE_PILL_PREV_CH];
                click_point(env, rprev.x + rprev.w * 0.5f, rprev.y + rprev.h * 0.5f);
                SUMMA_TEST_ASSERT_EQ(1u, v->chapter);

                /* Toggle fn, #, WJ via header pills */
                bool fn0 = v->show_footnotes;
                bool vn0 = v->show_verse_numbers;
                bool wj0 = v->highlight_wj;
                click_point(env,
                            v->pill_rects[BRED_BIBLE_PILL_TOGGLE_FN].x + 4.0f,
                            v->pill_rects[BRED_BIBLE_PILL_TOGGLE_FN].y + 4.0f);
                click_point(env,
                            v->pill_rects[BRED_BIBLE_PILL_TOGGLE_VNUM].x + 4.0f,
                            v->pill_rects[BRED_BIBLE_PILL_TOGGLE_VNUM].y + 4.0f);
                click_point(env,
                            v->pill_rects[BRED_BIBLE_PILL_TOGGLE_WJ].x + 4.0f,
                            v->pill_rects[BRED_BIBLE_PILL_TOGGLE_WJ].y + 4.0f);
                SUMMA_TEST_ASSERT_EQ(!fn0, v->show_footnotes);
                SUMMA_TEST_ASSERT_EQ(!vn0, v->show_verse_numbers);
                SUMMA_TEST_ASSERT_EQ(!wj0, v->highlight_wj);

                /* Yank verse with citation */
                SUMMA_TEST_ASSERT(bred_bible_yank_verse(&env->ed));
                const char* newest = bred_editor_kill_newest(&env->ed);
                SUMMA_TEST_ASSERT(newest != nullptr);
                SUMMA_TEST_ASSERT(strstr(newest, "beginning") != nullptr);
                SUMMA_TEST_ASSERT(strstr(newest, "Genesis 1:1 (BSB)") != nullptr);

                /* Full-text search and jump back */
                SUMMA_TEST_ASSERT(bred_bible_search(&env->ed, "loved the world"));
                SUMMA_TEST_ASSERT_EQ((int)BRED_BUF_BIBLE_SEARCH, (int)bred_editor_active_buffer(&env->ed)->kind);
                send_key(env, KM_KEY_ENTER, 0u);
                v = bred_bible_active_view(&env->ed);
                SUMMA_TEST_ASSERT(v != nullptr);
                SUMMA_TEST_ASSERT_EQ_STR("JHN", v->book_code);
                SUMMA_TEST_ASSERT_EQ(3u, v->chapter);
                SUMMA_TEST_ASSERT_EQ(16u, v->active_verse);

                /* Scheme API */
                char sout[256] = {0};
                SUMMA_TEST_ASSERT(bred_editor_eval_cstr(&env->ed, "(bred/bible-link! \"C\")", sout, sizeof(sout)));
                SUMMA_TEST_ASSERT(strstr(sout, "#t") != nullptr);
                SUMMA_TEST_ASSERT_EQ(3u, v->link_group);
                SUMMA_TEST_ASSERT(bred_editor_eval_cstr(&env->ed, "(bred/bible-state)", sout, sizeof(sout)));
                SUMMA_TEST_ASSERT(strstr(sout, "JHN 3:16 C") != nullptr);
                SUMMA_TEST_ASSERT(bred_editor_eval_cstr(&env->ed, "(bred/bible-unlink!)", sout, sizeof(sout)));
                SUMMA_TEST_ASSERT_EQ(0u, v->link_group);

                /* Buffer kill cleanup */
                size_t bidx = v->buf_idx;
                SUMMA_TEST_ASSERT(bred_editor_kill_buffer(&env->ed, bidx));
                SUMMA_TEST_ASSERT_EQ(0u, env->ed.bible->view_count);
            }
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("bred_bible_test", argc, argv);
    SUMMA_TEST_RUN(test_bible_prompt_before_download_and_async_http_zip_cache);
    SUMMA_TEST_RUN(test_bible_local_dir_zip_and_vpl_loading);
    SUMMA_TEST_RUN(test_bible_parallel_panes_link_groups_and_versification);
    SUMMA_TEST_RUN(test_bible_reader_ui_pills_search_yank_toggles_and_scheme);
    return summa_test_end();
}
