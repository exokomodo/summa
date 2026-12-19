#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L

#include <daybreak/db_codegen.h>
#include <daybreak/db_parser.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char*  data;
    size_t len;
    size_t cap;
    bool   oom;
} DbBuf;

static void db_buf_free(DbBuf* b) {
    free(b->data);
    b->data = nullptr;
    b->len  = 0;
    b->cap  = 0;
}

static void db_buf_append_n(DbBuf* b, const char* s, size_t n) {
    if (b->oom || !s || n == 0)
        return;
    size_t need = b->len + n + 1u;
    if (need > b->cap) {
        size_t next = b->cap ? b->cap * 2u : 1024u;
        while (next < need)
            next *= 2u;
        char* grown = realloc(b->data, next);
        if (!grown) {
            b->oom = true;
            return;
        }
        b->data = grown;
        b->cap  = next;
    }
    memcpy(b->data + b->len, s, n);
    b->len += n;
    b->data[b->len] = '\0';
}

static void db_buf_append(DbBuf* b, const char* s) {
    if (s)
        db_buf_append_n(b, s, strlen(s));
}

static void db_buf_indent(DbBuf* b, int depth) {
    for (int i = 0; i < depth; ++i)
        db_buf_append(b, "    ");
}

static char* db_cg_strdup(const char* s) {
    if (!s)
        return nullptr;
    size_t n = strlen(s);
    char*  p = malloc(n + 1u);
    if (!p)
        return nullptr;
    memcpy(p, s, n + 1u);
    return p;
}

static void db_buf_append_size(DbBuf* b, size_t val) {
    char tmp[32];
    int  n = snprintf(tmp, sizeof(tmp), "%zu", val);
    if (n > 0)
        db_buf_append_n(b, tmp, (size_t)n);
}

static void db_buf_append_i64(DbBuf* b, long long val) {
    char tmp[32];
    int  n = snprintf(tmp, sizeof(tmp), "%lld", val);
    if (n > 0)
        db_buf_append_n(b, tmp, (size_t)n);
}

static void db_buf_append_c_escaped(DbBuf* b, const char* s) {
    if (!s)
        return;
    for (const char* p = s; *p; ++p) {
        if (*p == '\\' || *p == '"') {
            db_buf_append_n(b, "\\", 1u);
            db_buf_append_n(b, p, 1u);
        } else {
            db_buf_append_n(b, p, 1u);
        }
    }
}

static void db_buf_append_json_str(DbBuf* b, const char* s) {
    db_buf_append_n(b, "\"", 1u);
    if (s) {
        for (const unsigned char* p = (const unsigned char*)s; *p; ++p) {
            unsigned char c = *p;
            switch (c) {
            case '"':
                db_buf_append(b, "\\\"");
                break;
            case '\\':
                db_buf_append(b, "\\\\");
                break;
            case '\b':
                db_buf_append(b, "\\b");
                break;
            case '\f':
                db_buf_append(b, "\\f");
                break;
            case '\n':
                db_buf_append(b, "\\n");
                break;
            case '\r':
                db_buf_append(b, "\\r");
                break;
            case '\t':
                db_buf_append(b, "\\t");
                break;
            default:
                if (c < 0x20u) {
                    char esc[8];
                    int  n = snprintf(esc, sizeof(esc), "\\u%04x", (unsigned int)c);
                    if (n > 0)
                        db_buf_append_n(b, esc, (size_t)n);
                } else {
                    db_buf_append_n(b, (const char*)p, 1u);
                }
                break;
            }
        }
    }
    db_buf_append_n(b, "\"", 1u);
}

static char* db_canonicalize_path(const char* path) {
    if (!path || !path[0])
        return db_cg_strdup("<memory>");
    if (strcmp(path, "<memory>") == 0)
        return db_cg_strdup(path);
    char* resolved = realpath(path, nullptr);
    if (resolved)
        return resolved;
    return db_cg_strdup(path);
}

/* ── Module Loader ───────────────────────────────────────────────────────── */

typedef struct {
    char*     path;
    DbProgram prog;
} DbModule;

typedef struct {
    DbModule*          modules;
    size_t             count;
    size_t             cap;
    const char* const* search_dirs;
    size_t             search_dir_count;
    char*              err_buf;
    size_t             err_cap;
} DbModuleSet;

static void db_module_set_free(DbModuleSet* ms) {
    for (size_t i = 0; i < ms->count; ++i) {
        free(ms->modules[i].path);
        db_program_free(&ms->modules[i].prog);
    }
    free(ms->modules);
    ms->modules = nullptr;
    ms->count   = 0;
}

static char* db_read_file_alloc(const char* path) {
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
    char* s = malloc((size_t)sz + 1u);
    if (!s) {
        fclose(f);
        return nullptr;
    }
    size_t n = fread(s, 1, (size_t)sz, f);
    fclose(f);
    s[n] = '\0';
    return s;
}

static char* db_dir_of(const char* path) {
    if (!path)
        return db_cg_strdup(".");
    const char* slash = strrchr(path, '/');
    if (!slash)
        return db_cg_strdup(".");
    if (slash == path)
        return db_cg_strdup("/");
    size_t n = (size_t)(slash - path);
    char*  d = malloc(n + 1u);
    if (!d)
        return nullptr;
    memcpy(d, path, n);
    d[n] = '\0';
    return d;
}

static char* db_resolve_import_path(const DbModuleSet* ms, const char* from_dir, const char* rel) {
    if (!rel)
        return nullptr;
    FILE* direct = fopen(rel, "rb");
    if (direct) {
        fclose(direct);
        return db_cg_strdup(rel);
    }
    if (from_dir && *from_dir) {
        size_t cap  = strlen(from_dir) + strlen(rel) + 4u;
        char*  cand = malloc(cap);
        if (cand) {
            snprintf(cand, cap, "%s/%s", from_dir, rel);
            FILE* f = fopen(cand, "rb");
            if (f) {
                fclose(f);
                return cand;
            }
            free(cand);
        }
    }
    for (size_t i = 0; i < ms->search_dir_count; ++i) {
        const char* dir = ms->search_dirs[i];
        if (!dir || !*dir)
            continue;
        size_t cap  = strlen(dir) + strlen(rel) + 4u;
        char*  cand = malloc(cap);
        if (cand) {
            snprintf(cand, cap, "%s/%s", dir, rel);
            FILE* f = fopen(cand, "rb");
            if (f) {
                fclose(f);
                return cand;
            }
            free(cand);
        }
    }
    return nullptr;
}

