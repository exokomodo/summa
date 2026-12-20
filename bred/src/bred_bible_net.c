#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include <bred/bred_bible.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/crypto/crypto.h>
#include <summa/http/http_client.h>
#include <summa/json/json.h>
#include <summa/usfm/usfm.h>
#include <summa/zip/zip.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum {
    BRED_BIBLE_DL_IDLE = 0,
    BRED_BIBLE_DL_DOWNLOADING,
    BRED_BIBLE_DL_VERIFYING,
    BRED_BIBLE_DL_EXTRACTING,
    BRED_BIBLE_DL_DONE,
    BRED_BIBLE_DL_ERROR,
};

struct BredBibleDownloadJob {
    pthread_t        thread;
    bool             thread_started;
    char             id[32];
    char             name[128];
    char             url[BRED_PATH_CAP];
    char             mirror_url[BRED_PATH_CAP];
    char             dest_dir[BRED_PATH_CAP];
    bool             is_lxx;
    bool             open_as_split;
    atomic_int       phase;
    _Atomic uint64_t bytes_rx;
    _Atomic int64_t  bytes_total;
    atomic_bool      cancel;
    char             error[256];
    char             zip_sha256[65];
    size_t           extracted_count;
};

static bool bible_str_ends_with_ci(const char* s, const char* suffix) {
    if (!s || !suffix)
        return false;
    size_t sl = strlen(s);
    size_t fl = strlen(suffix);
    if (sl < fl)
        return false;
    const char* p = s + sl - fl;
    for (size_t i = 0u; i < fl; ++i) {
        if (tolower((unsigned char)p[i]) != tolower((unsigned char)suffix[i]))
            return false;
    }
    return true;
}

static bool bible_mkdir_p(const char* path) {
    if (!path || !path[0])
        return false;
    char tmp[BRED_PATH_CAP];
    int  w = snprintf(tmp, sizeof(tmp), "%.511s", path);
    if (w < 0 || (size_t)w >= sizeof(tmp))
        return false;
    size_t len = strlen(tmp);
    while (len > 1u && tmp[len - 1u] == '/')
        tmp[--len] = '\0';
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

static void bible_sha256_hex(const uint8_t digest[32], char out[65]) {
    static const char HEX[] = "0123456789abcdef";
    for (size_t i = 0u; i < 32u; ++i) {
        out[i * 2u]      = HEX[(digest[i] >> 4u) & 0xFu];
        out[i * 2u + 1u] = HEX[digest[i] & 0xFu];
    }
    out[64] = '\0';
}

static bool bible_sha256_file(const char* path, char out_hex[65]) {
    FILE* fp = fopen(path, "rb");
    if (!fp)
        return false;
    SummaSha256Ctx ctx;
    summa_sha256_init(&ctx);
    uint8_t buf[16384];
    for (;;) {
        size_t n = fread(buf, 1u, sizeof(buf), fp);
        if (n > 0u)
            summa_sha256_update(&ctx, buf, n);
        if (n < sizeof(buf)) {
            if (ferror(fp)) {
                fclose(fp);
                return false;
            }
            break;
        }
    }
    fclose(fp);
    uint8_t digest[32];
    summa_sha256_final(&ctx, digest);
    bible_sha256_hex(digest, out_hex);
    return true;
}

static const char* bible_safe_basename(const char* name) {
    const char* slash = strrchr(name, '/');
    const char* bsl   = strrchr(name, '\\');
    const char* base  = name;
    if (slash && slash + 1 > base)
        base = slash + 1;
    if (bsl && bsl + 1 > base)
        base = bsl + 1;
    return base;
}

static bool bible_read_entire_file(const char* path, uint8_t** out_data, size_t* out_len) {
    *out_data = nullptr;
    *out_len  = 0u;
    FILE* fp  = fopen(path, "rb");
    if (!fp)
        return false;
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return false;
    }
    long sz = ftell(fp);
    if (sz < 0 || (unsigned long)sz > (128u * 1024u * 1024u)) {
        fclose(fp);
        return false;
    }
    if (fseek(fp, 0, SEEK_SET) != 0) {
        fclose(fp);
        return false;
    }
    size_t   len = (size_t)sz;
    uint8_t* buf = malloc(len + 1u);
    if (!buf) {
        fclose(fp);
        return false;
    }
    if (len > 0u && fread(buf, 1u, len, fp) != len) {
        free(buf);
        fclose(fp);
        return false;
    }
    fclose(fp);
    buf[len]  = '\0';
    *out_data = buf;
    *out_len  = len;
    return true;
}

