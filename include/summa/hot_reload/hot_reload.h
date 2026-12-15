#ifndef SUMMA_HOT_RELOAD_H
#define SUMMA_HOT_RELOAD_H

/*
 * summa/hot_reload/hot_reload.h — transactional hot reloading of dynamic C modules
 * No external dependencies. C23.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ── Types ─── */

typedef enum {
    SUMMA_HOT_RELOAD_OK = 0,
    SUMMA_HOT_RELOAD_UNCHANGED,
    SUMMA_HOT_RELOAD_ERR_INVALID_ARG,
    SUMMA_HOT_RELOAD_ERR_UNSUPPORTED,
    SUMMA_HOT_RELOAD_ERR_IO,
    SUMMA_HOT_RELOAD_ERR_OPEN,
    SUMMA_HOT_RELOAD_ERR_SYMBOL,
    SUMMA_HOT_RELOAD_ERR_ABI_MISMATCH,
    SUMMA_HOT_RELOAD_ERR_ALLOC,
} SummaHotReloadStatus;

typedef struct {
    const char* name;
    void*       target_slot;
    size_t      slot_size;
    bool        required;
} SummaHotReloadSymbolSpec;

#define SUMMA_HOT_RELOAD_SYMBOL(sym_name, slot_ptr) \
    ((SummaHotReloadSymbolSpec){                    \
        .name        = (sym_name),                  \
        .target_slot = (void*)(slot_ptr),           \
        .slot_size   = sizeof(*(slot_ptr)),         \
        .required    = true,                        \
    })

#define SUMMA_HOT_RELOAD_OPTIONAL_SYMBOL(sym_name, slot_ptr) \
    ((SummaHotReloadSymbolSpec){                             \
        .name        = (sym_name),                           \
        .target_slot = (void*)(slot_ptr),                    \
        .slot_size   = sizeof(*(slot_ptr)),                  \
        .required    = false,                                \
    })

typedef uint32_t (*SummaHotReloadAbiVersionFn)(void);
typedef void (*SummaHotReloadBeforeUnloadFn)(void* state, void* user_data);
typedef void (*SummaHotReloadAfterLoadFn)(void* state, uint64_t generation, void* user_data);

typedef struct {
    const char*                     path;
    const char*                     staging_dir;
    const char*                     abi_symbol;
    uint32_t                        expected_abi;
    const SummaHotReloadSymbolSpec* symbols;
    size_t                          symbol_count;
    void*                           state;
    void*                           user_data;
    SummaHotReloadBeforeUnloadFn    on_before_unload;
    SummaHotReloadAfterLoadFn       on_after_load;
} SummaHotReloadConfig;

typedef struct summa_hot_reload_module_t*   SummaHotReloadModule;
typedef struct summa_hot_reload_registry_t* SummaHotReloadRegistry;

/* ── API ───── */

SummaHotReloadModule summa_hot_reload_make(const SummaHotReloadConfig* config);
void                 summa_hot_reload_free(SummaHotReloadModule mod);

SummaHotReloadStatus summa_hot_reload_load(SummaHotReloadModule mod);
SummaHotReloadStatus summa_hot_reload_poll(SummaHotReloadModule mod);
void                 summa_hot_reload_unload(SummaHotReloadModule mod);

SummaHotReloadStatus
summa_hot_reload_resolve(const SummaHotReloadModule mod, const char* symbol_name, void* target_slot, size_t slot_size);

#define SUMMA_HOT_RELOAD_RESOLVE(mod, sym_name, slot_ptr) \
    summa_hot_reload_resolve((mod), (sym_name), (void*)(slot_ptr), sizeof(*(slot_ptr)))

bool        summa_hot_reload_is_loaded(const SummaHotReloadModule mod);
uint64_t    summa_hot_reload_generation(const SummaHotReloadModule mod);
const char* summa_hot_reload_path(const SummaHotReloadModule mod);
const char* summa_hot_reload_staged_path(const SummaHotReloadModule mod);
const char* summa_hot_reload_last_error(const SummaHotReloadModule mod);
const char* summa_hot_reload_status_string(SummaHotReloadStatus status);

SummaHotReloadRegistry summa_hot_reload_registry_make(bool owns_modules);
void                   summa_hot_reload_registry_free(SummaHotReloadRegistry reg);
bool                   summa_hot_reload_registry_add(SummaHotReloadRegistry reg, SummaHotReloadModule mod);
size_t                 summa_hot_reload_registry_count(const SummaHotReloadRegistry reg);
SummaHotReloadStatus
summa_hot_reload_registry_poll_all(SummaHotReloadRegistry reg, size_t* out_reloaded_count, size_t* out_error_count);
void summa_hot_reload_registry_unload_all(SummaHotReloadRegistry reg);

