#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _POSIX_C_SOURCE 200809L

#include <bred/bred_dbg_adapter.h>
#include <bred/bred_dbg_daybreak.h>
#include <bred/bred_dbg_scheme.h>
#include <bred/bred_dbg_sourcemap.h>
#include <bred/bred_editor.h>
#include <bred/bred_scheme.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

typedef struct {
    char type_pattern[BRED_DBG_SHORT_CAP];
    char proc_expr[BRED_PATH_CAP];
} BredDbgPrinterRule;

struct BredDbgSchemeState {
    BredDbgPrinterRule* printers;
    size_t              printer_count;
    size_t              printer_cap;
    char**              stop_hooks;
    size_t              stop_hook_count;
    size_t              stop_hook_cap;
    int                 hook_depth;
};

static char* dbg_scm_strdup(const char* s) {
    if (!s)
        return nullptr;
    size_t n = strlen(s);
    char*  p = malloc(n + 1u);
    if (!p)
        return nullptr;
    memcpy(p, s, n + 1u);
    return p;
}

static BredDbgSchemeState* dbg_scm_ensure(BredEditor* ed) {
    BredDbgState* dbg = bred_dbg_ensure(ed);
    if (!dbg)
        return nullptr;
    if (!dbg->scheme_state) {
        dbg->scheme_state = calloc(1u, sizeof(BredDbgSchemeState));
    }
    return dbg->scheme_state;
}

void bred_dbg_scheme_free(BredDbgState* dbg) {
    if (!dbg || !dbg->scheme_state)
        return;
    BredDbgSchemeState* ss = dbg->scheme_state;
    free(ss->printers);
    for (size_t i = 0; i < ss->stop_hook_count; ++i)
        free(ss->stop_hooks[i]);
    free(ss->stop_hooks);
    free(ss);
    dbg->scheme_state = nullptr;
}

/* Never shadow Scheme syntactic keywords when directly binding C locals. */
bool bred_dbg_is_scheme_keyword(const char* name) {
    static const char* const KEYWORDS[] = {
        "if",           "let",         "let*",
        "letrec",       "letrec*",     "let-values",
        "lambda",       "define",      "define-syntax",
        "syntax-rules", "cond",        "case",
        "begin",        "do",          "quote",
        "quasiquote",   "unquote",     "unquote-splicing",
        "set!",         "and",         "or",
        "when",         "unless",      "import",
        "export",       "else",        "=>",
        "delay",        "force",       "parameterize",
        "guard",        "case-lambda",
    };
    if (!name || !name[0])
        return true;
    for (size_t i = 0; i < sizeof(KEYWORDS) / sizeof(KEYWORDS[0]); ++i) {
        if (strcmp(name, KEYWORDS[i]) == 0)
            return true;
    }
    return false;
}

static bool dbg_scm_is_valid_ident(const char* name) {
    if (!name || !name[0])
        return false;
    for (const char* p = name; *p; ++p) {
        unsigned char c = (unsigned char)*p;
        if (!(isalnum(c) || c == '_' || c == '-' || c == '$' || c == '?'))
            return false;
    }
    return !isdigit((unsigned char)name[0]);
}

static char* dbg_scm_unquote_cstr(const char* raw) {
    if (!raw)
        return dbg_scm_strdup("");
    const char* q = strchr(raw, '"');
    if (!q)
        return dbg_scm_strdup(raw);
    q++;
    size_t cap = strlen(q) + 1u;
    char*  out = malloc(cap);
    if (!out)
        return nullptr;
    size_t w = 0;
    while (*q && *q != '"') {
        char ch = *q++;
        if (ch == '\\' && *q) {
            char e = *q++;
            switch (e) {
            case 'n':
                ch = '\n';
                break;
            case 'r':
                ch = '\r';
                break;
            case 't':
                ch = '\t';
                break;
            default:
                ch = e;
                break;
            }
        }
        out[w++] = ch;
    }
    out[w] = '\0';
    return out;
}

static KmHostValue dbg_scm_alist_entry(const char* key, KmHostValue val) {
    return km_host_pair_new(km_host_symbol_dup(key), val);
}

static KmHostValue dbg_scm_parse_inline_struct(const char* raw, int depth) {
    KmHostValue list = km_host_list_new(4u);
    if (!raw || raw[0] != '{' || depth <= 0)
        return list;
    const char* p = raw + 1;
    while (*p && *p != '}') {
        while (*p == ' ' || *p == '\t' || *p == ',')
            p++;
        if (!*p || *p == '}')
            break;
        const char* ks = p;
        while (*p && (isalnum((unsigned char)*p) || *p == '_'))
            p++;
        size_t kl = (size_t)(p - ks);
        while (*p == ' ' || *p == '\t')
            p++;
        if (kl == 0 || *p != '=')
            break;
        p++;
        while (*p == ' ' || *p == '\t')
            p++;
        const char* vs = p;
        int         br = 0;
        while (*p && !(br == 0 && (*p == ',' || *p == '}'))) {
            if (*p == '{')
                br++;
            else if (*p == '}' && br > 0)
                br--;
            p++;
        }
        size_t vl = (size_t)(p - vs);
        while (vl > 0 && isspace((unsigned char)vs[vl - 1u]))
            vl--;
        char key[BRED_DBG_SHORT_CAP];
        char val[BRED_DBG_VALUE_CAP];
        if (kl >= sizeof(key))
            kl = sizeof(key) - 1u;
        if (vl >= sizeof(val))
            vl = sizeof(val) - 1u;
        memcpy(key, ks, kl);
        key[kl] = '\0';
        memcpy(val, vs, vl);
        val[vl] = '\0';

        BredDbgVar tmp = {0};
        snprintf(tmp.name, sizeof(tmp.name), "%s", key);
        snprintf(tmp.raw_val, sizeof(tmp.raw_val), "%s", val);
        bred_dbg_parse_value_meta(&tmp);
        (void)km_host_list_push(&list, dbg_scm_alist_entry(key, bred_dbg_var_to_host_value(&tmp, depth - 1)));
    }
    return list;
}

KmHostValue bred_dbg_var_to_host_value(const BredDbgVar* var, int max_depth) {
    if (!var)
        return km_host_bool(false);
    switch (var->val_kind) {
    case BRED_DBG_VAL_BOOL:
        return km_host_bool(var->scalar.b);
    case BRED_DBG_VAL_INT:
        return km_host_int(var->scalar.i64);
    case BRED_DBG_VAL_UINT:
        return km_host_uint64(var->scalar.u64);
    case BRED_DBG_VAL_FLOAT:
        return km_host_float(var->scalar.f64);
    case BRED_DBG_VAL_STRING: {
        char* unq = dbg_scm_unquote_cstr(var->display_val[0] ? var->display_val : var->raw_val);
        return km_host_string_take(unq ? unq : dbg_scm_strdup(""));
    }
    case BRED_DBG_VAL_POINTER: {
        KmHostValue alist = km_host_list_new(4u);
        (void)km_host_list_push(&alist, dbg_scm_alist_entry("kind", km_host_symbol_dup("pointer")));
        (void)km_host_list_push(&alist, dbg_scm_alist_entry("addr", km_host_uint64(var->scalar.addr)));
        (void)km_host_list_push(&alist, dbg_scm_alist_entry("type", km_host_string_dup(var->type_name)));
        (void)km_host_list_push(&alist, dbg_scm_alist_entry("null?", km_host_bool(var->scalar.addr == 0)));
        return alist;
    }
    case BRED_DBG_VAL_STRUCT: {
        if (max_depth <= 0)
            return km_host_string_dup(var->raw_val);
        if (var->children_loaded && var->child_count > 0) {
            KmHostValue alist = km_host_list_new(var->child_count);
            for (size_t i = 0; i < var->child_count; ++i) {
                (void)km_host_list_push(
                    &alist,
                    dbg_scm_alist_entry(var->children[i].name,
                                        bred_dbg_var_to_host_value(&var->children[i], max_depth - 1)));
            }
            return alist;
        }
        return dbg_scm_parse_inline_struct(var->raw_val, max_depth);
    }
    case BRED_DBG_VAL_ARRAY: {
        size_t      cap = var->child_count > 64u ? 64u : var->child_count;
        KmHostValue vec = km_host_vector_new(cap);
        if (var->children_loaded && cap > 0) {
            for (size_t i = 0; i < cap; ++i) {
                (void)km_host_vector_push(&vec, bred_dbg_var_to_host_value(&var->children[i], max_depth - 1));
            }
            return vec;
        }
        km_host_value_free(&vec);
        return km_host_string_dup(var->raw_val);
    }
    case BRED_DBG_VAL_UNKNOWN:
    default:
        return km_host_string_dup(var->display_val[0] ? var->display_val : var->raw_val);
    }
}

