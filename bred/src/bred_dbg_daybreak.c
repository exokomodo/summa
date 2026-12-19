#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L

#include <bred/bred_dbg_daybreak.h>
#include <bred/bred_dbg_scheme.h>
#include <bred/bred_editor.h>
#include <bred/bred_project.h>
#include <ctype.h>
#include <dirent.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/json/json.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static uint64_t g_db_temp_seq = 0;

static char* db_dbg_strdup(const char* s) {
    if (!s)
        return nullptr;
    size_t n = strlen(s);
    char*  p = malloc(n + 1u);
    if (!p)
        return nullptr;
    memcpy(p, s, n + 1u);
    return p;
}

static bool db_dbg_has_suffix(const char* s, const char* suffix) {
    if (!s || !suffix)
        return false;
    size_t sl = strlen(s);
    size_t xl = strlen(suffix);
    return sl >= xl && strcmp(s + (sl - xl), suffix) == 0;
}

static const char* db_dbg_basename(const char* p) {
    if (!p || !p[0])
        return "";
    const char* s = strrchr(p, '/');
    return s ? (s + 1) : p;
}

static bool db_dbg_file_exists(const char* path) {
    if (!path || !path[0])
        return false;
    struct stat st = {0};
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static bool db_dbg_file_executable(const char* path) {
    if (!path || !path[0])
        return false;
    struct stat st = {0};
    return stat(path, &st) == 0 && S_ISREG(st.st_mode) && access(path, X_OK) == 0;
}

static void db_dbg_remove_tree(const char* path) {
    if (!path || !path[0])
        return;
    struct stat st = {0};
    if (lstat(path, &st) != 0)
        return;
    if (!S_ISDIR(st.st_mode)) {
        unlink(path);
        return;
    }
    DIR* d = opendir(path);
    if (!d)
        return;
    struct dirent* ent = nullptr;
    while ((ent = readdir(d)) != nullptr) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
            continue;
        size_t cap   = strlen(path) + strlen(ent->d_name) + 2u;
        char*  child = malloc(cap);
        if (!child)
            continue;
        snprintf(child, cap, "%s/%s", path, ent->d_name);
        db_dbg_remove_tree(child);
        free(child);
    }
    closedir(d);
    rmdir(path);
}

static char* db_dbg_read_file_alloc(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f)
        return nullptr;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return nullptr;
    }
    long sz = ftell(f);
    if (sz < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return nullptr;
    }
    char* buf = malloc((size_t)sz + 1u);
    if (!buf) {
        fclose(f);
        return nullptr;
    }
    size_t n = fread(buf, 1u, (size_t)sz, f);
    fclose(f);
    buf[n] = '\0';
    return buf;
}

static const char* db_dbg_json_str(const SummaJsonValue* obj, const char* key) {
    const SummaJsonValue* v = summa_json_object_get(obj, key);
    return (v && v->type == SUMMA_JSON_STRING && v->as.string.data) ? v->as.string.data : nullptr;
}

static double db_dbg_json_num(const SummaJsonValue* obj, const char* key, double fallback) {
    const SummaJsonValue* v = summa_json_object_get(obj, key);
    return (v && v->type == SUMMA_JSON_NUMBER) ? v->as.number : fallback;
}

static void db_dbg_clear_metadata(BredDbgDaybreakState* db) {
    if (!db)
        return;
    for (size_t i = 0; i < db->module_count; ++i)
        free(db->modules[i]);
    free(db->modules);
    db->modules      = nullptr;
    db->module_count = 0u;

    free(db->funcs);
    db->funcs      = nullptr;
    db->func_count = 0u;

    for (size_t i = 0; i < db->enum_count; ++i)
        free(db->enums[i].variants);
    free(db->enums);
    db->enums      = nullptr;
    db->enum_count = 0u;

    free(db->structs);
    db->structs      = nullptr;
    db->struct_count = 0u;

    for (size_t i = 0; i < db->synthetic_prefix_count; ++i)
        free(db->synthetic_prefixes[i]);
    free(db->synthetic_prefixes);
    db->synthetic_prefixes     = nullptr;
    db->synthetic_prefix_count = 0u;
}

BredDbgDaybreakState* bred_dbg_daybreak_ensure(BredDbgState* dbg) {
    if (!dbg)
        return nullptr;
    if (!dbg->daybreak) {
        BredDbgDaybreakState* db = calloc(1u, sizeof(*db));
        if (!db)
            return nullptr;
        db->filter_steps         = true;
        db->hide_synthetics      = true;
        db->step_filter_max_hops = 32u;
        dbg->daybreak            = db;
    }
    return dbg->daybreak;
}

void bred_dbg_daybreak_cleanup_temp(BredDbgState* dbg) {
    if (!dbg || !dbg->daybreak)
        return;
    BredDbgDaybreakState* db = dbg->daybreak;
    if (!db->owns_temp_artifacts)
        return;
    if (db->temp_c_path[0])
        unlink(db->temp_c_path);
    if (db->temp_bin_path[0])
        unlink(db->temp_bin_path);
    if (db->temp_map_path[0])
        unlink(db->temp_map_path);
    if (db->temp_dsym_path[0])
        db_dbg_remove_tree(db->temp_dsym_path);
    db->temp_c_path[0]      = '\0';
    db->temp_bin_path[0]    = '\0';
    db->temp_map_path[0]    = '\0';
    db->temp_dsym_path[0]   = '\0';
    db->owns_temp_artifacts = false;
}

void bred_dbg_daybreak_free(BredDbgState* dbg) {
    if (!dbg || !dbg->daybreak)
        return;
    bred_dbg_daybreak_cleanup_temp(dbg);
    db_dbg_clear_metadata(dbg->daybreak);
    free(dbg->daybreak);
    dbg->daybreak = nullptr;
}

void bred_dbg_daybreak_clear(BredEditor* ed) {
    if (!ed || !ed->dbg || !ed->dbg->daybreak)
        return;
    BredDbgDaybreakState* db = ed->dbg->daybreak;
    db_dbg_clear_metadata(db);
    db->active           = false;
    db->map_path[0]      = '\0';
    db->entry_source[0]  = '\0';
    db->pending_step_op  = BRED_DBG_DAYBREAK_STEP_NONE;
    db->step_filter_hops = 0u;
}

bool bred_dbg_daybreak_is_active(const BredDbgState* dbg) {
    return dbg && dbg->daybreak && dbg->daybreak->active;
}