static bool bible_write_file_atomic(const char* path, const void* data, size_t len) {
    char tmp[BRED_PATH_CAP + 8];
    snprintf(tmp, sizeof(tmp), "%.511s.tmp", path);
    FILE* fp = fopen(tmp, "wb");
    if (!fp)
        return false;
    if (len > 0u && fwrite(data, 1u, len, fp) != len) {
        fclose(fp);
        unlink(tmp);
        return false;
    }
    if (fclose(fp) != 0) {
        unlink(tmp);
        return false;
    }
    if (rename(tmp, path) != 0) {
        unlink(tmp);
        return false;
    }
    return true;
}

static void bible_sleep_ms(int ms) {
    struct timespec ts = {.tv_sec = ms / 1000, .tv_nsec = (long)(ms % 1000) * 1000000L};
    nanosleep(&ts, nullptr);
}

/* ── HTTP Download via summa/http (for http://) ───────────────────────────── */

typedef struct {
    FILE*                        fp;
    SummaSha256Ctx               sha;
    struct BredBibleDownloadJob* job;
    bool                         write_failed;
} BibleHttpStreamCtx;

static bool bible_http_on_chunk(const char* data, size_t len, void* ctx) {
    BibleHttpStreamCtx* sc = ctx;
    if (atomic_load(&sc->job->cancel))
        return false;
    if (len > 0u) {
        if (fwrite(data, 1u, len, sc->fp) != len) {
            sc->write_failed = true;
            return false;
        }
        summa_sha256_update(&sc->sha, data, len);
        atomic_fetch_add(&sc->job->bytes_rx, (uint64_t)len);
    }
    return true;
}

static void bible_http_on_progress(uint64_t dl_now, int64_t dl_total, uint64_t ul_now, int64_t ul_total, void* ctx) {
    (void)ul_now;
    (void)ul_total;
    BibleHttpStreamCtx* sc = ctx;
    atomic_store(&sc->job->bytes_rx, dl_now);
    if (dl_total > 0)
        atomic_store(&sc->job->bytes_total, dl_total);
}

static bool bible_download_http(struct BredBibleDownloadJob* job, const char* url, const char* tmp_path) {
    FILE* fp = fopen(tmp_path, "wb");
    if (!fp) {
        snprintf(job->error, sizeof(job->error), "Cannot create temp file");
        return false;
    }
    BibleHttpStreamCtx sc = {.fp = fp, .job = job};
    summa_sha256_init(&sc.sha);

    SummaHttpClientRequest req = {
        .method                    = "GET",
        .url                       = url,
        .connect_timeout_ms        = 15000,
        .read_timeout_ms           = 30000,
        .max_redirects             = 5,
        .buffer_body_with_callback = false,
        .disable_auto_decompress   = true,
        .cancel                    = &job->cancel,
    };
    SummaHttpClientCallbacks cb = {
        .on_body_chunk = bible_http_on_chunk,
        .on_progress   = bible_http_on_progress,
    };
    SummaHttpClientResponse resp = {0};
    SummaHttpClientError    err  = summa_http_client_perform(&req, &cb, &sc, &resp);
    int                     code = resp.status;
    summa_http_client_response_free(&resp);
    fclose(fp);

    if (err != SUMMA_HTTP_CLIENT_OK || sc.write_failed || code < 200 || code >= 300) {
        unlink(tmp_path);
        if (atomic_load(&job->cancel))
            snprintf(job->error, sizeof(job->error), "Download cancelled");
        else if (sc.write_failed)
            snprintf(job->error, sizeof(job->error), "Disk write error");
        else if (err != SUMMA_HTTP_CLIENT_OK)
            snprintf(job->error, sizeof(job->error), "HTTP error (%d)", (int)err);
        else
            snprintf(job->error, sizeof(job->error), "HTTP status %d", code);
        return false;
    }
    uint8_t digest[32];
    summa_sha256_final(&sc.sha, digest);
    bible_sha256_hex(digest, job->zip_sha256);
    return true;
}