static KmHostBinding* dbg_scm_build_frame_bindings(const BredDbgState* dbg, size_t* out_count) {
    *out_count = 0;
    if (!dbg || dbg->local_count == 0)
        return nullptr;
    size_t         max_b = dbg->local_count * 2u;
    KmHostBinding* binds = calloc(max_b, sizeof(KmHostBinding));
    if (!binds)
        return nullptr;
    size_t count = 0;
    for (size_t i = 0; i < dbg->local_count; ++i) {
        const BredDbgVar* v = &dbg->locals[i];
        if (!v->name[0])
            continue;
        /* Always bind $name alias (safe even for Scheme keywords like do/if/let/length). */
        char alias[BRED_DBG_SHORT_CAP + 4u];
        snprintf(alias, sizeof(alias), "$%s", v->name);
        char* alias_dup = dbg_scm_strdup(alias);
        if (alias_dup) {
            binds[count].name  = alias_dup;
            binds[count].value = bred_dbg_var_to_host_value(v, 2);
            count++;
        }
        /* Also bind directly by identifier unless it collides with a Scheme syntax keyword. */
        if (dbg_scm_is_valid_ident(v->name) && !bred_dbg_is_scheme_keyword(v->name)) {
            char* name_dup = dbg_scm_strdup(v->name);
            if (name_dup) {
                binds[count].name  = name_dup;
                binds[count].value = bred_dbg_var_to_host_value(v, 2);
                count++;
            }
        }
    }
    *out_count = count;
    return binds;
}

static void dbg_scm_free_bindings(KmHostBinding* binds, size_t count) {
    if (!binds)
        return;
    for (size_t i = 0; i < count; ++i) {
        free((char*)binds[i].name);
        km_host_value_free(&binds[i].value);
    }
    free(binds);
}

bool bred_dbg_eval_scheme_expr(
    BredEditor* ed, const char* expr, char* out_val, size_t val_cap, char* out_err, size_t err_cap) {
    if (out_val && val_cap > 0)
        out_val[0] = '\0';
    if (out_err && err_cap > 0)
        out_err[0] = '\0';
    if (ed && ed->dbg && ed->dbg->active_backend_kind == BRED_DBG_BACKEND_SCHEME &&
        ed->dbg->state == BRED_DBG_STOPPED && expr && expr[0]) {
        char tbuf[BRED_DBG_SHORT_CAP] = {0};
        return bred_dbg_eval_native(ed, expr, out_val, val_cap, tbuf, sizeof(tbuf), out_err, err_cap);
    }
    if (!ed || !ed->scheme || !expr || !expr[0]) {
        if (out_err && err_cap > 0)
            snprintf(out_err, err_cap, "no Scheme runtime or empty expression");
        return false;
    }
    size_t         bcount = 0;
    KmHostBinding* binds  = ed->dbg ? dbg_scm_build_frame_bindings(ed->dbg, &bcount) : nullptr;
    bool ok = km_cartridge_eval_with_bindings(ed->scheme, binds, bcount, expr, out_val, val_cap, out_err, err_cap);
    dbg_scm_free_bindings(binds, bcount);
    return ok;
}

bool bred_dbg_eval_scheme_predicate(
    BredEditor* ed, const char* expr, bool* out_truthy, char* out_err, size_t err_cap) {
    if (out_truthy)
        *out_truthy = false;
    if (out_err && err_cap > 0)
        out_err[0] = '\0';
    if (ed && ed->dbg && ed->dbg->active_backend_kind == BRED_DBG_BACKEND_SCHEME &&
        ed->dbg->state == BRED_DBG_STOPPED && expr && expr[0]) {
        char vbuf[BRED_DBG_VALUE_CAP] = {0};
        char tbuf[BRED_DBG_SHORT_CAP] = {0};
        if (!bred_dbg_eval_native(ed, expr, vbuf, sizeof(vbuf), tbuf, sizeof(tbuf), out_err, err_cap))
            return false;
        if (out_truthy)
            *out_truthy = (strcmp(vbuf, "#f") != 0 && strcmp(vbuf, "#false") != 0);
        return true;
    }
    if (!ed || !ed->scheme || !expr || !expr[0])
        return false;
    size_t         bcount = 0;
    KmHostBinding* binds  = ed->dbg ? dbg_scm_build_frame_bindings(ed->dbg, &bcount) : nullptr;
    bool ok = km_cartridge_eval_with_bindings_bool(ed->scheme, binds, bcount, expr, out_truthy, out_err, err_cap);
    dbg_scm_free_bindings(binds, bcount);
    return ok;
}

void bred_dbg_scheme_free_host_val(void* ptr) {
    if (!ptr)
        return;
    KmHostValue* hv = ptr;
    km_host_value_free(hv);
    free(hv);
}

static bool dbg_scm_is_alist(const KmHostValue* hv) {
    if (!hv || hv->kind != KM_HOST_LIST || hv->as.list.count == 0u)
        return false;
    for (size_t i = 0; i < hv->as.list.count; ++i) {
        const KmHostValue* it = &hv->as.list.items[i];
        if (it->kind != KM_HOST_PAIR || !it->as.pair.car ||
            (it->as.pair.car->kind != KM_HOST_SYMBOL && it->as.pair.car->kind != KM_HOST_STRING)) {
            return false;
        }
    }
    return true;
}

static void dbg_scm_format_host_val(const KmHostValue* hv, char* out, size_t cap, int depth) {
    if (!out || cap == 0u)
        return;
    out[0] = '\0';
    if (!hv || depth > 4) {
        snprintf(out, cap, "...");
        return;
    }
    switch (hv->kind) {
    case KM_HOST_BOOL:
        snprintf(out, cap, "%s", hv->as.boolean ? "#t" : "#f");
        break;
    case KM_HOST_INT:
        snprintf(out, cap, "%lld", (long long)hv->as.integer);
        break;
    case KM_HOST_UINT64:
        snprintf(out, cap, "%llu", (unsigned long long)hv->as.uinteger);
        break;
    case KM_HOST_FLOAT:
        snprintf(out, cap, "%.6g", hv->as.floating);
        break;
    case KM_HOST_STRING:
        snprintf(out, cap, "\"%.220s\"", hv->as.string ? hv->as.string : "");
        break;
    case KM_HOST_SYMBOL:
        snprintf(out, cap, "%.220s", hv->as.string ? hv->as.string : "");
        break;
    case KM_HOST_PAIR: {
        char a[112] = {0}, b[112] = {0};
        dbg_scm_format_host_val(hv->as.pair.car, a, sizeof(a), depth + 1);
        dbg_scm_format_host_val(hv->as.pair.cdr, b, sizeof(b), depth + 1);
        snprintf(out, cap, "(%.110s . %.110s)", a, b);
        break;
    }
    case KM_HOST_LIST:
    case KM_HOST_VECTOR: {
        bool   is_vec = (hv->kind == KM_HOST_VECTOR);
        size_t w      = 0u;
        if (is_vec && w + 2u < cap) {
            out[w++] = '#';
            out[w++] = '(';
        } else if (w + 1u < cap) {
            out[w++] = '(';
        }
        size_t shown = hv->as.list.count < 8u ? hv->as.list.count : 8u;
        for (size_t i = 0; i < shown && w + 8u < cap; ++i) {
            if (i > 0u)
                out[w++] = ' ';
            char elem[64] = {0};
            dbg_scm_format_host_val(&hv->as.list.items[i], elem, sizeof(elem), depth + 1);
            size_t el = strlen(elem);
            if (w + el + 8u >= cap) {
                memcpy(out + w, "...", 3u);
                w += 3u;
                break;
            }
            memcpy(out + w, elem, el);
            w += el;
        }
        if (hv->as.list.count > shown && w + 6u < cap) {
            memcpy(out + w, " ...", 4u);
            w += 4u;
        }
        if (w + 1u < cap)
            out[w++] = ')';
        out[w] = '\0';
        break;
    }
    case KM_HOST_BYTEVECTOR: {
        size_t w = 0u;
        if (w + 4u < cap) {
            memcpy(out, "#u8(", 4u);
            w = 4u;
        }
        size_t shown = hv->as.bytes.len < 8u ? hv->as.bytes.len : 8u;
        for (size_t i = 0; i < shown && w + 8u < cap; ++i) {
            if (i > 0u)
                out[w++] = ' ';
            w += (size_t)snprintf(out + w, cap - w, "%u", (unsigned)hv->as.bytes.data[i]);
        }
        if (hv->as.bytes.len > shown && w + 6u < cap) {
            memcpy(out + w, " ...", 4u);
            w += 4u;
        }
        if (w + 1u < cap)
            out[w++] = ')';
        out[w] = '\0';
        break;
    }
    case KM_HOST_NIL:
    default:
        snprintf(out, cap, "#<void>");
        break;
    }
}