bool bred_dbg_daybreak_set_step_filter(BredEditor* ed, bool enabled) {
    if (!ed)
        return false;
    BredDbgState* dbg = bred_dbg_ensure(ed);
    if (!dbg)
        return false;
    BredDbgDaybreakState* db = bred_dbg_daybreak_ensure(dbg);
    if (!db)
        return false;
    db->filter_steps = enabled;
    if (!enabled)
        db->pending_step_op = BRED_DBG_DAYBREAK_STEP_NONE;
    return true;
}

static bool db_dbg_set_default_synthetics(BredDbgDaybreakState* db) {
    static const char* const DEFAULTS[] = {"db_match_", "_db_", "__db_"};
    db->synthetic_prefixes              = calloc(3u, sizeof(char*));
    if (!db->synthetic_prefixes)
        return false;
    db->synthetic_prefix_count = 0u;
    for (size_t i = 0; i < 3u; ++i) {
        char* copy = db_dbg_strdup(DEFAULTS[i]);
        if (!copy)
            return false;
        db->synthetic_prefixes[db->synthetic_prefix_count++] = copy;
    }
    return true;
}

bool bred_dbg_daybreak_load_map_cstr(BredEditor* ed, const char* json_text, const char* logical_path) {
    if (!ed || !json_text || !json_text[0])
        return false;
    BredDbgState* dbg = bred_dbg_ensure(ed);
    if (!dbg)
        return false;
    BredDbgDaybreakState* db = bred_dbg_daybreak_ensure(dbg);
    if (!db)
        return false;

    SummaJsonResult parsed = summa_json_parse_cstr(json_text);
    if (!parsed.ok || parsed.value.type != SUMMA_JSON_OBJECT) {
        summa_json_free(&parsed.value);
        return false;
    }

    db_dbg_clear_metadata(db);
    snprintf(db->map_path, sizeof(db->map_path), "%.511s", logical_path ? logical_path : "");
    const char* entry = db_dbg_json_str(&parsed.value, "entry");
    snprintf(db->entry_source, sizeof(db->entry_source), "%.511s", entry ? entry : "");

    const SummaJsonValue* mods = summa_json_object_get(&parsed.value, "modules");
    size_t                mc   = summa_json_array_len(mods);
    if (mc > 0u) {
        db->modules = calloc(mc, sizeof(char*));
        for (size_t i = 0; i < mc && db->modules; ++i) {
            const SummaJsonValue* item = summa_json_array_get(mods, i);
            if (item && item->type == SUMMA_JSON_STRING && item->as.string.data) {
                char* dup = db_dbg_strdup(item->as.string.data);
                if (dup)
                    db->modules[db->module_count++] = dup;
            }
        }
    }

    const SummaJsonValue* fns = summa_json_object_get(&parsed.value, "functions");
    size_t                fc  = summa_json_array_len(fns);
    if (fc > 0u) {
        db->funcs = calloc(fc, sizeof(BredDbgDaybreakFunc));
        for (size_t i = 0; i < fc && db->funcs; ++i) {
            const SummaJsonValue* it = summa_json_array_get(fns, i);
            if (!it || it->type != SUMMA_JSON_OBJECT)
                continue;
            BredDbgDaybreakFunc* dst  = &db->funcs[db->func_count++];
            const char*          name = db_dbg_json_str(it, "name");
            const char*          file = db_dbg_json_str(it, "file");
            const char*          rt   = db_dbg_json_str(it, "return_type");
            snprintf(dst->name, sizeof(dst->name), "%.127s", name ? name : "");
            snprintf(dst->file, sizeof(dst->file), "%.511s", file ? file : "");
            snprintf(dst->ret_type, sizeof(dst->ret_type), "%.127s", rt ? rt : "");
            dst->line = (size_t)db_dbg_json_num(it, "line", 0.0);
        }
    }

    const SummaJsonValue* ens = summa_json_object_get(&parsed.value, "enums");
    size_t                ec  = summa_json_array_len(ens);
    if (ec > 0u) {
        db->enums = calloc(ec, sizeof(BredDbgDaybreakEnum));
        for (size_t i = 0; i < ec && db->enums; ++i) {
            const SummaJsonValue* it = summa_json_array_get(ens, i);
            if (!it || it->type != SUMMA_JSON_OBJECT)
                continue;
            BredDbgDaybreakEnum* dst  = &db->enums[db->enum_count++];
            const char*          name = db_dbg_json_str(it, "name");
            const char*          file = db_dbg_json_str(it, "file");
            snprintf(dst->name, sizeof(dst->name), "%.127s", name ? name : "");
            snprintf(dst->file, sizeof(dst->file), "%.511s", file ? file : "");
            dst->line = (size_t)db_dbg_json_num(it, "line", 0.0);

            const SummaJsonValue* vars = summa_json_object_get(it, "variants");
            size_t                vc   = summa_json_array_len(vars);
            if (vc > 0u) {
                dst->variants = calloc(vc, sizeof(BredDbgDaybreakEnumVariant));
                for (size_t v = 0; v < vc && dst->variants; ++v) {
                    const SummaJsonValue* vit = summa_json_array_get(vars, v);
                    if (!vit || vit->type != SUMMA_JSON_OBJECT)
                        continue;
                    BredDbgDaybreakEnumVariant* vd    = &dst->variants[dst->variant_count++];
                    const char*                 vname = db_dbg_json_str(vit, "name");
                    const char*                 cname = db_dbg_json_str(vit, "c_name");
                    snprintf(vd->name, sizeof(vd->name), "%.127s", vname ? vname : "");
                    snprintf(vd->c_name, sizeof(vd->c_name), "%.127s", cname ? cname : "");
                    vd->value = (int64_t)db_dbg_json_num(vit, "value", (double)v);
                }
            }
        }
    }

    const SummaJsonValue* sts = summa_json_object_get(&parsed.value, "structs");
    size_t                sc  = summa_json_array_len(sts);
    if (sc > 0u) {
        db->structs = calloc(sc, sizeof(BredDbgDaybreakStruct));
        for (size_t i = 0; i < sc && db->structs; ++i) {
            const SummaJsonValue* it = summa_json_array_get(sts, i);
            if (!it || it->type != SUMMA_JSON_OBJECT)
                continue;
            BredDbgDaybreakStruct* dst  = &db->structs[db->struct_count++];
            const char*            name = db_dbg_json_str(it, "name");
            const char*            kind = db_dbg_json_str(it, "kind");
            const char*            file = db_dbg_json_str(it, "file");
            snprintf(dst->name, sizeof(dst->name), "%.127s", name ? name : "");
            snprintf(dst->kind, sizeof(dst->kind), "%.15s", kind ? kind : "struct");
            snprintf(dst->file, sizeof(dst->file), "%.511s", file ? file : "");
            dst->line = (size_t)db_dbg_json_num(it, "line", 0.0);
        }
    }

    const SummaJsonValue* sp = summa_json_object_get(&parsed.value, "synthetic_prefixes");
    size_t                pc = summa_json_array_len(sp);
    if (pc > 0u) {
        db->synthetic_prefixes = calloc(pc, sizeof(char*));
        for (size_t i = 0; i < pc && db->synthetic_prefixes; ++i) {
            const SummaJsonValue* item = summa_json_array_get(sp, i);
            if (item && item->type == SUMMA_JSON_STRING && item->as.string.data && item->as.string.data[0]) {
                char* dup = db_dbg_strdup(item->as.string.data);
                if (dup)
                    db->synthetic_prefixes[db->synthetic_prefix_count++] = dup;
            }
        }
    }
    if (db->synthetic_prefix_count == 0u) {
        (void)db_dbg_set_default_synthetics(db);
    }

    summa_json_free(&parsed.value);

    db->active               = true;
    db->filter_steps         = true;
    db->hide_synthetics      = true;
    db->step_filter_max_hops = 32u;

    bred_dbg_daybreak_sync_breakpoint_paths(dbg);
    bred_dbg_daybreak_register_scheme_printers(ed);
    return true;
}

