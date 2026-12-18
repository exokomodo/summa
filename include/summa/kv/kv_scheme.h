#ifndef SUMMA_KV_SCHEME_H
#define SUMMA_KV_SCHEME_H

/*
 * summa/kv/kv_scheme.h — (summa kv) R7RS Scheme bindings for summa/kv.
 *
 * Exposes:
 *   kv-open, kv-close!, kv-put!, kv-get, kv-get-bytes, kv-exists?, kv-delete!,
 *   kv-batch!, kv-prefix, kv-range, kv-keys, kv-compact!, kv-sync!, kv-stats
 *
 * Zero external dependencies. C23.
 * Define SUMMA_DEFLATE_IMPLEMENTATION, SUMMA_CRYPTO_IMPLEMENTATION,
 * SUMMA_KV_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_KV_SCHEME_IMPLEMENTATION in one translation unit before including.
 */

#ifndef SUMMA_SCHEME_THREADSAFE
#define SUMMA_SCHEME_THREADSAFE
#endif

#include <stdbool.h>
#include <summa/kv/kv.h>
#include <summa/scheme/scheme.h>

/* Registers (summa kv) procedures into `env`. */
bool summa_kv_scheme_register(SummaSchemeEnvironment env);

/* Closes and frees all Scheme-managed KV stores at process shutdown. */
void summa_kv_scheme_shutdown_all(void);

#endif /* SUMMA_KV_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_KV_SCHEME_IMPLEMENTATION
#ifndef SUMMA_KV_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_KV_SCHEME_IMPLEMENTATION_ONCE

#ifndef SUMMA_SCHEME_THREADSAFE
#error "SUMMA_KV_SCHEME_IMPLEMENTATION requires SUMMA_SCHEME_THREADSAFE before including scheme.h"
#endif

#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SUMMA_KV_SCM_MAX_HANDLES 64u

typedef struct {
    bool     used;
    bool     closing;
    uint32_t gen;
    uint32_t active;
    SummaKv* db;
} SummaKvScmSlot;

static pthread_mutex_t    SUMMA_KV_SCM_MU                              = PTHREAD_MUTEX_INITIALIZER;
static SummaKvScmSlot     SUMMA_KV_SCM_SLOTS[SUMMA_KV_SCM_MAX_HANDLES] = {0};
static _Thread_local char SUMMA_KV_SCM_ERR[512];

static SummaSchemeError summa_kv_scm__err(const char* prefix, const char* detail) {
    if (detail && *detail) {
        snprintf(SUMMA_KV_SCM_ERR, sizeof(SUMMA_KV_SCM_ERR), "%.120s - %.360s", prefix, detail);
    } else {
        snprintf(SUMMA_KV_SCM_ERR, sizeof(SUMMA_KV_SCM_ERR), "%.480s", prefix);
    }
    return summa_make_error(SUMMA_KV_SCM_ERR);
}

static int64_t summa_kv_scm__make_handle(size_t idx, uint32_t gen) {
    return (int64_t)(((uint64_t)(gen & 0x7fffu) << 16u) | (uint64_t)(idx + 1u));
}

static bool summa_kv_scm__acquire(const SummaSchemeValue* hv, SummaKv** out_db, size_t* out_slot) {
    int64_t id = 0;
    if (!hv || hv->type != SummaSchemeIntegerType || !summa_scheme_number_to_i64(hv, &id) || id <= 0)
        return false;
    size_t   idx = (size_t)((uint64_t)id & 0xffffu);
    uint32_t gen = (uint32_t)(((uint64_t)id >> 16u) & 0x7fffu);
    if (idx == 0u || idx > SUMMA_KV_SCM_MAX_HANDLES)
        return false;
    size_t slot_idx = idx - 1u;

    pthread_mutex_lock(&SUMMA_KV_SCM_MU);
    SummaKvScmSlot* s = &SUMMA_KV_SCM_SLOTS[slot_idx];
    if (!s->used || s->closing || !s->db || s->gen != gen) {
        pthread_mutex_unlock(&SUMMA_KV_SCM_MU);
        return false;
    }
    s->active++;
    *out_db   = s->db;
    *out_slot = slot_idx;
    pthread_mutex_unlock(&SUMMA_KV_SCM_MU);
    return true;
}

static void summa_kv_scm__release(size_t slot_idx) {
    SummaKv* to_close = nullptr;
    pthread_mutex_lock(&SUMMA_KV_SCM_MU);
    SummaKvScmSlot* s = &SUMMA_KV_SCM_SLOTS[slot_idx];
    if (s->active > 0u)
        s->active--;
    if (s->closing && s->active == 0u) {
        to_close   = s->db;
        s->db      = nullptr;
        s->used    = false;
        s->closing = false;
    }
    pthread_mutex_unlock(&SUMMA_KV_SCM_MU);
    if (to_close)
        summa_kv_close(to_close);
}

