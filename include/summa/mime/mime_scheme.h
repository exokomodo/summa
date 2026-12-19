#ifndef SUMMA_MIME_SCHEME_H
#define SUMMA_MIME_SCHEME_H

/*
 * summa/mime/mime_scheme.h — (summa mime) pure functional R7RS Scheme bindings.
 *
 * Exposes:
 *   mime-from-extension, mime-extension-for-type, mime-sniff,
 *   mime-parse-media-type, mime-parse-disposition,
 *   mime-qp-encode, mime-qp-decode,
 *   mime-encode-word, mime-decode-words,
 *   mime-multipart-parse, mime-multipart-write
 *
 * Zero external dependencies. C23.
 * Define SUMMA_MIME_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_MIME_SCHEME_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
#include <summa/mime/mime.h>

bool summa_mime_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_MIME_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_MIME_SCHEME_IMPLEMENTATION
#ifndef SUMMA_MIME_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_MIME_SCHEME_IMPLEMENTATION_ONCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool summa_mime_scm__make_str(const char* s, size_t len, SummaSchemeValue* out) {
    SummaString ss = summa_scheme_string_make_n(s ? s : "", len);
    if (!ss) {
        return false;
    }
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = ss}};
    return true;
}

static bool summa_mime_scm__make_bv(const uint8_t* data, size_t len, SummaSchemeValue* out) {
    SummaSchemeBytevectorData bv = summa_scheme_bytevector_make_from_bytes(data, len);
    if (!bv) {
        return false;
    }
    *out = summa_make_scheme_bytevector(bv);
    return true;
}

static bool summa_mime_scm__extract_bytes(const SummaSchemeValue* v, const uint8_t** out_data, size_t* out_len) {
    if (!v || !out_data || !out_len) {
        return false;
    }
    if (v->type == SummaSchemeStringType && v->value.string.value) {
        *out_data = (const uint8_t*)(v->value.string.value->value ? v->value.string.value->value : "");
        *out_len  = v->value.string.value->length;
        return true;
    }
    if (v->type == SummaSchemeBytevectorType && v->value.bytevector.value) {
        *out_data = v->value.bytevector.value->data;
        *out_len  = v->value.bytevector.value->length;
        return true;
    }
    return false;
}

static bool summa_mime_scm__is_sym(const SummaSchemeValue* v, const char* name) {
    return v && v->type == SummaSchemeSymbolType && v->value.symbol.value &&
           strcmp(v->value.symbol.value->value, name) == 0;
}

static void summa_mime_scm__push_kv(SummaSchemeValue* alist, const char* key, SummaSchemeValue val) {
    *alist = summa_scheme_pair_make(summa_scheme_pair_make(summa_make_scheme_symbol(key), val), *alist);
}

static SummaSchemeError summa_mime_scm__err(const char* fn, SummaMimeStatus st) {
    char msg[256];
    snprintf(msg, sizeof(msg), "%s - %.128s", fn, summa_mime_status_str(st));
    return summa_make_error(msg);
}

static bool summa_mime_scm__params_to_alist(const SummaMimeParam* params, size_t count, SummaSchemeValue* out) {
    SummaSchemeValue list = summa_make_scheme_null();
    for (size_t i = count; i > 0u; --i) {
        const SummaMimeParam* p  = &params[i - 1u];
        SummaSchemeValue      kv = summa_make_scheme_unspecified();
        SummaSchemeValue      vv = summa_make_scheme_unspecified();
        if (!summa_mime_scm__make_str(p->name, p->name_len, &kv) ||
            !summa_mime_scm__make_str(p->value, p->value_len, &vv)) {
            summa_scheme_value_free(&kv);
            summa_scheme_value_free(&vv);
            summa_scheme_value_free(&list);
            return false;
        }
        list = summa_scheme_pair_make(summa_scheme_pair_make(kv, vv), list);
    }
    *out = list;
    return true;
}

/* ── Natives ──────────────────────────────────────────────────────────────── */

