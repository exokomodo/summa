#ifndef SUMMA_TAR_SCHEME_H
#define SUMMA_TAR_SCHEME_H

/*
 * summa/tar/tar_scheme.h — (summa tar) R7RS Scheme bindings for summa/tar.
 *
 * Exposes:
 *   tar-path-safe?, tar-encode, tar-decode, tar-gz-encode, tar-gz-decode
 *
 * Zero external dependencies. C23.
 * Define SUMMA_DEFLATE_IMPLEMENTATION, SUMMA_TAR_IMPLEMENTATION,
 * SUMMA_SCHEME_IMPLEMENTATION, and SUMMA_TAR_SCHEME_IMPLEMENTATION in one
 * translation unit before including.
 */

#include <stdbool.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
#include <summa/tar/tar.h>

bool summa_tar_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_TAR_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_TAR_SCHEME_IMPLEMENTATION
#ifndef SUMMA_TAR_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_TAR_SCHEME_IMPLEMENTATION_ONCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool summa_tar_scm__is_sym(const SummaSchemeValue* v, const char* name) {
    return v && v->type == SummaSchemeSymbolType && v->value.symbol.value &&
           strcmp(v->value.symbol.value->value, name) == 0;
}

static bool summa_tar_scm__type_from_sym(const SummaSchemeValue* v, SummaTarEntryType* out) {
    if (summa_tar_scm__is_sym(v, "file")) {
        *out = SUMMA_TAR_TYPE_FILE;
        return true;
    }
    if (summa_tar_scm__is_sym(v, "dir")) {
        *out = SUMMA_TAR_TYPE_DIR;
        return true;
    }
    if (summa_tar_scm__is_sym(v, "symlink")) {
        *out = SUMMA_TAR_TYPE_SYMLINK;
        return true;
    }
    if (summa_tar_scm__is_sym(v, "hardlink")) {
        *out = SUMMA_TAR_TYPE_HARDLINK;
        return true;
    }
    if (summa_tar_scm__is_sym(v, "fifo")) {
        *out = SUMMA_TAR_TYPE_FIFO;
        return true;
    }
    if (summa_tar_scm__is_sym(v, "chardev")) {
        *out = SUMMA_TAR_TYPE_CHARDEV;
        return true;
    }
    if (summa_tar_scm__is_sym(v, "blockdev")) {
        *out = SUMMA_TAR_TYPE_BLOCKDEV;
        return true;
    }
    return false;
}

static const char* summa_tar_scm__type_to_sym(SummaTarEntryType t) {
    switch (t) {
    case SUMMA_TAR_TYPE_FILE:
        return "file";
    case SUMMA_TAR_TYPE_HARDLINK:
        return "hardlink";
    case SUMMA_TAR_TYPE_SYMLINK:
        return "symlink";
    case SUMMA_TAR_TYPE_CHARDEV:
        return "chardev";
    case SUMMA_TAR_TYPE_BLOCKDEV:
        return "blockdev";
    case SUMMA_TAR_TYPE_DIR:
        return "dir";
    case SUMMA_TAR_TYPE_FIFO:
        return "fifo";
    }
    return "file";
}

static bool summa_tar_scm__parse_encode_opts(const SummaSchemeValue* opts_val,
                                             SummaTarEncodeOptions*  out,
                                             char*                   err_buf,
                                             size_t                  err_cap) {
    *out                 = summa_tar_encode_options_default();
    SummaSchemeValue cur = *opts_val;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* kv = &cur.value.pair->car;
        if (kv->type != SummaSchemePairType || !kv->value.pair) {
            snprintf(err_buf, err_cap, "options must be an alist");
            return false;
        }
        const SummaSchemeValue* k = &kv->value.pair->car;
        const SummaSchemeValue* v = &kv->value.pair->cdr;
        if (summa_tar_scm__is_sym(k, "force-pax")) {
            if (v->type != SummaSchemeBooleanType) {
                snprintf(err_buf, err_cap, "force-pax must be boolean");
                return false;
            }
            out->force_pax = v->value.boolean.value;
        } else if (summa_tar_scm__is_sym(k, "gzip-level")) {
            if (v->type != SummaSchemeIntegerType || v->value.integer.value < -1 || v->value.integer.value > 9) {
                snprintf(err_buf, err_cap, "gzip-level must be integer in -1..9");
                return false;
            }
            out->gzip_level = (int)v->value.integer.value;
        }
        cur = cur.value.pair->cdr;
    }
    if (cur.type != SummaSchemeNullType) {
        snprintf(err_buf, err_cap, "options must be a proper alist");
        return false;
    }
    return true;
}