/* ── Argument Parsing Helpers ─────────────────────────────────────────────── */

static bool summa_kv_scm__eq_ci(const char* a, const char* b) {
    if (!a || !b)
        return false;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return false;
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

static bool summa_kv_scm__str_or_sym(const SummaSchemeValue* v, const char** out_s) {
    if (!v || !out_s)
        return false;
    if (v->type == SummaSchemeStringType && v->value.string.value) {
        *out_s = v->value.string.value->value ? v->value.string.value->value : "";
        return true;
    }
    if (v->type == SummaSchemeSymbolType && v->value.symbol.value) {
        *out_s = v->value.symbol.value->value;
        return true;
    }
    return false;
}

static bool summa_kv_scm__bytes(const SummaSchemeValue* v, const uint8_t** out_ptr, size_t* out_len) {
    if (!v || !out_ptr || !out_len)
        return false;
    if (v->type == SummaSchemeStringType && v->value.string.value) {
        *out_ptr = (const uint8_t*)(v->value.string.value->value ? v->value.string.value->value : "");
        *out_len = v->value.string.value->length;
        return true;
    }
    if (v->type == SummaSchemeBytevectorType && v->value.bytevector.value) {
        *out_ptr = v->value.bytevector.value->data;
        *out_len = v->value.bytevector.value->length;
        return true;
    }
    return false;
}

static const SummaSchemeValue* summa_kv_scm__entry_val(const SummaSchemeValue* entry, SummaSchemeValue* storage) {
    if (!entry || entry->type != SummaSchemePairType || !entry->value.pair)
        return nullptr;
    const SummaSchemeValue* cdr = &entry->value.pair->cdr;
    if (cdr->type == SummaSchemePairType && cdr->value.pair && cdr->value.pair->cdr.type == SummaSchemeNullType) {
        *storage = cdr->value.pair->car;
        return storage;
    }
    *storage = *cdr;
    return storage;
}

static bool summa_kv_scm__parse_open_opts(const SummaSchemeValue* v, SummaKvOptions* out_opts, char* err, size_t cap) {
    *out_opts = summa_kv_options_default();
    if (!v || v->type == SummaSchemeNullType || (v->type == SummaSchemeBooleanType && !summa_scheme_truthy(v)))
        return true;
    if (v->type != SummaSchemePairType || !summa_scheme_is_proper_list(v, nullptr)) {
        snprintf(err, cap, "options must be an alist");
        return false;
    }

    SummaSchemeValue cur = *v;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* entry = &cur.value.pair->car;
        const char*             k     = nullptr;
        SummaSchemeValue        tmp   = {0};
        const SummaSchemeValue* val   = summa_kv_scm__entry_val(entry, &tmp);
        if (!entry || entry->type != SummaSchemePairType || !summa_kv_scm__str_or_sym(&entry->value.pair->car, &k) ||
            !val) {
            snprintf(err, cap, "malformed option entry");
            return false;
        }
        if (summa_kv_scm__eq_ci(k, "sync")) {
            if (val->type == SummaSchemeBooleanType) {
                out_opts->sync_mode = summa_scheme_truthy(val) ? SUMMA_KV_SYNC_COMMIT : SUMMA_KV_SYNC_NONE;
            } else {
                const char* sm = nullptr;
                if (!summa_kv_scm__str_or_sym(val, &sm)) {
                    snprintf(err, cap, "sync option must be 'none, 'commit, 'always, or boolean");
                    return false;
                }
                if (summa_kv_scm__eq_ci(sm, "none"))
                    out_opts->sync_mode = SUMMA_KV_SYNC_NONE;
                else if (summa_kv_scm__eq_ci(sm, "commit"))
                    out_opts->sync_mode = SUMMA_KV_SYNC_COMMIT;
                else if (summa_kv_scm__eq_ci(sm, "always"))
                    out_opts->sync_mode = SUMMA_KV_SYNC_ALWAYS;
                else {
                    snprintf(err, cap, "unknown sync mode: %s", sm);
                    return false;
                }
            }
        } else if (summa_kv_scm__eq_ci(k, "read-only?") || summa_kv_scm__eq_ci(k, "read-only")) {
            out_opts->read_only = summa_scheme_truthy(val);
        } else if (summa_kv_scm__eq_ci(k, "create-if-missing?") || summa_kv_scm__eq_ci(k, "create-if-missing")) {
            out_opts->create_if_missing = summa_scheme_truthy(val);
        } else if (summa_kv_scm__eq_ci(k, "truncate-corrupt-tail?") ||
                   summa_kv_scm__eq_ci(k, "truncate-corrupt-tail")) {
            out_opts->truncate_corrupt_tail = summa_scheme_truthy(val);
        } else if (summa_kv_scm__eq_ci(k, "encryption-key")) {
            const uint8_t* kp   = nullptr;
            size_t         klen = 0u;
            if (!summa_kv_scm__bytes(val, &kp, &klen) || klen != SUMMA_KV_KEY_SIZE_ENCRYPTION) {
                snprintf(err, cap, "encryption-key must be a 32-byte string or bytevector");
                return false;
            }
            out_opts->encrypted = true;
            memcpy(out_opts->encryption_key, kp, SUMMA_KV_KEY_SIZE_ENCRYPTION);
        }
        cur = cur.value.pair->cdr;
    }
    return true;
}