static SummaSchemeError summa_mime_scm_from_ext([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                [[maybe_unused]] void*                        userdata,
                                                SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("mime-from-extension - expects (path-or-ext)");
    }
    const char* t = summa_mime_from_extension(args->value[0].value.string.value->value);
    return summa_mime_scm__make_str(t, strlen(t), out) ? summa_success() : summa_make_error("out of memory");
}

static SummaSchemeError summa_mime_scm_ext_for_type([[maybe_unused]] const SummaSchemeEnvironment env,
                                                    const SummaList                               args,
                                                    [[maybe_unused]] void*                        userdata,
                                                    SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("mime-extension-for-type - expects (media-type)");
    }
    const char* ext = summa_mime_extension_for_type(args->value[0].value.string.value->value);
    if (!ext) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    return summa_mime_scm__make_str(ext, strlen(ext), out) ? summa_success() : summa_make_error("out of memory");
}

static SummaSchemeError summa_mime_scm_sniff([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    const uint8_t* data = nullptr;
    size_t         len  = 0u;
    if (!args || args->length != 1u || !summa_mime_scm__extract_bytes(&args->value[0], &data, &len)) {
        return summa_make_error("mime-sniff - expects (string-or-bytevector)");
    }
    const char* t = summa_mime_sniff(data, len);
    return summa_mime_scm__make_str(t, strlen(t), out) ? summa_success() : summa_make_error("out of memory");
}

static SummaSchemeError summa_mime_scm_parse_media_type([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        [[maybe_unused]] void*                        userdata,
                                                        SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("mime-parse-media-type - expects (str)");
    }
    SummaString        s  = args->value[0].value.string.value;
    SummaMimeMediaType mt = {0};
    SummaMimeStatus    st = summa_mime_parse_media_type(s->value, s->length, &mt);
    if (st != SUMMA_MIME_OK) {
        return summa_mime_scm__err("mime-parse-media-type", st);
    }
    SummaSchemeValue tv = summa_make_scheme_unspecified();
    SummaSchemeValue sv = summa_make_scheme_unspecified();
    SummaSchemeValue pv = summa_make_scheme_unspecified();
    bool             ok = summa_mime_scm__make_str(mt.type, strlen(mt.type), &tv) &&
                          summa_mime_scm__make_str(mt.subtype, strlen(mt.subtype), &sv) &&
                          summa_mime_scm__params_to_alist(mt.params, mt.param_count, &pv);
    summa_mime_media_type_free(&mt);
    if (!ok) {
        summa_scheme_value_free(&tv);
        summa_scheme_value_free(&sv);
        summa_scheme_value_free(&pv);
        return summa_make_error("mime-parse-media-type - out of memory");
    }
    SummaSchemeValue alist = summa_make_scheme_null();
    summa_mime_scm__push_kv(&alist, "params", pv);
    summa_mime_scm__push_kv(&alist, "subtype", sv);
    summa_mime_scm__push_kv(&alist, "type", tv);
    *out = alist;
    return summa_success();
}

static SummaSchemeError summa_mime_scm_parse_disposition([[maybe_unused]] const SummaSchemeEnvironment env,
                                                         const SummaList                               args,
                                                         [[maybe_unused]] void*                        userdata,
                                                         SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("mime-parse-disposition - expects (str)");
    }
    SummaString          s    = args->value[0].value.string.value;
    SummaMimeDisposition disp = {0};
    SummaMimeStatus      st   = summa_mime_parse_disposition(s->value, s->length, &disp);
    if (st != SUMMA_MIME_OK) {
        return summa_mime_scm__err("mime-parse-disposition", st);
    }
    const char*      fn = summa_mime_disposition_filename(&disp);
    SummaSchemeValue dv = summa_make_scheme_unspecified();
    SummaSchemeValue fv = summa_make_scheme_boolean(false);
    SummaSchemeValue pv = summa_make_scheme_unspecified();
    bool             ok = summa_mime_scm__make_str(disp.disposition, strlen(disp.disposition), &dv) &&
                          (!fn || summa_mime_scm__make_str(fn, strlen(fn), &fv)) &&
                          summa_mime_scm__params_to_alist(disp.params, disp.param_count, &pv);
    summa_mime_disposition_free(&disp);
    if (!ok) {
        summa_scheme_value_free(&dv);
        summa_scheme_value_free(&fv);
        summa_scheme_value_free(&pv);
        return summa_make_error("mime-parse-disposition - out of memory");
    }
    SummaSchemeValue alist = summa_make_scheme_null();
    summa_mime_scm__push_kv(&alist, "params", pv);
    summa_mime_scm__push_kv(&alist, "filename", fv);
    summa_mime_scm__push_kv(&alist, "disposition", dv);
    *out = alist;
    return summa_success();
}