/* ── HTTPS Download via OS curl (for ECDSA/RSA public TLS 1.3 hosts) ──────── */

static bool bible_download_https_curl(struct BredBibleDownloadJob* job, const char* url, const char* tmp_path) {
    pid_t pid = fork();
    if (pid < 0) {
        snprintf(job->error, sizeof(job->error), "fork() failed for curl");
        return false;
    }
    if (pid == 0) {
        setpgid(0, 0);
        char* const argv[] = {"curl",
                              "-fLsS",
                              "--connect-timeout",
                              "15",
                              "--max-time",
                              "180",
                              "-o",
                              (char*)tmp_path,
                              (char*)url,
                              nullptr};
        execvp("curl", argv);
        _exit(127);
    }

    int  status     = 0;
    bool cancelled  = false;
    int  kill_ticks = 0;
    for (;;) {
        pid_t wr = waitpid(pid, &status, WNOHANG);
        if (wr == pid)
            break;
        if (wr < 0) {
            if (errno == EINTR)
                continue;
            snprintf(job->error, sizeof(job->error), "waitpid() failed");
            return false;
        }
        struct stat st;
        if (stat(tmp_path, &st) == 0 && st.st_size >= 0)
            atomic_store(&job->bytes_rx, (uint64_t)st.st_size);
        if (atomic_load(&job->cancel)) {
            if (!cancelled) {
                cancelled = true;
                kill(-pid, SIGTERM);
            } else if (++kill_ticks >= 80) {
                kill(-pid, SIGKILL);
            }
        }
        bible_sleep_ms(25);
    }

    if (cancelled) {
        unlink(tmp_path);
        snprintf(job->error, sizeof(job->error), "Download cancelled");
        return false;
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        unlink(tmp_path);
        int ec = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
        snprintf(job->error, sizeof(job->error), "curl failed (exit %d)", ec);
        return false;
    }
    atomic_store(&job->phase, BRED_BIBLE_DL_VERIFYING);
    if (!bible_sha256_file(tmp_path, job->zip_sha256)) {
        unlink(tmp_path);
        snprintf(job->error, sizeof(job->error), "Failed to compute archive SHA-256");
        return false;
    }
    return true;
}

static bool bible_download_url(struct BredBibleDownloadJob* job, const char* url, const char* tmp_path) {
    if (strncmp(url, "http://", 7u) == 0)
        return bible_download_http(job, url, tmp_path);
    if (strncmp(url, "https://", 8u) == 0)
        return bible_download_https_curl(job, url, tmp_path);
    snprintf(job->error, sizeof(job->error), "Unsupported URL scheme");
    return false;
}

/* ── Worker Thread: Download -> Extract (summa/zip) -> Manifest ───────────── */