static bool db_has_module(const DbModuleSet* ms, const char* path) {
    for (size_t i = 0; i < ms->count; ++i) {
        if (strcmp(ms->modules[i].path, path) == 0)
            return true;
    }
    return false;
}

static bool db_load_program_recursive(DbModuleSet* ms, DbProgram prog, const char* key_path, const char* dir) {
    for (size_t i = 0; i < prog.count; ++i) {
        const DbDecl* d = prog.decls[i];
        if (d->kind != DB_DECL_IMPORT)
            continue;
        char* raw_resolved = db_resolve_import_path(ms, dir, d->as.path);
        if (!raw_resolved) {
            if (ms->err_buf && ms->err_cap > 0) {
                snprintf(ms->err_buf, ms->err_cap, "unable to resolve import: %.200s", d->as.path);
            }
            db_program_free(&prog);
            return false;
        }
        char* resolved = db_canonicalize_path(raw_resolved);
        free(raw_resolved);
        if (!resolved) {
            db_program_free(&prog);
            return false;
        }
        if (db_has_module(ms, resolved)) {
            free(resolved);
            continue;
        }
        char* imp_src = db_read_file_alloc(resolved);
        if (!imp_src) {
            free(resolved);
            db_program_free(&prog);
            return false;
        }
        DbProgram imp_prog = {0};
        bool      ok       = db_parse_cstr(imp_src, &imp_prog, ms->err_buf, ms->err_cap);
        free(imp_src);
        if (!ok) {
            free(resolved);
            db_program_free(&prog);
            return false;
        }
        char* imp_dir = db_dir_of(resolved);
        ok            = db_load_program_recursive(ms, imp_prog, resolved, imp_dir);
        free(imp_dir);
        free(resolved);
        if (!ok) {
            db_program_free(&prog);
            return false;
        }
    }

    if (ms->count == ms->cap) {
        size_t    next  = ms->cap ? ms->cap * 2u : 8u;
        DbModule* grown = realloc(ms->modules, next * sizeof(DbModule));
        if (!grown) {
            db_program_free(&prog);
            return false;
        }
        ms->modules = grown;
        ms->cap     = next;
    }
    ms->modules[ms->count++] = (DbModule){.path = db_cg_strdup(key_path), .prog = prog};
    return true;
}

/* ── Type Table & Symbol Inference ───────────────────────────────────────── */

typedef struct {
    char* name;
    char* ctype;
} DbSymType;

typedef struct {
    DbSymType* globals;
    size_t     global_count;
    size_t     global_cap;
    DbSymType* fun_rets;
    size_t     fun_count;
    size_t     fun_cap;
    DbSymType* locals;
    size_t     local_count;
    size_t     local_cap;
} DbTypeEnv;

static void db_sym_list_free(DbSymType* arr, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        free(arr[i].name);
        free(arr[i].ctype);
    }
    free(arr);
}

static void db_type_env_free(DbTypeEnv* env) {
    db_sym_list_free(env->globals, env->global_count);
    db_sym_list_free(env->fun_rets, env->fun_count);
    db_sym_list_free(env->locals, env->local_count);
    memset(env, 0, sizeof(*env));
}

static void db_sym_put(DbSymType** arr, size_t* count, size_t* cap, const char* name, const char* ctype) {
    for (size_t i = 0; i < *count; ++i) {
        if (strcmp((*arr)[i].name, name) == 0) {
            free((*arr)[i].ctype);
            (*arr)[i].ctype = db_cg_strdup(ctype);
            return;
        }
    }
    if (*count == *cap) {
        size_t     next  = *cap ? *cap * 2u : 16u;
        DbSymType* grown = realloc(*arr, next * sizeof(DbSymType));
        if (!grown)
            return;
        *arr = grown;
        *cap = next;
    }
    (*arr)[(*count)++] = (DbSymType){.name = db_cg_strdup(name), .ctype = db_cg_strdup(ctype)};
}

static const char* db_sym_get(const DbSymType* arr, size_t count, const char* name) {
    for (size_t i = count; i > 0; --i) {
        if (strcmp(arr[i - 1u].name, name) == 0)
            return arr[i - 1u].ctype;
    }
    return nullptr;
}

static void db_format_type_expr(const DbTypeExpr* ty, DbBuf* out) {
    if (!ty) {
        db_buf_append(out, "int");
        return;
    }
    if (ty->is_ptr) {
        db_format_type_expr(ty->pointee, out);
        db_buf_append(out, "*");
        return;
    }
    if (strcmp(ty->name, "i64") == 0)
        db_buf_append(out, "int64_t");
    else if (strcmp(ty->name, "u64") == 0)
        db_buf_append(out, "uint64_t");
    else if (strcmp(ty->name, "f64") == 0)
        db_buf_append(out, "double");
    else if (strcmp(ty->name, "f32") == 0)
        db_buf_append(out, "float");
    else if (strcmp(ty->name, "usize") == 0)
        db_buf_append(out, "size_t");
    else
        db_buf_append(out, ty->name);
}

static char* db_type_expr_to_cstr(const DbTypeExpr* ty) {
    DbBuf b = {0};
    db_format_type_expr(ty, &b);
    return b.data ? b.data : db_cg_strdup("int");
}