static SummaSchemeError summa_kv_scm__iter_to_alist(SummaKvIter* it, bool keys_only, SummaSchemeValue* out) {
    size_t           count = summa_kv_iter_count(it);
    SummaSchemeValue list  = summa_make_scheme_null();
    /* Cons in reverse order so resulting list matches ascending key order. */
    SummaSchemeValue* elems = count ? calloc(count, sizeof(*elems)) : nullptr;
    if (count && !elems) {
        summa_kv_iter_destroy(it);
        return summa_kv_scm__err("kv", "out of memory");
    }

    size_t         idx = 0u;
    const uint8_t *k = nullptr, *v = nullptr;
    size_t         klen = 0u, vlen = 0u;
    while (summa_kv_iter_next(it, &k, &klen, &v, &vlen) && idx < count) {
        SummaString ks = summa_scheme_string_make_n(k ? (const char*)k : "", klen);
        if (!ks) {
            for (size_t j = 0u; j < idx; ++j)
                summa_scheme_value_free(&elems[j]);
            free(elems);
            summa_kv_iter_destroy(it);
            return summa_kv_scm__err("kv", "out of memory");
        }
        SummaSchemeValue ksv = {.type = SummaSchemeStringType, .value.string = {.value = ks}};
        if (keys_only) {
            elems[idx++] = ksv;
        } else {
            SummaString vs = summa_scheme_string_make_n(v ? (const char*)v : "", vlen);
            if (!vs) {
                summa_scheme_value_free(&ksv);
                for (size_t j = 0u; j < idx; ++j)
                    summa_scheme_value_free(&elems[j]);
                free(elems);
                summa_kv_iter_destroy(it);
                return summa_kv_scm__err("kv", "out of memory");
            }
            SummaSchemeValue vsv = {.type = SummaSchemeStringType, .value.string = {.value = vs}};
            elems[idx++]         = summa_scheme_pair_make(ksv, vsv);
        }
    }
    summa_kv_iter_destroy(it);

    for (size_t i = idx; i > 0u; --i)
        list = summa_scheme_pair_make(elems[i - 1u], list);
    free(elems);
    *out = list;
    return summa_success();
}

/* ── Native Scheme Procedures ─────────────────────────────────────────────── */

static SummaSchemeError summa_kv_scm_open([[maybe_unused]] const SummaSchemeEnvironment env,
                                          const SummaList                               args,
                                          [[maybe_unused]] void*                        userdata,
                                          SummaSchemeValue*                             out) {
    if (!args || args->length > 2u)
        return summa_kv_scm__err("kv-open", "expects ([path-or-#f] [opts])");

    const char* path = nullptr;
    if (args->length >= 1u &&
        !(args->value[0].type == SummaSchemeBooleanType && !summa_scheme_truthy(&args->value[0]))) {
        if (args->value[0].type != SummaSchemeStringType || !args->value[0].value.string.value)
            return summa_kv_scm__err("kv-open", "path must be a string or #f");
        path = args->value[0].value.string.value->value ? args->value[0].value.string.value->value : "";
    }

    SummaKvOptions opts     = summa_kv_options_default();
    char           err[256] = {0};
    if (args->length == 2u && !summa_kv_scm__parse_open_opts(&args->value[1], &opts, err, sizeof(err))) {
        summa_crypto_wipe(opts.encryption_key, sizeof(opts.encryption_key));
        return summa_kv_scm__err("kv-open", err);
    }

    SummaKv*      db = nullptr;
    SummaKvStatus st = summa_kv_open(path, &opts, &db);
    summa_crypto_wipe(opts.encryption_key, sizeof(opts.encryption_key));
    if (st != SUMMA_KV_OK)
        return summa_kv_scm__err("kv-open", summa_kv_status_str(st));

    int64_t handle = -1;
    pthread_mutex_lock(&SUMMA_KV_SCM_MU);
    for (size_t i = 0u; i < SUMMA_KV_SCM_MAX_HANDLES; ++i) {
        if (!SUMMA_KV_SCM_SLOTS[i].used) {
            SUMMA_KV_SCM_SLOTS[i].used    = true;
            SUMMA_KV_SCM_SLOTS[i].closing = false;
            SUMMA_KV_SCM_SLOTS[i].active  = 0u;
            SUMMA_KV_SCM_SLOTS[i].gen     = (SUMMA_KV_SCM_SLOTS[i].gen + 1u) & 0x7fffu;
            SUMMA_KV_SCM_SLOTS[i].db      = db;
            handle                        = summa_kv_scm__make_handle(i, SUMMA_KV_SCM_SLOTS[i].gen);
            break;
        }
    }
    pthread_mutex_unlock(&SUMMA_KV_SCM_MU);

    if (handle < 0) {
        summa_kv_close(db);
        return summa_kv_scm__err("kv-open", "maximum open Scheme KV handles exceeded");
    }
    *out = summa_make_scheme_integer(handle);
    return summa_success();
}