static void dbg_scm_populate_var_from_host_val(BredDbgVar*        out,
                                               const char*        name,
                                               const KmHostValue* hv,
                                               const char*        formatted_override) {
    memset(out, 0, sizeof(*out));
    snprintf(out->name, sizeof(out->name), "%.127s", name ? name : "");
    snprintf(out->eval_expr, sizeof(out->eval_expr), "%.255s", name ? name : "");
    if (formatted_override && formatted_override[0]) {
        snprintf(out->raw_val, sizeof(out->raw_val), "%.255s", formatted_override);
    } else {
        dbg_scm_format_host_val(hv, out->raw_val, sizeof(out->raw_val), 0);
    }
    if (!hv) {
        snprintf(out->type_name, sizeof(out->type_name), "scheme");
        bred_dbg_format_var(out);
        return;
    }
    switch (hv->kind) {
    case KM_HOST_BOOL:
        out->val_kind = BRED_DBG_VAL_BOOL;
        out->scalar.b = hv->as.boolean;
        snprintf(out->type_name, sizeof(out->type_name), "boolean");
        break;
    case KM_HOST_INT:
        out->val_kind   = BRED_DBG_VAL_INT;
        out->scalar.i64 = hv->as.integer;
        snprintf(out->type_name, sizeof(out->type_name), "integer");
        break;
    case KM_HOST_UINT64:
        out->val_kind   = BRED_DBG_VAL_UINT;
        out->scalar.u64 = hv->as.uinteger;
        snprintf(out->type_name, sizeof(out->type_name), "uint64");
        break;
    case KM_HOST_FLOAT:
        out->val_kind   = BRED_DBG_VAL_FLOAT;
        out->scalar.f64 = hv->as.floating;
        snprintf(out->type_name, sizeof(out->type_name), "flonum");
        break;
    case KM_HOST_STRING:
        out->val_kind = BRED_DBG_VAL_STRING;
        snprintf(out->type_name, sizeof(out->type_name), "string");
        break;
    case KM_HOST_SYMBOL:
        out->val_kind = BRED_DBG_VAL_UNKNOWN;
        snprintf(out->type_name, sizeof(out->type_name), "symbol");
        break;
    case KM_HOST_PAIR:
        out->val_kind       = BRED_DBG_VAL_STRUCT;
        out->has_children   = true;
        out->total_children = 2u;
        snprintf(out->type_name, sizeof(out->type_name), "pair");
        break;
    case KM_HOST_LIST:
        if (dbg_scm_is_alist(hv)) {
            out->val_kind       = BRED_DBG_VAL_STRUCT;
            out->has_children   = true;
            out->total_children = hv->as.list.count;
            snprintf(out->type_name, sizeof(out->type_name), "alist[%zu]", hv->as.list.count);
        } else {
            out->val_kind       = BRED_DBG_VAL_ARRAY;
            out->total_children = hv->as.list.count;
            out->has_children   = (hv->as.list.count > 0u);
            snprintf(out->type_name, sizeof(out->type_name), "list[%zu]", hv->as.list.count);
        }
        break;
    case KM_HOST_VECTOR:
        out->val_kind       = BRED_DBG_VAL_ARRAY;
        out->total_children = hv->as.list.count;
        out->has_children   = (hv->as.list.count > 0u);
        snprintf(out->type_name, sizeof(out->type_name), "vector[%zu]", hv->as.list.count);
        break;
    case KM_HOST_BYTEVECTOR:
        out->val_kind       = BRED_DBG_VAL_ARRAY;
        out->total_children = hv->as.bytes.len;
        out->has_children   = (hv->as.bytes.len > 0u);
        snprintf(out->type_name, sizeof(out->type_name), "bytevector[%zu]", hv->as.bytes.len);
        break;
    case KM_HOST_NIL:
    default:
        out->val_kind = BRED_DBG_VAL_UNKNOWN;
        snprintf(out->type_name, sizeof(out->type_name), "scheme");
        break;
    }
    if (out->has_children) {
        KmHostValue* copy = malloc(sizeof(KmHostValue));
        if (copy) {
            *copy                = km_host_value_clone(hv);
            out->is_host_scheme  = true;
            out->host_scheme_val = copy;
        }
    }
    bred_dbg_format_var(out);
}

bool bred_dbg_scheme_expand_var(BredEditor* ed, BredDbgVar* var) {
    if (!var || !var->is_host_scheme || !var->host_scheme_val)
        return false;
    const KmHostValue* hv    = var->host_scheme_val;
    size_t             psize = var->page_size ? var->page_size : bred_dbg_page_size(ed ? ed->dbg : nullptr);
    if (psize == 0u)
        psize = BRED_DBG_DEFAULT_PAGE_SIZE;

    if (hv->kind == KM_HOST_PAIR) {
        BredDbgVar* ch = calloc(2u, sizeof(BredDbgVar));
        if (!ch)
            return false;
        dbg_scm_populate_var_from_host_val(&ch[0], "car", hv->as.pair.car, nullptr);
        dbg_scm_populate_var_from_host_val(&ch[1], "cdr", hv->as.pair.cdr, nullptr);
        bred_dbg_var_free_children(var);
        var->children       = ch;
        var->child_count    = 2u;
        var->child_cap      = 2u;
        var->total_children = 2u;
        var->page_size      = psize;
        var->has_more_pages = false;
        return true;
    }

    if (hv->kind == KM_HOST_LIST || hv->kind == KM_HOST_VECTOR) {
        size_t total = hv->as.list.count;
        if (total == 0u)
            return false;
        size_t start = var->page_offset;
        if (start >= total) {
            start            = ((total - 1u) / psize) * psize;
            var->page_offset = start;
        }
        size_t end = start + psize;
        if (end > total)
            end = total;
        size_t      n        = end - start;
        bool        is_alist = dbg_scm_is_alist(hv);
        BredDbgVar* ch       = calloc(n, sizeof(BredDbgVar));
        if (!ch)
            return false;
        for (size_t k = 0; k < n; ++k) {
            size_t             idx = start + k;
            const KmHostValue* it  = &hv->as.list.items[idx];
            if (is_alist && it->kind == KM_HOST_PAIR && it->as.pair.car && it->as.pair.car->as.string) {
                dbg_scm_populate_var_from_host_val(&ch[k], it->as.pair.car->as.string, it->as.pair.cdr, nullptr);
            } else {
                char nm[32];
                snprintf(nm, sizeof(nm), "[%zu]", idx);
                dbg_scm_populate_var_from_host_val(&ch[k], nm, it, nullptr);
            }
        }
        bred_dbg_var_free_children(var);
        var->children       = ch;
        var->child_count    = n;
        var->child_cap      = n;
        var->total_children = total;
        var->page_size      = psize;
        var->has_more_pages = (start + n < total);
        return true;
    }

    if (hv->kind == KM_HOST_BYTEVECTOR) {
        size_t total = hv->as.bytes.len;
        if (total == 0u)
            return false;
        size_t start = var->page_offset;
        if (start >= total) {
            start            = ((total - 1u) / psize) * psize;
            var->page_offset = start;
        }
        size_t end = start + psize;
        if (end > total)
            end = total;
        size_t      n  = end - start;
        BredDbgVar* ch = calloc(n, sizeof(BredDbgVar));
        if (!ch)
            return false;
        for (size_t k = 0; k < n; ++k) {
            size_t      idx    = start + k;
            KmHostValue byte_v = km_host_uint64((uint64_t)hv->as.bytes.data[idx]);
            char        nm[32];
            snprintf(nm, sizeof(nm), "[%zu]", idx);
            dbg_scm_populate_var_from_host_val(&ch[k], nm, &byte_v, nullptr);
            snprintf(ch[k].type_name, sizeof(ch[k].type_name), "uint8");
        }
        bred_dbg_var_free_children(var);
        var->children       = ch;
        var->child_count    = n;
        var->child_cap      = n;
        var->total_children = total;
        var->page_size      = psize;
        var->has_more_pages = (start + n < total);
        return true;
    }

    return false;
}