static void* bible_download_worker(void* arg) {
    struct BredBibleDownloadJob* job = arg;
    char                         usfm_dir[BRED_PATH_CAP + 16];
    char                         tmp_zip[BRED_PATH_CAP + 32];
    char                         manifest_path[BRED_PATH_CAP + 32];
    snprintf(usfm_dir, sizeof(usfm_dir), "%.500s/usfm", job->dest_dir);
    snprintf(tmp_zip, sizeof(tmp_zip), "%.500s/archive.zip.tmp", job->dest_dir);
    snprintf(manifest_path, sizeof(manifest_path), "%.500s/manifest.json", job->dest_dir);

    if (!bible_mkdir_p(usfm_dir)) {
        snprintf(job->error, sizeof(job->error), "Cannot create directory %.180s", usfm_dir);
        atomic_store(&job->phase, BRED_BIBLE_DL_ERROR);
        return nullptr;
    }

    atomic_store(&job->phase, BRED_BIBLE_DL_DOWNLOADING);
    const char* used_url = job->url;
    bool        dl_ok    = bible_download_url(job, job->url, tmp_zip);
    if (!dl_ok && !atomic_load(&job->cancel) && job->mirror_url[0]) {
        used_url = job->mirror_url;
        atomic_store(&job->bytes_rx, 0u);
        atomic_store(&job->bytes_total, -1);
        dl_ok = bible_download_url(job, job->mirror_url, tmp_zip);
    }
    if (!dl_ok) {
        atomic_store(&job->phase, BRED_BIBLE_DL_ERROR);
        return nullptr;
    }

    atomic_store(&job->phase, BRED_BIBLE_DL_EXTRACTING);
    SummaZipReader zr  = {0};
    SummaZipError  zst = summa_zip_reader_open_file(&zr, tmp_zip);
    if (zst != SUMMA_ZIP_OK) {
        unlink(tmp_zip);
        snprintf(job->error, sizeof(job->error), "Invalid zip: %.180s", summa_zip_error_str(zst));
        atomic_store(&job->phase, BRED_BIBLE_DL_ERROR);
        return nullptr;
    }

    SummaJsonValue files_arr = summa_json_array();
    size_t         extracted = 0u;
    size_t         ecount    = summa_zip_reader_count(&zr);
    for (size_t i = 0u; i < ecount; ++i) {
        if (atomic_load(&job->cancel)) {
            snprintf(job->error, sizeof(job->error), "Download cancelled");
            summa_json_free(&files_arr);
            summa_zip_reader_close(&zr);
            unlink(tmp_zip);
            atomic_store(&job->phase, BRED_BIBLE_DL_ERROR);
            return nullptr;
        }
        const SummaZipEntryInfo* info = summa_zip_reader_entry(&zr, i);
        if (!info || info->is_dir || !info->name)
            continue;
        if (!bible_str_ends_with_ci(info->name, ".usfm") && !bible_str_ends_with_ci(info->name, ".sfm"))
            continue;
        if (!summa_zip_is_safe_path(info->name))
            continue;

        uint8_t* data = nullptr;
        size_t   size = 0u;
        if (summa_zip_reader_extract(&zr, i, 16u * 1024u * 1024u, &data, &size) != SUMMA_ZIP_OK)
            continue;

        const char* base = bible_safe_basename(info->name);
        if (!base || !base[0] || strchr(base, '/') || strstr(base, "..")) {
            free(data);
            continue;
        }
        char out_path[BRED_PATH_CAP + 300];
        snprintf(out_path, sizeof(out_path), "%.500s/%.255s", usfm_dir, base);
        if (!bible_write_file_atomic(out_path, data, size)) {
            free(data);
            continue;
        }

        uint8_t fdig[32];
        char    fhex[65];
        summa_sha256(data, size, fdig);
        bible_sha256_hex(fdig, fhex);
        free(data);

        SummaJsonValue fo = summa_json_object();
        summa_json_object_set(&fo, "name", summa_json_string(base));
        summa_json_object_set(&fo, "sha256", summa_json_string(fhex));
        summa_json_object_set(&fo, "bytes", summa_json_number((double)size));
        summa_json_array_push(&files_arr, fo);
        extracted++;
    }
    summa_zip_reader_close(&zr);
    unlink(tmp_zip);

    if (extracted == 0u) {
        summa_json_free(&files_arr);
        snprintf(job->error, sizeof(job->error), "Archive contained no .usfm/.sfm files");
        atomic_store(&job->phase, BRED_BIBLE_DL_ERROR);
        return nullptr;
    }

    SummaJsonValue root = summa_json_object();
    summa_json_object_set(&root, "version", summa_json_number(1.0));
    summa_json_object_set(&root, "id", summa_json_string(job->id));
    summa_json_object_set(&root, "name", summa_json_string(job->name));
    summa_json_object_set(&root, "source_url", summa_json_string(used_url));
    summa_json_object_set(&root, "zip_sha256", summa_json_string(job->zip_sha256));
    summa_json_object_set(&root, "is_lxx", summa_json_bool(job->is_lxx));
    summa_json_object_set(&root, "file_count", summa_json_number((double)extracted));
    summa_json_object_set(&root, "files", files_arr);
    SummaJsonStringResult jres = summa_json_stringify(&root, true);
    if (jres.ok && jres.data) {
        bible_write_file_atomic(manifest_path, jres.data, jres.len);
        summa_json_free_string(&jres);
    }
    summa_json_free(&root);

    job->extracted_count = extracted;
    atomic_store(&job->phase, BRED_BIBLE_DL_DONE);
    return nullptr;
}

