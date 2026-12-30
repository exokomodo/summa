/*
 * Registers every summa Scheme binding in bred's interpreter, so extension code
 * can (import (summa json)) and so on. The implementations are compiled in
 * bred_scheme_libs_impl.c.
 */
#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include <bred/bred_scheme.h>
#include <stdio.h>
#include <sqlite/sqlite_scheme.h>
#include <summa/scheme/scheme.h>

#include <summa/base/base_scheme.h>
#include <summa/bloom/bloom_scheme.h>
#include <summa/cbor/cbor_scheme.h>
#include <summa/cidr/cidr_scheme.h>
#include <summa/color/color_scheme.h>
#include <summa/cron/cron_scheme.h>
#include <summa/crypto/cose_scheme.h>
#include <summa/crypto/crypto_scheme.h>
#include <summa/csv/csv_scheme.h>
#include <summa/diff/diff_scheme.h>
#include <summa/dns/dns_scheme.h>
#include <summa/expr/expr_scheme.h>
#include <summa/fuzzy/fuzzy_scheme.h>
#include <summa/glob/glob_scheme.h>
#include <summa/graph/graph_scheme.h>
#include <summa/http/http_auth.h>
#include <summa/http/http_client_scheme.h>
#include <summa/http/http_form.h>
#include <summa/http/http_headers.h>
#include <summa/http/http_json.h>
#include <summa/http/http_middleware.h>
#include <summa/http/http_router.h>
#include <summa/http/http_scheme.h>
#include <summa/http/http_sse.h>
#include <summa/http/http_stream.h>
#include <summa/http/http_tls_scheme.h>
#include <summa/http/http_ws.h>
#include <summa/ini/ini_scheme.h>
#include <summa/kv/kv_scheme.h>
#include <summa/log/log_scheme.h>
#include <summa/markdown/markdown_scheme.h>
#include <summa/mime/mime_scheme.h>
#include <summa/msgpack/msgpack_scheme.h>
#include <summa/otp/otp_scheme.h>
#include <summa/path/path_scheme.h>
#include <summa/pdf/pdf_scheme.h>
#include <summa/qrcode/qrcode_scheme.h>
#include <summa/regex/regex_scheme.h>
#include <summa/rhema/rhema_scheme.h>
#include <summa/semver/semver_scheme.h>
#include <summa/sql/sql_scheme.h>
#include <summa/stats/stats_scheme.h>
#include <summa/tar/tar_scheme.h>
#include <summa/template/template_scheme.h>
#include <summa/time/time_scheme.h>
#include <summa/toml/toml_scheme.h>
#include <summa/trie/trie_scheme.h>
#include <summa/url/url_scheme.h>
#include <summa/usfm/usfm_scheme.h>
#include <summa/uuid/uuid_scheme.h>
#include <summa/worker_pool/worker_pool_scheme.h>
#include <summa/xml/xml_scheme.h>
#include <summa/yaml/yaml_scheme.h>
#include <summa/zip/zip_scheme.h>

/* (summa http) is one library spread over several headers. As extensions, the parts are also
 * registered in the interpreter each server worker thread creates for its handler. */
static bool bred_register_http(SummaSchemeEnvironment env) {
    static const SummaHttpSchemeExtFn PARTS[] = {
        summa_http_headers_scheme_register,
        summa_http_json_scheme_register,
        summa_http_form_scheme_register,
        summa_http_router_scheme_register,
        summa_http_middleware_scheme_register,
        summa_http_auth_scheme_register,
        summa_http_stream_scheme_register,
        summa_http_sse_scheme_register,
        summa_http_ws_scheme_register,
        summa_http_tls_scheme_register, /* also gives (summa http client) its https:// support */
    };
    for (size_t i = 0; i < sizeof(PARTS) / sizeof(PARTS[0]); ++i) {
        if (!summa_http_scheme_register_extension(PARTS[i]))
            return false;
    }
    return summa_http_scheme_register(env);
}

/* The JSON codec ships inside the HTTP JSON bridge. (summa json) is just the codec. */
static bool bred_register_json(SummaSchemeEnvironment env) {
    static const char* const     NAMES[] = {"string->json", "json->string"};
    const SummaSchemeEnvironment bridge  = summa_scheme_environment_make_global();
    bool                         ok      = summa_http_json_scheme_register(bridge);
    for (size_t i = 0; ok && i < sizeof(NAMES) / sizeof(NAMES[0]); ++i) {
        SummaSchemeBinding b = {};
        ok = !summa_scheme_environment_get_name(bridge, summa_scheme_symbol_intern(NAMES[i]), &b).had;
        if (ok) {
            SummaSchemeValue copy = {};
            summa_scheme_value_copy(&copy, &b.value);
            summa_scheme_environment_set(env, summa_scheme_binding_make(b.name, copy));
        }
    }
    summa_scheme_environment_release(bridge);
    return ok;
}