static SummaSchemeError summa_kv_scm_close([[maybe_unused]] const SummaSchemeEnvironment env,
                                           const SummaList                               args,
                                           [[maybe_unused]] void*                        userdata,
                                           SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeIntegerType)
        return summa_kv_scm__err("kv-close!", "expects 1 kv handle argument");
    int64_t id = 0;
    if (!summa_scheme_number_to_i64(&args->value[0], &id) || id <= 0)
        return summa_kv_scm__err("kv-close!", "invalid kv handle");
    size_t   idx = (size_t)((uint64_t)id & 0xffffu);
    uint32_t gen = (uint32_t)(((uint64_t)id >> 16u) & 0x7fffu);
    if (idx == 0u || idx > SUMMA_KV_SCM_MAX_HANDLES) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }

    SummaKv* to_close = nullptr;
    bool     found    = false;
    pthread_mutex_lock(&SUMMA_KV_SCM_MU);
    SummaKvScmSlot* s = &SUMMA_KV_SCM_SLOTS[idx - 1u];
    if (s->used && !s->closing && s->gen == gen) {
        found = true;
        if (s->active == 0u) {
            to_close = s->db;
            s->db    = nullptr;
            s->used  = false;
        } else {
            s->closing = true;
        }
    }
    pthread_mutex_unlock(&SUMMA_KV_SCM_MU);
    if (to_close)
        summa_kv_close(to_close);
    *out = summa_make_scheme_boolean(found);
    return summa_success();
}

static SummaSchemeError summa_kv_scm_put([[maybe_unused]] const SummaSchemeEnvironment env,
                                         const SummaList                               args,
                                         [[maybe_unused]] void*                        userdata,
                                         SummaSchemeValue*                             out) {
    if (!args || (args->length != 3u && args->length != 4u))
        return summa_kv_scm__err("kv-put!", "expects (db key val [ttl-ms])");

    const uint8_t *k = nullptr, *v = nullptr;
    size_t         klen = 0u, vlen = 0u;
    if (!summa_kv_scm__bytes(&args->value[1], &k, &klen) || !summa_kv_scm__bytes(&args->value[2], &v, &vlen))
        return summa_kv_scm__err("kv-put!", "key and value must be strings or bytevectors");

    int64_t ttl_ms = 0;
    if (args->length == 4u && !summa_scheme_number_to_i64(&args->value[3], &ttl_ms))
        return summa_kv_scm__err("kv-put!", "ttl-ms must be an exact integer");

    SummaKv* db   = nullptr;
    size_t   slot = 0u;
    if (!summa_kv_scm__acquire(&args->value[0], &db, &slot))
        return summa_kv_scm__err("kv-put!", "invalid or closed kv handle");

    SummaKvStatus st = summa_kv_put_ttl(db, k, klen, v, vlen, ttl_ms);
    summa_kv_scm__release(slot);
    if (st != SUMMA_KV_OK)
        return summa_kv_scm__err("kv-put!", summa_kv_status_str(st));

    *out = summa_make_scheme_boolean(true);
    return summa_success();
}

static SummaSchemeError summa_kv_scm__get_common(const SummaList args, bool as_bytes, SummaSchemeValue* out) {
    const char* fn = as_bytes ? "kv-get-bytes" : "kv-get";
    if (!args || args->length != 2u)
        return summa_kv_scm__err(fn, "expects (db key)");

    const uint8_t* k    = nullptr;
    size_t         klen = 0u;
    if (!summa_kv_scm__bytes(&args->value[1], &k, &klen))
        return summa_kv_scm__err(fn, "key must be a string or bytevector");

    SummaKv* db   = nullptr;
    size_t   slot = 0u;
    if (!summa_kv_scm__acquire(&args->value[0], &db, &slot))
        return summa_kv_scm__err(fn, "invalid or closed kv handle");

    uint8_t*      val  = nullptr;
    size_t        vlen = 0u;
    SummaKvStatus st   = summa_kv_get(db, k, klen, &val, &vlen);
    summa_kv_scm__release(slot);

    if (st == SUMMA_KV_NOT_FOUND) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    if (st != SUMMA_KV_OK)
        return summa_kv_scm__err(fn, summa_kv_status_str(st));

    if (as_bytes) {
        SummaSchemeBytevectorData bv = summa_scheme_bytevector_make_from_bytes(val, vlen);
        free(val);
        if (!bv)
            return summa_kv_scm__err(fn, "out of memory");
        *out = summa_make_scheme_bytevector(bv);
    } else {
        SummaString s = summa_scheme_string_make_n(val ? (const char*)val : "", vlen);
        free(val);
        if (!s)
            return summa_kv_scm__err(fn, "out of memory");
        *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = s}};
    }
    return summa_success();
}