static bool summa_tar_scm__parse_decode_opts(const SummaSchemeValue* opts_val,
                                             SummaTarDecodeOptions*  out,
                                             char*                   err_buf,
                                             size_t                  err_cap) {
    *out                 = summa_tar_decode_options_default();
    SummaSchemeValue cur = *opts_val;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* kv = &cur.value.pair->car;
        if (kv->type != SummaSchemePairType || !kv->value.pair) {
            snprintf(err_buf, err_cap, "options must be an alist");
            return false;
        }
        const SummaSchemeValue* k = &kv->value.pair->car;
        const SummaSchemeValue* v = &kv->value.pair->cdr;
        if (summa_tar_scm__is_sym(k, "reject-unsafe-paths")) {
            if (v->type != SummaSchemeBooleanType) {
                snprintf(err_buf, err_cap, "reject-unsafe-paths must be boolean");
                return false;
            }
            out->reject_unsafe_paths = v->value.boolean.value;
        } else if (summa_tar_scm__is_sym(k, "strict-eof")) {
            if (v->type != SummaSchemeBooleanType) {
                snprintf(err_buf, err_cap, "strict-eof must be boolean");
                return false;
            }
            out->strict_eof = v->value.boolean.value;
        } else if (summa_tar_scm__is_sym(k, "max-entries")) {
            if (v->type != SummaSchemeIntegerType || v->value.integer.value < 0) {
                snprintf(err_buf, err_cap, "max-entries must be non-negative integer");
                return false;
            }
            out->max_entries = (size_t)v->value.integer.value;
        } else if (summa_tar_scm__is_sym(k, "max-entry-bytes")) {
            if (v->type != SummaSchemeIntegerType || v->value.integer.value < 0) {
                snprintf(err_buf, err_cap, "max-entry-bytes must be non-negative integer");
                return false;
            }
            out->max_entry_bytes = (size_t)v->value.integer.value;
        } else if (summa_tar_scm__is_sym(k, "max-total-bytes")) {
            if (v->type != SummaSchemeIntegerType || v->value.integer.value < 0) {
                snprintf(err_buf, err_cap, "max-total-bytes must be non-negative integer");
                return false;
            }
            out->max_total_bytes = (size_t)v->value.integer.value;
        }
        cur = cur.value.pair->cdr;
    }
    if (cur.type != SummaSchemeNullType) {
        snprintf(err_buf, err_cap, "options must be a proper alist");
        return false;
    }
    return true;
}