#endif /* SUMMA_HOT_RELOAD_H */

/* ── Implementation ── */
#ifdef SUMMA_HOT_RELOAD_IMPLEMENTATION
#ifndef SUMMA_HOT_RELOAD_IMPLEMENTATION_ONCE
#define SUMMA_HOT_RELOAD_IMPLEMENTATION_ONCE

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#define SUMMA_HOT_RELOAD_BACKEND_WIN32 1
#elif defined(__unix__) || defined(__APPLE__)
#include <dlfcn.h>
#include <sys/stat.h>
#define SUMMA_HOT_RELOAD_BACKEND_POSIX 1
#else
#define SUMMA_HOT_RELOAD_BACKEND_NONE 1
#endif

typedef struct {
    char*  name;
    void*  target_slot;
    size_t slot_size;
    bool   required;
} summa_hot_reload_sym_entry_t;

typedef struct {
    int64_t  mtime_sec;
    int64_t  mtime_nsec;
    uint64_t file_size;
    uint64_t inode;
    uint64_t content_hash;
} summa_hot_reload_snapshot_t;

struct summa_hot_reload_module_t {
    char*                         path;
    char*                         staging_dir;
    char*                         abi_symbol;
    uint32_t                      expected_abi;
    summa_hot_reload_sym_entry_t* symbols;
    size_t                        symbol_count;
    void*                         state;
    void*                         user_data;
    SummaHotReloadBeforeUnloadFn  on_before_unload;
    SummaHotReloadAfterLoadFn     on_after_load;

    void*                       handle;
    char*                       staged_path;
    uint64_t                    generation;
    bool                        has_snapshot;
    summa_hot_reload_snapshot_t last_snapshot;
    char                        last_error[256];
};

struct summa_hot_reload_registry_t {
    SummaHotReloadModule* modules;
    size_t                count;
    size_t                capacity;
    bool                  owns_modules;
};

static char* summa_hot_reload_strdup(const char* src) {
    if (src == nullptr) {
        return nullptr;
    }
    const size_t len = strlen(src);
    char*        dst = malloc(len + 1u);
    if (dst != nullptr) {
        memcpy(dst, src, len + 1u);
    }
    return dst;
}

static void summa_hot_reload_set_error(SummaHotReloadModule mod, const char* msg) {
    if (mod == nullptr) {
        return;
    }
    if (msg == nullptr) {
        mod->last_error[0] = '\0';
        return;
    }
    snprintf(mod->last_error, sizeof(mod->last_error), "%s", msg);
}

static bool summa_hot_reload_snapshots_equal(const summa_hot_reload_snapshot_t* a,
                                             const summa_hot_reload_snapshot_t* b) {
    return a->mtime_sec == b->mtime_sec && a->mtime_nsec == b->mtime_nsec && a->file_size == b->file_size &&
           a->inode == b->inode && a->content_hash == b->content_hash;
}

static uint64_t summa_hot_reload_fnv1a_step(uint64_t hash, const uint8_t* data, size_t len) {
    for (size_t i = 0; i < len; i++) {
        hash ^= (uint64_t)data[i];
        hash *= UINT64_C(1099511628211);
    }
    return hash;
}

static SummaHotReloadStatus
summa_hot_reload_hash_file(const char* path, uint64_t* out_hash, uint64_t* out_bytes, char* err_buf, size_t err_size) {
    FILE* f = fopen(path, "rb");
    if (f == nullptr) {
        snprintf(err_buf, err_size, "failed to open '%s': %s", path, strerror(errno));
        return SUMMA_HOT_RELOAD_ERR_IO;
    }

    uint64_t hash      = UINT64_C(14695981039346656037);
    uint64_t total     = 0u;
    uint8_t  buf[4096] = {};
    for (;;) {
        const size_t n = fread(buf, 1u, sizeof(buf), f);
        if (n > 0u) {
            hash = summa_hot_reload_fnv1a_step(hash, buf, n);
            total += (uint64_t)n;
        }
        if (n < sizeof(buf)) {
            if (ferror(f)) {
                snprintf(err_buf, err_size, "failed to read '%s': %s", path, strerror(errno));
                fclose(f);
                return SUMMA_HOT_RELOAD_ERR_IO;
            }
            break;
        }
    }
    fclose(f);

    if (total == 0u) {
        snprintf(err_buf, err_size, "module file '%s' is empty", path);
        return SUMMA_HOT_RELOAD_ERR_IO;
    }

    *out_hash  = hash;
    *out_bytes = total;
    return SUMMA_HOT_RELOAD_OK;
}