bool bred_dbg_daybreak_load_map(BredEditor* ed, const char* map_path) {
    if (!ed || !map_path || !map_path[0])
        return false;
    char* text = db_dbg_read_file_alloc(map_path);
    if (!text)
        return false;
    bool ok = bred_dbg_daybreak_load_map_cstr(ed, text, map_path);
    free(text);
    return ok;
}

/* ── Path, Synthetic & Frame Predicates ──────────────────────────────────── */

bool bred_dbg_daybreak_is_day_file(const BredDbgDaybreakState* db, const char* path) {
    if (!path || !path[0])
        return false;
    if (db_dbg_has_suffix(path, ".day"))
        return true;
    if (db) {
        for (size_t i = 0; i < db->module_count; ++i) {
            if (db->modules[i] && strcmp(db->modules[i], path) == 0)
                return true;
        }
    }
    return false;
}

bool bred_dbg_daybreak_is_user_frame(const BredDbgDaybreakState* db, const BredDbgFrame* frame) {
    if (!frame)
        return false;
    if (frame->mapped_file[0] && bred_dbg_daybreak_is_day_file(db, frame->mapped_file))
        return true;
    if (frame->raw_file[0] && bred_dbg_daybreak_is_day_file(db, frame->raw_file))
        return true;
    return false;
}

bool bred_dbg_daybreak_is_synthetic_var(const BredDbgDaybreakState* db, const char* name) {
    if (!name || !name[0])
        return false;
    if (db && db->synthetic_prefix_count > 0u) {
        for (size_t i = 0; i < db->synthetic_prefix_count; ++i) {
            const char* pfx = db->synthetic_prefixes[i];
            if (pfx && pfx[0] && strncmp(name, pfx, strlen(pfx)) == 0)
                return true;
        }
        return false;
    }
    return strncmp(name, "db_match_", 9u) == 0 || strncmp(name, "_db_", 4u) == 0 || strncmp(name, "__db_", 5u) == 0;
}

void bred_dbg_daybreak_sync_breakpoint_paths(BredDbgState* dbg) {
    if (!dbg || !dbg->daybreak || !dbg->daybreak->active)
        return;
    const BredDbgDaybreakState* db = dbg->daybreak;
    for (size_t i = 0; i < dbg->bp_count; ++i) {
        BredDbgBreakpoint* bp = &dbg->bps[i];
        if (!db_dbg_has_suffix(bp->file, ".day"))
            continue;
        char* canon_bp = realpath(bp->file, nullptr);
        bool  matched  = false;
        for (size_t m = 0; m < db->module_count; ++m) {
            if (!db->modules[m])
                continue;
            if (strcmp(db->modules[m], bp->file) == 0 || (canon_bp && strcmp(db->modules[m], canon_bp) == 0)) {
                snprintf(bp->remote_file, sizeof(bp->remote_file), "%.511s", db->modules[m]);
                matched = true;
                break;
            }
        }
        if (!matched) {
            const char* bp_base = db_dbg_basename(bp->file);
            size_t      hits    = 0u;
            const char* hit_mod = nullptr;
            for (size_t m = 0; m < db->module_count; ++m) {
                if (db->modules[m] && strcmp(db_dbg_basename(db->modules[m]), bp_base) == 0) {
                    hit_mod = db->modules[m];
                    hits++;
                }
            }
            if (hits == 1u && hit_mod) {
                snprintf(bp->remote_file, sizeof(bp->remote_file), "%.511s", hit_mod);
            } else if (canon_bp) {
                snprintf(bp->remote_file, sizeof(bp->remote_file), "%.511s", canon_bp);
            }
        }
        free(canon_bp);
    }
}

/* ── Value & Enum Formatting ─────────────────────────────────────────────── */

static void db_dbg_clean_type_name(const char* type_name, char* out, size_t cap) {
    if (!out || cap == 0u)
        return;
    out[0] = '\0';
    if (!type_name)
        return;
    const char* p = type_name;
    while (*p && isspace((unsigned char)*p))
        p++;
    if (strncmp(p, "const ", 6u) == 0)
        p += 6u;
    if (strncmp(p, "enum ", 5u) == 0)
        p += 5u;
    while (*p && isspace((unsigned char)*p))
        p++;
    snprintf(out, cap, "%s", p);
    size_t n = strlen(out);
    while (n > 0u && isspace((unsigned char)out[n - 1u])) {
        out[--n] = '\0';
    }
}

bool bred_dbg_daybreak_lookup_enum_int(
    const BredDbgDaybreakState* db, const char* enum_name, int64_t val, char* out, size_t cap) {
    if (!db || !enum_name || !enum_name[0] || !out || cap == 0u)
        return false;
    char clean[BRED_DBG_SHORT_CAP];
    db_dbg_clean_type_name(enum_name, clean, sizeof(clean));
    for (size_t i = 0; i < db->enum_count; ++i) {
        const BredDbgDaybreakEnum* en = &db->enums[i];
        if (strcmp(en->name, clean) != 0)
            continue;
        for (size_t v = 0; v < en->variant_count; ++v) {
            if (en->variants[v].value == val) {
                snprintf(out, cap, "%.60s.%.60s", en->name, en->variants[v].name);
                return true;
            }
        }
    }
    return false;
}