static char* db_infer_expr_ctype(const DbTypeEnv* env, const DbExpr* ex) {
    if (!ex)
        return db_cg_strdup("int");
    switch (ex->kind) {
    case DB_EXPR_INT:
        return db_cg_strdup("int");
    case DB_EXPR_FLOAT:
        return db_cg_strdup("double");
    case DB_EXPR_BOOL:
        return db_cg_strdup("bool");
    case DB_EXPR_STRING:
        return db_cg_strdup("ccstring");
    case DB_EXPR_IDENT: {
        const char* loc = db_sym_get(env->locals, env->local_count, ex->as.literal);
        if (loc)
            return db_cg_strdup(loc);
        const char* glb = db_sym_get(env->globals, env->global_count, ex->as.literal);
        if (glb)
            return db_cg_strdup(glb);
        return db_cg_strdup("int");
    }
    case DB_EXPR_ENUM_LIT:
        return db_cg_strdup(ex->as.enum_lit.enum_name);
    case DB_EXPR_STRUCT_LIT:
        return db_cg_strdup(ex->as.struct_lit.type_name);
    case DB_EXPR_NEW: {
        size_t n = strlen(ex->as.struct_lit.type_name) + 2u;
        char*  s = malloc(n);
        if (s)
            snprintf(s, n, "%s*", ex->as.struct_lit.type_name);
        return s;
    }
    case DB_EXPR_ARRAY_LIT:
        if (ex->as.array_lit.item_count > 0) {
            return db_infer_expr_ctype(env, ex->as.array_lit.items[0]);
        }
        return db_cg_strdup("int");
    case DB_EXPR_CALL: {
        const char* c      = ex->as.call.callee;
        const char* fn_ret = db_sym_get(env->fun_rets, env->fun_count, c);
        if (fn_ret)
            return db_cg_strdup(fn_ret);
        if (strcmp(c, "db_list_new") == 0)
            return db_cg_strdup("DbIntList");
        if (strcmp(c, "db_str_concat") == 0)
            return db_cg_strdup("cstring");
        if (strcmp(c, "db_list_len") == 0 || strcmp(c, "db_str_len") == 0 || strcmp(c, "sizeof") == 0) {
            return db_cg_strdup("size_t");
        }
        if (strcmp(c, "db_list_get") == 0 || strcmp(c, "db_dron_eval_sum") == 0) {
            return db_cg_strdup("int64_t");
        }
        if (strcmp(c, "db_str_eq") == 0 || strcmp(c, "db_dron_valid") == 0 || strcmp(c, "eq") == 0 ||
            strcmp(c, "equals") == 0 || strcmp(c, "neq") == 0 || strcmp(c, "lt") == 0 || strcmp(c, "lte") == 0 ||
            strcmp(c, "gt") == 0 || strcmp(c, "gte") == 0 || strcmp(c, "not") == 0 || strcmp(c, "and") == 0 ||
            strcmp(c, "or") == 0) {
            return db_cg_strdup("bool");
        }
        if (strcmp(c, "pow") == 0 || strcmp(c, "sin") == 0 || strcmp(c, "cos") == 0 || strcmp(c, "sqrt") == 0) {
            return db_cg_strdup("double");
        }
        return db_cg_strdup("int");
    }
    case DB_EXPR_MATCH:
        for (size_t i = 0; i < ex->as.match.arm_count; ++i) {
            const DbStmt* b = ex->as.match.arms[i].body;
            if (b->kind == DB_STMT_EXPR)
                return db_infer_expr_ctype(env, b->as.expr);
            if (b->kind == DB_STMT_BLOCK && b->as.block.count > 0) {
                const DbStmt* last = b->as.block.items[b->as.block.count - 1u];
                if (last->kind == DB_STMT_EXPR)
                    return db_infer_expr_ctype(env, last->as.expr);
            }
        }
        return db_cg_strdup("int");
    case DB_EXPR_MEMBER:
        return db_cg_strdup("int");
    }
    return db_cg_strdup("int");
}

/* ── C23 Code Emission ───────────────────────────────────────────────────── */

static void db_emit_expr(const DbExpr* ex, DbBuf* out);

static void db_emit_binop_chain(const DbExpr* ex, const char* op, DbBuf* out) {
    db_buf_append(out, "(");
    for (size_t i = 0; i < ex->as.call.arg_count; ++i) {
        if (i > 0) {
            db_buf_append(out, " ");
            db_buf_append(out, op);
            db_buf_append(out, " ");
        }
        db_buf_append(out, "(");
        db_emit_expr(ex->as.call.args[i], out);
        db_buf_append(out, ")");
    }
    db_buf_append(out, ")");
}

