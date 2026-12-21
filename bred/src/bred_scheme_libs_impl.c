/*
 * Single-TU implementation host for the summa Scheme bindings bred registers
 * (see bred_scheme_libs.c), plus the summa headers behind them that no other
 * TU in the link instantiates.
 *
 * WORKER_POOL, ARENA, JSON, REGEX and DEFLATE live in komodo/src/km_summa_impl.c;
 * USFM, CRYPTO, UTF8, X509, TLS13 and HTTP_TLS live in bred_summa_impl.c; ZIP lives in
 * komodo/src/km_summa_impl.c; SCHEME and HASH_MAP
 * live in komodo/src/km_cartridge.c. None of those may be defined here.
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

#define SUMMA_BASE_IMPLEMENTATION
#define SUMMA_BASE_SCHEME_IMPLEMENTATION
#include <summa/base/base_scheme.h>

#define SUMMA_BLOOM_IMPLEMENTATION
#define SUMMA_BLOOM_SCHEME_IMPLEMENTATION
#include <summa/bloom/bloom_scheme.h>

#define SUMMA_CBOR_IMPLEMENTATION
#define SUMMA_CBOR_SCHEME_IMPLEMENTATION
#include <summa/cbor/cbor_scheme.h>

#define SUMMA_CIDR_IMPLEMENTATION
#define SUMMA_CIDR_SCHEME_IMPLEMENTATION
#include <summa/cidr/cidr_scheme.h>

#define SUMMA_COLOR_IMPLEMENTATION
#define SUMMA_COLOR_SCHEME_IMPLEMENTATION
#include <summa/color/color_scheme.h>

#define SUMMA_COSE_IMPLEMENTATION
#define SUMMA_COSE_SCHEME_IMPLEMENTATION
#include <summa/crypto/cose_scheme.h>

#define SUMMA_CRON_IMPLEMENTATION
#define SUMMA_CRON_SCHEME_IMPLEMENTATION
#include <summa/cron/cron_scheme.h>

#define SUMMA_CSV_IMPLEMENTATION
#define SUMMA_CSV_SCHEME_IMPLEMENTATION
#include <summa/csv/csv_scheme.h>

#define SUMMA_DIFF_IMPLEMENTATION
#define SUMMA_DIFF_SCHEME_IMPLEMENTATION
#include <summa/diff/diff_scheme.h>

#define SUMMA_DNS_IMPLEMENTATION
#define SUMMA_DNS_SCHEME_IMPLEMENTATION
#include <summa/dns/dns_scheme.h>

#define SUMMA_EXPR_IMPLEMENTATION
#define SUMMA_EXPR_SCHEME_IMPLEMENTATION
#include <summa/expr/expr_scheme.h>

#define SUMMA_FUZZY_IMPLEMENTATION
#define SUMMA_FUZZY_SCHEME_IMPLEMENTATION
#include <summa/fuzzy/fuzzy_scheme.h>

#define SUMMA_GLOB_IMPLEMENTATION
#define SUMMA_GLOB_SCHEME_IMPLEMENTATION
#include <summa/glob/glob_scheme.h>

#define SUMMA_GRAPH_IMPLEMENTATION
#define SUMMA_GRAPH_SCHEME_IMPLEMENTATION
#include <summa/graph/graph_scheme.h>

#define SUMMA_INI_IMPLEMENTATION
#define SUMMA_INI_SCHEME_IMPLEMENTATION
#include <summa/ini/ini_scheme.h>

#define SUMMA_KV_IMPLEMENTATION
#define SUMMA_KV_SCHEME_IMPLEMENTATION
#include <summa/kv/kv_scheme.h>

#define SUMMA_LOG_IMPLEMENTATION
#define SUMMA_LOG_SCHEME_IMPLEMENTATION
#include <summa/log/log_scheme.h>

#define SUMMA_MARKDOWN_IMPLEMENTATION
#define SUMMA_MARKDOWN_SCHEME_IMPLEMENTATION
#include <summa/markdown/markdown_scheme.h>

#define SUMMA_MIME_IMPLEMENTATION
#define SUMMA_MIME_SCHEME_IMPLEMENTATION
#include <summa/mime/mime_scheme.h>

#define SUMMA_MSGPACK_IMPLEMENTATION
#define SUMMA_MSGPACK_SCHEME_IMPLEMENTATION
#include <summa/msgpack/msgpack_scheme.h>

#define SUMMA_OTP_IMPLEMENTATION
#define SUMMA_OTP_SCHEME_IMPLEMENTATION
#include <summa/otp/otp_scheme.h>

#define SUMMA_PATH_IMPLEMENTATION
#define SUMMA_PATH_SCHEME_IMPLEMENTATION
#include <summa/path/path_scheme.h>

#define SUMMA_PDF_IMPLEMENTATION
#define SUMMA_PDF_SCHEME_IMPLEMENTATION
#include <summa/pdf/pdf_scheme.h>

#define SUMMA_QRCODE_IMPLEMENTATION
#define SUMMA_QRCODE_SCHEME_IMPLEMENTATION
#include <summa/qrcode/qrcode_scheme.h>

#define SUMMA_RHEMA_IMPLEMENTATION
#define SUMMA_RHEMA_SCHEME_IMPLEMENTATION
#include <summa/rhema/rhema_scheme.h>

#define SUMMA_SEMVER_IMPLEMENTATION
#define SUMMA_SEMVER_SCHEME_IMPLEMENTATION
#include <summa/semver/semver_scheme.h>

#define SUMMA_SQL_IMPLEMENTATION
#define SUMMA_SQL_SCHEME_IMPLEMENTATION
#include <summa/sql/sql_scheme.h>

#define SUMMA_STATS_IMPLEMENTATION
#define SUMMA_STATS_SCHEME_IMPLEMENTATION
#include <summa/stats/stats_scheme.h>

#define SUMMA_TAR_IMPLEMENTATION
#define SUMMA_TAR_SCHEME_IMPLEMENTATION
#include <summa/tar/tar_scheme.h>

#define SUMMA_TEMPLATE_IMPLEMENTATION
#define SUMMA_TEMPLATE_SCHEME_IMPLEMENTATION
#include <summa/template/template_scheme.h>

#define SUMMA_TIME_IMPLEMENTATION
#define SUMMA_TIME_SCHEME_IMPLEMENTATION
#include <summa/time/time_scheme.h>

#define SUMMA_TOML_IMPLEMENTATION
#define SUMMA_TOML_SCHEME_IMPLEMENTATION
#include <summa/toml/toml_scheme.h>

#define SUMMA_TRIE_IMPLEMENTATION
#define SUMMA_TRIE_SCHEME_IMPLEMENTATION
#include <summa/trie/trie_scheme.h>

#define SUMMA_URL_IMPLEMENTATION
#define SUMMA_URL_SCHEME_IMPLEMENTATION
#include <summa/url/url_scheme.h>

#define SUMMA_UUID_IMPLEMENTATION
#define SUMMA_UUID_SCHEME_IMPLEMENTATION
#include <summa/uuid/uuid_scheme.h>

#define SUMMA_XML_IMPLEMENTATION
#define SUMMA_XML_SCHEME_IMPLEMENTATION
#include <summa/xml/xml_scheme.h>

#define SUMMA_YAML_IMPLEMENTATION
#define SUMMA_YAML_SCHEME_IMPLEMENTATION
#include <summa/yaml/yaml_scheme.h>

/* Bindings whose C half is instantiated elsewhere. */
#define SUMMA_CRYPTO_SCHEME_IMPLEMENTATION
#include <summa/crypto/crypto_scheme.h>