static bool db_dbg_parse_i64(const char* s, int64_t* out) {
    if (!s || !*s)
        return false;
    while (isspace((unsigned char)*s))
        s++;
    if (!*s)
        return false;
    char*     end = nullptr;
    long long v   = strtoll(s, &end, 0);
    if (end == s)
        return false;
    while (*end && isspace((unsigned char)*end))
        end++;
    if (*end != '\0')
        return false;
    *out = (int64_t)v;
    return true;
}

bool bred_dbg_daybreak_format_enum(
    const BredDbgDaybreakState* db, const char* type_name, const char* raw_val, char* out, size_t cap) {
    if (!db || !raw_val || !raw_val[0] || !out || cap == 0u)
        return false;
    char clean_type[BRED_DBG_SHORT_CAP] = {0};
    if (type_name && type_name[0])
        db_dbg_clean_type_name(type_name, clean_type, sizeof(clean_type));

    /* 1. Try matching by declared enum type */
    if (clean_type[0]) {
        for (size_t i = 0; i < db->enum_count; ++i) {
            const BredDbgDaybreakEnum* en = &db->enums[i];
            if (strcmp(en->name, clean_type) != 0)
                continue;
            int64_t iv = 0;
            bool    hi = db_dbg_parse_i64(raw_val, &iv);
            for (size_t v = 0; v < en->variant_count; ++v) {
                if ((en->variants[v].c_name[0] && strcmp(raw_val, en->variants[v].c_name) == 0) ||
                    (hi && en->variants[v].value == iv)) {
                    snprintf(out, cap, "%.60s.%.60s", en->name, en->variants[v].name);
                    return true;
                }
            }
        }
    }

    /* 2. Fallback: exact C enumerator name match across all known enums */
    for (size_t i = 0; i < db->enum_count; ++i) {
        const BredDbgDaybreakEnum* en = &db->enums[i];
        for (size_t v = 0; v < en->variant_count; ++v) {
            if (en->variants[v].c_name[0] && strcmp(raw_val, en->variants[v].c_name) == 0) {
                snprintf(out, cap, "%.60s.%.60s", en->name, en->variants[v].name);
                return true;
            }
        }
    }
    return false;
}

static bool db_dbg_extract_quoted_string(const char* raw, char* out, size_t cap) {
    if (!raw || !out || cap < 3u)
        return false;
    const char* q = strchr(raw, '"');
    if (!q)
        return false;
    const char* p = q + 1;
    while (*p) {
        if (*p == '\\' && p[1]) {
            p += 2;
            continue;
        }
        if (*p == '"') {
            size_t len = (size_t)((p + 1) - q);
            if (len >= cap)
                len = cap - 1u;
            memcpy(out, q, len);
            out[len] = '\0';
            return true;
        }
        p++;
    }
    return false;
}

static bool db_dbg_is_cstr_type(const char* t) {
    if (!t || !t[0])
        return false;
    return strcmp(t, "ccstring") == 0 || strcmp(t, "cstring") == 0 || strcmp(t, "const char *") == 0 ||
           strcmp(t, "char *") == 0 || strcmp(t, "const char*") == 0 || strcmp(t, "char*") == 0;
}

static bool db_dbg_extract_inline_field(const char* raw, const char* key, char* out, size_t cap) {
    if (!raw || !key || !out || cap == 0u)
        return false;
    const char* p = strstr(raw, key);
    if (!p)
        return false;
    p += strlen(key);
    while (*p && isspace((unsigned char)*p))
        p++;
    if (*p != '=')
        return false;
    p++;
    while (*p && isspace((unsigned char)*p))
        p++;
    size_t w = 0u;
    if (*p == '"') {
        out[w++] = *p++;
        while (*p && w + 2u < cap) {
            if (*p == '\\' && p[1]) {
                out[w++] = *p++;
                out[w++] = *p++;
                continue;
            }
            out[w++] = *p;
            if (*p == '"') {
                p++;
                break;
            }
            p++;
        }
        out[w] = '\0';
        return w > 0u;
    }
    while (*p && *p != ',' && *p != '}' && w + 1u < cap) {
        out[w++] = *p++;
    }
    while (w > 0u && isspace((unsigned char)out[w - 1u]))
        w--;
    out[w] = '\0';
    return w > 0u;
}

static void db_dbg_format_array_braces(const char* raw, char* out, size_t cap) {
    if (!raw || !out || cap == 0u)
        return;
    size_t n = strlen(raw);
    if (n >= 2u && raw[0] == '{' && raw[n - 1u] == '}') {
        size_t copy = n < cap ? n : cap - 1u;
        memcpy(out, raw, copy);
        out[copy] = '\0';
        out[0]    = '[';
        if (copy >= 2u && out[copy - 1u] == '}')
            out[copy - 1u] = ']';
    } else {
        snprintf(out, cap, "%s", raw);
    }
}