static void db_emit_expr(const DbExpr* ex, DbBuf* out) {
    if (!ex)
        return;
    switch (ex->kind) {
    case DB_EXPR_INT:
    case DB_EXPR_FLOAT:
    case DB_EXPR_STRING:
    case DB_EXPR_IDENT:
        db_buf_append(out, ex->as.literal);
        break;
    case DB_EXPR_BOOL:
        db_buf_append(out, ex->as.boolean ? "true" : "false");
        break;
    case DB_EXPR_ENUM_LIT:
        db_buf_append(out, ex->as.enum_lit.enum_name);
        db_buf_append(out, "_");
        db_buf_append(out, ex->as.enum_lit.variant);
        break;
    case DB_EXPR_MEMBER:
        db_emit_expr(ex->as.member.base, out);
        db_buf_append(out, ".");
        db_buf_append(out, ex->as.member.field);
        break;
    case DB_EXPR_STRUCT_LIT:
        db_buf_append(out, "(");
        db_buf_append(out, ex->as.struct_lit.type_name);
        db_buf_append(out, "){");
        for (size_t i = 0; i < ex->as.struct_lit.field_count; ++i) {
            if (i > 0)
                db_buf_append(out, ", ");
            db_buf_append(out, ".");
            db_buf_append(out, ex->as.struct_lit.fields[i].name);
            db_buf_append(out, " = ");
            db_emit_expr(ex->as.struct_lit.fields[i].value, out);
        }
        db_buf_append(out, "}");
        break;
    case DB_EXPR_NEW:
        db_buf_append(out, "((");
        db_buf_append(out, ex->as.struct_lit.type_name);
        db_buf_append(out, "*)db_alloc_copy(&(");
        db_buf_append(out, ex->as.struct_lit.type_name);
        db_buf_append(out, "){");
        for (size_t i = 0; i < ex->as.struct_lit.field_count; ++i) {
            if (i > 0)
                db_buf_append(out, ", ");
            db_buf_append(out, ".");
            db_buf_append(out, ex->as.struct_lit.fields[i].name);
            db_buf_append(out, " = ");
            db_emit_expr(ex->as.struct_lit.fields[i].value, out);
        }
        db_buf_append(out, "}, sizeof(");
        db_buf_append(out, ex->as.struct_lit.type_name);
        db_buf_append(out, ")))");
        break;
    case DB_EXPR_ARRAY_LIT:
        db_buf_append(out, "{");
        for (size_t i = 0; i < ex->as.array_lit.item_count; ++i) {
            if (i > 0)
                db_buf_append(out, ", ");
            db_emit_expr(ex->as.array_lit.items[i], out);
        }
        db_buf_append(out, "}");
        break;
    case DB_EXPR_CALL: {
        const char* fn   = ex->as.call.callee;
        size_t      argc = ex->as.call.arg_count;
        if (strcmp(fn, "add") == 0 && argc >= 2)
            db_emit_binop_chain(ex, "+", out);
        else if (strcmp(fn, "sub") == 0 && argc >= 2)
            db_emit_binop_chain(ex, "-", out);
        else if (strcmp(fn, "mul") == 0 && argc >= 2)
            db_emit_binop_chain(ex, "*", out);
        else if (strcmp(fn, "div") == 0 && argc >= 2)
            db_emit_binop_chain(ex, "/", out);
        else if (strcmp(fn, "mod") == 0 && argc == 2)
            db_emit_binop_chain(ex, "%", out);
        else if ((strcmp(fn, "eq") == 0 || strcmp(fn, "equals") == 0) && argc == 2) {
            db_emit_binop_chain(ex, "==", out);
        } else if (strcmp(fn, "neq") == 0 && argc == 2)
            db_emit_binop_chain(ex, "!=", out);
        else if (strcmp(fn, "lt") == 0 && argc == 2)
            db_emit_binop_chain(ex, "<", out);
        else if (strcmp(fn, "lte") == 0 && argc == 2)
            db_emit_binop_chain(ex, "<=", out);
        else if (strcmp(fn, "gt") == 0 && argc == 2)
            db_emit_binop_chain(ex, ">", out);
        else if (strcmp(fn, "gte") == 0 && argc == 2)
            db_emit_binop_chain(ex, ">=", out);
        else if (strcmp(fn, "and") == 0 && argc >= 2)
            db_emit_binop_chain(ex, "&&", out);
        else if (strcmp(fn, "or") == 0 && argc >= 2)
            db_emit_binop_chain(ex, "||", out);
        else if (strcmp(fn, "not") == 0 && argc == 1) {
            db_buf_append(out, "(!(");
            db_emit_expr(ex->as.call.args[0], out);
            db_buf_append(out, "))");
        } else if (strcmp(fn, "truthy") == 0 && argc == 1) {
            db_buf_append(out, "(!!(");
            db_emit_expr(ex->as.call.args[0], out);
            db_buf_append(out, "))");
        } else if (strcmp(fn, "deref") == 0 && argc == 1) {
            db_buf_append(out, "(*(");
            db_emit_expr(ex->as.call.args[0], out);
            db_buf_append(out, "))");
        } else if (strcmp(fn, "addr") == 0 && argc == 1) {
            db_buf_append(out, "(&(");
            db_emit_expr(ex->as.call.args[0], out);
            db_buf_append(out, "))");
        } else if (strcmp(fn, "index") == 0 && argc == 2) {
            db_buf_append(out, "(");
            db_emit_expr(ex->as.call.args[0], out);
            db_buf_append(out, ")[");
            db_emit_expr(ex->as.call.args[1], out);
            db_buf_append(out, "]");
        } else if (strcmp(fn, "sizeof") == 0 && argc == 1) {
            db_buf_append(out, "sizeof(");
            db_emit_expr(ex->as.call.args[0], out);
            db_buf_append(out, ")");
        } else if (strcmp(fn, "unused") == 0 && argc == 1) {
            db_buf_append(out, "(void)(");
            db_emit_expr(ex->as.call.args[0], out);
            db_buf_append(out, ")");
        } else if (strcmp(fn, "cast") == 0 && argc == 2) {
            db_buf_append(out, "((");
            db_emit_expr(ex->as.call.args[0], out);
            db_buf_append(out, ")(");
            db_emit_expr(ex->as.call.args[1], out);
            db_buf_append(out, "))");
        } else if (strcmp(fn, "interpolate_cstring") == 0 && argc >= 1) {
            for (size_t i = 0; i < argc; ++i) {
                if (i > 0)
                    db_buf_append(out, " ");
                db_emit_expr(ex->as.call.args[i], out);
            }
        } else {
            db_buf_append(out, fn);
            db_buf_append(out, "(");
            for (size_t i = 0; i < argc; ++i) {
                if (i > 0)
                    db_buf_append(out, ", ");
                db_emit_expr(ex->as.call.args[i], out);
            }
            db_buf_append(out, ")");
        }
        break;
    }
    case DB_EXPR_MATCH:
        /* Match in statement/bind/tail position is handled by db_emit_stmt */
        db_buf_append(out, "0");
        break;
    }
}

typedef struct {
    bool        emit_line_directives;
    const char* current_file;
} DbEmitCtx;

static void db_emit_line_directive(const DbEmitCtx* ctx, size_t line, DbBuf* out) {
    if (!ctx || !ctx->emit_line_directives || !ctx->current_file || !ctx->current_file[0])
        return;
    if (line == 0u)
        line = 1u;
    db_buf_append(out, "#line ");
    db_buf_append_size(out, line);
    db_buf_append(out, " \"");
    db_buf_append_c_escaped(out, ctx->current_file);
    db_buf_append(out, "\"\n");
}

static void db_emit_stmt(const DbEmitCtx* ctx,
                         DbTypeEnv*       env,
                         const DbStmt*    st,
                         int              depth,
                         bool             tail_return,
                         const char*      assign_target,
                         DbBuf*           out);

static void db_emit_cond_expr(const DbExpr* cond, DbBuf* out) {
    DbBuf tmp = {0};
    db_emit_expr(cond, &tmp);
    bool strip = false;
    if (tmp.len >= 2u && tmp.data[0] == '(' && tmp.data[tmp.len - 1u] == ')') {
        int depth = 0;
        strip     = true;
        for (size_t i = 0; i + 1u < tmp.len; ++i) {
            if (tmp.data[i] == '(')
                depth++;
            else if (tmp.data[i] == ')') {
                depth--;
                if (depth == 0) {
                    strip = false;
                    break;
                }
            }
        }
    }
    if (strip)
        db_buf_append_n(out, tmp.data + 1u, tmp.len - 2u);
    else if (tmp.data)
        db_buf_append(out, tmp.data);
    db_buf_free(&tmp);
}