/* ── Public Network / Storage API ─────────────────────────────────────────── */

bool bred_bible_net_is_dir_installed(const char* data_dir, const char* id) {
    if (!data_dir || !data_dir[0] || !id || !id[0])
        return false;
    char manifest[BRED_PATH_CAP + 96];
    snprintf(manifest, sizeof(manifest), "%.440s/%.31s/manifest.json", data_dir, id);
    struct stat st;
    return stat(manifest, &st) == 0 && S_ISREG(st.st_mode);
}

bool bred_bible_net_is_running(const BredEditor* ed) {
    if (!ed || !ed->bible || !ed->bible->dl_job)
        return false;
    int ph = atomic_load(&ed->bible->dl_job->phase);
    return ph == BRED_BIBLE_DL_DOWNLOADING || ph == BRED_BIBLE_DL_VERIFYING || ph == BRED_BIBLE_DL_EXTRACTING;
}

bool bred_bible_net_status_text(const BredEditor* ed, char* out, size_t cap) {
    if (!out || cap == 0u)
        return false;
    out[0] = '\0';
    if (!ed || !ed->bible || !ed->bible->dl_job)
        return false;
    struct BredBibleDownloadJob* job = ed->bible->dl_job;
    int                          ph  = atomic_load(&job->phase);
    uint64_t                     rx  = atomic_load(&job->bytes_rx);
    int64_t                      tot = atomic_load(&job->bytes_total);
    if (ph == BRED_BIBLE_DL_DOWNLOADING) {
        if (tot > 0)
            snprintf(out, cap, "Downloading %.31s: %.1f/%.1f KB", job->id, (double)rx / 1024.0, (double)tot / 1024.0);
        else
            snprintf(out, cap, "Downloading %.31s: %.1f KB", job->id, (double)rx / 1024.0);
        return true;
    }
    if (ph == BRED_BIBLE_DL_VERIFYING) {
        snprintf(out, cap, "Verifying SHA-256 for %.31s...", job->id);
        return true;
    }
    if (ph == BRED_BIBLE_DL_EXTRACTING) {
        snprintf(out, cap, "Extracting %.31s USFM...", job->id);
        return true;
    }
    return false;
}