static char* summa_hot_reload_build_staged_path(const SummaHotReloadModule mod, uint64_t seq) {
    const char* src       = mod->path;
    const char* last_fwd  = strrchr(src, '/');
    const char* last_back = strrchr(src, '\\');
    const char* last_sep  = last_fwd;
    if (last_back != nullptr && (last_sep == nullptr || last_back > last_sep)) {
        last_sep = last_back;
    }
    const char*  base     = last_sep != nullptr ? last_sep + 1 : src;
    const char*  dot      = strrchr(base, '.');
    const char*  ext      = dot != nullptr ? dot : "";
    const size_t stem_len = dot != nullptr ? (size_t)(dot - base) : strlen(base);

    const char* dir_src = mod->staging_dir;
    size_t      dir_len = 0u;
    if (dir_src != nullptr) {
        dir_len = strlen(dir_src);
        while (dir_len > 1u && (dir_src[dir_len - 1u] == '/' || dir_src[dir_len - 1u] == '\\')) {
            dir_len--;
        }
    } else if (last_sep != nullptr) {
        dir_src = src;
        dir_len = (size_t)(last_sep - src);
        if (dir_len == 0u) {
            dir_len = 1u;
        }
    } else {
        dir_src = ".";
        dir_len = 1u;
    }

    const bool          dir_is_root = (dir_len == 1u && (dir_src[0] == '/' || dir_src[0] == '\\'));
    const char*         slash       = dir_is_root ? "" : "/";
    const unsigned long tag         = (unsigned long)((uintptr_t)mod & UINTPTR_MAX);

    const size_t buf_cap = dir_len + 1u + stem_len + 64u + strlen(ext) + 1u;
    char*        out     = malloc(buf_cap);
    if (out == nullptr) {
        return nullptr;
    }
    snprintf(out,
             buf_cap,
             "%.*s%s%.*s.hot.%lx.%llu.%llu%s",
             (int)dir_len,
             dir_src,
             slash,
             (int)stem_len,
             base,
             tag,
             (unsigned long long)seq,
             (unsigned long long)(mod->generation + 1u),
             ext);
    return out;
}

static SummaHotReloadStatus
summa_hot_reload_copy_file(const char* src_path, const char* dst_path, char* err_buf, size_t err_size) {
    FILE* in = fopen(src_path, "rb");
    if (in == nullptr) {
        snprintf(err_buf, err_size, "failed to open source '%s': %s", src_path, strerror(errno));
        return SUMMA_HOT_RELOAD_ERR_IO;
    }
    FILE* out = fopen(dst_path, "wb");
    if (out == nullptr) {
        snprintf(err_buf, err_size, "failed to create staged '%s': %s", dst_path, strerror(errno));
        fclose(in);
        return SUMMA_HOT_RELOAD_ERR_IO;
    }

    uint8_t buf[8192] = {};
    for (;;) {
        const size_t n = fread(buf, 1u, sizeof(buf), in);
        if (n > 0u && fwrite(buf, 1u, n, out) != n) {
            snprintf(err_buf, err_size, "failed to write staged '%s': %s", dst_path, strerror(errno));
            fclose(in);
            fclose(out);
            remove(dst_path);
            return SUMMA_HOT_RELOAD_ERR_IO;
        }
        if (n < sizeof(buf)) {
            if (ferror(in)) {
                snprintf(err_buf, err_size, "failed to read source '%s': %s", src_path, strerror(errno));
                fclose(in);
                fclose(out);
                remove(dst_path);
                return SUMMA_HOT_RELOAD_ERR_IO;
            }
            break;
        }
    }

    fclose(in);
    if (fclose(out) != 0) {
        snprintf(err_buf, err_size, "failed to flush staged '%s': %s", dst_path, strerror(errno));
        remove(dst_path);
        return SUMMA_HOT_RELOAD_ERR_IO;
    }
    return SUMMA_HOT_RELOAD_OK;
}

#if defined(SUMMA_HOT_RELOAD_BACKEND_POSIX)