static bool
summa_tar_scm__parse_entries(const SummaSchemeValue* list_val, SummaTarArchive* ar, char* err_buf, size_t err_cap) {
    SummaSchemeValue cur = *list_val;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* entry_val = &cur.value.pair->car;
        SummaTarEntry           entry;
        memset(&entry, 0, sizeof(entry));
        entry.type        = SUMMA_TAR_TYPE_FILE;
        bool     has_mode = false;
        uint8_t* tmp_data = nullptr;

        SummaSchemeValue ecur = *entry_val;
        while (ecur.type == SummaSchemePairType && ecur.value.pair) {
            const SummaSchemeValue* kv = &ecur.value.pair->car;
            if (kv->type != SummaSchemePairType || !kv->value.pair) {
                free(tmp_data);
                snprintf(err_buf, err_cap, "entry must be an alist");
                return false;
            }
            const SummaSchemeValue* k = &kv->value.pair->car;
            const SummaSchemeValue* v = &kv->value.pair->cdr;

            if (summa_tar_scm__is_sym(k, "name")) {
                if (v->type != SummaSchemeStringType || !v->value.string.value) {
                    free(tmp_data);
                    snprintf(err_buf, err_cap, "entry name must be a string");
                    return false;
                }
                entry.name = v->value.string.value->value;
            } else if (summa_tar_scm__is_sym(k, "type")) {
                if (!summa_tar_scm__type_from_sym(v, &entry.type)) {
                    free(tmp_data);
                    snprintf(err_buf, err_cap, "invalid entry type symbol");
                    return false;
                }
            } else if (summa_tar_scm__is_sym(k, "data")) {
                free(tmp_data);
                tmp_data = nullptr;
                if (v->type == SummaSchemeBytevectorType && v->value.bytevector.value) {
                    entry.data = v->value.bytevector.value->data;
                    entry.size = v->value.bytevector.value->length;
                } else if (v->type == SummaSchemeStringType && v->value.string.value) {
                    size_t slen = v->value.string.value->length;
                    if (slen > 0u) {
                        tmp_data = (uint8_t*)malloc(slen);
                        if (!tmp_data) {
                            snprintf(err_buf, err_cap, "out of memory");
                            return false;
                        }
                        memcpy(tmp_data, v->value.string.value->value, slen);
                    }
                    entry.data = tmp_data;
                    entry.size = slen;
                } else {
                    snprintf(err_buf, err_cap, "entry data must be a bytevector or string");
                    return false;
                }
            } else if (summa_tar_scm__is_sym(k, "mode")) {
                if (v->type != SummaSchemeIntegerType || v->value.integer.value < 0) {
                    free(tmp_data);
                    snprintf(err_buf, err_cap, "entry mode must be a non-negative integer");
                    return false;
                }
                entry.mode = (uint32_t)v->value.integer.value;
                has_mode   = true;
            } else if (summa_tar_scm__is_sym(k, "mtime")) {
                if (v->type != SummaSchemeIntegerType) {
                    free(tmp_data);
                    snprintf(err_buf, err_cap, "entry mtime must be an integer");
                    return false;
                }
                entry.mtime = v->value.integer.value;
            } else if (summa_tar_scm__is_sym(k, "uid")) {
                if (v->type != SummaSchemeIntegerType || v->value.integer.value < 0) {
                    free(tmp_data);
                    snprintf(err_buf, err_cap, "entry uid must be a non-negative integer");
                    return false;
                }
                entry.uid = (uint64_t)v->value.integer.value;
            } else if (summa_tar_scm__is_sym(k, "gid")) {
                if (v->type != SummaSchemeIntegerType || v->value.integer.value < 0) {
                    free(tmp_data);
                    snprintf(err_buf, err_cap, "entry gid must be a non-negative integer");
                    return false;
                }
                entry.gid = (uint64_t)v->value.integer.value;
            } else if (summa_tar_scm__is_sym(k, "uname")) {
                if (v->type != SummaSchemeStringType || !v->value.string.value) {
                    free(tmp_data);
                    snprintf(err_buf, err_cap, "entry uname must be a string");
                    return false;
                }
                entry.uname = v->value.string.value->value;
            } else if (summa_tar_scm__is_sym(k, "gname")) {
                if (v->type != SummaSchemeStringType || !v->value.string.value) {
                    free(tmp_data);
                    snprintf(err_buf, err_cap, "entry gname must be a string");
                    return false;
                }
                entry.gname = v->value.string.value->value;
            } else if (summa_tar_scm__is_sym(k, "linkname")) {
                if (v->type != SummaSchemeStringType || !v->value.string.value) {
                    free(tmp_data);
                    snprintf(err_buf, err_cap, "entry linkname must be a string");
                    return false;
                }
                entry.linkname = v->value.string.value->value;
            }
            ecur = ecur.value.pair->cdr;
        }
        if (ecur.type != SummaSchemeNullType) {
            free(tmp_data);
            snprintf(err_buf, err_cap, "entry must be a proper alist");
            return false;
        }
        if (!entry.name || entry.name[0] == '\0') {
            free(tmp_data);
            snprintf(err_buf, err_cap, "entry missing required name");
            return false;
        }
        if ((entry.type == SUMMA_TAR_TYPE_SYMLINK || entry.type == SUMMA_TAR_TYPE_HARDLINK) &&
            (!entry.linkname || entry.linkname[0] == '\0')) {
            free(tmp_data);
            snprintf(err_buf, err_cap, "symlink/hardlink entry missing required linkname");
            return false;
        }
        if (!has_mode) {
            if (entry.type == SUMMA_TAR_TYPE_DIR) {
                entry.mode = 0755u;
            } else if (entry.type == SUMMA_TAR_TYPE_SYMLINK) {
                entry.mode = 0777u;
            } else {
                entry.mode = 0644u;
            }
        }
        if (entry.type != SUMMA_TAR_TYPE_FILE) {
            entry.data = nullptr;
            entry.size = 0u;
        }

        SummaTarError err = summa_tar_archive_add_entry(ar, &entry);
        free(tmp_data);
        if (err != SUMMA_TAR_OK) {
            snprintf(err_buf, err_cap, "%s", summa_tar_error_str(err));
            return false;
        }
        cur = cur.value.pair->cdr;
    }
    if (cur.type != SummaSchemeNullType) {
        snprintf(err_buf, err_cap, "entries must be a proper list");
        return false;
    }
    return true;
}