typedef struct {
    const char*        name[3]; /* unused trailing parts are null */
    KmSchemeRegisterFn fn;
    bool               has_prelude;
} BredSummaLib;

static const BredSummaLib SUMMA_LIBS[] = {
    {{"summa", "base"}, summa_base_scheme_register, false},
    {{"summa", "bloom"}, summa_bloom_scheme_register, false},
    {{"summa", "cbor"}, summa_cbor_scheme_register, false},
    {{"summa", "cidr"}, summa_cidr_scheme_register, false},
    {{"summa", "color"}, summa_color_scheme_register, false},
    {{"summa", "cron"}, summa_cron_scheme_register, false},
    {{"summa", "crypto"}, summa_crypto_scheme_register, false},
    {{"summa", "crypto", "cose"}, summa_cose_scheme_register, false},
    {{"summa", "csv"}, summa_csv_scheme_register, false},
    {{"summa", "diff"}, summa_diff_scheme_register, false},
    {{"summa", "dns"}, summa_dns_scheme_register, false},
    {{"summa", "expr"}, summa_expr_scheme_register, false},
    {{"summa", "fuzzy"}, summa_fuzzy_scheme_register, false},
    {{"summa", "glob"}, summa_glob_scheme_register, false},
    {{"summa", "graph"}, summa_graph_scheme_register, false},
    {{"summa", "http"}, bred_register_http, true},
    {{"summa", "http", "client"}, summa_http_client_scheme_register, true},
    {{"summa", "ini"}, summa_ini_scheme_register, false},
    {{"summa", "json"}, bred_register_json, false},
    {{"summa", "kv"}, summa_kv_scheme_register, false},
    {{"summa", "log"}, summa_log_scheme_register, false},
    {{"summa", "markdown"}, summa_md_scheme_register, false},
    {{"summa", "mime"}, summa_mime_scheme_register, false},
    {{"summa", "msgpack"}, summa_msgpack_scheme_register, false},
    {{"summa", "otp"}, summa_otp_scheme_register, false},
    {{"summa", "path"}, summa_path_scheme_register, false},
    {{"summa", "pdf"}, summa_pdf_scheme_register, false},
    {{"summa", "qrcode"}, summa_qr_scheme_register, false},
    {{"summa", "regex"}, summa_regex_scheme_register, false},
    {{"summa", "rhema"}, summa_rhema_scheme_register, false},
    {{"summa", "semver"}, summa_semver_scheme_register, false},
    {{"summa", "sql"}, summa_sql_scheme_register, false},
    {{"summa", "sqlite"}, sqlite_scheme_register, false},
    {{"summa", "stats"}, summa_stats_scheme_register, false},
    {{"summa", "tar"}, summa_tar_scheme_register, false},
    {{"summa", "template"}, summa_tpl_scheme_register, false},
    {{"summa", "time"}, summa_time_scheme_register, false},
    {{"summa", "toml"}, summa_toml_scheme_register, false},
    {{"summa", "trie"}, summa_trie_scheme_register, false},
    {{"summa", "url"}, summa_url_scheme_register, false},
    {{"summa", "usfm"}, summa_usfm_scheme_register, false},
    {{"summa", "uuid"}, summa_uuid_scheme_register, false},
    {{"summa", "worker-pool"}, summa_worker_pool_scheme_register, false},
    {{"summa", "xml"}, summa_xml_scheme_register, false},
    {{"summa", "yaml"}, summa_yaml_scheme_register, false},
    {{"summa", "zip"}, summa_zip_scheme_register, false},
};

void bred_scheme_register_summa_libs(BredEditor* ed) {
    if (!ed || !ed->scheme)
        return;
    for (size_t i = 0; i < sizeof(SUMMA_LIBS) / sizeof(SUMMA_LIBS[0]); ++i) {
        const BredSummaLib* lib   = &SUMMA_LIBS[i];
        const size_t        parts = lib->name[2] ? 3u : 2u;
        if (!km_cartridge_register_binding(ed->scheme, lib->name, parts, lib->fn, lib->has_prelude)) {
            char msg[128];
            snprintf(msg,
                     sizeof(msg),
                     "Failed to register Scheme library (%s %s%s%s)",
                     lib->name[0],
                     lib->name[1],
                     lib->name[2] ? " " : "",
                     lib->name[2] ? lib->name[2] : "");
            bred_editor_log(ed, msg);
        }
    }
}

void bred_scheme_shutdown_summa_libs(void) {
    summa_http_client_scheme_shutdown_all();
    summa_http_ws_scheme_shutdown_all();
    summa_http_tls_scheme_shutdown_all();
    summa_http_scheme_shutdown_all();
    summa_http_middleware_scheme_shutdown_all();
    summa_worker_pool_scheme_shutdown_all();
    summa_log_scheme_shutdown_all();
    summa_kv_scheme_shutdown_all();
    summa_usfm_scheme_close_all();
    sqlite_scheme_close_all();
}