static SummaSchemeError summa_kv_scm_get([[maybe_unused]] const SummaSchemeEnvironment env,
                                         const SummaList                               args,
                                         [[maybe_unused]] void*                        userdata,
                                         SummaSchemeValue*                             out) {
    return summa_kv_scm__get_common(args, false, out);
}

static SummaSchemeError summa_kv_scm_get_bytes([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    return summa_kv_scm__get_common(args, true, out);
}

static SummaSchemeError summa_kv_scm_exists([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || args->length != 2u)
        return summa_kv_scm__err("kv-exists?", "expects (db key)");

    const uint8_t* k    = nullptr;
    size_t         klen = 0u;
    if (!summa_kv_scm__bytes(&args->value[1], &k, &klen))
        return summa_kv_scm__err("kv-exists?", "key must be a string or bytevector");

    SummaKv* db   = nullptr;
    size_t   slot = 0u;
    if (!summa_kv_scm__acquire(&args->value[0], &db, &slot))
        return summa_kv_scm__err("kv-exists?", "invalid or closed kv handle");

    bool          ex = false;
    SummaKvStatus st = summa_kv_exists(db, k, klen, &ex);
    summa_kv_scm__release(slot);
    if (st != SUMMA_KV_OK)
        return summa_kv_scm__err("kv-exists?", summa_kv_status_str(st));

    *out = summa_make_scheme_boolean(ex);
    return summa_success();
}

static SummaSchemeError summa_kv_scm_delete([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || args->length != 2u)
        return summa_kv_scm__err("kv-delete!", "expects (db key)");

    const uint8_t* k    = nullptr;
    size_t         klen = 0u;
    if (!summa_kv_scm__bytes(&args->value[1], &k, &klen))
        return summa_kv_scm__err("kv-delete!", "key must be a string or bytevector");

    SummaKv* db   = nullptr;
    size_t   slot = 0u;
    if (!summa_kv_scm__acquire(&args->value[0], &db, &slot))
        return summa_kv_scm__err("kv-delete!", "invalid or closed kv handle");

    SummaKvStatus st = summa_kv_delete(db, k, klen);
    summa_kv_scm__release(slot);
    if (st == SUMMA_KV_NOT_FOUND) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    if (st != SUMMA_KV_OK)
        return summa_kv_scm__err("kv-delete!", summa_kv_status_str(st));

    *out = summa_make_scheme_boolean(true);
    return summa_success();
}

static SummaSchemeError summa_kv_scm_batch([[maybe_unused]] const SummaSchemeEnvironment env,
                                           const SummaList                               args,
                                           [[maybe_unused]] void*                        userdata,
                                           SummaSchemeValue*                             out) {
    if (!args || args->length != 2u)
        return summa_kv_scm__err("kv-batch!", "expects (db ops)");
    if (args->value[1].type != SummaSchemeNullType &&
        (args->value[1].type != SummaSchemePairType || !summa_scheme_is_proper_list(&args->value[1], nullptr))) {
        return summa_kv_scm__err("kv-batch!", "ops must be a proper list");
    }

    SummaKvBatch* batch = summa_kv_batch_create();
    if (!batch)
        return summa_kv_scm__err("kv-batch!", "out of memory");

    SummaSchemeValue cur = args->value[1];
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* op = &cur.value.pair->car;
        if (op->type != SummaSchemePairType || !op->value.pair || !summa_scheme_is_proper_list(op, nullptr)) {
            summa_kv_batch_destroy(batch);
            return summa_kv_scm__err("kv-batch!", "each op must be a proper list");
        }
        const char* kind = nullptr;
        if (!summa_kv_scm__str_or_sym(&op->value.pair->car, &kind)) {
            summa_kv_batch_destroy(batch);
            return summa_kv_scm__err("kv-batch!", "op must start with 'put or 'delete");
        }
        SummaSchemeValue tail = op->value.pair->cdr;
        if (summa_kv_scm__eq_ci(kind, "put")) {
            if (tail.type != SummaSchemePairType || !tail.value.pair ||
                tail.value.pair->cdr.type != SummaSchemePairType || !tail.value.pair->cdr.value.pair) {
                summa_kv_batch_destroy(batch);
                return summa_kv_scm__err("kv-batch!", "put op expects (put key val [ttl-ms])");
            }
            const uint8_t *k = nullptr, *v = nullptr;
            size_t         klen = 0u, vlen = 0u;
            if (!summa_kv_scm__bytes(&tail.value.pair->car, &k, &klen) ||
                !summa_kv_scm__bytes(&tail.value.pair->cdr.value.pair->car, &v, &vlen)) {
                summa_kv_batch_destroy(batch);
                return summa_kv_scm__err("kv-batch!", "put key and value must be strings or bytevectors");
            }
            int64_t          ttl  = 0;
            SummaSchemeValue rest = tail.value.pair->cdr.value.pair->cdr;
            if (rest.type == SummaSchemePairType && rest.value.pair) {
                if (!summa_scheme_number_to_i64(&rest.value.pair->car, &ttl) ||
                    rest.value.pair->cdr.type != SummaSchemeNullType) {
                    summa_kv_batch_destroy(batch);
                    return summa_kv_scm__err("kv-batch!", "put ttl-ms must be a trailing integer");
                }
            }
            if (summa_kv_batch_put_ttl(batch, k, klen, v, vlen, ttl) != SUMMA_KV_OK) {
                summa_kv_batch_destroy(batch);
                return summa_kv_scm__err("kv-batch!", "out of memory");
            }
        } else if (summa_kv_scm__eq_ci(kind, "delete") || summa_kv_scm__eq_ci(kind, "del")) {
            if (tail.type != SummaSchemePairType || !tail.value.pair ||
                tail.value.pair->cdr.type != SummaSchemeNullType) {
                summa_kv_batch_destroy(batch);
                return summa_kv_scm__err("kv-batch!", "delete op expects (delete key)");
            }
            const uint8_t* k    = nullptr;
            size_t         klen = 0u;
            if (!summa_kv_scm__bytes(&tail.value.pair->car, &k, &klen)) {
                summa_kv_batch_destroy(batch);
                return summa_kv_scm__err("kv-batch!", "delete key must be a string or bytevector");
            }
            if (summa_kv_batch_delete(batch, k, klen) != SUMMA_KV_OK) {
                summa_kv_batch_destroy(batch);
                return summa_kv_scm__err("kv-batch!", "out of memory");
            }
        } else {
            summa_kv_batch_destroy(batch);
            return summa_kv_scm__err("kv-batch!", "unknown batch op (expected 'put or 'delete)");
        }
        cur = cur.value.pair->cdr;
    }

    SummaKv* db   = nullptr;
    size_t   slot = 0u;
    if (!summa_kv_scm__acquire(&args->value[0], &db, &slot)) {
        summa_kv_batch_destroy(batch);
        return summa_kv_scm__err("kv-batch!", "invalid or closed kv handle");
    }

    SummaKvStatus st = summa_kv_batch_commit(db, batch);
    summa_kv_scm__release(slot);
    summa_kv_batch_destroy(batch);
    if (st != SUMMA_KV_OK)
        return summa_kv_scm__err("kv-batch!", summa_kv_status_str(st));

    *out = summa_make_scheme_boolean(true);
    return summa_success();
}