static int64_t summa_hot_reload_stat_nsec(const struct stat* st) {
#if defined(__APPLE__)
#if !defined(_POSIX_C_SOURCE) || defined(_DARWIN_C_SOURCE)
    return (int64_t)st->st_mtimespec.tv_nsec;
#else
    return (int64_t)st->st_mtimensec;
#endif
#elif defined(_POSIX_C_SOURCE) && _POSIX_C_SOURCE >= 200809L
    return (int64_t)st->st_mtim.tv_nsec;
#else
    (void)st;
    return 0;
#endif
}

static SummaHotReloadStatus
summa_hot_reload_probe_file(const char* path, summa_hot_reload_snapshot_t* out_snap, char* err_buf, size_t err_size) {
    struct stat st = {};
    if (stat(path, &st) != 0) {
        snprintf(err_buf, err_size, "stat failed for '%s': %s", path, strerror(errno));
        return SUMMA_HOT_RELOAD_ERR_IO;
    }
#ifdef S_ISREG
    if (!S_ISREG(st.st_mode)) {
        snprintf(err_buf, err_size, "module path '%s' is not a regular file", path);
        return SUMMA_HOT_RELOAD_ERR_IO;
    }
#endif
    if (st.st_size <= 0) {
        snprintf(err_buf, err_size, "module file '%s' is empty", path);
        return SUMMA_HOT_RELOAD_ERR_IO;
    }

    uint64_t                   hash       = 0u;
    uint64_t                   byte_count = 0u;
    const SummaHotReloadStatus hash_st    = summa_hot_reload_hash_file(path, &hash, &byte_count, err_buf, err_size);
    if (hash_st != SUMMA_HOT_RELOAD_OK) {
        return hash_st;
    }

    *out_snap = (summa_hot_reload_snapshot_t){
        .mtime_sec    = (int64_t)st.st_mtime,
        .mtime_nsec   = summa_hot_reload_stat_nsec(&st),
        .file_size    = byte_count,
        .inode        = (uint64_t)st.st_ino,
        .content_hash = hash,
    };
    return SUMMA_HOT_RELOAD_OK;
}

static void* summa_hot_reload_os_open(const char* path, char* err_buf, size_t err_size) {
    (void)dlerror();
    void* handle = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (handle == nullptr) {
        const char* dl_err = dlerror();
        snprintf(err_buf, err_size, "dlopen('%s') failed: %s", path, dl_err != nullptr ? dl_err : "unknown error");
    }
    return handle;
}

static void* summa_hot_reload_os_sym(void* handle, const char* symbol_name, char* err_buf, size_t err_size) {
    (void)dlerror();
    void*       sym    = dlsym(handle, symbol_name);
    const char* dl_err = dlerror();
    if (dl_err != nullptr) {
        snprintf(err_buf, err_size, "dlsym('%s') failed: %s", symbol_name, dl_err);
        return nullptr;
    }
    if (sym == nullptr) {
        snprintf(err_buf, err_size, "symbol '%s' resolved to null", symbol_name);
    }
    return sym;
}

static void summa_hot_reload_os_close(void* handle) {
    if (handle != nullptr) {
        dlclose(handle);
    }
}

#elif defined(SUMMA_HOT_RELOAD_BACKEND_WIN32)

static SummaHotReloadStatus
summa_hot_reload_probe_file(const char* path, summa_hot_reload_snapshot_t* out_snap, char* err_buf, size_t err_size) {
    WIN32_FILE_ATTRIBUTE_DATA data = {};
    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &data)) {
        snprintf(err_buf, err_size, "GetFileAttributesExA failed for '%s'", path);
        return SUMMA_HOT_RELOAD_ERR_IO;
    }
    if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        snprintf(err_buf, err_size, "module path '%s' is a directory", path);
        return SUMMA_HOT_RELOAD_ERR_IO;
    }

    uint64_t                   hash       = 0u;
    uint64_t                   byte_count = 0u;
    const SummaHotReloadStatus hash_st    = summa_hot_reload_hash_file(path, &hash, &byte_count, err_buf, err_size);
    if (hash_st != SUMMA_HOT_RELOAD_OK) {
        return hash_st;
    }

    const uint64_t ft = ((uint64_t)data.ftLastWriteTime.dwHighDateTime << 32) | data.ftLastWriteTime.dwLowDateTime;
    *out_snap         = (summa_hot_reload_snapshot_t){
        .mtime_sec    = (int64_t)ft,
        .mtime_nsec   = 0,
        .file_size    = byte_count,
        .inode        = 0u,
        .content_hash = hash,
    };
    return SUMMA_HOT_RELOAD_OK;
}