#define SUMMA_ZIP_SCHEME_IMPLEMENTATION
#include <summa/zip/zip_scheme.h>

#define SUMMA_REGEX_SCHEME_IMPLEMENTATION
#include <summa/regex/regex_scheme.h>

#define SUMMA_USFM_SCHEME_IMPLEMENTATION
#include <summa/usfm/usfm_scheme.h>

#define SUMMA_WORKER_POOL_SCHEME_IMPLEMENTATION
#include <summa/worker_pool/worker_pool_scheme.h>

/* The HTTP bindings reach into the private helpers of the C half, so both live here. */
#define SUMMA_HTTP_IMPLEMENTATION
#define SUMMA_HTTP_SCHEME_IMPLEMENTATION
#define SUMMA_HTTP_HEADERS_IMPLEMENTATION
#define SUMMA_HTTP_HEADERS_SCHEME_IMPLEMENTATION
#define SUMMA_HTTP_JSON_IMPLEMENTATION
#define SUMMA_HTTP_JSON_SCHEME_IMPLEMENTATION
#define SUMMA_HTTP_FORM_IMPLEMENTATION
#define SUMMA_HTTP_FORM_SCHEME_IMPLEMENTATION
#define SUMMA_HTTP_ROUTER_IMPLEMENTATION
#define SUMMA_HTTP_ROUTER_SCHEME_IMPLEMENTATION
#define SUMMA_HTTP_STREAM_IMPLEMENTATION
#define SUMMA_HTTP_STREAM_SCHEME_IMPLEMENTATION
#define SUMMA_HTTP_SSE_IMPLEMENTATION
#define SUMMA_HTTP_SSE_SCHEME_IMPLEMENTATION
#define SUMMA_HTTP_WS_IMPLEMENTATION
#define SUMMA_HTTP_WS_SCHEME_IMPLEMENTATION
#define SUMMA_HTTP_MIDDLEWARE_IMPLEMENTATION
#define SUMMA_HTTP_MIDDLEWARE_SCHEME_IMPLEMENTATION
#define SUMMA_HTTP_AUTH_IMPLEMENTATION
#define SUMMA_HTTP_AUTH_SCHEME_IMPLEMENTATION
#define SUMMA_HTTP_CLIENT_IMPLEMENTATION
#define SUMMA_HTTP_CLIENT_SCHEME_IMPLEMENTATION
#define SUMMA_HTTP_TLS_SCHEME_IMPLEMENTATION
#include <summa/http/http_scheme.h>
#include <summa/http/http_headers.h>
#include <summa/http/http_json.h>
#include <summa/http/http_form.h>
#include <summa/http/http_router.h>
#include <summa/http/http_stream.h>
#include <summa/http/http_sse.h>
#include <summa/http/http_ws.h>
#include <summa/http/http_middleware.h>
#include <summa/http/http_auth.h>
#include <summa/http/http_client_scheme.h>
#include <summa/http/http_tls_scheme.h>