static void db_emit_match_stmt(const DbEmitCtx* ctx,
                               DbTypeEnv*       env,
                               const DbExpr*    m,
                               int              depth,
                               bool             tail_return,
                               const char*      assign_target,
                               DbBuf*           out) {
    for (size_t i = 0; i < m->as.match.arm_count; ++i) {
        const DbMatchArm* arm = &m->as.match.arms[i];
        db_emit_line_directive(ctx, arm->line ? arm->line : m->line, out);
        db_buf_indent(out, depth);
        if (i == 0) {
            if (arm->is_default)
                db_buf_append(out, "if (1) {\n");
            else {
                db_buf_append(out, "if (");
                db_emit_cond_expr(arm->cond, out);
                db_buf_append(out, ") {\n");
            }
        } else {
            if (arm->is_default)
                db_buf_append(out, "else {\n");
            else {
                db_buf_append(out, "else if (");
                db_emit_cond_expr(arm->cond, out);
                db_buf_append(out, ") {\n");
            }
        }
        db_emit_stmt(ctx, env, arm->body, depth + 1, tail_return, assign_target, out);
        db_buf_indent(out, depth);
        db_buf_append(out, "}\n");
    }
}

static bool db_is_builtin_pure_call(const char* fn) {
    static const char* PURE[] = {"add", "sub",    "mul",   "div",  "mod",   "eq",     "equals",
                                 "neq", "lt",     "lte",   "gt",   "gte",   "and",    "or",
                                 "not", "truthy", "deref", "addr", "index", "sizeof", "cast"};
    for (size_t i = 0; i < sizeof(PURE) / sizeof(PURE[0]); ++i) {
        if (strcmp(fn, PURE[i]) == 0)
            return true;
    }
    return false;
}

static void db_emit_stmt(const DbEmitCtx* ctx,
                         DbTypeEnv*       env,
                         const DbStmt*    st,
                         int              depth,
                         bool             tail_return,
                         const char*      assign_target,
                         DbBuf*           out) {
    if (!st)
        return;
    switch (st->kind) {
    case DB_STMT_BIND: {
        char* ctype =
            st->as.bind.type ? db_type_expr_to_cstr(st->as.bind.type) : db_infer_expr_ctype(env, st->as.bind.value);
        db_sym_put(&env->locals, &env->local_count, &env->local_cap, st->as.bind.name, ctype);
        db_emit_line_directive(ctx, st->line, out);
        if (st->as.bind.value->kind == DB_EXPR_ARRAY_LIT) {
            db_buf_indent(out, depth);
            db_buf_append(out, ctype);
            db_buf_append(out, " ");
            db_buf_append(out, st->as.bind.name);
            db_buf_append(out, "[] = ");
            db_emit_expr(st->as.bind.value, out);
            db_buf_append(out, ";\n");
        } else if (st->as.bind.value->kind == DB_EXPR_MATCH) {
            db_buf_indent(out, depth);
            db_buf_append(out, ctype);
            db_buf_append(out, " ");
            db_buf_append(out, st->as.bind.name);
            db_buf_append(out, ";\n");
            db_emit_match_stmt(ctx, env, st->as.bind.value, depth, false, st->as.bind.name, out);
        } else {
            db_buf_indent(out, depth);
            db_buf_append(out, ctype);
            db_buf_append(out, " ");
            db_buf_append(out, st->as.bind.name);
            db_buf_append(out, " = ");
            db_emit_expr(st->as.bind.value, out);
            db_buf_append(out, ";\n");
        }
        free(ctype);
        break;
    }
    case DB_STMT_SET:
        if (st->as.set.value->kind == DB_EXPR_MATCH) {
            db_emit_match_stmt(ctx, env, st->as.set.value, depth, false, st->as.set.target, out);
        } else {
            db_emit_line_directive(ctx, st->line, out);
            db_buf_indent(out, depth);
            db_buf_append(out, st->as.set.target);
            db_buf_append(out, " = ");
            db_emit_expr(st->as.set.value, out);
            db_buf_append(out, ";\n");
        }
        break;
    case DB_STMT_RETURN:
        db_emit_line_directive(ctx, st->line, out);
        db_buf_indent(out, depth);
        db_buf_append(out, "return ");
        db_emit_expr(st->as.expr, out);
        db_buf_append(out, ";\n");
        break;
    case DB_STMT_EXPR:
        if (st->as.expr->kind == DB_EXPR_MATCH) {
            db_emit_match_stmt(ctx, env, st->as.expr, depth, tail_return, assign_target, out);
        } else if (tail_return) {
            db_emit_line_directive(ctx, st->line, out);
            db_buf_indent(out, depth);
            db_buf_append(out, "return ");
            db_emit_expr(st->as.expr, out);
            db_buf_append(out, ";\n");
        } else if (assign_target) {
            db_emit_line_directive(ctx, st->line, out);
            db_buf_indent(out, depth);
            db_buf_append(out, assign_target);
            db_buf_append(out, " = ");
            db_emit_expr(st->as.expr, out);
            db_buf_append(out, ";\n");
        } else {
            db_emit_line_directive(ctx, st->line, out);
            db_buf_indent(out, depth);
            bool pure_expr =
                (st->as.expr->kind != DB_EXPR_CALL) || db_is_builtin_pure_call(st->as.expr->as.call.callee);
            if (pure_expr)
                db_buf_append(out, "(void)(");
            db_emit_expr(st->as.expr, out);
            if (pure_expr)
                db_buf_append(out, ")");
            db_buf_append(out, ";\n");
        }
        break;
    case DB_STMT_BLOCK:
        for (size_t i = 0; i < st->as.block.count; ++i) {
            bool is_last = (i + 1u == st->as.block.count);
            db_emit_stmt(ctx,
                         env,
                         st->as.block.items[i],
                         depth,
                         is_last ? tail_return : false,
                         is_last ? assign_target : nullptr,
                         out);
        }
        break;
    }
}