static bool summa_tar_scm__push_kv(SummaSchemeValue* alist, const char* key, SummaSchemeValue val) {
    SummaSchemeValue pair = summa_scheme_pair_make(summa_make_scheme_symbol(key), val);
    *alist                = summa_scheme_pair_make(pair, *alist);
    return true;
}

static bool summa_tar_scm__archive_to_scheme(const SummaTarArchive* ar, SummaSchemeValue* out) {
    SummaSchemeValue result = summa_make_scheme_null();
    for (size_t i = ar->count; i > 0u; --i) {
        const SummaTarEntry* e     = &ar->entries[i - 1u];
        SummaSchemeValue     alist = summa_make_scheme_null();

        SummaSchemeBytevectorData bv = summa_scheme_bytevector_make_from_bytes(e->data, e->size);
        if (!bv) {
            summa_scheme_value_free(&alist);
            summa_scheme_value_free(&result);
            return false;
        }
        summa_tar_scm__push_kv(&alist, "data", summa_make_scheme_bytevector(bv));
        summa_tar_scm__push_kv(&alist, "size", summa_make_scheme_integer((int64_t)e->size));

        if (e->gname && e->gname[0] != '\0') {
            SummaString gs = summa_scheme_string_make_n(e->gname, strlen(e->gname));
            if (!gs) {
                summa_scheme_value_free(&alist);
                summa_scheme_value_free(&result);
                return false;
            }
            summa_tar_scm__push_kv(
                &alist, "gname", (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = gs}});
        }
        if (e->uname && e->uname[0] != '\0') {
            SummaString us = summa_scheme_string_make_n(e->uname, strlen(e->uname));
            if (!us) {
                summa_scheme_value_free(&alist);
                summa_scheme_value_free(&result);
                return false;
            }
            summa_tar_scm__push_kv(
                &alist, "uname", (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = us}});
        }
        if (e->linkname && e->linkname[0] != '\0') {
            SummaString ls = summa_scheme_string_make_n(e->linkname, strlen(e->linkname));
            if (!ls) {
                summa_scheme_value_free(&alist);
                summa_scheme_value_free(&result);
                return false;
            }
            summa_tar_scm__push_kv(
                &alist, "linkname", (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = ls}});
        }
        summa_tar_scm__push_kv(&alist, "gid", summa_make_scheme_integer((int64_t)e->gid));
        summa_tar_scm__push_kv(&alist, "uid", summa_make_scheme_integer((int64_t)e->uid));
        summa_tar_scm__push_kv(&alist, "mtime", summa_make_scheme_integer(e->mtime));
        summa_tar_scm__push_kv(&alist, "mode", summa_make_scheme_integer((int64_t)e->mode));
        summa_tar_scm__push_kv(&alist, "type", summa_make_scheme_symbol(summa_tar_scm__type_to_sym(e->type)));

        SummaString ns = summa_scheme_string_make_n(e->name, strlen(e->name));
        if (!ns) {
            summa_scheme_value_free(&alist);
            summa_scheme_value_free(&result);
            return false;
        }
        summa_tar_scm__push_kv(
            &alist, "name", (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = ns}});

        result = summa_scheme_pair_make(alist, result);
    }
    *out = result;
    return true;
}

/* ── Natives ──────────────────────────────────────────────────────────────── */

static SummaSchemeError summa_tar_scm_path_safe_p([[maybe_unused]] const SummaSchemeEnvironment env,
                                                  const SummaList                               args,
                                                  [[maybe_unused]] void*                        userdata,
                                                  SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("tar-path-safe? - expects (string)");
    }
    const char* s = args->value[0].value.string.value->value;
    *out          = summa_make_scheme_boolean(summa_tar_path_is_safe(s));
    return summa_success();
}