void bred_dbg_eval_scheme_watches(BredEditor* ed) {
    if (!ed || !ed->dbg)
        return;
    BredDbgState* dbg = ed->dbg;
    for (size_t i = 0; i < dbg->watch_count; ++i) {
        BredDbgWatch* w = &dbg->watches[i];
        if (w->kind != BRED_DBG_WATCH_SCHEME)
            continue;
        snprintf(w->prev_value, sizeof(w->prev_value), "%s", w->value);
        bred_dbg_var_cleanup(&w->var);
        memset(&w->var, 0, sizeof(w->var));
        w->has_error    = false;
        w->error_msg[0] = '\0';
        w->changed      = false;
        snprintf(w->var.name, sizeof(w->var.name), "%.127s", w->expr);
        snprintf(w->var.eval_expr, sizeof(w->var.eval_expr), "%.255s", w->expr);
        snprintf(w->var.ui_path, sizeof(w->var.ui_path), "watch:%u", w->id);
        if (dbg->state != BRED_DBG_STOPPED) {
            snprintf(w->value, sizeof(w->value), "<unavailable>");
            snprintf(w->var.raw_val, sizeof(w->var.raw_val), "<unavailable>");
            snprintf(w->var.display_val, sizeof(w->var.display_val), "<unavailable>");
            continue;
        }
        char err[BRED_DBG_MSG_CAP] = {0};
        if (dbg->active_backend_kind == BRED_DBG_BACKEND_SCHEME) {
            if (bred_dbg_eval_var_native(ed, w->expr, &w->var, err, sizeof(err))) {
                snprintf(w->var.name, sizeof(w->var.name), "%.127s", w->expr);
                snprintf(w->var.eval_expr, sizeof(w->var.eval_expr), "%.255s", w->expr);
                snprintf(w->var.ui_path, sizeof(w->var.ui_path), "watch:%u", w->id);
                w->var.fmt = w->fmt;
                bred_dbg_format_var(&w->var);
                size_t budget = 64u;
                bred_dbg_restore_vars_state(ed, &w->var, 1u, nullptr, "", 0, &budget);
                w->fmt = w->var.fmt;
                snprintf(w->type_name, sizeof(w->type_name), "%s", w->var.type_name);
                snprintf(
                    w->value, sizeof(w->value), "%s", w->var.display_val[0] ? w->var.display_val : w->var.raw_val);
                if (w->prev_value[0] && strcmp(w->prev_value, w->value) != 0)
                    w->changed = true;
                w->var.changed = w->changed;
            } else {
                w->has_error = true;
                snprintf(w->error_msg, sizeof(w->error_msg), "%s", err[0] ? err : "scheme error");
                snprintf(w->value, sizeof(w->value), "<error: %.120s>", w->error_msg);
                snprintf(w->var.raw_val, sizeof(w->var.raw_val), "%s", w->value);
                snprintf(w->var.display_val, sizeof(w->var.display_val), "%s", w->value);
            }
            continue;
        }
        if (!ed->scheme) {
            w->has_error = true;
            snprintf(w->error_msg, sizeof(w->error_msg), "no Scheme runtime");
            snprintf(w->value, sizeof(w->value), "<error: no Scheme runtime>");
            snprintf(w->var.raw_val, sizeof(w->var.raw_val), "%s", w->value);
            snprintf(w->var.display_val, sizeof(w->var.display_val), "%s", w->value);
            continue;
        }
        char           val[BRED_DBG_VALUE_CAP] = {0};
        KmHostValue    hv                      = {0};
        size_t         bcount                  = 0;
        KmHostBinding* binds                   = dbg_scm_build_frame_bindings(dbg, &bcount);
        bool           ok                      = km_cartridge_eval_with_bindings_value(
            ed->scheme, binds, bcount, w->expr, &hv, val, sizeof(val), err, sizeof(err));
        dbg_scm_free_bindings(binds, bcount);
        if (ok) {
            dbg_scm_populate_var_from_host_val(&w->var, w->expr, &hv, val);
            km_host_value_free(&hv);
            snprintf(w->var.ui_path, sizeof(w->var.ui_path), "watch:%u", w->id);
            w->var.fmt = w->fmt;
            bred_dbg_format_var(&w->var);
            size_t budget = 64u;
            bred_dbg_restore_vars_state(ed, &w->var, 1u, nullptr, "", 0, &budget);
            w->fmt = w->var.fmt;
            snprintf(w->type_name, sizeof(w->type_name), "%s", w->var.type_name);
            snprintf(w->value, sizeof(w->value), "%s", w->var.display_val[0] ? w->var.display_val : w->var.raw_val);
            if (w->prev_value[0] && strcmp(w->prev_value, w->value) != 0)
                w->changed = true;
            w->var.changed = w->changed;
        } else {
            km_host_value_free(&hv);
            w->has_error = true;
            snprintf(w->error_msg, sizeof(w->error_msg), "%s", err[0] ? err : "scheme error");
            snprintf(w->value, sizeof(w->value), "<error: %.120s>", w->error_msg);
            snprintf(w->var.raw_val, sizeof(w->var.raw_val), "%s", w->value);
            snprintf(w->var.display_val, sizeof(w->var.display_val), "%s", w->value);
        }
    }
}

bool bred_dbg_register_printer(BredEditor* ed, const char* type_pattern, const char* proc_expr) {
    if (!ed || !type_pattern || !type_pattern[0] || !proc_expr || !proc_expr[0])
        return false;
    BredDbgSchemeState* ss = dbg_scm_ensure(ed);
    if (!ss)
        return false;
    for (size_t i = 0; i < ss->printer_count; ++i) {
        if (strcmp(ss->printers[i].type_pattern, type_pattern) == 0) {
            snprintf(ss->printers[i].proc_expr, sizeof(ss->printers[i].proc_expr), "%.511s", proc_expr);
            return true;
        }
    }
    if (ss->printer_count == ss->printer_cap) {
        size_t              next  = ss->printer_cap ? ss->printer_cap * 2u : 4u;
        BredDbgPrinterRule* grown = realloc(ss->printers, next * sizeof(*grown));
        if (!grown)
            return false;
        ss->printers    = grown;
        ss->printer_cap = next;
    }
    BredDbgPrinterRule rule = {0};
    snprintf(rule.type_pattern, sizeof(rule.type_pattern), "%.127s", type_pattern);
    snprintf(rule.proc_expr, sizeof(rule.proc_expr), "%.511s", proc_expr);
    ss->printers[ss->printer_count++] = rule;
    return true;
}

bool bred_dbg_format_with_printer(BredEditor* ed, const BredDbgVar* var, char* out, size_t cap) {
    if (!ed || !ed->scheme || !ed->dbg || !ed->dbg->scheme_state || !var || !out || cap == 0)
        return false;
    BredDbgSchemeState* ss = ed->dbg->scheme_state;
    for (size_t i = 0; i < ss->printer_count; ++i) {
        if (strstr(var->type_name, ss->printers[i].type_pattern) != nullptr) {
            KmHostValue hv       = bred_dbg_var_to_host_value(var, 2);
            char        err[256] = {0};
            bool        ok       = km_cartridge_call_expr_with_value(
                ed->scheme, ss->printers[i].proc_expr, &hv, out, cap, err, sizeof(err));
            km_host_value_free(&hv);
            return ok;
        }
    }
    return false;
}