static void db_emit_modules(const DbModuleSet* ms, const DbCompileOptions* opts, DbBuf* out) {
    DbTypeEnv env = {0};
    DbEmitCtx ctx = {
        .emit_line_directives = opts ? opts->emit_line_directives : false,
        .current_file         = nullptr,
    };

    db_buf_append(out, "/* Generated by Daybreak (exokomodo/summa) */\n");
    db_buf_append(out, "#define DAYBREAK_RUNTIME_IMPLEMENTATION\n");
    db_buf_append(out, "#include <daybreak/db_runtime.h>\n");

    /* Emit deduplicated importc headers */
    const char* seen_c[128];
    size_t      seen_c_count = 0;
    for (size_t m = 0; m < ms->count; ++m) {
        const DbProgram* p = &ms->modules[m].prog;
        for (size_t i = 0; i < p->count; ++i) {
            if (p->decls[i]->kind != DB_DECL_IMPORTC)
                continue;
            const char* h   = p->decls[i]->as.path;
            bool        dup = false;
            for (size_t j = 0; j < seen_c_count; ++j) {
                if (strcmp(seen_c[j], h) == 0) {
                    dup = true;
                    break;
                }
            }
            if (!dup && seen_c_count < 128u) {
                seen_c[seen_c_count++] = h;
                db_buf_append(out, "#include <");
                db_buf_append(out, h);
                db_buf_append(out, ">\n");
            }
        }
    }
    db_buf_append(out, "\n");

    /* Collect function return types and emit forward struct/union typedefs */
    for (size_t m = 0; m < ms->count; ++m) {
        const DbProgram* p = &ms->modules[m].prog;
        for (size_t i = 0; i < p->count; ++i) {
            const DbDecl* d = p->decls[i];
            if (d->kind == DB_DECL_STRUCT) {
                db_buf_append(out, "typedef struct ");
                db_buf_append(out, d->as.record.name);
                db_buf_append(out, " ");
                db_buf_append(out, d->as.record.name);
                db_buf_append(out, ";\n");
            } else if (d->kind == DB_DECL_UNION) {
                db_buf_append(out, "typedef union ");
                db_buf_append(out, d->as.record.name);
                db_buf_append(out, " ");
                db_buf_append(out, d->as.record.name);
                db_buf_append(out, ";\n");
            } else if (d->kind == DB_DECL_FUN) {
                char* rt = db_type_expr_to_cstr(d->as.fun.ret_type);
                db_sym_put(&env.fun_rets, &env.fun_count, &env.fun_cap, d->as.fun.name, rt);
                free(rt);
            }
        }
    }
    db_buf_append(out, "\n");

    /* Emit enums & struct/union definitions */
    for (size_t m = 0; m < ms->count; ++m) {
        ctx.current_file   = ms->modules[m].path;
        const DbProgram* p = &ms->modules[m].prog;
        for (size_t i = 0; i < p->count; ++i) {
            const DbDecl* d = p->decls[i];
            if (d->kind == DB_DECL_ENUM) {
                db_emit_line_directive(&ctx, d->line, out);
                db_buf_append(out, "typedef enum {\n");
                for (size_t v = 0; v < d->as.enum_decl.variant_count; ++v) {
                    db_buf_append(out, "    ");
                    db_buf_append(out, d->as.enum_decl.name);
                    db_buf_append(out, "_");
                    db_buf_append(out, d->as.enum_decl.variants[v].name);
                    if (d->as.enum_decl.variants[v].has_value) {
                        db_buf_append(out, " = ");
                        db_emit_expr(d->as.enum_decl.variants[v].value, out);
                    }
                    db_buf_append(out, ",\n");
                }
                db_buf_append(out, "} ");
                db_buf_append(out, d->as.enum_decl.name);
                db_buf_append(out, ";\n\n");
            } else if (d->kind == DB_DECL_STRUCT || d->kind == DB_DECL_UNION) {
                db_emit_line_directive(&ctx, d->line, out);
                db_buf_append(out, d->kind == DB_DECL_STRUCT ? "struct " : "union ");
                db_buf_append(out, d->as.record.name);
                db_buf_append(out, " {\n");
                for (size_t f = 0; f < d->as.record.field_count; ++f) {
                    db_buf_append(out, "    ");
                    db_format_type_expr(d->as.record.fields[f].type, out);
                    db_buf_append(out, " ");
                    db_buf_append(out, d->as.record.fields[f].name);
                    db_buf_append(out, ";\n");
                }
                db_buf_append(out, "};\n\n");
            }
        }
    }

    /* Emit top-level bindings */
    for (size_t m = 0; m < ms->count; ++m) {
        ctx.current_file   = ms->modules[m].path;
        const DbProgram* p = &ms->modules[m].prog;
        for (size_t i = 0; i < p->count; ++i) {
            const DbDecl* d = p->decls[i];
            if (d->kind != DB_DECL_BIND)
                continue;
            char* ctype =
                d->as.bind.type ? db_type_expr_to_cstr(d->as.bind.type) : db_infer_expr_ctype(&env, d->as.bind.value);
            db_sym_put(&env.globals, &env.global_count, &env.global_cap, d->as.bind.name, ctype);
            db_emit_line_directive(&ctx, d->line, out);
            db_buf_append(out, "static ");
            db_buf_append(out, ctype);
            db_buf_append(out, " ");
            db_buf_append(out, d->as.bind.name);
            db_buf_append(out, " = ");
            db_emit_expr(d->as.bind.value, out);
            db_buf_append(out, ";\n");
            free(ctype);
        }
    }
    db_buf_append(out, "\n");

    /* Emit function prototypes */
    for (size_t m = 0; m < ms->count; ++m) {
        const DbProgram* p = &ms->modules[m].prog;
        for (size_t i = 0; i < p->count; ++i) {
            const DbDecl* d = p->decls[i];
            if (d->kind != DB_DECL_FUN)
                continue;
            db_format_type_expr(d->as.fun.ret_type, out);
            db_buf_append(out, " ");
            db_buf_append(out, d->as.fun.name);
            db_buf_append(out, "(");
            if (d->as.fun.param_count == 0) {
                db_buf_append(out, "void");
            } else {
                for (size_t k = 0; k < d->as.fun.param_count; ++k) {
                    if (k > 0)
                        db_buf_append(out, ", ");
                    db_format_type_expr(d->as.fun.params[k].type, out);
                    db_buf_append(out, " ");
                    db_buf_append(out, d->as.fun.params[k].name);
                }
            }
            db_buf_append(out, ");\n");
        }
    }
    db_buf_append(out, "\n");

    /* Emit function definitions */
    for (size_t m = 0; m < ms->count; ++m) {
        ctx.current_file   = ms->modules[m].path;
        const DbProgram* p = &ms->modules[m].prog;
        for (size_t i = 0; i < p->count; ++i) {
            const DbDecl* d = p->decls[i];
            if (d->kind != DB_DECL_FUN)
                continue;
            for (size_t k = 0; k < env.local_count; ++k) {
                free(env.locals[k].name);
                free(env.locals[k].ctype);
            }
            env.local_count = 0;
            char* rt        = db_type_expr_to_cstr(d->as.fun.ret_type);
            bool  is_void   = (strcmp(rt, "void") == 0);
            db_emit_line_directive(&ctx, d->line, out);
            db_buf_append(out, rt);
            free(rt);
            db_buf_append(out, " ");
            db_buf_append(out, d->as.fun.name);
            db_buf_append(out, "(");
            if (d->as.fun.param_count == 0) {
                db_buf_append(out, "void");
            } else {
                for (size_t k = 0; k < d->as.fun.param_count; ++k) {
                    if (k > 0)
                        db_buf_append(out, ", ");
                    char* pt = db_type_expr_to_cstr(d->as.fun.params[k].type);
                    db_sym_put(&env.locals, &env.local_count, &env.local_cap, d->as.fun.params[k].name, pt);
                    db_buf_append(out, pt);
                    db_buf_append(out, " ");
                    db_buf_append(out, d->as.fun.params[k].name);
                    free(pt);
                }
            }
            db_buf_append(out, ") {\n");
            db_emit_stmt(&ctx, &env, d->as.fun.body, 1, !is_void, nullptr, out);
            db_buf_append(out, "}\n\n");
        }
    }

    db_type_env_free(&env);
}