bool bred_bible_net_start_download(BredEditor*                  ed,
                                   const BredBibleCatalogEntry* entry,
                                   const char*                  url_override,
                                   bool                         open_as_split) {
    if (!ed || !entry)
        return false;
    BredBibleState* bs = bred_bible_ensure(ed);
    if (!bs)
        return false;
    if (bs->dl_job) {
        snprintf(ed->echo, sizeof(ed->echo), "Bible download already in progress");
        return false;
    }

    struct BredBibleDownloadJob* job = calloc(1u, sizeof(*job));
    if (!job)
        return false;
    snprintf(job->id, sizeof(job->id), "%.31s", entry->id);
    snprintf(job->name, sizeof(job->name), "%.127s", entry->name);
    const char* url = (url_override && url_override[0]) ? url_override : entry->url;
    snprintf(job->url, sizeof(job->url), "%.511s", url);
    if ((!url_override || !url_override[0]) && entry->mirror_url)
        snprintf(job->mirror_url, sizeof(job->mirror_url), "%.511s", entry->mirror_url);
    snprintf(job->dest_dir, sizeof(job->dest_dir), "%.440s/%.31s", bred_bible_data_dir(ed), entry->id);
    job->is_lxx        = entry->is_lxx;
    job->open_as_split = open_as_split;
    atomic_init(&job->phase, BRED_BIBLE_DL_DOWNLOADING);
    atomic_init(&job->bytes_rx, 0u);
    atomic_init(&job->bytes_total, -1);
    atomic_init(&job->cancel, false);

    bs->dl_job = job;
    if (pthread_create(&job->thread, nullptr, bible_download_worker, job) != 0) {
        free(job);
        bs->dl_job = nullptr;
        snprintf(ed->echo, sizeof(ed->echo), "Failed to spawn download thread");
        return false;
    }
    job->thread_started = true;
    snprintf(ed->echo, sizeof(ed->echo), "Downloading %.31s...", entry->id);
    return true;
}

void bred_bible_net_cancel(BredEditor* ed) {
    if (!ed || !ed->bible || !ed->bible->dl_job)
        return;
    struct BredBibleDownloadJob* job = ed->bible->dl_job;
    atomic_store(&job->cancel, true);
    if (job->thread_started)
        pthread_join(job->thread, nullptr);
    free(job);
    ed->bible->dl_job = nullptr;
}

void bred_bible_net_poll(BredEditor* ed) {
    if (!ed || !ed->bible || !ed->bible->dl_job)
        return;
    struct BredBibleDownloadJob* job = ed->bible->dl_job;
    int                          ph  = atomic_load(&job->phase);
    if (ph != BRED_BIBLE_DL_DONE && ph != BRED_BIBLE_DL_ERROR)
        return;

    if (job->thread_started)
        pthread_join(job->thread, nullptr);

    char id[32];
    char err[256];
    bool ok            = (ph == BRED_BIBLE_DL_DONE);
    bool open_as_split = job->open_as_split;
    snprintf(id, sizeof(id), "%.31s", job->id);
    snprintf(err, sizeof(err), "%.255s", job->error);
    size_t count = job->extracted_count;
    free(job);
    ed->bible->dl_job = nullptr;

    if (!ok) {
        snprintf(ed->echo, sizeof(ed->echo), "Bible download failed (%.31s): %.180s", id, err);
        ed->bell_triggered = true;
        return;
    }
    snprintf(ed->echo, sizeof(ed->echo), "Installed %.31s (%zu USFM files)", id, count);
    (void)bred_bible_activate_downloaded(ed, id, open_as_split);
}

/* ── Loading Local Dir / Zip / Single USFM / VPL ──────────────────────────── */