void bred_dbg_daybreak_format_var(BredEditor* ed, BredDbgVar* var) {
    if (!ed || !ed->dbg || !ed->dbg->daybreak || !ed->dbg->daybreak->active || !var)
        return;
    if (var->fmt != BRED_DBG_FMT_AUTO)
        return;
    const BredDbgDaybreakState* db = ed->dbg->daybreak;

    /* 1. Daybreak enum formatting (Enum.Variant) */
    char ebuf[BRED_DBG_VALUE_CAP];
    if (bred_dbg_daybreak_format_enum(db, var->type_name, var->raw_val, ebuf, sizeof(ebuf))) {
        snprintf(var->display_val, sizeof(var->display_val), "%s", ebuf);
        return;
    }

    /* 2. Daybreak C strings (ccstring / cstring / const char *) */
    if (db_dbg_is_cstr_type(var->type_name)) {
        char sbuf[BRED_DBG_VALUE_CAP];
        if (db_dbg_extract_quoted_string(var->raw_val, sbuf, sizeof(sbuf))) {
            snprintf(var->display_val, sizeof(var->display_val), "%s", sbuf);
            var->val_kind = BRED_DBG_VAL_STRING;
            return;
        }
    }

    /* 3. SummaString */
    if (var->type_name[0] && strstr(var->type_name, "SummaString") != nullptr) {
        if (var->raw_val[0] == '{') {
            char vfield[BRED_DBG_VALUE_CAP] = {0};
            char lfield[64]                 = {0};
            if (db_dbg_extract_inline_field(var->raw_val, "value", vfield, sizeof(vfield)) &&
                db_dbg_extract_inline_field(var->raw_val, "length", lfield, sizeof(lfield))) {
                char qbuf[BRED_DBG_VALUE_CAP] = {0};
                if (db_dbg_extract_quoted_string(vfield, qbuf, sizeof(qbuf))) {
                    snprintf(var->display_val, sizeof(var->display_val), "%.200s (len=%.24s)", qbuf, lfield);
                    var->val_kind = BRED_DBG_VAL_STRING;
                    return;
                }
            }
        }
        if (strcmp(var->raw_val, "0x0") == 0 || strcmp(var->raw_val, "NULL") == 0 ||
            strcmp(var->raw_val, "nullptr") == 0) {
            snprintf(var->display_val, sizeof(var->display_val), "<null>");
            return;
        }
        if (ed->dbg->state == BRED_DBG_STOPPED && ed->dbg->backend && ed->dbg->backend->vt &&
            ed->dbg->backend->vt->eval_expr && var->eval_expr[0]) {
            char expr[BRED_DBG_VALUE_CAP + 48u];
            char val_out[BRED_DBG_VALUE_CAP] = {0};
            char len_out[64]                 = {0};
            char ty_out[BRED_DBG_SHORT_CAP]  = {0};
            char err_out[BRED_DBG_MSG_CAP]   = {0};
            snprintf(expr, sizeof(expr), "((SummaString)(%.180s))->value", var->eval_expr);
            bool ok_v = bred_dbg_eval_native(
                ed, expr, val_out, sizeof(val_out), ty_out, sizeof(ty_out), err_out, sizeof(err_out));
            snprintf(expr, sizeof(expr), "((SummaString)(%.180s))->length", var->eval_expr);
            bool ok_l = bred_dbg_eval_native(
                ed, expr, len_out, sizeof(len_out), ty_out, sizeof(ty_out), err_out, sizeof(err_out));
            if (ok_v && ok_l) {
                char qbuf[BRED_DBG_VALUE_CAP] = {0};
                if (db_dbg_extract_quoted_string(val_out, qbuf, sizeof(qbuf))) {
                    snprintf(var->display_val, sizeof(var->display_val), "%.200s (len=%.24s)", qbuf, len_out);
                    var->val_kind = BRED_DBG_VAL_STRING;
                    return;
                }
            }
        }
        return;
    }

    /* 4. DbIntList / SummaArray */
    if (var->type_name[0] &&
        (strstr(var->type_name, "DbIntList") != nullptr || strstr(var->type_name, "SummaArray") != nullptr)) {
        bool is_int_list = strstr(var->type_name, "DbIntList") != nullptr;
        if (var->raw_val[0] == '{') {
            char lfield[64] = {0};
            if (db_dbg_extract_inline_field(var->raw_val, "length", lfield, sizeof(lfield))) {
                snprintf(var->display_val,
                         sizeof(var->display_val),
                         "%s[len=%.24s]",
                         is_int_list ? "DbIntList" : "SummaArray",
                         lfield);
                var->val_kind = BRED_DBG_VAL_ARRAY;
                return;
            }
        }
        if (ed->dbg->state == BRED_DBG_STOPPED && ed->dbg->backend && ed->dbg->backend->vt &&
            ed->dbg->backend->vt->eval_expr && var->eval_expr[0]) {
            char expr[BRED_DBG_VALUE_CAP + 64u];
            char len_out[64]                = {0};
            char ty_out[BRED_DBG_SHORT_CAP] = {0};
            char err_out[BRED_DBG_MSG_CAP]  = {0};
            snprintf(expr, sizeof(expr), "((SummaArray)(%.180s))->length", var->eval_expr);
            if (bred_dbg_eval_native(
                    ed, expr, len_out, sizeof(len_out), ty_out, sizeof(ty_out), err_out, sizeof(err_out))) {
                int64_t len = 0;
                if (db_dbg_parse_i64(len_out, &len) && len >= 0) {
                    if (is_int_list && len > 0) {
                        char    acc[BRED_DBG_VALUE_CAP];
                        size_t  w     = 0u;
                        int64_t shown = len > 8 ? 8 : len;
                        acc[w++]      = '[';
                        bool all_ok   = true;
                        for (int64_t k = 0; k < shown; ++k) {
                            char el_out[64] = {0};
                            snprintf(expr,
                                     sizeof(expr),
                                     "((const int64_t*)(((SummaArray)(%.150s))->elements))[%" PRId64 "]",
                                     var->eval_expr,
                                     k);
                            if (!bred_dbg_eval_native(ed,
                                                      expr,
                                                      el_out,
                                                      sizeof(el_out),
                                                      ty_out,
                                                      sizeof(ty_out),
                                                      err_out,
                                                      sizeof(err_out))) {
                                all_ok = false;
                                break;
                            }
                            if (k > 0 && w + 2u < sizeof(acc)) {
                                acc[w++] = ',';
                                acc[w++] = ' ';
                            }
                            size_t eln = strlen(el_out);
                            if (w + eln + 8u < sizeof(acc)) {
                                memcpy(acc + w, el_out, eln);
                                w += eln;
                            }
                        }
                        if (all_ok) {
                            if (len > shown && w + 5u < sizeof(acc)) {
                                memcpy(acc + w, ", ...", 5u);
                                w += 5u;
                            }
                            if (w + 2u < sizeof(acc))
                                acc[w++] = ']';
                            acc[w] = '\0';
                            snprintf(var->display_val, sizeof(var->display_val), "%s", acc);
                            var->val_kind = BRED_DBG_VAL_ARRAY;
                            return;
                        }
                    }
                    snprintf(var->display_val,
                             sizeof(var->display_val),
                             "%s[len=%" PRId64 "]",
                             is_int_list ? "DbIntList" : "SummaArray",
                             len);
                    var->val_kind = BRED_DBG_VAL_ARRAY;
                    return;
                }
            }
        }
        return;
    }

    /* 5. Fixed C arrays `{2, 3, 5}` -> `[2, 3, 5]` */
    if (var->type_name[0] && strchr(var->type_name, '[') != nullptr && var->raw_val[0] == '{') {
        db_dbg_format_array_braces(var->raw_val, var->display_val, sizeof(var->display_val));
        var->val_kind = BRED_DBG_VAL_ARRAY;
    }
}

bool bred_dbg_daybreak_format_watch(
    BredEditor* ed, const char* expr, const char* type_name, const char* raw_val, char* out, size_t cap) {
    if (!ed || !ed->dbg || !ed->dbg->daybreak || !ed->dbg->daybreak->active || !out || cap == 0u)
        return false;
    BredDbgVar tmp = {0};
    snprintf(tmp.name, sizeof(tmp.name), "%.127s", expr ? expr : "");
    snprintf(tmp.eval_expr, sizeof(tmp.eval_expr), "%.255s", expr ? expr : "");
    snprintf(tmp.type_name, sizeof(tmp.type_name), "%.127s", type_name ? type_name : "");
    snprintf(tmp.raw_val, sizeof(tmp.raw_val), "%.255s", raw_val ? raw_val : "");
    tmp.fmt = BRED_DBG_FMT_AUTO;
    bred_dbg_parse_value_meta(&tmp);
    bred_dbg_daybreak_format_var(ed, &tmp);
    if (tmp.display_val[0] && strcmp(tmp.display_val, raw_val ? raw_val : "") != 0) {
        snprintf(out, cap, "%s", tmp.display_val);
        return true;
    }
    return false;
}