static SummaSchemeError summa_kv_scm_prefix([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || (args->length != 2u && args->length != 3u))
        return summa_kv_scm__err("kv-prefix", "expects (db prefix [limit])");

    const uint8_t* p    = nullptr;
    size_t         plen = 0u;
    if (!summa_kv_scm__bytes(&args->value[1], &p, &plen))
        return summa_kv_scm__err("kv-prefix", "prefix must be a string or bytevector");

    int64_t limit = 0;
    if (args->length == 3u && (!summa_scheme_number_to_i64(&args->value[2], &limit) || limit < 0))
        return summa_kv_scm__err("kv-prefix", "limit must be a non-negative integer");

    SummaKv* db   = nullptr;
    size_t   slot = 0u;
    if (!summa_kv_scm__acquire(&args->value[0], &db, &slot))
        return summa_kv_scm__err("kv-prefix", "invalid or closed kv handle");

    SummaKvIter*  it = nullptr;
    SummaKvStatus st = summa_kv_iter_prefix(db, p, plen, (size_t)limit, &it);
    summa_kv_scm__release(slot);
    if (st != SUMMA_KV_OK)
        return summa_kv_scm__err("kv-prefix", summa_kv_status_str(st));

    return summa_kv_scm__iter_to_alist(it, false, out);
}