bool bred_dbg_add_stop_hook(BredEditor* ed, const char* expr) {
    if (!ed || !expr || !expr[0])
        return false;
    BredDbgSchemeState* ss = dbg_scm_ensure(ed);
    if (!ss)
        return false;
    if (ss->stop_hook_count == ss->stop_hook_cap) {
        size_t next  = ss->stop_hook_cap ? ss->stop_hook_cap * 2u : 4u;
        char** grown = realloc(ss->stop_hooks, next * sizeof(char*));
        if (!grown)
            return false;
        ss->stop_hooks    = grown;
        ss->stop_hook_cap = next;
    }
    char* copy = dbg_scm_strdup(expr);
    if (!copy)
        return false;
    ss->stop_hooks[ss->stop_hook_count++] = copy;
    return true;
}

void bred_dbg_run_stop_hooks(BredEditor* ed) {
    if (!ed || !ed->scheme || !ed->dbg || !ed->dbg->scheme_state)
        return;
    BredDbgSchemeState* ss = ed->dbg->scheme_state;
    if (ss->hook_depth >= 4 || ss->stop_hook_count == 0)
        return;
    ss->hook_depth++;
    for (size_t i = 0; i < ss->stop_hook_count; ++i) {
        char val[128] = {0};
        char err[256] = {0};
        (void)bred_dbg_eval_scheme_expr(ed, ss->stop_hooks[i], val, sizeof(val), err, sizeof(err));
    }
    ss->hook_depth--;
}

/* ── Native Scheme Primitives for (bred debug) ───────────────────────────── */

static const char* dbg_hv_str(const KmHostValue* v) {
    return (v && (v->kind == KM_HOST_STRING || v->kind == KM_HOST_SYMBOL)) ? (v->as.string ? v->as.string : "")
                                                                           : nullptr;
}

static bool
dbg_scm_state(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    BredEditor* ed = ud;
    *out           = km_host_string_dup(ed->dbg ? bred_dbg_state_name(ed->dbg->state) : "idle");
    return true;
}

static bool
dbg_scm_launch(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed   = ud;
    const char* prog = (argc >= 1) ? dbg_hv_str(&argv[0]) : nullptr;
    if (!prog || !prog[0]) {
        snprintf(err, err_cap, "dbg/launch! expects program path");
        return false;
    }
    BredDbgLaunchConfig cfg = {.backend = BRED_DBG_BACKEND_AUTO};
    snprintf(cfg.program, sizeof(cfg.program), "%.511s", prog);
    if (argc >= 2 && dbg_hv_str(&argv[1]))
        snprintf(cfg.args, sizeof(cfg.args), "%.511s", dbg_hv_str(&argv[1]));
    if (argc >= 3 && dbg_hv_str(&argv[2]))
        bred_dbg_config_set_backend(&cfg, dbg_hv_str(&argv[2]));
    if (argc >= 4 && dbg_hv_str(&argv[3]))
        snprintf(cfg.cwd, sizeof(cfg.cwd), "%.511s", dbg_hv_str(&argv[3]));
    if (argc >= 5)
        cfg.stop_on_entry = argv[4].kind == KM_HOST_BOOL && argv[4].as.boolean;
    *out = km_host_bool(bred_dbg_launch(ed, &cfg));
    return true;
}

static bool
dbg_scm_last_error(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    const BredEditor* ed = ud;
    *out                 = km_host_string_dup(ed->dbg ? ed->dbg->last_error : "");
    return true;
}

static bool dbg_scm_stop(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    *out = km_host_bool(bred_dbg_stop(ud));
    return true;
}

static bool dbg_scm_cont(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    *out = km_host_bool(bred_dbg_continue(ud));
    return true;
}

static bool
dbg_scm_pause(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    *out = km_host_bool(bred_dbg_pause(ud));
    return true;
}

static bool
dbg_scm_step_over(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    *out = km_host_bool(bred_dbg_step_over(ud));
    return true;
}

static bool
dbg_scm_step_into(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    *out = km_host_bool(bred_dbg_step_into(ud));
    return true;
}

static bool
dbg_scm_step_out(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    *out = km_host_bool(bred_dbg_step_out(ud));
    return true;
}

static bool
dbg_scm_select_frame(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    if (argc < 1 || argv[0].kind != KM_HOST_INT) {
        snprintf(err, err_cap, "dbg/select-frame! expects integer");
        return false;
    }
    *out = km_host_bool(bred_dbg_select_frame(ud, (size_t)argv[0].as.integer));
    return true;
}

static bool
dbg_scm_select_thread(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    if (argc < 1 || argv[0].kind != KM_HOST_INT) {
        snprintf(err, err_cap, "dbg/select-thread! expects integer");
        return false;
    }
    *out = km_host_bool(bred_dbg_select_thread(ud, argv[0].as.integer));
    return true;
}

static bool
dbg_scm_locals(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    BredEditor* ed    = ud;
    KmHostValue alist = km_host_list_new(ed->dbg ? ed->dbg->local_count : 0u);
    if (ed->dbg) {
        for (size_t i = 0; i < ed->dbg->local_count; ++i) {
            (void)km_host_list_push(
                &alist,
                dbg_scm_alist_entry(ed->dbg->locals[i].name, bred_dbg_var_to_host_value(&ed->dbg->locals[i], 2)));
        }
    }
    *out = alist;
    return true;
}

/* What the sidebar shows, as alists: name, type and the formatted (possibly pretty-printed) value. */
static bool
dbg_scm_describe_locals(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    const BredEditor* ed   = ud;
    KmHostValue       list = km_host_list_new(ed->dbg ? ed->dbg->local_count : 0u);
    for (size_t i = 0; ed->dbg && i < ed->dbg->local_count; ++i) {
        const BredDbgVar* v   = &ed->dbg->locals[i];
        KmHostValue       obj = km_host_list_new(3u);
        (void)km_host_list_push(&obj, dbg_scm_alist_entry("name", km_host_string_dup(v->name)));
        (void)km_host_list_push(&obj, dbg_scm_alist_entry("type", km_host_string_dup(v->type_name)));
        (void)km_host_list_push(&obj, dbg_scm_alist_entry("value", km_host_string_dup(v->display_val)));
        (void)km_host_list_push(&list, obj);
    }
    *out = list;
    return true;
}

static bool dbg_scm_var(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed   = ud;
    const char* name = (argc >= 1) ? dbg_hv_str(&argv[0]) : nullptr;
    if (!name || !name[0]) {
        snprintf(err, err_cap, "dbg/var expects name string");
        return false;
    }
    if (ed->dbg) {
        for (size_t i = 0; i < ed->dbg->local_count; ++i) {
            if (strcmp(ed->dbg->locals[i].name, name) == 0) {
                *out = bred_dbg_var_to_host_value(&ed->dbg->locals[i], 2);
                return true;
            }
        }
    }
    char val[BRED_DBG_VALUE_CAP]  = {0};
    char type[BRED_DBG_SHORT_CAP] = {0};
    char ebuf[BRED_DBG_MSG_CAP]   = {0};
    if (!bred_dbg_eval_native(ed, name, val, sizeof(val), type, sizeof(type), ebuf, sizeof(ebuf))) {
        *out = km_host_bool(false);
        return true;
    }
    BredDbgVar tmp = {0};
    snprintf(tmp.name, sizeof(tmp.name), "%s", name);
    snprintf(tmp.type_name, sizeof(tmp.type_name), "%s", type);
    snprintf(tmp.raw_val, sizeof(tmp.raw_val), "%s", val);
    bred_dbg_parse_value_meta(&tmp);
    *out = bred_dbg_var_to_host_value(&tmp, 2);
    return true;
}

static bool dbg_scm_eval(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    const char* expr = (argc >= 1) ? dbg_hv_str(&argv[0]) : nullptr;
    if (!expr || !expr[0]) {
        snprintf(err, err_cap, "dbg/eval expects expression string");
        return false;
    }
    char val[BRED_DBG_VALUE_CAP]  = {0};
    char type[BRED_DBG_SHORT_CAP] = {0};
    char ebuf[BRED_DBG_MSG_CAP]   = {0};
    if (!bred_dbg_eval_native(ud, expr, val, sizeof(val), type, sizeof(type), ebuf, sizeof(ebuf))) {
        snprintf(err, err_cap, "%s", ebuf[0] ? ebuf : "dbg/eval failed");
        return false;
    }
    *out = km_host_string_dup(val);
    return true;
}