static void* summa_hot_reload_os_open(const char* path, char* err_buf, size_t err_size) {
    HMODULE h = LoadLibraryA(path);
    if (h == nullptr) {
        snprintf(err_buf, err_size, "LoadLibraryA('%s') failed (err=%lu)", path, (unsigned long)GetLastError());
    }
    return (void*)h;
}

static void* summa_hot_reload_os_sym(void* handle, const char* symbol_name, char* err_buf, size_t err_size) {
    FARPROC proc = GetProcAddress((HMODULE)handle, symbol_name);
    if (proc == nullptr) {
        snprintf(err_buf, err_size, "GetProcAddress('%s') failed", symbol_name);
        return nullptr;
    }
    void* raw = nullptr;
    memcpy(&raw, &proc, sizeof(void*));
    return raw;
}

static void summa_hot_reload_os_close(void* handle) {
    if (handle != nullptr) {
        FreeLibrary((HMODULE)handle);
    }
}

#else

static SummaHotReloadStatus
summa_hot_reload_probe_file(const char* path, summa_hot_reload_snapshot_t* out_snap, char* err_buf, size_t err_size) {
    (void)path;
    (void)out_snap;
    snprintf(err_buf, err_size, "hot reload is unsupported on this platform");
    return SUMMA_HOT_RELOAD_ERR_UNSUPPORTED;
}

static void* summa_hot_reload_os_open(const char* path, char* err_buf, size_t err_size) {
    (void)path;
    snprintf(err_buf, err_size, "hot reload is unsupported on this platform");
    return nullptr;
}

static void* summa_hot_reload_os_sym(void* handle, const char* symbol_name, char* err_buf, size_t err_size) {
    (void)handle;
    (void)symbol_name;
    snprintf(err_buf, err_size, "hot reload is unsupported on this platform");
    return nullptr;
}

static void summa_hot_reload_os_close(void* handle) {
    (void)handle;
}

#endif

static void summa_hot_reload_clear_slots(const SummaHotReloadModule mod) {
    void* nil_ptr = nullptr;
    for (size_t i = 0; i < mod->symbol_count; i++) {
        memcpy(mod->symbols[i].target_slot, &nil_ptr, sizeof(void*));
    }
}

SummaHotReloadModule summa_hot_reload_make(const SummaHotReloadConfig* config) {
    if (config == nullptr || config->path == nullptr || config->path[0] == '\0') {
        return nullptr;
    }
    if (config->symbol_count > 0u && config->symbols == nullptr) {
        return nullptr;
    }
    for (size_t i = 0; i < config->symbol_count; i++) {
        const SummaHotReloadSymbolSpec* spec = &config->symbols[i];
        if (spec->name == nullptr || spec->name[0] == '\0' || spec->target_slot == nullptr ||
            spec->slot_size != sizeof(void*)) {
            return nullptr;
        }
    }

    SummaHotReloadModule mod = calloc(1u, sizeof(struct summa_hot_reload_module_t));
    if (mod == nullptr) {
        return nullptr;
    }

    mod->path = summa_hot_reload_strdup(config->path);
    if (mod->path == nullptr) {
        summa_hot_reload_free(mod);
        return nullptr;
    }

    if (config->staging_dir != nullptr && config->staging_dir[0] != '\0') {
        mod->staging_dir = summa_hot_reload_strdup(config->staging_dir);
        if (mod->staging_dir == nullptr) {
            summa_hot_reload_free(mod);
            return nullptr;
        }
    }

    if (config->abi_symbol != nullptr && config->abi_symbol[0] != '\0') {
        mod->abi_symbol = summa_hot_reload_strdup(config->abi_symbol);
        if (mod->abi_symbol == nullptr) {
            summa_hot_reload_free(mod);
            return nullptr;
        }
    }

    mod->expected_abi     = config->expected_abi;
    mod->state            = config->state;
    mod->user_data        = config->user_data;
    mod->on_before_unload = config->on_before_unload;
    mod->on_after_load    = config->on_after_load;

    if (config->symbol_count > 0u) {
        mod->symbols = calloc(config->symbol_count, sizeof(summa_hot_reload_sym_entry_t));
        if (mod->symbols == nullptr) {
            summa_hot_reload_free(mod);
            return nullptr;
        }
        mod->symbol_count = config->symbol_count;
        for (size_t i = 0; i < config->symbol_count; i++) {
            mod->symbols[i].name = summa_hot_reload_strdup(config->symbols[i].name);
            if (mod->symbols[i].name == nullptr) {
                summa_hot_reload_free(mod);
                return nullptr;
            }
            mod->symbols[i].target_slot = config->symbols[i].target_slot;
            mod->symbols[i].slot_size   = config->symbols[i].slot_size;
            mod->symbols[i].required    = config->symbols[i].required;
        }
    }

    return mod;
}