static bool bible_load_manifest_meta(const char* dir, BredBibleTranslation* out_tr) {
    char mpath[BRED_PATH_CAP + 32];
    snprintf(mpath, sizeof(mpath), "%.490s/manifest.json", dir);
    uint8_t* raw = nullptr;
    size_t   len = 0u;
    if (!bible_read_entire_file(mpath, &raw, &len))
        return false;
    SummaJsonResult res = summa_json_parse((const char*)raw, len);
    free(raw);
    if (!res.ok || res.value.type != SUMMA_JSON_OBJECT) {
        summa_json_free(&res.value);
        return false;
    }
    const SummaJsonValue* v_sha = summa_json_object_get(&res.value, "zip_sha256");
    if (v_sha && v_sha->type == SUMMA_JSON_STRING && v_sha->as.string.data)
        snprintf(out_tr->zip_sha256, sizeof(out_tr->zip_sha256), "%.64s", v_sha->as.string.data);
    const SummaJsonValue* v_lxx = summa_json_object_get(&res.value, "is_lxx");
    if (v_lxx && v_lxx->type == SUMMA_JSON_BOOL && v_lxx->as.boolean)
        out_tr->bible.is_lxx = true;
    summa_json_free(&res.value);
    return true;
}

static bool bible_load_zip_file(const char* path, BredBibleTranslation* out_tr, char* err, size_t err_cap) {
    SummaZipReader zr  = {0};
    SummaZipError  zst = summa_zip_reader_open_file(&zr, path);
    if (zst != SUMMA_ZIP_OK) {
        if (err && err_cap)
            snprintf(err, err_cap, "Invalid zip archive: %.120s", summa_zip_error_str(zst));
        return false;
    }
    size_t loaded = 0u;
    size_t ecount = summa_zip_reader_count(&zr);
    for (size_t i = 0u; i < ecount; ++i) {
        const SummaZipEntryInfo* info = summa_zip_reader_entry(&zr, i);
        if (!info || info->is_dir || !info->name)
            continue;
        if (!bible_str_ends_with_ci(info->name, ".usfm") && !bible_str_ends_with_ci(info->name, ".sfm"))
            continue;
        uint8_t* data = nullptr;
        size_t   size = 0u;
        if (summa_zip_reader_extract(&zr, i, 16u * 1024u * 1024u, &data, &size) != SUMMA_ZIP_OK)
            continue;
        SummaUsfmBook bk = {0};
        if (summa_usfm_parse_book((const char*)data, size, &bk) && summa_usfm_book_is_scripture(bk.code) &&
            bk.chapter_count > 0u) {
            if (summa_usfm_bible_add_book(&out_tr->bible, &bk))
                loaded++;
            else
                summa_usfm_book_free(&bk);
        } else {
            summa_usfm_book_free(&bk);
        }
        free(data);
    }
    summa_zip_reader_close(&zr);
    if (loaded == 0u) {
        if (err && err_cap)
            snprintf(err, err_cap, "Zip contains no readable scripture USFM files");
        return false;
    }
    (void)bible_sha256_file(path, out_tr->zip_sha256);
    summa_usfm_bible_sort_canonical(&out_tr->bible);
    return true;
}