static bool
dbg_scm_eval_scheme(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    const char* expr = (argc >= 1) ? dbg_hv_str(&argv[0]) : nullptr;
    if (!expr || !expr[0]) {
        snprintf(err, err_cap, "dbg/eval-scheme expects expression string");
        return false;
    }
    char val[BRED_DBG_VALUE_CAP] = {0};
    char ebuf[BRED_DBG_MSG_CAP]  = {0};
    if (!bred_dbg_eval_scheme_expr(ud, expr, val, sizeof(val), ebuf, sizeof(ebuf))) {
        snprintf(err, err_cap, "%s", ebuf[0] ? ebuf : "dbg/eval-scheme failed");
        return false;
    }
    *out = km_host_string_dup(val);
    return true;
}

static bool dbg_scm_mem(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed   = ud;
    const char* addr = (argc >= 1) ? dbg_hv_str(&argv[0]) : nullptr;
    size_t      len =
        (argc >= 2 && argv[1].kind == KM_HOST_INT && argv[1].as.integer > 0) ? (size_t)argv[1].as.integer : 64u;
    if (!addr || !addr[0]) {
        snprintf(err, err_cap, "dbg/mem expects address string");
        return false;
    }
    if (!bred_dbg_read_memory(ed, addr, len)) {
        *out = km_host_bytevector_dup(nullptr, 0u);
        return true;
    }
    *out = km_host_bytevector_dup(ed->dbg->mem.bytes, ed->dbg->mem.len);
    return true;
}

static bool dbg_scm_reg(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed   = ud;
    const char* name = (argc >= 1) ? dbg_hv_str(&argv[0]) : nullptr;
    if (!name || !name[0]) {
        snprintf(err, err_cap, "dbg/reg expects register name");
        return false;
    }
    if (ed->dbg) {
        (void)bred_dbg_refresh_registers(ed);
        for (size_t i = 0; i < ed->dbg->reg_count; ++i) {
            if (strcmp(ed->dbg->regs[i].name, name) == 0) {
                *out = km_host_string_dup(ed->dbg->regs[i].value);
                return true;
            }
        }
    }
    *out = km_host_bool(false);
    return true;
}

static bool
dbg_scm_stack(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    BredEditor* ed   = ud;
    KmHostValue list = km_host_list_new(ed->dbg ? ed->dbg->frame_count : 0u);
    if (ed->dbg) {
        for (size_t i = 0; i < ed->dbg->frame_count; ++i) {
            const BredDbgFrame* f   = &ed->dbg->frames[i];
            KmHostValue         obj = km_host_list_new(4u);
            (void)km_host_list_push(&obj, dbg_scm_alist_entry("index", km_host_int((int64_t)f->index)));
            (void)km_host_list_push(&obj, dbg_scm_alist_entry("func", km_host_string_dup(f->func)));
            (void)km_host_list_push(
                &obj,
                dbg_scm_alist_entry("file", km_host_string_dup(f->mapped_file[0] ? f->mapped_file : f->raw_file)));
            (void)km_host_list_push(&obj, dbg_scm_alist_entry("line", km_host_int((int64_t)f->line)));
            (void)km_host_list_push(&list, obj);
        }
    }
    *out = list;
    return true;
}

static bool
dbg_scm_threads(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    BredEditor* ed   = ud;
    KmHostValue list = km_host_list_new(ed->dbg ? ed->dbg->thread_count : 0u);
    if (ed->dbg) {
        for (size_t i = 0; i < ed->dbg->thread_count; ++i) {
            KmHostValue obj = km_host_list_new(2u);
            (void)km_host_list_push(&obj, dbg_scm_alist_entry("id", km_host_int(ed->dbg->threads[i].id)));
            (void)km_host_list_push(&obj, dbg_scm_alist_entry("name", km_host_string_dup(ed->dbg->threads[i].name)));
            (void)km_host_list_push(&list, obj);
        }
    }
    *out = list;
    return true;
}

static bool dbg_scm_bps(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    BredEditor* ed   = ud;
    KmHostValue list = km_host_list_new(ed->dbg ? ed->dbg->bp_count : 0u);
    if (ed->dbg) {
        for (size_t i = 0; i < ed->dbg->bp_count; ++i) {
            const BredDbgBreakpoint* bp  = &ed->dbg->bps[i];
            KmHostValue              obj = km_host_list_new(4u);
            (void)km_host_list_push(&obj, dbg_scm_alist_entry("id", km_host_int((int64_t)bp->id)));
            (void)km_host_list_push(&obj, dbg_scm_alist_entry("file", km_host_string_dup(bp->file)));
            (void)km_host_list_push(&obj, dbg_scm_alist_entry("line", km_host_int((int64_t)bp->line)));
            (void)km_host_list_push(&obj, dbg_scm_alist_entry("enabled", km_host_bool(bp->enabled)));
            (void)km_host_list_push(&list, obj);
        }
    }
    *out = list;
    return true;
}

static bool
dbg_scm_toggle_bp(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    const char* file = (argc >= 1) ? dbg_hv_str(&argv[0]) : nullptr;
    if (!file || argc < 2 || argv[1].kind != KM_HOST_INT || argv[1].as.integer <= 0) {
        snprintf(err, err_cap, "dbg/toggle-breakpoint! expects (file positive-line)");
        return false;
    }
    *out = km_host_bool(bred_dbg_toggle_breakpoint(ud, file, (size_t)argv[1].as.integer));
    return true;
}

static bool
dbg_scm_add_watch(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    const char* expr = (argc >= 1) ? dbg_hv_str(&argv[0]) : nullptr;
    if (!expr || !expr[0]) {
        snprintf(err, err_cap, "dbg/add-watch! expects expr string");
        return false;
    }
    *out = km_host_int((int64_t)bred_dbg_add_watch(ud, BRED_DBG_WATCH_NATIVE, expr));
    return true;
}

static bool
dbg_scm_add_scm_watch(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    const char* expr = (argc >= 1) ? dbg_hv_str(&argv[0]) : nullptr;
    if (!expr || !expr[0]) {
        snprintf(err, err_cap, "dbg/add-scheme-watch! expects expr string");
        return false;
    }
    *out = km_host_int((int64_t)bred_dbg_add_watch(ud, BRED_DBG_WATCH_SCHEME, expr));
    return true;
}

static bool
dbg_scm_rm_watch(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    if (argc < 1 || argv[0].kind != KM_HOST_INT) {
        snprintf(err, err_cap, "dbg/remove-watch! expects integer id");
        return false;
    }
    *out = km_host_bool(bred_dbg_remove_watch(ud, (uint32_t)argv[0].as.integer));
    return true;
}

static bool
dbg_scm_reg_printer(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    const char* pat  = (argc >= 1) ? dbg_hv_str(&argv[0]) : nullptr;
    const char* proc = (argc >= 2) ? dbg_hv_str(&argv[1]) : nullptr;
    if (!pat || !proc) {
        snprintf(err, err_cap, "dbg/register-printer! expects (type-pattern proc-expr)");
        return false;
    }
    *out = km_host_bool(bred_dbg_register_printer(ud, pat, proc));
    return true;
}

static bool
dbg_scm_add_hook(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    const char* expr = (argc >= 1) ? dbg_hv_str(&argv[0]) : nullptr;
    if (!expr || !expr[0]) {
        snprintf(err, err_cap, "dbg/add-hook! expects expr string");
        return false;
    }
    *out = km_host_bool(bred_dbg_add_stop_hook(ud, expr));
    return true;
}

static bool
dbg_scm_add_smap(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    const char* from = (argc >= 1) ? dbg_hv_str(&argv[0]) : nullptr;
    const char* to   = (argc >= 2) ? dbg_hv_str(&argv[1]) : nullptr;
    if (!from || !to) {
        snprintf(err, err_cap, "bred/dbg-add-source-map! expects (from to)");
        return false;
    }
    *out = km_host_bool(bred_dbg_sourcemap_add(ud, from, to));
    return true;
}