void bred_dbg_daybreak_postprocess_locals(BredEditor* ed) {
    if (!ed || !ed->dbg || !ed->dbg->daybreak || !ed->dbg->daybreak->active)
        return;
    BredDbgState*         dbg = ed->dbg;
    BredDbgDaybreakState* db  = dbg->daybreak;

    if (db->hide_synthetics && dbg->local_count > 0u) {
        size_t w = 0u;
        for (size_t i = 0; i < dbg->local_count; ++i) {
            if (bred_dbg_daybreak_is_synthetic_var(db, dbg->locals[i].name)) {
                bred_dbg_var_free_children(&dbg->locals[i]);
                continue;
            }
            if (w != i) {
                dbg->locals[w] = dbg->locals[i];
            }
            w++;
        }
        dbg->local_count = w;
    }

    for (size_t i = 0; i < dbg->local_count; ++i) {
        bred_dbg_daybreak_format_var(ed, &dbg->locals[i]);
    }
}

void bred_dbg_daybreak_register_scheme_printers(BredEditor* ed) {
    if (!ed || !ed->scheme)
        return;
    (void)bred_dbg_register_printer(
        ed, "SummaString", "(lambda (s) (if (string? s) s (string-append \"SummaString\" \"\")))");
    (void)bred_dbg_register_printer(ed, "DbIntList", "(lambda (xs) (if (string? xs) xs \"DbIntList\"))");
}

/* ── Step Filtering ("Just My Daybreak Code") ──────────────────────────── */

void bred_dbg_daybreak_begin_step(BredDbgState* dbg, BredDbgDaybreakStepOp op) {
    if (!dbg || !dbg->daybreak || !dbg->daybreak->active || !dbg->daybreak->filter_steps)
        return;
    dbg->daybreak->pending_step_op  = op;
    dbg->daybreak->step_filter_hops = 0u;
}

void bred_dbg_daybreak_cancel_step(BredDbgState* dbg) {
    if (!dbg || !dbg->daybreak)
        return;
    dbg->daybreak->pending_step_op  = BRED_DBG_DAYBREAK_STEP_NONE;
    dbg->daybreak->step_filter_hops = 0u;
}

static bool db_dbg_looks_like_crt_frame(const BredDbgFrame* fr) {
    if (!fr)
        return false;
    if (!fr->raw_file[0] && !fr->mapped_file[0])
        return true;
    const char* fn = fr->func;
    return strstr(fn, "_start") != nullptr || strcmp(fn, "start") == 0 || strstr(fn, "exit") != nullptr ||
           strstr(fn, "libc") != nullptr || strstr(fn, "dyld") != nullptr;
}

bool bred_dbg_daybreak_handle_stop(BredEditor* ed) {
    if (!ed || !ed->dbg || !ed->dbg->daybreak)
        return false;
    BredDbgState*         dbg = ed->dbg;
    BredDbgDaybreakState* db  = dbg->daybreak;
    if (!db->active || !db->filter_steps || db->pending_step_op == BRED_DBG_DAYBREAK_STEP_NONE)
        return false;
    if (dbg->state != BRED_DBG_STOPPED)
        return false;
    if (dbg->stop_reason != BRED_DBG_STOP_STEP) {
        bred_dbg_daybreak_cancel_step(dbg);
        return false;
    }

    while (dbg->state == BRED_DBG_STOPPED && db->pending_step_op != BRED_DBG_DAYBREAK_STEP_NONE) {
        if (dbg->frame_count > 0u && bred_dbg_daybreak_is_user_frame(db, &dbg->frames[0])) {
            bred_dbg_daybreak_cancel_step(dbg);
            return false;
        }
        if (db->step_filter_hops >= db->step_filter_max_hops) {
            bred_dbg_daybreak_cancel_step(dbg);
            return false;
        }
        if (!dbg->backend || !dbg->backend->vt) {
            bred_dbg_daybreak_cancel_step(dbg);
            return false;
        }

        bool has_day_caller = false;
        for (size_t i = 1u; i < dbg->frame_count; ++i) {
            if (bred_dbg_daybreak_is_user_frame(db, &dbg->frames[i])) {
                has_day_caller = true;
                break;
            }
        }

        const BredDbgBackendVTable* vt = dbg->backend->vt;
        db->step_filter_hops++;
        dbg->pending_jump_source = false;

        bool ok = false;
        if (has_day_caller && vt->step_out) {
            ok = vt->step_out(dbg->backend, dbg);
        } else if (!has_day_caller && dbg->frame_count > 0u && db_dbg_looks_like_crt_frame(&dbg->frames[0]) &&
                   vt->cont) {
            ok = vt->cont(dbg->backend, dbg);
        } else if (vt->step_over) {
            ok = vt->step_over(dbg->backend, dbg);
        } else {
            bred_dbg_daybreak_cancel_step(dbg);
            return false;
        }

        if (!ok) {
            bred_dbg_daybreak_cancel_step(dbg);
            return false;
        }
        if (dbg->state != BRED_DBG_STOPPED) {
            return true;
        }
        (void)bred_dbg_refresh_all(ed);
    }
    return false;
}

/* ── Direct .day Build & Launch ──────────────────────────────────────────── */

static bool db_dbg_discover_daybreak_exe(const BredEditor* ed, const BredDbgDaybreakState* db, char* out, size_t cap) {
    if (db && db->daybreak_exe[0] && db_dbg_file_executable(db->daybreak_exe)) {
        snprintf(out, cap, "%s", db->daybreak_exe);
        return true;
    }
    const char* env_exe = getenv("BRED_DAYBREAK_EXE");
    if (env_exe && env_exe[0] && db_dbg_file_executable(env_exe)) {
        snprintf(out, cap, "%s", env_exe);
        return true;
    }
    static const char* const REL_CANDS[] = {
        "daybreak/daybreak",
        "bazel-bin/daybreak/daybreak",
    };
    for (size_t i = 0; i < sizeof(REL_CANDS) / sizeof(REL_CANDS[0]); ++i) {
        if (db_dbg_file_executable(REL_CANDS[i])) {
            snprintf(out, cap, "%s", REL_CANDS[i]);
            return true;
        }
    }
    char root[BRED_PATH_CAP] = {0};
    if (ed) {
        if (ed->project_active_root[0])
            snprintf(root, sizeof(root), "%s", ed->project_active_root);
        else if (ed->project_root[0])
            snprintf(root, sizeof(root), "%s", ed->project_root);
        else
            (void)bred_project_detect_root(ed, root, sizeof(root));
    }
    if (root[0]) {
        for (size_t i = 0; i < sizeof(REL_CANDS) / sizeof(REL_CANDS[0]); ++i) {
            char cand[BRED_PATH_CAP];
            if (bred_project_path_join(root, REL_CANDS[i], cand, sizeof(cand)) && db_dbg_file_executable(cand)) {
                snprintf(out, cap, "%s", cand);
                return true;
            }
        }
    }
    return bred_dbg_find_in_path("daybreak", out, cap);
}