void summa_hot_reload_unload(SummaHotReloadModule mod) {
    if (mod == nullptr) {
        return;
    }
    if (mod->handle != nullptr) {
        if (mod->on_before_unload != nullptr) {
            mod->on_before_unload(mod->state, mod->user_data);
        }
        summa_hot_reload_clear_slots(mod);
        summa_hot_reload_os_close(mod->handle);
        mod->handle = nullptr;
    }
    if (mod->staged_path != nullptr) {
        remove(mod->staged_path);
        free(mod->staged_path);
        mod->staged_path = nullptr;
    }
    mod->has_snapshot = false;
}

void summa_hot_reload_free(SummaHotReloadModule mod) {
    if (mod == nullptr) {
        return;
    }
    summa_hot_reload_unload(mod);
    if (mod->symbols != nullptr) {
        for (size_t i = 0; i < mod->symbol_count; i++) {
            free(mod->symbols[i].name);
        }
        free(mod->symbols);
        mod->symbols = nullptr;
    }
    free(mod->abi_symbol);
    free(mod->staging_dir);
    free(mod->path);
    free(mod);
}

SummaHotReloadStatus summa_hot_reload_load(SummaHotReloadModule mod) {
    if (mod == nullptr) {
        return SUMMA_HOT_RELOAD_ERR_INVALID_ARG;
    }
#if defined(SUMMA_HOT_RELOAD_BACKEND_NONE)
    summa_hot_reload_set_error(mod, "hot reload is unsupported on this platform");
    return SUMMA_HOT_RELOAD_ERR_UNSUPPORTED;
#endif

    char                        err_buf[256] = {};
    summa_hot_reload_snapshot_t snapshot     = {};
    const SummaHotReloadStatus  probe_st = summa_hot_reload_probe_file(mod->path, &snapshot, err_buf, sizeof(err_buf));
    if (probe_st != SUMMA_HOT_RELOAD_OK) {
        summa_hot_reload_set_error(mod, err_buf);
        return probe_st;
    }

    static uint64_t stage_seq  = 0u;
    char*           new_staged = summa_hot_reload_build_staged_path(mod, ++stage_seq);
    if (new_staged == nullptr) {
        summa_hot_reload_set_error(mod, "failed to allocate staged module path");
        return SUMMA_HOT_RELOAD_ERR_ALLOC;
    }

    const SummaHotReloadStatus copy_st = summa_hot_reload_copy_file(mod->path, new_staged, err_buf, sizeof(err_buf));
    if (copy_st != SUMMA_HOT_RELOAD_OK) {
        free(new_staged);
        summa_hot_reload_set_error(mod, err_buf);
        return copy_st;
    }

    void* new_handle = summa_hot_reload_os_open(new_staged, err_buf, sizeof(err_buf));
    if (new_handle == nullptr) {
        remove(new_staged);
        free(new_staged);
        summa_hot_reload_set_error(mod, err_buf);
        return SUMMA_HOT_RELOAD_ERR_OPEN;
    }

    if (mod->abi_symbol != nullptr) {
        void* abi_raw = summa_hot_reload_os_sym(new_handle, mod->abi_symbol, err_buf, sizeof(err_buf));
        if (abi_raw == nullptr) {
            summa_hot_reload_os_close(new_handle);
            remove(new_staged);
            free(new_staged);
            summa_hot_reload_set_error(mod, err_buf);
            return SUMMA_HOT_RELOAD_ERR_SYMBOL;
        }
        SummaHotReloadAbiVersionFn abi_fn = nullptr;
        memcpy(&abi_fn, &abi_raw, sizeof(void*));
        const uint32_t actual_abi = abi_fn();
        if (actual_abi != mod->expected_abi) {
            snprintf(mod->last_error,
                     sizeof(mod->last_error),
                     "ABI version mismatch for '%s': expected %u, got %u",
                     mod->path,
                     mod->expected_abi,
                     actual_abi);
            summa_hot_reload_os_close(new_handle);
            remove(new_staged);
            free(new_staged);
            return SUMMA_HOT_RELOAD_ERR_ABI_MISMATCH;
        }
    }

    void** resolved = nullptr;
    if (mod->symbol_count > 0u) {
        resolved = calloc(mod->symbol_count, sizeof(void*));
        if (resolved == nullptr) {
            summa_hot_reload_os_close(new_handle);
            remove(new_staged);
            free(new_staged);
            summa_hot_reload_set_error(mod, "failed to allocate symbol table buffer");
            return SUMMA_HOT_RELOAD_ERR_ALLOC;
        }
        for (size_t i = 0; i < mod->symbol_count; i++) {
            char  sym_err[256] = {};
            void* raw          = summa_hot_reload_os_sym(new_handle, mod->symbols[i].name, sym_err, sizeof(sym_err));
            if (raw == nullptr && mod->symbols[i].required) {
                free(resolved);
                summa_hot_reload_os_close(new_handle);
                remove(new_staged);
                free(new_staged);
                summa_hot_reload_set_error(mod, sym_err);
                return SUMMA_HOT_RELOAD_ERR_SYMBOL;
            }
            resolved[i] = raw;
        }
    }

    /* Validation succeeded; commit transaction and release previous module. */
    if (mod->handle != nullptr) {
        if (mod->on_before_unload != nullptr) {
            mod->on_before_unload(mod->state, mod->user_data);
        }
        summa_hot_reload_os_close(mod->handle);
        mod->handle = nullptr;
    }
    if (mod->staged_path != nullptr) {
        remove(mod->staged_path);
        free(mod->staged_path);
        mod->staged_path = nullptr;
    }

    for (size_t i = 0; i < mod->symbol_count; i++) {
        memcpy(mod->symbols[i].target_slot, &resolved[i], sizeof(void*));
    }
    free(resolved);

    mod->handle      = new_handle;
    mod->staged_path = new_staged;
    mod->generation++;
    mod->has_snapshot  = true;
    mod->last_snapshot = snapshot;
    mod->last_error[0] = '\0';

    if (mod->on_after_load != nullptr) {
        mod->on_after_load(mod->state, mod->generation, mod->user_data);
    }

    return SUMMA_HOT_RELOAD_OK;
}