static bool
dbg_scm_clear_smap(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    bred_dbg_sourcemap_clear(ud);
    *out = km_host_bool(true);
    return true;
}

static bool
dbg_scm_define_target(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed   = ud;
    const char* name = (argc >= 1) ? dbg_hv_str(&argv[0]) : nullptr;
    const char* prog = (argc >= 2) ? dbg_hv_str(&argv[1]) : nullptr;
    if (!name || !name[0] || !prog || !prog[0]) {
        snprintf(err, err_cap, "dbg/define-target! expects (name program [args [backend [cwd]]])");
        return false;
    }
    BredDbgState* dbg = bred_dbg_ensure(ed);
    if (!dbg)
        return false;
    BredDbgLaunchConfig cfg = {.backend = BRED_DBG_BACKEND_AUTO};
    snprintf(cfg.program, sizeof(cfg.program), "%.511s", prog);
    if (argc >= 3 && dbg_hv_str(&argv[2]))
        snprintf(cfg.args, sizeof(cfg.args), "%.511s", dbg_hv_str(&argv[2]));
    if (argc >= 4 && dbg_hv_str(&argv[3]))
        bred_dbg_config_set_backend(&cfg, dbg_hv_str(&argv[3]));
    if (argc >= 5 && dbg_hv_str(&argv[4]))
        snprintf(cfg.cwd, sizeof(cfg.cwd), "%.511s", dbg_hv_str(&argv[4]));

    for (size_t i = 0; i < dbg->saved_target_count; ++i) {
        if (strcmp(dbg->saved_target_names[i], name) == 0) {
            dbg->saved_targets[i] = cfg;
            *out                  = km_host_bool(true);
            return true;
        }
    }
    if (dbg->saved_target_count == dbg->saved_target_cap) {
        size_t               next = dbg->saved_target_cap ? dbg->saved_target_cap * 2u : 4u;
        BredDbgLaunchConfig* gt   = realloc(dbg->saved_targets, next * sizeof(*gt));
        char**               gn   = realloc(dbg->saved_target_names, next * sizeof(char*));
        if (!gt || !gn) {
            free(gt);
            free(gn);
            return false;
        }
        dbg->saved_targets      = gt;
        dbg->saved_target_names = gn;
        dbg->saved_target_cap   = next;
    }
    dbg->saved_target_names[dbg->saved_target_count] = dbg_scm_strdup(name);
    dbg->saved_targets[dbg->saved_target_count]      = cfg;
    dbg->saved_target_count++;
    *out = km_host_bool(true);
    return true;
}

static bool dbg_scm_load_daybreak_map(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    const char* path = (argc >= 1) ? dbg_hv_str(&argv[0]) : nullptr;
    if (!path || !path[0]) {
        snprintf(err, err_cap, "dbg/load-daybreak-map! expects path string");
        return false;
    }
    *out = km_host_bool(bred_dbg_daybreak_load_map(ud, path));
    return true;
}

static bool dbg_scm_define_daybreak_target(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed   = ud;
    const char* name = (argc >= 1) ? dbg_hv_str(&argv[0]) : nullptr;
    const char* prog = (argc >= 2) ? dbg_hv_str(&argv[1]) : nullptr;
    if (!name || !name[0] || !prog || !prog[0]) {
        snprintf(
            err, err_cap, "dbg/define-daybreak-target! expects (name program [include-dir [map-path [backend]]])");
        return false;
    }
    BredDbgState* dbg = bred_dbg_ensure(ed);
    if (!dbg)
        return false;
    BredDbgLaunchConfig cfg = {.backend = BRED_DBG_BACKEND_AUTO};
    snprintf(cfg.program, sizeof(cfg.program), "%.511s", prog);
    if (argc >= 3 && dbg_hv_str(&argv[2]))
        snprintf(cfg.daybreak_include_dir, sizeof(cfg.daybreak_include_dir), "%.511s", dbg_hv_str(&argv[2]));
    if (argc >= 4 && dbg_hv_str(&argv[3]))
        snprintf(cfg.daybreak_map, sizeof(cfg.daybreak_map), "%.511s", dbg_hv_str(&argv[3]));
    if (argc >= 5 && dbg_hv_str(&argv[4]))
        bred_dbg_config_set_backend(&cfg, dbg_hv_str(&argv[4]));

    for (size_t i = 0; i < dbg->saved_target_count; ++i) {
        if (strcmp(dbg->saved_target_names[i], name) == 0) {
            dbg->saved_targets[i] = cfg;
            *out                  = km_host_bool(true);
            return true;
        }
    }
    if (dbg->saved_target_count == dbg->saved_target_cap) {
        size_t               next = dbg->saved_target_cap ? dbg->saved_target_cap * 2u : 4u;
        BredDbgLaunchConfig* gt   = realloc(dbg->saved_targets, next * sizeof(*gt));
        char**               gn   = realloc(dbg->saved_target_names, next * sizeof(char*));
        if (!gt || !gn) {
            free(gt);
            free(gn);
            return false;
        }
        dbg->saved_targets      = gt;
        dbg->saved_target_names = gn;
        dbg->saved_target_cap   = next;
    }
    dbg->saved_target_names[dbg->saved_target_count] = dbg_scm_strdup(name);
    dbg->saved_targets[dbg->saved_target_count]      = cfg;
    dbg->saved_target_count++;
    *out = km_host_bool(true);
    return true;
}

static bool
dbg_scm_daybreak_active(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    BredEditor* ed = ud;
    *out           = km_host_bool(ed->dbg && bred_dbg_daybreak_is_active(ed->dbg));
    return true;
}

static bool dbg_scm_daybreak_step_filter(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    if (argc < 1 || argv[0].kind != KM_HOST_BOOL) {
        snprintf(err, err_cap, "dbg/daybreak-step-filter! expects boolean");
        return false;
    }
    *out = km_host_bool(bred_dbg_daybreak_set_step_filter(ud, argv[0].as.boolean));
    return true;
}

static bool dbg_scm_daybreak_enum_name(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed    = ud;
    const char* ename = (argc >= 1) ? dbg_hv_str(&argv[0]) : nullptr;
    if (!ename || argc < 2) {
        snprintf(err, err_cap, "dbg/daybreak-enum-name expects (enum-name value)");
        return false;
    }
    if (!ed->dbg || !ed->dbg->daybreak) {
        *out = km_host_bool(false);
        return true;
    }
    char formatted[BRED_DBG_SHORT_CAP] = {0};
    if (argv[1].kind == KM_HOST_INT) {
        if (bred_dbg_daybreak_lookup_enum_int(
                ed->dbg->daybreak, ename, argv[1].as.integer, formatted, sizeof(formatted))) {
            *out = km_host_string_dup(formatted);
            return true;
        }
    } else if (dbg_hv_str(&argv[1])) {
        if (bred_dbg_daybreak_format_enum(
                ed->dbg->daybreak, ename, dbg_hv_str(&argv[1]), formatted, sizeof(formatted))) {
            *out = km_host_string_dup(formatted);
            return true;
        }
    }
    *out = km_host_bool(false);
    return true;
}

static bool
dbg_scm_daybreak_launch(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed   = ud;
    const char* prog = (argc >= 1) ? dbg_hv_str(&argv[0]) : nullptr;
    if (!prog || !prog[0]) {
        snprintf(err, err_cap, "dbg/daybreak-launch! expects program path");
        return false;
    }
    BredDbgLaunchConfig cfg = {.backend = BRED_DBG_BACKEND_AUTO};
    snprintf(cfg.program, sizeof(cfg.program), "%.511s", prog);
    if (argc >= 2 && dbg_hv_str(&argv[1]))
        snprintf(cfg.daybreak_include_dir, sizeof(cfg.daybreak_include_dir), "%.511s", dbg_hv_str(&argv[1]));
    if (argc >= 3 && dbg_hv_str(&argv[2]))
        snprintf(cfg.daybreak_map, sizeof(cfg.daybreak_map), "%.511s", dbg_hv_str(&argv[2]));
    if (argc >= 4 && dbg_hv_str(&argv[3]))
        bred_dbg_config_set_backend(&cfg, dbg_hv_str(&argv[3]));
    *out = km_host_bool(bred_dbg_launch(ed, &cfg));
    return true;
}