static bool db_dbg_discover_cc(const BredDbgDaybreakState* db, char* out, size_t cap) {
    if (db && db->cc_exe[0] && db_dbg_file_executable(db->cc_exe)) {
        snprintf(out, cap, "%s", db->cc_exe);
        return true;
    }
    return bred_dbg_find_in_path("cc", out, cap) || bred_dbg_find_in_path("clang", out, cap) ||
           bred_dbg_find_in_path("gcc", out, cap);
}

static bool db_dbg_has_repo_headers(const char* root) {
    if (!root || !root[0])
        return false;
    char db_hdr[BRED_PATH_CAP];
    char sum_hdr[BRED_PATH_CAP];
    if (!bred_project_path_join(root, "daybreak/include/daybreak/db_runtime.h", db_hdr, sizeof(db_hdr)))
        return false;
    if (!bred_project_path_join(root, "include/summa/array/array.h", sum_hdr, sizeof(sum_hdr)))
        return false;
    return db_dbg_file_exists(db_hdr) && db_dbg_file_exists(sum_hdr);
}

static void db_dbg_dirname(const char* path, char* out, size_t cap) {
    if (!out || cap == 0u)
        return;
    out[0] = '\0';
    if (!path || !path[0]) {
        snprintf(out, cap, ".");
        return;
    }
    const char* slash = strrchr(path, '/');
    if (!slash) {
        snprintf(out, cap, ".");
        return;
    }
    if (slash == path) {
        snprintf(out, cap, "/");
        return;
    }
    size_t n = (size_t)(slash - path);
    if (n >= cap)
        n = cap - 1u;
    memcpy(out, path, n);
    out[n] = '\0';
}

static bool db_dbg_discover_include_root(
    const BredEditor* ed, const BredDbgDaybreakState* db, const char* prog_path, char* out, size_t cap) {
    if (db && db->include_root[0] && db_dbg_has_repo_headers(db->include_root)) {
        snprintf(out, cap, "%s", db->include_root);
        return true;
    }
    if (db_dbg_has_repo_headers(".")) {
        snprintf(out, cap, ".");
        return true;
    }
    char root[BRED_PATH_CAP] = {0};
    if (ed) {
        if (ed->project_active_root[0])
            snprintf(root, sizeof(root), "%s", ed->project_active_root);
        else if (ed->project_root[0])
            snprintf(root, sizeof(root), "%s", ed->project_root);
        else
            (void)bred_project_detect_root(ed, root, sizeof(root));
    }
    if (root[0] && db_dbg_has_repo_headers(root)) {
        snprintf(out, cap, "%s", root);
        return true;
    }
    if (prog_path && prog_path[0]) {
        char  cur[BRED_PATH_CAP];
        char* rp = realpath(prog_path, nullptr);
        snprintf(cur, sizeof(cur), "%.511s", rp ? rp : prog_path);
        free(rp);
        for (int depth = 0; depth < 8; ++depth) {
            char parent[BRED_PATH_CAP];
            db_dbg_dirname(cur, parent, sizeof(parent));
            if (strcmp(parent, cur) == 0)
                break;
            if (db_dbg_has_repo_headers(parent)) {
                snprintf(out, cap, "%s", parent);
                return true;
            }
            snprintf(cur, sizeof(cur), "%s", parent);
        }
    }
    return false;
}

static bool db_dbg_run_tool(const char* const* argv, char* err_out, size_t err_cap) {
    if (err_out && err_cap > 0u)
        err_out[0] = '\0';
    BredDbgProc proc;
    bred_dbg_proc_init(&proc);
    if (!bred_dbg_proc_spawn(&proc, argv, nullptr, false)) {
        if (err_out && err_cap > 0u)
            snprintf(err_out, err_cap, "failed to spawn %.200s", argv[0] ? argv[0] : "tool");
        return false;
    }
    size_t epos  = 0u;
    int    code  = -1;
    int    spins = 0;
    while (spins < 1500) {
        char      chunk[256];
        ptrdiff_t nr = bred_dbg_proc_read_stdout(&proc, chunk, sizeof(chunk));
        ptrdiff_t ne = bred_dbg_proc_read_stderr(&proc, chunk, sizeof(chunk));
        if (ne > 0 && err_out && err_cap > 1u && epos < err_cap - 1u) {
            size_t copy = (size_t)ne < (err_cap - 1u - epos) ? (size_t)ne : (err_cap - 1u - epos);
            memcpy(err_out + epos, chunk, copy);
            epos += copy;
            err_out[epos] = '\0';
        }
        if (nr > 0 || ne > 0) {
            spins = 0;
            continue;
        }
        if (!bred_dbg_proc_is_alive(&proc, &code))
            break;
        struct timespec ts = {0, 10000000L};
        (void)nanosleep(&ts, nullptr);
        spins++;
    }
    bred_dbg_proc_stop(&proc);
    return code == 0;
}

static const char* db_dbg_tmpdir(void) {
    const char* t = getenv("TEST_TMPDIR");
    if (t && t[0])
        return t;
    t = getenv("TMPDIR");
    if (t && t[0])
        return t;
    return "/tmp";
}