static SummaSchemeError summa_kv_scm_range([[maybe_unused]] const SummaSchemeEnvironment env,
                                           const SummaList                               args,
                                           [[maybe_unused]] void*                        userdata,
                                           SummaSchemeValue*                             out) {
    if (!args || args->length < 3u || args->length > 4u)
        return summa_kv_scm__err("kv-range", "expects (db start-or-#f end-or-#f [limit])");

    const uint8_t *sk = nullptr, *ek = nullptr;
    size_t         slen = 0u, elen = 0u;
    if (!(args->value[1].type == SummaSchemeBooleanType && !summa_scheme_truthy(&args->value[1]))) {
        if (!summa_kv_scm__bytes(&args->value[1], &sk, &slen))
            return summa_kv_scm__err("kv-range", "start must be string, bytevector, or #f");
    }
    if (!(args->value[2].type == SummaSchemeBooleanType && !summa_scheme_truthy(&args->value[2]))) {
        if (!summa_kv_scm__bytes(&args->value[2], &ek, &elen))
            return summa_kv_scm__err("kv-range", "end must be string, bytevector, or #f");
    }

    int64_t limit = 0;
    if (args->length == 4u && (!summa_scheme_number_to_i64(&args->value[3], &limit) || limit < 0))
        return summa_kv_scm__err("kv-range", "limit must be a non-negative integer");

    SummaKv* db   = nullptr;
    size_t   slot = 0u;
    if (!summa_kv_scm__acquire(&args->value[0], &db, &slot))
        return summa_kv_scm__err("kv-range", "invalid or closed kv handle");

    SummaKvIter*  it = nullptr;
    SummaKvStatus st = summa_kv_iter_range(db, sk, slen, ek, elen, (size_t)limit, &it);
    summa_kv_scm__release(slot);
    if (st != SUMMA_KV_OK)
        return summa_kv_scm__err("kv-range", summa_kv_status_str(st));

    return summa_kv_scm__iter_to_alist(it, false, out);
}

static SummaSchemeError summa_kv_scm_keys([[maybe_unused]] const SummaSchemeEnvironment env,
                                          const SummaList                               args,
                                          [[maybe_unused]] void*                        userdata,
                                          SummaSchemeValue*                             out) {
    if (!args || (args->length != 1u && args->length != 2u))
        return summa_kv_scm__err("kv-keys", "expects (db [prefix])");

    const uint8_t* p    = (const uint8_t*)"";
    size_t         plen = 0u;
    if (args->length == 2u && !summa_kv_scm__bytes(&args->value[1], &p, &plen))
        return summa_kv_scm__err("kv-keys", "prefix must be a string or bytevector");

    SummaKv* db   = nullptr;
    size_t   slot = 0u;
    if (!summa_kv_scm__acquire(&args->value[0], &db, &slot))
        return summa_kv_scm__err("kv-keys", "invalid or closed kv handle");

    SummaKvIter*  it = nullptr;
    SummaKvStatus st = summa_kv_iter_prefix(db, p, plen, 0u, &it);
    summa_kv_scm__release(slot);
    if (st != SUMMA_KV_OK)
        return summa_kv_scm__err("kv-keys", summa_kv_status_str(st));

    return summa_kv_scm__iter_to_alist(it, true, out);
}