static bool
dbg_scm_pair_array(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    const char* ptr_expr = (argc >= 1) ? dbg_hv_str(&argv[0]) : nullptr;
    const char* len_expr = (argc >= 2) ? dbg_hv_str(&argv[1]) : nullptr;
    const char* scope    = (argc >= 3) ? dbg_hv_str(&argv[2]) : "";
    if (!ptr_expr || !ptr_expr[0] || !len_expr || !len_expr[0]) {
        snprintf(err, err_cap, "dbg/pair-array! expects (ptr-expr len-expr [scope-func])");
        return false;
    }
    uint32_t id = bred_dbg_pair_array_expr(ud, ptr_expr, len_expr, scope);
    *out        = km_host_bool(id != 0u);
    return true;
}

static bool dbg_scm_pair_array_fields(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    const char* stype  = (argc >= 1) ? dbg_hv_str(&argv[0]) : nullptr;
    const char* pfield = (argc >= 2) ? dbg_hv_str(&argv[1]) : nullptr;
    const char* lfield = (argc >= 3) ? dbg_hv_str(&argv[2]) : nullptr;
    if (!stype || !stype[0] || !pfield || !pfield[0] || !lfield || !lfield[0]) {
        snprintf(err, err_cap, "dbg/pair-array-fields! expects (struct-type ptr-field len-field)");
        return false;
    }
    uint32_t id = bred_dbg_pair_array_fields(ud, stype, pfield, lfield);
    *out        = km_host_bool(id != 0u);
    return true;
}

static bool
dbg_scm_unpair_array(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    const char* ptr_name = (argc >= 1) ? dbg_hv_str(&argv[0]) : nullptr;
    if (!ptr_name || !ptr_name[0]) {
        snprintf(err, err_cap, "dbg/unpair-array! expects ptr-name string");
        return false;
    }
    *out = km_host_bool(bred_dbg_unpair_array_by_ptr(ud, ptr_name));
    return true;
}

static bool dbg_scm_clear_array_pairs(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    bred_dbg_clear_array_pairs(ud);
    *out = km_host_bool(true);
    return true;
}

static bool
dbg_scm_set_page_size(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    if (argc < 1 || argv[0].kind != KM_HOST_INT || argv[0].as.integer <= 0) {
        snprintf(err, err_cap, "dbg/set-page-size! expects positive integer");
        return false;
    }
    bred_dbg_set_page_size(ud, (size_t)argv[0].as.integer);
    *out = km_host_int((int64_t)bred_dbg_page_size(((BredEditor*)ud)->dbg));
    return true;
}

void bred_dbg_scheme_attach(BredEditor* ed) {
    if (!ed || !ed->scheme)
        return;
    struct Reg {
        const char*    name;
        KmHostNativeFn fn;
    };
    static const struct Reg NATIVES[] = {
        {"dbg/state", dbg_scm_state},
        {"dbg/launch!", dbg_scm_launch},
        {"dbg/last-error", dbg_scm_last_error},
        {"dbg/stop!", dbg_scm_stop},
        {"dbg/continue!", dbg_scm_cont},
        {"dbg/pause!", dbg_scm_pause},
        {"dbg/step-over!", dbg_scm_step_over},
        {"dbg/step-into!", dbg_scm_step_into},
        {"dbg/step-out!", dbg_scm_step_out},
        {"dbg/select-frame!", dbg_scm_select_frame},
        {"dbg/select-thread!", dbg_scm_select_thread},
        {"dbg/locals", dbg_scm_locals},
        {"dbg/describe-locals", dbg_scm_describe_locals},
        {"dbg/var", dbg_scm_var},
        {"dbg/eval", dbg_scm_eval},
        {"dbg/eval-scheme", dbg_scm_eval_scheme},
        {"dbg/mem", dbg_scm_mem},
        {"dbg/reg", dbg_scm_reg},
        {"dbg/stack", dbg_scm_stack},
        {"dbg/threads", dbg_scm_threads},
        {"dbg/breakpoints", dbg_scm_bps},
        {"dbg/toggle-breakpoint!", dbg_scm_toggle_bp},
        {"dbg/add-watch!", dbg_scm_add_watch},
        {"dbg/add-scheme-watch!", dbg_scm_add_scm_watch},
        {"dbg/remove-watch!", dbg_scm_rm_watch},
        {"dbg/register-printer!", dbg_scm_reg_printer},
        {"dbg/add-hook!", dbg_scm_add_hook},
        {"dbg/add-source-map!", dbg_scm_add_smap},
        {"dbg/clear-source-maps!", dbg_scm_clear_smap},
        {"bred/dbg-add-source-map!", dbg_scm_add_smap},
        {"bred/dbg-clear-source-maps!", dbg_scm_clear_smap},
        {"dbg/define-target!", dbg_scm_define_target},
        {"dbg/load-daybreak-map!", dbg_scm_load_daybreak_map},
        {"dbg/define-daybreak-target!", dbg_scm_define_daybreak_target},
        {"dbg/daybreak-active?", dbg_scm_daybreak_active},
        {"dbg/daybreak-step-filter!", dbg_scm_daybreak_step_filter},
        {"dbg/daybreak-enum-name", dbg_scm_daybreak_enum_name},
        {"dbg/daybreak-launch!", dbg_scm_daybreak_launch},
        {"dbg/pair-array!", dbg_scm_pair_array},
        {"dbg/pair-array-fields!", dbg_scm_pair_array_fields},
        {"dbg/unpair-array!", dbg_scm_unpair_array},
        {"dbg/clear-array-pairs!", dbg_scm_clear_array_pairs},
        {"dbg/set-page-size!", dbg_scm_set_page_size},
        {"dbg/register-adapter!", bred_scm_dbg_register_adapter},
        {"dbg/notify-stopped!", bred_scm_dbg_notify_stopped},
        {"dbg/notify-running!", bred_scm_dbg_notify_running},
        {"dbg/notify-exited!", bred_scm_dbg_notify_exited},
        {"dbg/console-append!", bred_scm_dbg_console_append},
        {"dbg/output-append!", bred_scm_dbg_output_append},
        {"dbg/adapter-breakpoints", bred_scm_dbg_adapter_breakpoints},
        {"dbg/breakpoint-verified!", bred_scm_dbg_breakpoint_verified},
    };
    KmHostNativeEntry entries[sizeof(NATIVES) / sizeof(NATIVES[0])] = {};
    for (size_t i = 0; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        (void)km_cartridge_define_native(ed->scheme, NATIVES[i].name, NATIVES[i].fn, ed);
        entries[i] = (KmHostNativeEntry){
            .name     = NATIVES[i].name,
            .fn       = NATIVES[i].fn,
            .userdata = ed,
        };
    }
    const char* lib_parts[2] = {"bred", "debug-native"};
    (void)km_cartridge_register_library(ed->scheme, lib_parts, 2u, entries, sizeof(entries) / sizeof(entries[0]));
}

static bool dbg_file_is_regular(const char* path) {
    if (!path || !path[0])
        return false;
    struct stat st = {0};
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

bool bred_dbg_load_project_config(BredEditor* ed) {
    if (!ed)
        return false;
    char candidates[3][BRED_PATH_CAP];
    int  count = 0;
    if (ed->project_root[0]) {
        snprintf(candidates[count++], BRED_PATH_CAP, "%.480s/.bred-debug.scm", ed->project_root);
    }
    snprintf(candidates[count++], BRED_PATH_CAP, ".bred-debug.scm");
    const char* home = getenv("HOME");
    if (home && home[0]) {
        snprintf(candidates[count++], BRED_PATH_CAP, "%.460s/.config/bred/debug.scm", home);
    }
    bool loaded_any = false;
    for (int i = 0; i < count; ++i) {
        if (!dbg_file_is_regular(candidates[i]))
            continue;
        char err[256] = {0};
        if (bred_scheme_load_file(ed, candidates[i], err, sizeof(err))) {
            loaded_any = true;
            char msg[BRED_PATH_CAP + 48u];
            snprintf(msg, sizeof(msg), "Loaded debug config: %.480s", candidates[i]);
            bred_editor_log(ed, msg);
        }
    }
    return loaded_any;
}