static void db_emit_debug_map_json(const DbModuleSet* ms, DbBuf* out) {
    db_buf_append(out, "{\n");
    db_buf_append(out, "  \"version\": 1,\n");
    db_buf_append(out, "  \"entry\": ");
    db_buf_append_json_str(out, ms->count > 0 ? ms->modules[ms->count - 1u].path : "");
    db_buf_append(out, ",\n");

    db_buf_append(out, "  \"modules\": [\n");
    for (size_t m = 0; m < ms->count; ++m) {
        if (m > 0)
            db_buf_append(out, ",\n");
        db_buf_append(out, "    ");
        db_buf_append_json_str(out, ms->modules[m].path);
    }
    db_buf_append(out, "\n  ],\n");

    db_buf_append(out, "  \"functions\": [\n");
    bool first_fn = true;
    for (size_t m = 0; m < ms->count; ++m) {
        const DbProgram* p = &ms->modules[m].prog;
        for (size_t i = 0; i < p->count; ++i) {
            const DbDecl* d = p->decls[i];
            if (d->kind != DB_DECL_FUN)
                continue;
            if (!first_fn)
                db_buf_append(out, ",\n");
            first_fn = false;
            char* rt = db_type_expr_to_cstr(d->as.fun.ret_type);
            db_buf_append(out, "    {\n      \"name\": ");
            db_buf_append_json_str(out, d->as.fun.name);
            db_buf_append(out, ",\n      \"file\": ");
            db_buf_append_json_str(out, ms->modules[m].path);
            db_buf_append(out, ",\n      \"line\": ");
            db_buf_append_size(out, d->line);
            db_buf_append(out, ",\n      \"return_type\": ");
            db_buf_append_json_str(out, rt);
            free(rt);
            db_buf_append(out, ",\n      \"params\": [");
            for (size_t k = 0; k < d->as.fun.param_count; ++k) {
                if (k > 0)
                    db_buf_append(out, ", ");
                char* pt = db_type_expr_to_cstr(d->as.fun.params[k].type);
                db_buf_append(out, "{\"name\": ");
                db_buf_append_json_str(out, d->as.fun.params[k].name);
                db_buf_append(out, ", \"type\": ");
                db_buf_append_json_str(out, pt);
                db_buf_append(out, "}");
                free(pt);
            }
            db_buf_append(out, "]\n    }");
        }
    }
    db_buf_append(out, "\n  ],\n");

    db_buf_append(out, "  \"enums\": [\n");
    bool first_en = true;
    for (size_t m = 0; m < ms->count; ++m) {
        const DbProgram* p = &ms->modules[m].prog;
        for (size_t i = 0; i < p->count; ++i) {
            const DbDecl* d = p->decls[i];
            if (d->kind != DB_DECL_ENUM)
                continue;
            if (!first_en)
                db_buf_append(out, ",\n");
            first_en = false;
            db_buf_append(out, "    {\n      \"name\": ");
            db_buf_append_json_str(out, d->as.enum_decl.name);
            db_buf_append(out, ",\n      \"file\": ");
            db_buf_append_json_str(out, ms->modules[m].path);
            db_buf_append(out, ",\n      \"line\": ");
            db_buf_append_size(out, d->line);
            db_buf_append(out, ",\n      \"variants\": [\n");
            long long next_val = 0;
            for (size_t v = 0; v < d->as.enum_decl.variant_count; ++v) {
                const DbEnumVariant* var = &d->as.enum_decl.variants[v];
                long long            val = next_val;
                if (var->has_value && var->value && var->value->kind == DB_EXPR_INT && var->value->as.literal) {
                    val = strtoll(var->value->as.literal, nullptr, 0);
                }
                next_val = val + 1;
                if (v > 0)
                    db_buf_append(out, ",\n");
                DbBuf cname = {0};
                db_buf_append(&cname, d->as.enum_decl.name);
                db_buf_append(&cname, "_");
                db_buf_append(&cname, var->name);
                db_buf_append(out, "        {\"name\": ");
                db_buf_append_json_str(out, var->name);
                db_buf_append(out, ", \"c_name\": ");
                db_buf_append_json_str(out, cname.data ? cname.data : "");
                db_buf_append(out, ", \"value\": ");
                db_buf_append_i64(out, val);
                db_buf_append(out, "}");
                db_buf_free(&cname);
            }
            db_buf_append(out, "\n      ]\n    }");
        }
    }
    db_buf_append(out, "\n  ],\n");

    db_buf_append(out, "  \"structs\": [\n");
    bool first_st = true;
    for (size_t m = 0; m < ms->count; ++m) {
        const DbProgram* p = &ms->modules[m].prog;
        for (size_t i = 0; i < p->count; ++i) {
            const DbDecl* d = p->decls[i];
            if (d->kind != DB_DECL_STRUCT && d->kind != DB_DECL_UNION)
                continue;
            if (!first_st)
                db_buf_append(out, ",\n");
            first_st = false;
            db_buf_append(out, "    {\n      \"name\": ");
            db_buf_append_json_str(out, d->as.record.name);
            db_buf_append(out, ",\n      \"kind\": ");
            db_buf_append_json_str(out, d->kind == DB_DECL_STRUCT ? "struct" : "union");
            db_buf_append(out, ",\n      \"file\": ");
            db_buf_append_json_str(out, ms->modules[m].path);
            db_buf_append(out, ",\n      \"line\": ");
            db_buf_append_size(out, d->line);
            db_buf_append(out, ",\n      \"fields\": [");
            for (size_t f = 0; f < d->as.record.field_count; ++f) {
                if (f > 0)
                    db_buf_append(out, ", ");
                char* ft = db_type_expr_to_cstr(d->as.record.fields[f].type);
                db_buf_append(out, "{\"name\": ");
                db_buf_append_json_str(out, d->as.record.fields[f].name);
                db_buf_append(out, ", \"type\": ");
                db_buf_append_json_str(out, ft);
                db_buf_append(out, "}");
                free(ft);
            }
            db_buf_append(out, "]\n    }");
        }
    }
    db_buf_append(out, "\n  ],\n");

    db_buf_append(out, "  \"synthetic_prefixes\": [\"db_match_\", \"_db_\", \"__db_\"]\n");
    db_buf_append(out, "}\n");
}