SummaHotReloadStatus summa_hot_reload_poll(SummaHotReloadModule mod) {
    if (mod == nullptr) {
        return SUMMA_HOT_RELOAD_ERR_INVALID_ARG;
    }
    if (mod->handle == nullptr || !mod->has_snapshot) {
        return summa_hot_reload_load(mod);
    }

    char                        err_buf[256] = {};
    summa_hot_reload_snapshot_t current      = {};
    const SummaHotReloadStatus  probe_st = summa_hot_reload_probe_file(mod->path, &current, err_buf, sizeof(err_buf));
    if (probe_st != SUMMA_HOT_RELOAD_OK) {
        summa_hot_reload_set_error(mod, err_buf);
        return probe_st;
    }

    if (summa_hot_reload_snapshots_equal(&mod->last_snapshot, &current)) {
        return SUMMA_HOT_RELOAD_UNCHANGED;
    }

    return summa_hot_reload_load(mod);
}

SummaHotReloadStatus summa_hot_reload_resolve(const SummaHotReloadModule mod,
                                              const char*                symbol_name,
                                              void*                      target_slot,
                                              size_t                     slot_size) {
    if (mod == nullptr || symbol_name == nullptr || symbol_name[0] == '\0' || target_slot == nullptr ||
        slot_size != sizeof(void*)) {
        return SUMMA_HOT_RELOAD_ERR_INVALID_ARG;
    }
    if (mod->handle == nullptr) {
        summa_hot_reload_set_error(mod, "cannot resolve symbol: module is not loaded");
        return SUMMA_HOT_RELOAD_ERR_OPEN;
    }

    char  err_buf[256] = {};
    void* raw          = summa_hot_reload_os_sym(mod->handle, symbol_name, err_buf, sizeof(err_buf));
    if (raw == nullptr) {
        summa_hot_reload_set_error(mod, err_buf);
        return SUMMA_HOT_RELOAD_ERR_SYMBOL;
    }
    memcpy(target_slot, &raw, sizeof(void*));
    return SUMMA_HOT_RELOAD_OK;
}

bool summa_hot_reload_is_loaded(const SummaHotReloadModule mod) {
    return mod != nullptr && mod->handle != nullptr;
}

uint64_t summa_hot_reload_generation(const SummaHotReloadModule mod) {
    return mod != nullptr ? mod->generation : 0u;
}

const char* summa_hot_reload_path(const SummaHotReloadModule mod) {
    return mod != nullptr ? mod->path : nullptr;
}