static SummaSchemeError summa_mime_scm_qp_encode([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    const uint8_t* data = nullptr;
    size_t         len  = 0u;
    if (!args || (args->length != 1u && args->length != 2u) ||
        !summa_mime_scm__extract_bytes(&args->value[0], &data, &len)) {
        return summa_make_error("mime-qp-encode - expects (data [q-mode?])");
    }
    bool            qmode = (args->length == 2u) && summa_scheme_truthy(&args->value[1]);
    SummaMimeBuffer buf   = {0};
    SummaMimeStatus st    = summa_mime_qp_encode(data, len, qmode, &buf);
    if (st != SUMMA_MIME_OK) {
        return summa_mime_scm__err("mime-qp-encode", st);
    }
    bool ok = summa_mime_scm__make_str(buf.data ? (const char*)buf.data : "", buf.len, out);
    summa_mime_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("mime-qp-encode - out of memory");
}

static SummaSchemeError summa_mime_scm_qp_decode([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    const uint8_t* data = nullptr;
    size_t         len  = 0u;
    if (!args || (args->length != 1u && args->length != 2u) ||
        !summa_mime_scm__extract_bytes(&args->value[0], &data, &len)) {
        return summa_make_error("mime-qp-decode - expects (str [q-mode?])");
    }
    bool            qmode = (args->length == 2u) && summa_scheme_truthy(&args->value[1]);
    SummaMimeBuffer buf   = {0};
    SummaMimeStatus st    = summa_mime_qp_decode(data, len, qmode, &buf);
    if (st != SUMMA_MIME_OK) {
        return summa_mime_scm__err("mime-qp-decode", st);
    }
    bool ok = summa_mime_scm__make_bv(buf.data, buf.len, out);
    summa_mime_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("mime-qp-decode - out of memory");
}

static SummaSchemeError summa_mime_scm_encode_word([[maybe_unused]] const SummaSchemeEnvironment env,
                                                   const SummaList                               args,
                                                   [[maybe_unused]] void*                        userdata,
                                                   SummaSchemeValue*                             out) {
    if (!args || (args->length != 1u && args->length != 2u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("mime-encode-word - expects (str [base64?])");
    }
    bool            b64 = (args->length == 2u) ? summa_scheme_truthy(&args->value[1]) : true;
    SummaString     s   = args->value[0].value.string.value;
    SummaMimeBuffer buf = {0};
    SummaMimeStatus st  = summa_mime_encode_word(s->value, s->length, b64, &buf);
    if (st != SUMMA_MIME_OK) {
        return summa_mime_scm__err("mime-encode-word", st);
    }
    bool ok = summa_mime_scm__make_str(buf.data ? (const char*)buf.data : "", buf.len, out);
    summa_mime_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("mime-encode-word - out of memory");
}

static SummaSchemeError summa_mime_scm_decode_words([[maybe_unused]] const SummaSchemeEnvironment env,
                                                    const SummaList                               args,
                                                    [[maybe_unused]] void*                        userdata,
                                                    SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("mime-decode-words - expects (str)");
    }
    SummaString     s   = args->value[0].value.string.value;
    SummaMimeBuffer buf = {0};
    SummaMimeStatus st  = summa_mime_decode_words(s->value, s->length, &buf);
    if (st != SUMMA_MIME_OK) {
        return summa_mime_scm__err("mime-decode-words", st);
    }
    bool ok = summa_mime_scm__make_str(buf.data ? (const char*)buf.data : "", buf.len, out);
    summa_mime_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("mime-decode-words - out of memory");
}

static SummaSchemeError summa_mime_scm_mp_parse([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                [[maybe_unused]] void*                        userdata,
                                                SummaSchemeValue*                             out) {
    const uint8_t* data = nullptr;
    size_t         len  = 0u;
    if (!args || args->length != 2u || !summa_mime_scm__extract_bytes(&args->value[0], &data, &len) ||
        args->value[1].type != SummaSchemeStringType || !args->value[1].value.string.value) {
        return summa_make_error("mime-multipart-parse - expects (data boundary)");
    }
    SummaMimeMultipart mp = {0};
    SummaMimeStatus    st = summa_mime_multipart_parse(data, len, args->value[1].value.string.value->value, &mp);
    if (st != SUMMA_MIME_OK) {
        return summa_mime_scm__err("mime-multipart-parse", st);
    }
    SummaSchemeValue parts = summa_make_scheme_null();
    for (size_t i = mp.count; i > 0u; --i) {
        const SummaMimePart* p       = &mp.parts[i - 1u];
        SummaSchemeValue     headers = summa_make_scheme_null();
        for (size_t h = p->header_count; h > 0u; --h) {
            SummaSchemeValue hk = summa_make_scheme_unspecified();
            SummaSchemeValue hv = summa_make_scheme_unspecified();
            if (!summa_mime_scm__make_str(p->headers[h - 1u].name, strlen(p->headers[h - 1u].name), &hk) ||
                !summa_mime_scm__make_str(p->headers[h - 1u].value, strlen(p->headers[h - 1u].value), &hv)) {
                summa_scheme_value_free(&hk);
                summa_scheme_value_free(&hv);
                summa_scheme_value_free(&headers);
                summa_scheme_value_free(&parts);
                summa_mime_multipart_free(&mp);
                return summa_make_error("mime-multipart-parse - out of memory");
            }
            headers = summa_scheme_pair_make(summa_scheme_pair_make(hk, hv), headers);
        }
        SummaSchemeValue nv = summa_make_scheme_boolean(false);
        SummaSchemeValue fv = summa_make_scheme_boolean(false);
        SummaSchemeValue cv = summa_make_scheme_boolean(false);
        SummaSchemeValue bv = summa_make_scheme_unspecified();
        bool ok = (!p->name || summa_mime_scm__make_str(p->name, strlen(p->name), &nv)) &&
                  (!p->filename || summa_mime_scm__make_str(p->filename, strlen(p->filename), &fv)) &&
                  (!p->content_type || summa_mime_scm__make_str(p->content_type, strlen(p->content_type), &cv)) &&
                  summa_mime_scm__make_bv(p->body, p->body_len, &bv);
        if (!ok) {
            summa_scheme_value_free(&nv);
            summa_scheme_value_free(&fv);
            summa_scheme_value_free(&cv);
            summa_scheme_value_free(&bv);
            summa_scheme_value_free(&headers);
            summa_scheme_value_free(&parts);
            summa_mime_multipart_free(&mp);
            return summa_make_error("mime-multipart-parse - out of memory");
        }
        SummaSchemeValue alist = summa_make_scheme_null();
        summa_mime_scm__push_kv(&alist, "body", bv);
        summa_mime_scm__push_kv(&alist, "headers", headers);
        summa_mime_scm__push_kv(&alist, "content-type", cv);
        summa_mime_scm__push_kv(&alist, "filename", fv);
        summa_mime_scm__push_kv(&alist, "name", nv);
        parts = summa_scheme_pair_make(alist, parts);
    }
    summa_mime_multipart_free(&mp);
    *out = parts;
    return summa_success();
}

static SummaSchemeError summa_mime_scm_mp_write([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                [[maybe_unused]] void*                        userdata,
                                                SummaSchemeValue*                             out) {
    if (!args || args->length != 2u || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value) {
        return summa_make_error("mime-multipart-write - expects (parts-list boundary)");
    }
    SummaMimeMultipart mp;
    summa_mime_multipart_init(&mp);
    SummaSchemeValue cur = args->value[0];
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* palist       = &cur.value.pair->car;
        const char*             name         = nullptr;
        const char*             filename     = nullptr;
        const char*             content_type = nullptr;
        const uint8_t*          body         = nullptr;
        size_t                  body_len     = 0u;
        SummaSchemeValue        pcur         = *palist;
        while (pcur.type == SummaSchemePairType && pcur.value.pair) {
            const SummaSchemeValue* kv = &pcur.value.pair->car;
            if (kv->type != SummaSchemePairType || !kv->value.pair) {
                summa_mime_multipart_free(&mp);
                return summa_make_error("mime-multipart-write - invalid part alist");
            }
            const SummaSchemeValue* k = &kv->value.pair->car;
            const SummaSchemeValue* v = &kv->value.pair->cdr;
            if (summa_mime_scm__is_sym(k, "name") && v->type == SummaSchemeStringType && v->value.string.value) {
                name = v->value.string.value->value;
            } else if (summa_mime_scm__is_sym(k, "filename") && v->type == SummaSchemeStringType &&
                       v->value.string.value) {
                filename = v->value.string.value->value;
            } else if (summa_mime_scm__is_sym(k, "content-type") && v->type == SummaSchemeStringType &&
                       v->value.string.value) {
                content_type = v->value.string.value->value;
            } else if (summa_mime_scm__is_sym(k, "body")) {
                if (!summa_mime_scm__extract_bytes(v, &body, &body_len)) {
                    summa_mime_multipart_free(&mp);
                    return summa_make_error("mime-multipart-write - body must be string or bytevector");
                }
            }
            pcur = pcur.value.pair->cdr;
        }
        if (pcur.type != SummaSchemeNullType || !name) {
            summa_mime_multipart_free(&mp);
            return summa_make_error("mime-multipart-write - each part requires a proper alist with name");
        }
        SummaMimeStatus st = (filename || content_type)
                                 ? summa_mime_multipart_add_file(&mp, name, filename, content_type, body, body_len)
                                 : summa_mime_multipart_add_field(&mp, name, (const char*)body, body_len);
        if (st != SUMMA_MIME_OK) {
            summa_mime_multipart_free(&mp);
            return summa_mime_scm__err("mime-multipart-write", st);
        }
        cur = cur.value.pair->cdr;
    }
    if (cur.type != SummaSchemeNullType) {
        summa_mime_multipart_free(&mp);
        return summa_make_error("mime-multipart-write - parts must be a proper list");
    }
    SummaMimeBuffer buf = {0};
    SummaMimeStatus st  = summa_mime_multipart_write(&mp, args->value[1].value.string.value->value, &buf);
    summa_mime_multipart_free(&mp);
    if (st != SUMMA_MIME_OK) {
        return summa_mime_scm__err("mime-multipart-write", st);
    }
    bool ok = summa_mime_scm__make_bv(buf.data, buf.len, out);
    summa_mime_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("mime-multipart-write - out of memory");
}

bool summa_mime_scheme_register(SummaSchemeEnvironment env) {
    if (!env) {
        return false;
    }
    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"mime-from-extension", summa_mime_scm_from_ext},
        {"mime-extension-for-type", summa_mime_scm_ext_for_type},
        {"mime-sniff", summa_mime_scm_sniff},
        {"mime-parse-media-type", summa_mime_scm_parse_media_type},
        {"mime-parse-disposition", summa_mime_scm_parse_disposition},
        {"mime-qp-encode", summa_mime_scm_qp_encode},
        {"mime-qp-decode", summa_mime_scm_qp_decode},
        {"mime-encode-word", summa_mime_scm_encode_word},
        {"mime-decode-words", summa_mime_scm_decode_words},
        {"mime-multipart-parse", summa_mime_scm_mp_parse},
        {"mime-multipart-write", summa_mime_scm_mp_write},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had) {
            return false;
        }
    }
    return true;
}

#endif /* SUMMA_MIME_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_MIME_SCHEME_IMPLEMENTATION */