static bool bible_load_dir(const char* dir, BredBibleTranslation* out_tr, char* err, size_t err_cap) {
    char usfm_sub[BRED_PATH_CAP + 16];
    snprintf(usfm_sub, sizeof(usfm_sub), "%.490s/usfm", dir);
    struct stat st;
    const char* scan_dir = (stat(usfm_sub, &st) == 0 && S_ISDIR(st.st_mode)) ? usfm_sub : dir;

    DIR* dp = opendir(scan_dir);
    if (!dp) {
        if (err && err_cap)
            snprintf(err, err_cap, "Cannot open directory");
        return false;
    }

    size_t         loaded = 0u;
    struct dirent* de;
    while ((de = readdir(dp)) != nullptr) {
        if (de->d_name[0] == '.')
            continue;
        if (!bible_str_ends_with_ci(de->d_name, ".usfm") && !bible_str_ends_with_ci(de->d_name, ".sfm"))
            continue;
        char fp[BRED_PATH_CAP + 300];
        snprintf(fp, sizeof(fp), "%.500s/%.255s", scan_dir, de->d_name);
        uint8_t* data = nullptr;
        size_t   len  = 0u;
        if (!bible_read_entire_file(fp, &data, &len))
            continue;
        SummaUsfmBook bk = {0};
        if (summa_usfm_parse_book((const char*)data, len, &bk) && summa_usfm_book_is_scripture(bk.code) &&
            bk.chapter_count > 0u) {
            if (summa_usfm_bible_add_book(&out_tr->bible, &bk))
                loaded++;
            else
                summa_usfm_book_free(&bk);
        } else {
            summa_usfm_book_free(&bk);
        }
        free(data);
    }
    closedir(dp);

    /* Fallback: if directory had no USFM files, check for VPL .txt/.vpl */
    if (loaded == 0u) {
        dp = opendir(dir);
        if (dp) {
            while ((de = readdir(dp)) != nullptr) {
                if (!bible_str_ends_with_ci(de->d_name, ".txt") && !bible_str_ends_with_ci(de->d_name, ".vpl"))
                    continue;
                char fp[BRED_PATH_CAP + 300];
                snprintf(fp, sizeof(fp), "%.500s/%.255s", dir, de->d_name);
                uint8_t* data = nullptr;
                size_t   len  = 0u;
                if (!bible_read_entire_file(fp, &data, &len))
                    continue;
                SummaUsfmBible tmp = {0};
                if (summa_usfm_from_vpl((const char*)data, len, &tmp)) {
                    summa_usfm_bible_free(&out_tr->bible);
                    out_tr->bible = tmp;
                    loaded        = out_tr->bible.book_count;
                    free(data);
                    break;
                }
                free(data);
            }
            closedir(dp);
        }
    }

    if (loaded == 0u) {
        if (err && err_cap)
            snprintf(err, err_cap, "No readable scripture USFM or VPL files in directory");
        return false;
    }
    (void)bible_load_manifest_meta(dir, out_tr);
    summa_usfm_bible_sort_canonical(&out_tr->bible);
    return true;
}

bool bred_bible_net_load_dir_or_zip(const char* path, BredBibleTranslation* out_tr, char* err, size_t err_cap) {
    if (!path || !path[0] || !out_tr)
        return false;
    struct stat st;
    if (stat(path, &st) != 0) {
        if (err && err_cap)
            snprintf(err, err_cap, "Path not found");
        return false;
    }

    summa_usfm_bible_init(&out_tr->bible);
    snprintf(out_tr->source_path, sizeof(out_tr->source_path), "%.511s", path);

    bool ok = false;
    if (S_ISDIR(st.st_mode)) {
        ok = bible_load_dir(path, out_tr, err, err_cap);
    } else if (bible_str_ends_with_ci(path, ".zip")) {
        ok = bible_load_zip_file(path, out_tr, err, err_cap);
    } else if (bible_str_ends_with_ci(path, ".usfm") || bible_str_ends_with_ci(path, ".sfm")) {
        uint8_t* data = nullptr;
        size_t   len  = 0u;
        if (bible_read_entire_file(path, &data, &len)) {
            SummaUsfmBook bk = {0};
            if (summa_usfm_parse_book((const char*)data, len, &bk) && bk.chapter_count > 0u) {
                ok = summa_usfm_bible_add_book(&out_tr->bible, &bk);
                if (!ok)
                    summa_usfm_book_free(&bk);
            } else {
                summa_usfm_book_free(&bk);
            }
            free(data);
        }
        if (!ok && err && err_cap)
            snprintf(err, err_cap, "Failed to parse USFM file");
    } else {
        uint8_t* data = nullptr;
        size_t   len  = 0u;
        if (bible_read_entire_file(path, &data, &len)) {
            ok = summa_usfm_from_vpl((const char*)data, len, &out_tr->bible);
            free(data);
        }
        if (!ok && err && err_cap)
            snprintf(err, err_cap, "Failed to parse VPL text file");
    }

    if (!ok) {
        summa_usfm_bible_free(&out_tr->bible);
        return false;
    }
    out_tr->loaded = true;
    return true;
}