static SummaSchemeError
summa_tar_scm__encode_common(const SummaList args, bool gzip, const char* proc_name, SummaSchemeValue* out) {
    if (!args || (args->length != 1u && args->length != 2u)) {
        char msg[128];
        snprintf(msg, sizeof(msg), "%s - expects (entries [opts])", proc_name);
        return summa_make_error(msg);
    }
    SummaTarEncodeOptions opts = summa_tar_encode_options_default();
    char                  err_buf[256];
    if (args->length == 2u && !summa_tar_scm__parse_encode_opts(&args->value[1], &opts, err_buf, sizeof(err_buf))) {
        char msg[320];
        snprintf(msg, sizeof(msg), "%s - %s", proc_name, err_buf);
        return summa_make_error(msg);
    }
    SummaTarArchive ar;
    summa_tar_archive_init(&ar);
    if (!summa_tar_scm__parse_entries(&args->value[0], &ar, err_buf, sizeof(err_buf))) {
        summa_tar_archive_free(&ar);
        char msg[320];
        snprintf(msg, sizeof(msg), "%s - %s", proc_name, err_buf);
        return summa_make_error(msg);
    }
    SummaTarBuffer buf = {0};
    SummaTarError  err = gzip ? summa_tar_gz_encode(&ar, &opts, &buf) : summa_tar_encode(&ar, &opts, &buf);
    summa_tar_archive_free(&ar);
    if (err != SUMMA_TAR_OK) {
        char msg[160];
        snprintf(msg, sizeof(msg), "%s - %s", proc_name, summa_tar_error_str(err));
        return summa_make_error(msg);
    }
    SummaSchemeBytevectorData bv = summa_scheme_bytevector_make_from_bytes(buf.data, buf.len);
    summa_tar_buffer_free(&buf);
    if (!bv) {
        char msg[128];
        snprintf(msg, sizeof(msg), "%s - out of memory", proc_name);
        return summa_make_error(msg);
    }
    *out = summa_make_scheme_bytevector(bv);
    return summa_success();
}

static SummaSchemeError
summa_tar_scm__decode_common(const SummaList args, bool gzip, const char* proc_name, SummaSchemeValue* out) {
    if (!args || (args->length != 1u && args->length != 2u)) {
        char msg[128];
        snprintf(msg, sizeof(msg), "%s - expects (bytevector [opts])", proc_name);
        return summa_make_error(msg);
    }
    if (args->value[0].type != SummaSchemeBytevectorType || !args->value[0].value.bytevector.value) {
        char msg[128];
        snprintf(msg, sizeof(msg), "%s - expected bytevector", proc_name);
        return summa_make_error(msg);
    }
    SummaTarDecodeOptions opts = summa_tar_decode_options_default();
    char                  err_buf[256];
    if (args->length == 2u && !summa_tar_scm__parse_decode_opts(&args->value[1], &opts, err_buf, sizeof(err_buf))) {
        char msg[320];
        snprintf(msg, sizeof(msg), "%s - %s", proc_name, err_buf);
        return summa_make_error(msg);
    }
    SummaSchemeBytevectorData bv = args->value[0].value.bytevector.value;
    SummaTarArchive           ar;
    summa_tar_archive_init(&ar);
    SummaTarError err = gzip ? summa_tar_gz_decode(bv->data, bv->length, &opts, &ar)
                             : summa_tar_decode(bv->data, bv->length, &opts, &ar);
    if (err != SUMMA_TAR_OK) {
        char msg[160];
        snprintf(msg, sizeof(msg), "%s - %s", proc_name, summa_tar_error_str(err));
        return summa_make_error(msg);
    }
    bool ok = summa_tar_scm__archive_to_scheme(&ar, out);
    summa_tar_archive_free(&ar);
    if (!ok) {
        char msg[128];
        snprintf(msg, sizeof(msg), "%s - out of memory", proc_name);
        return summa_make_error(msg);
    }
    return summa_success();
}

static SummaSchemeError summa_tar_scm_encode([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    return summa_tar_scm__encode_common(args, false, "tar-encode", out);
}

static SummaSchemeError summa_tar_scm_decode([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    return summa_tar_scm__decode_common(args, false, "tar-decode", out);
}

static SummaSchemeError summa_tar_scm_gz_encode([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                [[maybe_unused]] void*                        userdata,
                                                SummaSchemeValue*                             out) {
    return summa_tar_scm__encode_common(args, true, "tar-gz-encode", out);
}

static SummaSchemeError summa_tar_scm_gz_decode([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                [[maybe_unused]] void*                        userdata,
                                                SummaSchemeValue*                             out) {
    return summa_tar_scm__decode_common(args, true, "tar-gz-decode", out);
}

bool summa_tar_scheme_register(SummaSchemeEnvironment env) {
    if (!env) {
        return false;
    }

    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"tar-path-safe?", summa_tar_scm_path_safe_p},
        {"tar-encode", summa_tar_scm_encode},
        {"tar-decode", summa_tar_scm_decode},
        {"tar-gz-encode", summa_tar_scm_gz_encode},
        {"tar-gz-decode", summa_tar_scm_gz_decode},
    };

    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had) {
            return false;
        }
    }
    return true;
}

#endif /* SUMMA_TAR_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_TAR_SCHEME_IMPLEMENTATION */