bool db_compile_cstr_to_cstr_ex(const char*             source,
                                const char*             base_dir,
                                const char* const*      search_dirs,
                                size_t                  search_dir_count,
                                const DbCompileOptions* opts,
                                char**                  out_c_source,
                                size_t*                 out_len,
                                char**                  out_debug_map_json,
                                size_t*                 out_debug_map_len,
                                char*                   err_buf,
                                size_t                  err_cap) {
    if (!source || !out_c_source)
        return false;
    *out_c_source = nullptr;
    if (out_len)
        *out_len = 0;
    if (out_debug_map_json)
        *out_debug_map_json = nullptr;
    if (out_debug_map_len)
        *out_debug_map_len = 0;

    DbProgram prog = {0};
    if (!db_parse_cstr(source, &prog, err_buf, err_cap))
        return false;

    DbModuleSet ms = {
        .search_dirs      = search_dirs,
        .search_dir_count = search_dir_count,
        .err_buf          = err_buf,
        .err_cap          = err_cap,
    };
    const char* raw_name = (opts && opts->source_name && opts->source_name[0]) ? opts->source_name : "<memory>";
    char*       key_path = db_canonicalize_path(raw_name);
    if (!key_path) {
        db_program_free(&prog);
        if (err_buf && err_cap > 0)
            snprintf(err_buf, err_cap, "out of memory resolving entry path");
        return false;
    }
    bool loaded = db_load_program_recursive(&ms, prog, key_path, base_dir ? base_dir : ".");
    free(key_path);
    if (!loaded) {
        db_module_set_free(&ms);
        return false;
    }

    DbBuf out = {0};
    db_emit_modules(&ms, opts, &out);
    DbBuf map_buf = {0};
    if (out_debug_map_json) {
        db_emit_debug_map_json(&ms, &map_buf);
    }
    db_module_set_free(&ms);
    if (out.oom || map_buf.oom) {
        db_buf_free(&out);
        db_buf_free(&map_buf);
        if (err_buf && err_cap > 0)
            snprintf(err_buf, err_cap, "out of memory generating C23");
        return false;
    }
    *out_c_source = out.data ? out.data : db_cg_strdup("");
    if (out_len)
        *out_len = out.len;
    if (out_debug_map_json) {
        *out_debug_map_json = map_buf.data ? map_buf.data : db_cg_strdup("");
        if (out_debug_map_len)
            *out_debug_map_len = map_buf.len;
    }
    return true;
}

bool db_compile_file_to_cstr_ex(const char*             entry_path,
                                const char* const*      search_dirs,
                                size_t                  search_dir_count,
                                const DbCompileOptions* opts,
                                char**                  out_c_source,
                                size_t*                 out_len,
                                char**                  out_debug_map_json,
                                size_t*                 out_debug_map_len,
                                char*                   err_buf,
                                size_t                  err_cap) {
    if (!entry_path || !out_c_source)
        return false;
    char* src = db_read_file_alloc(entry_path);
    if (!src) {
        if (err_buf && err_cap > 0)
            snprintf(err_buf, err_cap, "failed to open file: %.200s", entry_path);
        return false;
    }
    char*            canon_entry = db_canonicalize_path(entry_path);
    char*            dir         = db_dir_of(canon_entry ? canon_entry : entry_path);
    DbCompileOptions local_opts  = opts ? *opts : (DbCompileOptions){0};
    if (!local_opts.source_name || !local_opts.source_name[0]) {
        local_opts.source_name = canon_entry ? canon_entry : entry_path;
    }
    bool ok = db_compile_cstr_to_cstr_ex(src,
                                         dir,
                                         search_dirs,
                                         search_dir_count,
                                         &local_opts,
                                         out_c_source,
                                         out_len,
                                         out_debug_map_json,
                                         out_debug_map_len,
                                         err_buf,
                                         err_cap);
    free(dir);
    free(canon_entry);
    free(src);
    return ok;
}

bool db_compile_cstr_to_cstr(const char*        source,
                             const char*        base_dir,
                             const char* const* search_dirs,
                             size_t             search_dir_count,
                             char**             out_c_source,
                             size_t*            out_len,
                             char*              err_buf,
                             size_t             err_cap) {
    return db_compile_cstr_to_cstr_ex(source,
                                      base_dir,
                                      search_dirs,
                                      search_dir_count,
                                      nullptr,
                                      out_c_source,
                                      out_len,
                                      nullptr,
                                      nullptr,
                                      err_buf,
                                      err_cap);
}

bool db_compile_file_to_cstr(const char*        entry_path,
                             const char* const* search_dirs,
                             size_t             search_dir_count,
                             char**             out_c_source,
                             size_t*            out_len,
                             char*              err_buf,
                             size_t             err_cap) {
    return db_compile_file_to_cstr_ex(
        entry_path, search_dirs, search_dir_count, nullptr, out_c_source, out_len, nullptr, nullptr, err_buf, err_cap);
}