bool bred_dbg_daybreak_on_launch(BredEditor* ed, const BredDbgLaunchConfig* in_cfg, BredDbgLaunchConfig* out_cfg) {
    if (!ed || !in_cfg || !out_cfg)
        return false;
    *out_cfg          = *in_cfg;
    BredDbgState* dbg = bred_dbg_ensure(ed);
    if (!dbg)
        return false;
    bred_dbg_daybreak_cancel_step(dbg);

    bool is_mock = (in_cfg->backend == BRED_DBG_BACKEND_MOCK) ||
                   (dbg->backend && dbg->backend->vt && dbg->backend->vt->kind == BRED_DBG_BACKEND_MOCK &&
                    in_cfg->backend == BRED_DBG_BACKEND_AUTO);

    if (db_dbg_has_suffix(in_cfg->program, ".day")) {
        BredDbgDaybreakState* db = bred_dbg_daybreak_ensure(dbg);
        if (!db)
            return false;
        if (is_mock) {
            if (in_cfg->daybreak_map[0]) {
                (void)bred_dbg_daybreak_load_map(ed, in_cfg->daybreak_map);
            } else {
                db->active = true;
            }
            bred_dbg_daybreak_sync_breakpoint_paths(dbg);
            return true;
        }

        bred_dbg_daybreak_cleanup_temp(dbg);

        char daybreak_exe[BRED_PATH_CAP] = {0};
        if (!db_dbg_discover_daybreak_exe(ed, db, daybreak_exe, sizeof(daybreak_exe))) {
            snprintf(dbg->last_error, sizeof(dbg->last_error), "daybreak compiler executable not found");
            return false;
        }
        char cc_exe[BRED_PATH_CAP] = {0};
        if (!db_dbg_discover_cc(db, cc_exe, sizeof(cc_exe))) {
            snprintf(dbg->last_error, sizeof(dbg->last_error), "C compiler (cc/clang/gcc) not found");
            return false;
        }
        char inc_root[BRED_PATH_CAP] = {0};
        if (!db_dbg_discover_include_root(ed, db, in_cfg->program, inc_root, sizeof(inc_root))) {
            snprintf(dbg->last_error,
                     sizeof(dbg->last_error),
                     "unable to locate daybreak/include and summa include headers");
            return false;
        }

        uint64_t    seq = ++g_db_temp_seq;
        const char* tmp = db_dbg_tmpdir();
        snprintf(
            db->temp_c_path, sizeof(db->temp_c_path), "%.380s/bred_db_%ld_%" PRIu64 ".c", tmp, (long)getpid(), seq);
        snprintf(
            db->temp_bin_path, sizeof(db->temp_bin_path), "%.380s/bred_db_%ld_%" PRIu64, tmp, (long)getpid(), seq);
        snprintf(db->temp_map_path,
                 sizeof(db->temp_map_path),
                 "%.380s/bred_db_%ld_%" PRIu64 ".daymap.json",
                 tmp,
                 (long)getpid(),
                 seq);
        snprintf(db->temp_dsym_path, sizeof(db->temp_dsym_path), "%.480s.dSYM", db->temp_bin_path);
        db->owns_temp_artifacts = true;

        char prog_dir[BRED_PATH_CAP]   = {0};
        char parent_dir[BRED_PATH_CAP] = {0};
        db_dbg_dirname(in_cfg->program, prog_dir, sizeof(prog_dir));
        db_dbg_dirname(prog_dir, parent_dir, sizeof(parent_dir));

        const char* db_argv[16];
        size_t      argc = 0u;
        db_argv[argc++]  = daybreak_exe;
        db_argv[argc++]  = "emit";
        db_argv[argc++]  = "-g";
        db_argv[argc++]  = "--debug-map";
        db_argv[argc++]  = db->temp_map_path;
        if (prog_dir[0]) {
            db_argv[argc++] = "-I";
            db_argv[argc++] = prog_dir;
        }
        if (parent_dir[0] && strcmp(parent_dir, prog_dir) != 0) {
            db_argv[argc++] = "-I";
            db_argv[argc++] = parent_dir;
        }
        if (in_cfg->daybreak_include_dir[0]) {
            db_argv[argc++] = "-I";
            db_argv[argc++] = in_cfg->daybreak_include_dir;
        } else if (db->search_dir[0]) {
            db_argv[argc++] = "-I";
            db_argv[argc++] = db->search_dir;
        }
        db_argv[argc++] = in_cfg->program;
        db_argv[argc++] = "-o";
        db_argv[argc++] = db->temp_c_path;
        db_argv[argc]   = nullptr;

        char err_buf[BRED_DBG_MSG_CAP] = {0};
        if (!db_dbg_run_tool(db_argv, err_buf, sizeof(err_buf))) {
            snprintf(dbg->last_error,
                     sizeof(dbg->last_error),
                     "daybreak emit failed: %.200s",
                     err_buf[0] ? err_buf : "unknown error");
            bred_dbg_daybreak_cleanup_temp(dbg);
            return false;
        }

        char inc_db[BRED_PATH_CAP + 4u];
        char inc_sum[BRED_PATH_CAP + 4u];
        snprintf(inc_db, sizeof(inc_db), "-I%.460s/daybreak/include", inc_root);
        snprintf(inc_sum, sizeof(inc_sum), "-I%.460s/include", inc_root);
        const char* cc_argv[] = {
            cc_exe,
            "-std=c2x",
            "-g",
            "-O0",
            inc_db,
            inc_sum,
            "-o",
            db->temp_bin_path,
            db->temp_c_path,
            "-lm",
            nullptr,
        };
        if (!db_dbg_run_tool(cc_argv, err_buf, sizeof(err_buf))) {
            snprintf(dbg->last_error,
                     sizeof(dbg->last_error),
                     "daybreak C compile failed: %.200s",
                     err_buf[0] ? err_buf : "unknown error");
            bred_dbg_daybreak_cleanup_temp(dbg);
            return false;
        }

        if (!bred_dbg_daybreak_load_map(ed, db->temp_map_path)) {
            snprintf(dbg->last_error, sizeof(dbg->last_error), "failed to load generated daymap");
            bred_dbg_daybreak_cleanup_temp(dbg);
            return false;
        }
        snprintf(out_cfg->program, sizeof(out_cfg->program), "%.511s", db->temp_bin_path);
        bred_dbg_daybreak_sync_breakpoint_paths(dbg);
        return true;
    }

    /* Pre-built binary: load explicit map or auto-discover <program>.daymap.json */
    if (in_cfg->daybreak_map[0]) {
        if (!bred_dbg_daybreak_load_map(ed, in_cfg->daybreak_map)) {
            snprintf(dbg->last_error, sizeof(dbg->last_error), "failed to load daymap: %.200s", in_cfg->daybreak_map);
            return false;
        }
    } else {
        char auto_map[BRED_PATH_CAP + 16u];
        snprintf(auto_map, sizeof(auto_map), "%.490s.daymap.json", in_cfg->program);
        if (db_dbg_file_exists(auto_map)) {
            (void)bred_dbg_daybreak_load_map(ed, auto_map);
        }
    }
    bred_dbg_daybreak_sync_breakpoint_paths(dbg);
    return true;
}