const char* summa_hot_reload_staged_path(const SummaHotReloadModule mod) {
    return mod != nullptr ? mod->staged_path : nullptr;
}

const char* summa_hot_reload_last_error(const SummaHotReloadModule mod) {
    return mod != nullptr ? mod->last_error : "";
}

const char* summa_hot_reload_status_string(SummaHotReloadStatus status) {
    switch (status) {
    case SUMMA_HOT_RELOAD_OK:
        return "ok";
    case SUMMA_HOT_RELOAD_UNCHANGED:
        return "unchanged";
    case SUMMA_HOT_RELOAD_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_HOT_RELOAD_ERR_UNSUPPORTED:
        return "unsupported platform";
    case SUMMA_HOT_RELOAD_ERR_IO:
        return "I/O error";
    case SUMMA_HOT_RELOAD_ERR_OPEN:
        return "open error";
    case SUMMA_HOT_RELOAD_ERR_SYMBOL:
        return "symbol resolution error";
    case SUMMA_HOT_RELOAD_ERR_ABI_MISMATCH:
        return "ABI version mismatch";
    case SUMMA_HOT_RELOAD_ERR_ALLOC:
        return "allocation error";
    default:
        return "unknown status";
    }
}

SummaHotReloadRegistry summa_hot_reload_registry_make(bool owns_modules) {
    SummaHotReloadRegistry reg = calloc(1u, sizeof(struct summa_hot_reload_registry_t));
    if (reg == nullptr) {
        return nullptr;
    }
    reg->owns_modules = owns_modules;
    return reg;
}

void summa_hot_reload_registry_free(SummaHotReloadRegistry reg) {
    if (reg == nullptr) {
        return;
    }
    if (reg->owns_modules) {
        for (size_t i = 0; i < reg->count; i++) {
            summa_hot_reload_free(reg->modules[i]);
        }
    }
    free(reg->modules);
    free(reg);
}

bool summa_hot_reload_registry_add(SummaHotReloadRegistry reg, SummaHotReloadModule mod) {
    if (reg == nullptr || mod == nullptr) {
        return false;
    }
    for (size_t i = 0; i < reg->count; i++) {
        if (reg->modules[i] == mod) {
            return false;
        }
    }
    if (reg->count >= reg->capacity) {
        const size_t          new_cap = reg->capacity == 0u ? 8u : reg->capacity * 2u;
        SummaHotReloadModule* grown   = realloc(reg->modules, new_cap * sizeof(SummaHotReloadModule));
        if (grown == nullptr) {
            return false;
        }
        reg->modules  = grown;
        reg->capacity = new_cap;
    }
    reg->modules[reg->count++] = mod;
    return true;
}

size_t summa_hot_reload_registry_count(const SummaHotReloadRegistry reg) {
    return reg != nullptr ? reg->count : 0u;
}

SummaHotReloadStatus
summa_hot_reload_registry_poll_all(SummaHotReloadRegistry reg, size_t* out_reloaded_count, size_t* out_error_count) {
    if (out_reloaded_count != nullptr) {
        *out_reloaded_count = 0u;
    }
    if (out_error_count != nullptr) {
        *out_error_count = 0u;
    }
    if (reg == nullptr) {
        return SUMMA_HOT_RELOAD_ERR_INVALID_ARG;
    }

    SummaHotReloadStatus first_err = SUMMA_HOT_RELOAD_OK;
    for (size_t i = 0; i < reg->count; i++) {
        const SummaHotReloadStatus st = summa_hot_reload_poll(reg->modules[i]);
        if (st == SUMMA_HOT_RELOAD_OK) {
            if (out_reloaded_count != nullptr) {
                (*out_reloaded_count)++;
            }
        } else if (st != SUMMA_HOT_RELOAD_UNCHANGED) {
            if (out_error_count != nullptr) {
                (*out_error_count)++;
            }
            if (first_err == SUMMA_HOT_RELOAD_OK) {
                first_err = st;
            }
        }
    }
    return first_err;
}

void summa_hot_reload_registry_unload_all(SummaHotReloadRegistry reg) {
    if (reg == nullptr) {
        return;
    }
    for (size_t i = 0; i < reg->count; i++) {
        summa_hot_reload_unload(reg->modules[i]);
    }
}

#endif /* SUMMA_HOT_RELOAD_IMPLEMENTATION_ONCE */
#endif /* SUMMA_HOT_RELOAD_IMPLEMENTATION */