static SummaSchemeError summa_kv_scm_compact([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_kv_scm__err("kv-compact!", "expects (db)");
    SummaKv* db   = nullptr;
    size_t   slot = 0u;
    if (!summa_kv_scm__acquire(&args->value[0], &db, &slot))
        return summa_kv_scm__err("kv-compact!", "invalid or closed kv handle");
    SummaKvStatus st = summa_kv_compact(db);
    summa_kv_scm__release(slot);
    if (st != SUMMA_KV_OK)
        return summa_kv_scm__err("kv-compact!", summa_kv_status_str(st));
    *out = summa_make_scheme_boolean(true);
    return summa_success();
}

static SummaSchemeError summa_kv_scm_sync([[maybe_unused]] const SummaSchemeEnvironment env,
                                          const SummaList                               args,
                                          [[maybe_unused]] void*                        userdata,
                                          SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_kv_scm__err("kv-sync!", "expects (db)");
    SummaKv* db   = nullptr;
    size_t   slot = 0u;
    if (!summa_kv_scm__acquire(&args->value[0], &db, &slot))
        return summa_kv_scm__err("kv-sync!", "invalid or closed kv handle");
    SummaKvStatus st = summa_kv_sync(db);
    summa_kv_scm__release(slot);
    if (st != SUMMA_KV_OK)
        return summa_kv_scm__err("kv-sync!", summa_kv_status_str(st));
    *out = summa_make_scheme_boolean(true);
    return summa_success();
}

static SummaSchemeError summa_kv_scm_stats([[maybe_unused]] const SummaSchemeEnvironment env,
                                           const SummaList                               args,
                                           [[maybe_unused]] void*                        userdata,
                                           SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_kv_scm__err("kv-stats", "expects (db)");
    SummaKv* db   = nullptr;
    size_t   slot = 0u;
    if (!summa_kv_scm__acquire(&args->value[0], &db, &slot))
        return summa_kv_scm__err("kv-stats", "invalid or closed kv handle");
    SummaKvStats  stats = {0};
    SummaKvStatus st    = summa_kv_stats(db, &stats);
    summa_kv_scm__release(slot);
    if (st != SUMMA_KV_OK)
        return summa_kv_scm__err("kv-stats", summa_kv_status_str(st));

    SummaSchemeValue res = summa_make_scheme_null();
    res                  = summa_scheme_pair_make(
        summa_scheme_pair_make(summa_make_scheme_symbol("in-memory"), summa_make_scheme_boolean(stats.in_memory)),
        res);
    res = summa_scheme_pair_make(
        summa_scheme_pair_make(summa_make_scheme_symbol("encrypted"), summa_make_scheme_boolean(stats.encrypted)),
        res);
    res =
        summa_scheme_pair_make(summa_scheme_pair_make(summa_make_scheme_symbol("recovered-torn-bytes"),
                                                      summa_make_scheme_integer((int64_t)stats.recovered_torn_bytes)),
                               res);
    res = summa_scheme_pair_make(summa_scheme_pair_make(summa_make_scheme_symbol("compactions"),
                                                        summa_make_scheme_integer((int64_t)stats.compactions)),
                                 res);
    res = summa_scheme_pair_make(summa_scheme_pair_make(summa_make_scheme_symbol("total-commits"),
                                                        summa_make_scheme_integer((int64_t)stats.total_commits)),
                                 res);
    res = summa_scheme_pair_make(summa_scheme_pair_make(summa_make_scheme_symbol("dead-records"),
                                                        summa_make_scheme_integer((int64_t)stats.dead_records)),
                                 res);
    res = summa_scheme_pair_make(summa_scheme_pair_make(summa_make_scheme_symbol("wal-bytes"),
                                                        summa_make_scheme_integer((int64_t)stats.wal_bytes)),
                                 res);
    res = summa_scheme_pair_make(summa_scheme_pair_make(summa_make_scheme_symbol("live-bytes"),
                                                        summa_make_scheme_integer((int64_t)stats.live_bytes)),
                                 res);
    res = summa_scheme_pair_make(summa_scheme_pair_make(summa_make_scheme_symbol("live-keys"),
                                                        summa_make_scheme_integer((int64_t)stats.live_keys)),
                                 res);

    *out = res;
    return summa_success();
}

/* ── Registration & Shutdown ──────────────────────────────────────────────── */

bool summa_kv_scheme_register(SummaSchemeEnvironment env) {
    if (!env)
        return false;

    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"kv-open", summa_kv_scm_open},
        {"kv-close!", summa_kv_scm_close},
        {"kv-put!", summa_kv_scm_put},
        {"kv-get", summa_kv_scm_get},
        {"kv-get-bytes", summa_kv_scm_get_bytes},
        {"kv-exists?", summa_kv_scm_exists},
        {"kv-delete!", summa_kv_scm_delete},
        {"kv-batch!", summa_kv_scm_batch},
        {"kv-prefix", summa_kv_scm_prefix},
        {"kv-range", summa_kv_scm_range},
        {"kv-keys", summa_kv_scm_keys},
        {"kv-compact!", summa_kv_scm_compact},
        {"kv-sync!", summa_kv_scm_sync},
        {"kv-stats", summa_kv_scm_stats},
    };

    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had)
            return false;
    }
    return true;
}

void summa_kv_scheme_shutdown_all(void) {
    SummaKv* to_close[SUMMA_KV_SCM_MAX_HANDLES] = {0};
    size_t   n                                  = 0u;

    pthread_mutex_lock(&SUMMA_KV_SCM_MU);
    for (size_t i = 0u; i < SUMMA_KV_SCM_MAX_HANDLES; ++i) {
        if (SUMMA_KV_SCM_SLOTS[i].used && SUMMA_KV_SCM_SLOTS[i].db && SUMMA_KV_SCM_SLOTS[i].active == 0u) {
            to_close[n++]                 = SUMMA_KV_SCM_SLOTS[i].db;
            SUMMA_KV_SCM_SLOTS[i].db      = nullptr;
            SUMMA_KV_SCM_SLOTS[i].used    = false;
            SUMMA_KV_SCM_SLOTS[i].closing = false;
        }
    }
    pthread_mutex_unlock(&SUMMA_KV_SCM_MU);

    for (size_t i = 0u; i < n; ++i)
        summa_kv_close(to_close[i]);
}

#endif /* SUMMA_KV_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_KV_SCHEME_IMPLEMENTATION */
