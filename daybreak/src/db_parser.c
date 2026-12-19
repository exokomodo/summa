#include <daybreak/db_parser.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const DbToken* tokens;
    size_t         count;
    size_t         pos;
    char*          err_buf;
    size_t         err_cap;
    bool           has_error;
} DbParser;

static char* db_str_dup_n(const char* s, size_t n) {
    char* p = malloc(n + 1u);
    if (!p)
        return nullptr;
    if (s && n > 0)
        memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

static char* db_tok_dup(const DbToken* tok) {
    return db_str_dup_n(tok->lexeme, tok->len);
}

static const DbToken* db_peek(const DbParser* p) {
    if (p->pos >= p->count)
        return &p->tokens[p->count - 1u];
    return &p->tokens[p->pos];
}

static const DbToken* db_peek_n(const DbParser* p, size_t offset) {
    size_t idx = p->pos + offset;
    if (idx >= p->count)
        return &p->tokens[p->count - 1u];
    return &p->tokens[idx];
}

static bool db_at(const DbParser* p, DbTokenKind k) {
    return db_peek(p)->kind == k;
}

static const DbToken* db_advance(DbParser* p) {
    const DbToken* cur = db_peek(p);
    if (p->pos + 1u < p->count)
        p->pos++;
    return cur;
}

static void db_fail(DbParser* p, const DbToken* tok, const char* msg) {
    if (p->has_error)
        return;
    p->has_error = true;
    if (p->err_buf && p->err_cap > 0) {
        snprintf(p->err_buf,
                 p->err_cap,
                 "line %zu:%zu: %.200s (got %s)",
                 tok ? tok->line : 0u,
                 tok ? tok->col : 0u,
                 msg,
                 db_token_kind_name(tok ? tok->kind : DB_TOK_EOF));
    }
}

static const DbToken* db_expect(DbParser* p, DbTokenKind k, const char* msg) {
    const DbToken* cur = db_peek(p);
    if (cur->kind != k) {
        db_fail(p, cur, msg);
        return nullptr;
    }
    return db_advance(p);
}

/* ── AST Memory Management ───────────────────────────────────────────────── */

void db_type_free(DbTypeExpr* t) {
    if (!t)
        return;
    free(t->name);
    db_type_free(t->pointee);
    free(t);
}

void db_expr_free(DbExpr* e) {
    if (!e)
        return;
    switch (e->kind) {
    case DB_EXPR_INT:
    case DB_EXPR_FLOAT:
    case DB_EXPR_STRING:
    case DB_EXPR_IDENT:
        free(e->as.literal);
        break;
    case DB_EXPR_BOOL:
        break;
    case DB_EXPR_ENUM_LIT:
        free(e->as.enum_lit.enum_name);
        free(e->as.enum_lit.variant);
        break;
    case DB_EXPR_MEMBER:
        db_expr_free(e->as.member.base);
        free(e->as.member.field);
        break;
    case DB_EXPR_CALL:
        free(e->as.call.callee);
        for (size_t i = 0; i < e->as.call.arg_count; ++i) {
            db_expr_free(e->as.call.args[i]);
        }
        free(e->as.call.args);
        break;
    case DB_EXPR_STRUCT_LIT:
    case DB_EXPR_NEW:
        free(e->as.struct_lit.type_name);
        for (size_t i = 0; i < e->as.struct_lit.field_count; ++i) {
            free(e->as.struct_lit.fields[i].name);
            db_expr_free(e->as.struct_lit.fields[i].value);
        }
        free(e->as.struct_lit.fields);
        break;
    case DB_EXPR_ARRAY_LIT:
        for (size_t i = 0; i < e->as.array_lit.item_count; ++i) {
            db_expr_free(e->as.array_lit.items[i]);
        }
        free(e->as.array_lit.items);
        break;
    case DB_EXPR_MATCH:
        for (size_t i = 0; i < e->as.match.arm_count; ++i) {
            db_expr_free(e->as.match.arms[i].cond);
            db_stmt_free(e->as.match.arms[i].body);
        }
        free(e->as.match.arms);
        break;
    }
    free(e);
}

void db_stmt_free(DbStmt* s) {
    if (!s)
        return;
    switch (s->kind) {
    case DB_STMT_BIND:
        free(s->as.bind.name);
        db_type_free(s->as.bind.type);
        db_expr_free(s->as.bind.value);
        break;
    case DB_STMT_SET:
        free(s->as.set.target);
        db_expr_free(s->as.set.value);
        break;
    case DB_STMT_RETURN:
    case DB_STMT_EXPR:
        db_expr_free(s->as.expr);
        break;
    case DB_STMT_BLOCK:
        for (size_t i = 0; i < s->as.block.count; ++i) {
            db_stmt_free(s->as.block.items[i]);
        }
        free(s->as.block.items);
        break;
    }
    free(s);
}

void db_decl_free(DbDecl* d) {
    if (!d)
        return;
    switch (d->kind) {
    case DB_DECL_IMPORT:
    case DB_DECL_IMPORTC:
        free(d->as.path);
        break;
    case DB_DECL_STRUCT:
    case DB_DECL_UNION:
        free(d->as.record.name);
        for (size_t i = 0; i < d->as.record.field_count; ++i) {
            free(d->as.record.fields[i].name);
            db_type_free(d->as.record.fields[i].type);
        }
        free(d->as.record.fields);
        break;
    case DB_DECL_ENUM:
        free(d->as.enum_decl.name);
        for (size_t i = 0; i < d->as.enum_decl.variant_count; ++i) {
            free(d->as.enum_decl.variants[i].name);
            db_expr_free(d->as.enum_decl.variants[i].value);
        }
        free(d->as.enum_decl.variants);
        break;
    case DB_DECL_BIND:
        free(d->as.bind.name);
        db_type_free(d->as.bind.type);
        db_expr_free(d->as.bind.value);
        break;
    case DB_DECL_FUN:
        free(d->as.fun.name);
        for (size_t i = 0; i < d->as.fun.param_count; ++i) {
            free(d->as.fun.params[i].name);
            db_type_free(d->as.fun.params[i].type);
        }
        free(d->as.fun.params);
        db_type_free(d->as.fun.ret_type);
        db_stmt_free(d->as.fun.body);
        break;
    }
    free(d);
}

void db_program_free(DbProgram* prog) {
    if (!prog)
        return;
    for (size_t i = 0; i < prog->count; ++i) {
        db_decl_free(prog->decls[i]);
    }
    free(prog->decls);
    prog->decls = nullptr;
    prog->count = 0;
}

/* ── Recursive-Descent Parsing ───────────────────────────────────────────── */

static DbExpr* db_parse_expr(DbParser* p);
static DbStmt* db_parse_stmt(DbParser* p);

static DbTypeExpr* db_parse_type(DbParser* p) {
    const DbToken* tok = db_expect(p, DB_TOK_IDENT, "expected type name");
    if (!tok)
        return nullptr;
    DbTypeExpr* ty = calloc(1, sizeof(*ty));
    if (!ty)
        return nullptr;
    if (tok->len == 3 && memcmp(tok->lexeme, "ptr", 3) == 0 && db_at(p, DB_TOK_LT)) {
        db_advance(p);
        ty->is_ptr  = true;
        ty->pointee = db_parse_type(p);
        if (!ty->pointee || !db_expect(p, DB_TOK_GT, "expected '>' closing ptr<T>")) {
            db_type_free(ty);
            return nullptr;
        }
        return ty;
    }
    ty->name = db_tok_dup(tok);
    return ty;
}

static bool db_parse_struct_fields_lit(DbParser* p, DbExpr* out) {
    if (!db_expect(p, DB_TOK_LBRACE, "expected '{'"))
        return false;
    const DbToken* type_tok = db_expect(p, DB_TOK_IDENT, "expected struct/union type name after '{'");
    if (!type_tok)
        return false;
    out->as.struct_lit.type_name = db_tok_dup(type_tok);

    size_t cap = 0;
    while (!p->has_error && !db_at(p, DB_TOK_RBRACE) && !db_at(p, DB_TOK_EOF)) {
        const DbToken* fname = db_expect(p, DB_TOK_IDENT, "expected field name in initializer");
        if (!fname || !db_expect(p, DB_TOK_LARROW, "expected '<-' after field name"))
            return false;
        DbExpr* val = db_parse_expr(p);
        if (!val)
            return false;
        if (out->as.struct_lit.field_count == cap) {
            size_t       next  = cap ? cap * 2u : 4u;
            DbFieldInit* grown = realloc(out->as.struct_lit.fields, next * sizeof(DbFieldInit));
            if (!grown) {
                db_expr_free(val);
                return false;
            }
            out->as.struct_lit.fields = grown;
            cap                       = next;
        }
        out->as.struct_lit.fields[out->as.struct_lit.field_count++] =
            (DbFieldInit){.name = db_tok_dup(fname), .value = val};
    }
    return db_expect(p, DB_TOK_RBRACE, "expected '}'") != nullptr;
}

static DbStmt* db_parse_block_body(DbParser* p, size_t line) {
    DbStmt* blk = calloc(1, sizeof(*blk));
    if (!blk)
        return nullptr;
    blk->kind  = DB_STMT_BLOCK;
    blk->line  = line;
    size_t cap = 0;
    while (!p->has_error && !db_at(p, DB_TOK_KW_END) && !db_at(p, DB_TOK_EOF)) {
        DbStmt* st = db_parse_stmt(p);
        if (!st) {
            db_stmt_free(blk);
            return nullptr;
        }
        if (blk->as.block.count == cap) {
            size_t   next  = cap ? cap * 2u : 8u;
            DbStmt** grown = realloc(blk->as.block.items, next * sizeof(DbStmt*));
            if (!grown) {
                db_stmt_free(st);
                db_stmt_free(blk);
                return nullptr;
            }
            blk->as.block.items = grown;
            cap                 = next;
        }
        blk->as.block.items[blk->as.block.count++] = st;
    }
    if (!db_expect(p, DB_TOK_KW_END, "expected 'end' to close block")) {
        db_stmt_free(blk);
        return nullptr;
    }
    return blk;
}

static DbExpr* db_parse_match_expr(DbParser* p) {
    const DbToken* kw = db_expect(p, DB_TOK_KW_MATCH, "expected 'match'");
    if (!kw)
        return nullptr;
    DbExpr* ex = calloc(1, sizeof(*ex));
    if (!ex)
        return nullptr;
    ex->kind   = DB_EXPR_MATCH;
    ex->line   = kw->line;
    size_t cap = 0;

    while (!p->has_error && !db_at(p, DB_TOK_KW_END) && !db_at(p, DB_TOK_EOF)) {
        DbExpr* cond = db_parse_expr(p);
        if (!cond) {
            db_expr_free(ex);
            return nullptr;
        }
        size_t arm_line = cond->line;
        bool   is_def   = (cond->kind == DB_EXPR_CALL && strcmp(cond->as.call.callee, "default") == 0 &&
                           cond->as.call.arg_count == 0);
        if (is_def) {
            db_expr_free(cond);
            cond = nullptr;
        }
        if (!db_expect(p, DB_TOK_FATARROW, "expected '=>' in match arm")) {
            db_expr_free(cond);
            db_expr_free(ex);
            return nullptr;
        }
        DbStmt* rhs = nullptr;
        if (db_at(p, DB_TOK_KW_DO)) {
            const DbToken* dotok = db_advance(p);
            rhs                  = db_parse_block_body(p, dotok->line);
        } else {
            DbExpr* rhs_ex = db_parse_expr(p);
            if (rhs_ex) {
                rhs = calloc(1, sizeof(*rhs));
                if (rhs) {
                    rhs->kind    = DB_STMT_EXPR;
                    rhs->line    = rhs_ex->line;
                    rhs->as.expr = rhs_ex;
                } else {
                    db_expr_free(rhs_ex);
                }
            }
        }
        if (!rhs) {
            db_expr_free(cond);
            db_expr_free(ex);
            return nullptr;
        }
        if (ex->as.match.arm_count == cap) {
            size_t      next  = cap ? cap * 2u : 4u;
            DbMatchArm* grown = realloc(ex->as.match.arms, next * sizeof(DbMatchArm));
            if (!grown) {
                db_expr_free(cond);
                db_stmt_free(rhs);
                db_expr_free(ex);
                return nullptr;
            }
            ex->as.match.arms = grown;
            cap               = next;
        }
        ex->as.match.arms[ex->as.match.arm_count++] =
            (DbMatchArm){.cond = cond, .is_default = is_def, .line = arm_line, .body = rhs};
    }

    if (!db_expect(p, DB_TOK_KW_END, "expected 'end' to close match")) {
        db_expr_free(ex);
        return nullptr;
    }
    return ex;
}

static DbExpr* db_parse_primary(DbParser* p) {
    const DbToken* tok = db_peek(p);
    if (tok->kind == DB_TOK_INT || tok->kind == DB_TOK_FLOAT || tok->kind == DB_TOK_STRING ||
        tok->kind == DB_TOK_IDENT) {
        db_advance(p);
        DbExpr* ex = calloc(1, sizeof(*ex));
        if (!ex)
            return nullptr;
        if (tok->kind == DB_TOK_INT)
            ex->kind = DB_EXPR_INT;
        else if (tok->kind == DB_TOK_FLOAT)
            ex->kind = DB_EXPR_FLOAT;
        else if (tok->kind == DB_TOK_STRING)
            ex->kind = DB_EXPR_STRING;
        else
            ex->kind = DB_EXPR_IDENT;
        ex->line       = tok->line;
        ex->as.literal = db_tok_dup(tok);
        return ex;
    }
    if (tok->kind == DB_TOK_KW_TRUE || tok->kind == DB_TOK_KW_FALSE) {
        db_advance(p);
        DbExpr* ex = calloc(1, sizeof(*ex));
        if (!ex)
            return nullptr;
        ex->kind       = DB_EXPR_BOOL;
        ex->line       = tok->line;
        ex->as.boolean = (tok->kind == DB_TOK_KW_TRUE);
        return ex;
    }
    if (tok->kind == DB_TOK_HASH) {
        db_advance(p);
        const DbToken* ename = db_expect(p, DB_TOK_IDENT, "expected enum name after '#'");
        if (!ename || !db_expect(p, DB_TOK_DOT, "expected '.' after enum name"))
            return nullptr;
        const DbToken* vname = db_expect(p, DB_TOK_IDENT, "expected enum variant name");
        if (!vname)
            return nullptr;
        DbExpr* ex = calloc(1, sizeof(*ex));
        if (!ex)
            return nullptr;
        ex->kind                  = DB_EXPR_ENUM_LIT;
        ex->line                  = tok->line;
        ex->as.enum_lit.enum_name = db_tok_dup(ename);
        ex->as.enum_lit.variant   = db_tok_dup(vname);
        return ex;
    }
    if (tok->kind == DB_TOK_LPAREN) {
        db_advance(p);
        const DbToken* callee = db_expect(p, DB_TOK_IDENT, "expected function/builtin name after '('");
        if (!callee)
            return nullptr;
        DbExpr* ex = calloc(1, sizeof(*ex));
        if (!ex)
            return nullptr;
        ex->kind           = DB_EXPR_CALL;
        ex->line           = tok->line;
        ex->as.call.callee = db_tok_dup(callee);
        size_t cap         = 0;
        while (!p->has_error && !db_at(p, DB_TOK_RPAREN) && !db_at(p, DB_TOK_EOF)) {
            DbExpr* arg = db_parse_expr(p);
            if (!arg) {
                db_expr_free(ex);
                return nullptr;
            }
            if (ex->as.call.arg_count == cap) {
                size_t   next  = cap ? cap * 2u : 4u;
                DbExpr** grown = realloc(ex->as.call.args, next * sizeof(DbExpr*));
                if (!grown) {
                    db_expr_free(arg);
                    db_expr_free(ex);
                    return nullptr;
                }
                ex->as.call.args = grown;
                cap              = next;
            }
            ex->as.call.args[ex->as.call.arg_count++] = arg;
        }
        if (!db_expect(p, DB_TOK_RPAREN, "expected ')' after call arguments")) {
            db_expr_free(ex);
            return nullptr;
        }
        return ex;
    }
    if (tok->kind == DB_TOK_LBRACE) {
        DbExpr* ex = calloc(1, sizeof(*ex));
        if (!ex)
            return nullptr;
        ex->kind = DB_EXPR_STRUCT_LIT;
        ex->line = tok->line;
        if (!db_parse_struct_fields_lit(p, ex)) {
            db_expr_free(ex);
            return nullptr;
        }
        return ex;
    }
    if (tok->kind == DB_TOK_KW_NEW) {
        db_advance(p);
        DbExpr* ex = calloc(1, sizeof(*ex));
        if (!ex)
            return nullptr;
        ex->kind = DB_EXPR_NEW;
        ex->line = tok->line;
        if (!db_parse_struct_fields_lit(p, ex)) {
            db_expr_free(ex);
            return nullptr;
        }
        return ex;
    }
    if (tok->kind == DB_TOK_LBRACKET) {
        db_advance(p);
        DbExpr* ex = calloc(1, sizeof(*ex));
        if (!ex)
            return nullptr;
        ex->kind   = DB_EXPR_ARRAY_LIT;
        ex->line   = tok->line;
        size_t cap = 0;
        while (!p->has_error && !db_at(p, DB_TOK_RBRACKET) && !db_at(p, DB_TOK_EOF)) {
            DbExpr* item = db_parse_expr(p);
            if (!item) {
                db_expr_free(ex);
                return nullptr;
            }
            if (ex->as.array_lit.item_count == cap) {
                size_t   next  = cap ? cap * 2u : 4u;
                DbExpr** grown = realloc(ex->as.array_lit.items, next * sizeof(DbExpr*));
                if (!grown) {
                    db_expr_free(item);
                    db_expr_free(ex);
                    return nullptr;
                }
                ex->as.array_lit.items = grown;
                cap                    = next;
            }
            ex->as.array_lit.items[ex->as.array_lit.item_count++] = item;
        }
        if (!db_expect(p, DB_TOK_RBRACKET, "expected ']' closing array literal")) {
            db_expr_free(ex);
            return nullptr;
        }
        return ex;
    }
    if (tok->kind == DB_TOK_KW_MATCH) {
        return db_parse_match_expr(p);
    }
    db_fail(p, tok, "expected expression");
    return nullptr;
}

static DbExpr* db_parse_expr(DbParser* p) {
    DbExpr* ex = db_parse_primary(p);
    while (ex && !p->has_error && db_at(p, DB_TOK_DOT)) {
        db_advance(p);
        const DbToken* field = db_expect(p, DB_TOK_IDENT, "expected field name after '.'");
        if (!field) {
            db_expr_free(ex);
            return nullptr;
        }
        DbExpr* mem = calloc(1, sizeof(*mem));
        if (!mem) {
            db_expr_free(ex);
            return nullptr;
        }
        mem->kind            = DB_EXPR_MEMBER;
        mem->line            = field->line;
        mem->as.member.base  = ex;
        mem->as.member.field = db_tok_dup(field);
        ex                   = mem;
    }
    return ex;
}

static DbStmt* db_parse_stmt(DbParser* p) {
    const DbToken* tok = db_peek(p);
    if (tok->kind == DB_TOK_KW_LET || tok->kind == DB_TOK_KW_MUT) {
        bool is_mut = (tok->kind == DB_TOK_KW_MUT);
        db_advance(p);
        const DbToken* name = db_expect(p, DB_TOK_IDENT, "expected variable name");
        if (!name)
            return nullptr;
        DbTypeExpr* ty = nullptr;
        if (db_at(p, DB_TOK_COLON)) {
            db_advance(p);
            ty = db_parse_type(p);
            if (!ty)
                return nullptr;
        }
        if (!db_expect(p, DB_TOK_LARROW, "expected '<-' in binding")) {
            db_type_free(ty);
            return nullptr;
        }
        DbExpr* val = db_parse_expr(p);
        if (!val) {
            db_type_free(ty);
            return nullptr;
        }
        DbStmt* st = calloc(1, sizeof(*st));
        if (!st) {
            db_type_free(ty);
            db_expr_free(val);
            return nullptr;
        }
        st->kind           = DB_STMT_BIND;
        st->line           = tok->line;
        st->as.bind.is_mut = is_mut;
        st->as.bind.name   = db_tok_dup(name);
        st->as.bind.type   = ty;
        st->as.bind.value  = val;
        return st;
    }
    if (tok->kind == DB_TOK_KW_SET) {
        db_advance(p);
        const DbToken* name = db_expect(p, DB_TOK_IDENT, "expected target name after 'set'");
        if (!name || !db_expect(p, DB_TOK_LARROW, "expected '<-' in set"))
            return nullptr;
        DbExpr* val = db_parse_expr(p);
        if (!val)
            return nullptr;
        DbStmt* st = calloc(1, sizeof(*st));
        if (!st) {
            db_expr_free(val);
            return nullptr;
        }
        st->kind          = DB_STMT_SET;
        st->line          = tok->line;
        st->as.set.target = db_tok_dup(name);
        st->as.set.value  = val;
        return st;
    }
    if (tok->kind == DB_TOK_KW_RETURN) {
        db_advance(p);
        DbExpr* val = db_parse_expr(p);
        if (!val)
            return nullptr;
        DbStmt* st = calloc(1, sizeof(*st));
        if (!st) {
            db_expr_free(val);
            return nullptr;
        }
        st->kind    = DB_STMT_RETURN;
        st->line    = tok->line;
        st->as.expr = val;
        return st;
    }
    if (tok->kind == DB_TOK_KW_DO) {
        db_advance(p);
        return db_parse_block_body(p, tok->line);
    }
    DbExpr* ex = db_parse_expr(p);
    if (!ex)
        return nullptr;
    DbStmt* st = calloc(1, sizeof(*st));
    if (!st) {
        db_expr_free(ex);
        return nullptr;
    }
    st->kind    = DB_STMT_EXPR;
    st->line    = tok->line;
    st->as.expr = ex;
    return st;
}

static DbDecl* db_parse_decl(DbParser* p) {
    const DbToken* tok = db_peek(p);
    if (tok->kind == DB_TOK_KW_IMPORT || tok->kind == DB_TOK_KW_IMPORTC) {
        bool is_c = (tok->kind == DB_TOK_KW_IMPORTC);
        db_advance(p);
        const DbToken* str = db_expect(p, DB_TOK_STRING, "expected header/file path string");
        if (!str || str->len < 2u)
            return nullptr;
        DbDecl* d = calloc(1, sizeof(*d));
        if (!d)
            return nullptr;
        d->kind    = is_c ? DB_DECL_IMPORTC : DB_DECL_IMPORT;
        d->line    = tok->line;
        d->as.path = db_str_dup_n(str->lexeme + 1u, str->len - 2u);
        return d;
    }

    if (tok->kind == DB_TOK_KW_TYPE) {
        db_advance(p);
        const DbToken* tname = db_expect(p, DB_TOK_IDENT, "expected type name");
        if (!tname)
            return nullptr;
        const DbToken* kind_tok = db_peek(p);
        if (kind_tok->kind == DB_TOK_KW_STRUCT || kind_tok->kind == DB_TOK_KW_UNION) {
            bool is_union = (kind_tok->kind == DB_TOK_KW_UNION);
            db_advance(p);
            if (!db_expect(p, DB_TOK_KW_IS, "expected 'is' after struct/union"))
                return nullptr;
            DbDecl* d = calloc(1, sizeof(*d));
            if (!d)
                return nullptr;
            d->kind           = is_union ? DB_DECL_UNION : DB_DECL_STRUCT;
            d->line           = tok->line;
            d->as.record.name = db_tok_dup(tname);
            size_t cap        = 0;
            while (!p->has_error && !db_at(p, DB_TOK_KW_END) && !db_at(p, DB_TOK_EOF)) {
                const DbToken* fn = db_expect(p, DB_TOK_IDENT, "expected field name");
                if (!fn || !db_expect(p, DB_TOK_COLON, "expected ':' after field name")) {
                    db_decl_free(d);
                    return nullptr;
                }
                DbTypeExpr* fty = db_parse_type(p);
                if (!fty) {
                    db_decl_free(d);
                    return nullptr;
                }
                if (d->as.record.field_count == cap) {
                    size_t   next  = cap ? cap * 2u : 4u;
                    DbParam* grown = realloc(d->as.record.fields, next * sizeof(DbParam));
                    if (!grown) {
                        db_type_free(fty);
                        db_decl_free(d);
                        return nullptr;
                    }
                    d->as.record.fields = grown;
                    cap                 = next;
                }
                d->as.record.fields[d->as.record.field_count++] = (DbParam){.name = db_tok_dup(fn), .type = fty};
            }
            if (!db_expect(p, DB_TOK_KW_END, "expected 'end' after type fields")) {
                db_decl_free(d);
                return nullptr;
            }
            return d;
        }
        if (kind_tok->kind == DB_TOK_KW_ENUM) {
            db_advance(p);
            if (!db_expect(p, DB_TOK_KW_IS, "expected 'is' after enum"))
                return nullptr;
            DbDecl* d = calloc(1, sizeof(*d));
            if (!d)
                return nullptr;
            d->kind              = DB_DECL_ENUM;
            d->line              = tok->line;
            d->as.enum_decl.name = db_tok_dup(tname);
            size_t cap           = 0;
            while (!p->has_error && !db_at(p, DB_TOK_KW_END) && !db_at(p, DB_TOK_EOF)) {
                const DbToken* vn = db_expect(p, DB_TOK_IDENT, "expected enum variant name");
                if (!vn) {
                    db_decl_free(d);
                    return nullptr;
                }
                DbExpr* val     = nullptr;
                bool    has_val = false;
                if (db_at(p, DB_TOK_LARROW)) {
                    db_advance(p);
                    val = db_parse_expr(p);
                    if (!val) {
                        db_decl_free(d);
                        return nullptr;
                    }
                    has_val = true;
                }
                if (d->as.enum_decl.variant_count == cap) {
                    size_t         next  = cap ? cap * 2u : 4u;
                    DbEnumVariant* grown = realloc(d->as.enum_decl.variants, next * sizeof(DbEnumVariant));
                    if (!grown) {
                        db_expr_free(val);
                        db_decl_free(d);
                        return nullptr;
                    }
                    d->as.enum_decl.variants = grown;
                    cap                      = next;
                }
                d->as.enum_decl.variants[d->as.enum_decl.variant_count++] =
                    (DbEnumVariant){.name = db_tok_dup(vn), .value = val, .has_value = has_val};
            }
            if (!db_expect(p, DB_TOK_KW_END, "expected 'end' after enum")) {
                db_decl_free(d);
                return nullptr;
            }
            return d;
        }
        db_fail(p, kind_tok, "expected 'struct', 'union', or 'enum'");
        return nullptr;
    }

    if (tok->kind == DB_TOK_KW_LET || tok->kind == DB_TOK_KW_MUT) {
        DbStmt* st = db_parse_stmt(p);
        if (!st)
            return nullptr;
        DbDecl* d = calloc(1, sizeof(*d));
        if (!d) {
            db_stmt_free(st);
            return nullptr;
        }
        d->kind           = DB_DECL_BIND;
        d->line           = tok->line;
        d->as.bind.is_mut = st->as.bind.is_mut;
        d->as.bind.name   = st->as.bind.name;
        d->as.bind.type   = st->as.bind.type;
        d->as.bind.value  = st->as.bind.value;
        free(st);
        return d;
    }

    if (tok->kind == DB_TOK_KW_FUN) {
        db_advance(p);
        const DbToken* fname = db_expect(p, DB_TOK_IDENT, "expected function name");
        if (!fname || !db_expect(p, DB_TOK_LPAREN, "expected '(' after function name"))
            return nullptr;
        DbDecl* d = calloc(1, sizeof(*d));
        if (!d)
            return nullptr;
        d->kind        = DB_DECL_FUN;
        d->line        = tok->line;
        d->as.fun.name = db_tok_dup(fname);
        size_t cap     = 0;
        while (!p->has_error && !db_at(p, DB_TOK_RPAREN) && !db_at(p, DB_TOK_EOF)) {
            const DbToken* pn = db_expect(p, DB_TOK_IDENT, "expected parameter name");
            if (!pn || !db_expect(p, DB_TOK_COLON, "expected ':' after parameter name")) {
                db_decl_free(d);
                return nullptr;
            }
            DbTypeExpr* pty = db_parse_type(p);
            if (!pty) {
                db_decl_free(d);
                return nullptr;
            }
            if (d->as.fun.param_count == cap) {
                size_t   next  = cap ? cap * 2u : 4u;
                DbParam* grown = realloc(d->as.fun.params, next * sizeof(DbParam));
                if (!grown) {
                    db_type_free(pty);
                    db_decl_free(d);
                    return nullptr;
                }
                d->as.fun.params = grown;
                cap              = next;
            }
            d->as.fun.params[d->as.fun.param_count++] = (DbParam){.name = db_tok_dup(pn), .type = pty};
        }
        if (!db_expect(p, DB_TOK_RPAREN, "expected ')' after parameters")) {
            db_decl_free(d);
            return nullptr;
        }
        d->as.fun.ret_type = db_parse_type(p);
        if (!d->as.fun.ret_type || !db_expect(p, DB_TOK_KW_DO, "expected 'do' before function body")) {
            db_decl_free(d);
            return nullptr;
        }
        d->as.fun.body = db_parse_block_body(p, tok->line);
        if (!d->as.fun.body) {
            db_decl_free(d);
            return nullptr;
        }
        return d;
    }

    (void)db_peek_n;
    db_fail(p, tok, "expected top-level declaration (import, importc, type, let, mut, fun)");
    return nullptr;
}

bool db_parse_tokens(const DbTokenList* tokens, DbProgram* out, char* err_buf, size_t err_cap) {
    if (!tokens || !tokens->tokens || tokens->count == 0 || !out)
        return false;
    memset(out, 0, sizeof(*out));
    DbParser parser = {
        .tokens    = tokens->tokens,
        .count     = tokens->count,
        .pos       = 0,
        .err_buf   = err_buf,
        .err_cap   = err_cap,
        .has_error = false,
    };
    size_t cap = 0;
    while (!parser.has_error && !db_at(&parser, DB_TOK_EOF)) {
        DbDecl* d = db_parse_decl(&parser);
        if (!d)
            break;
        if (out->count == cap) {
            size_t   next  = cap ? cap * 2u : 8u;
            DbDecl** grown = realloc(out->decls, next * sizeof(DbDecl*));
            if (!grown) {
                db_decl_free(d);
                parser.has_error = true;
                break;
            }
            out->decls = grown;
            cap        = next;
        }
        out->decls[out->count++] = d;
    }
    if (parser.has_error) {
        db_program_free(out);
        return false;
    }
    return true;
}

bool db_parse_cstr(const char* src, DbProgram* out, char* err_buf, size_t err_cap) {
    DbTokenList toks = {0};
    if (!db_lex(src, &toks, err_buf, err_cap))
        return false;
    bool ok = db_parse_tokens(&toks, out, err_buf, err_cap);
    db_token_list_free(&toks);
    return ok;
}
