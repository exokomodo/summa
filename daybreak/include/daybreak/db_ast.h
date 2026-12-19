#ifndef DAYBREAK_DB_AST_H
#define DAYBREAK_DB_AST_H

/*
 * daybreak/db_ast.h — AST nodes for Daybreak types, declarations, statements, and expressions.
 */

#include <stdbool.h>
#include <stddef.h>

typedef struct DbTypeExpr DbTypeExpr;
typedef struct DbExpr     DbExpr;
typedef struct DbStmt     DbStmt;
typedef struct DbDecl     DbDecl;

struct DbTypeExpr {
    bool        is_ptr;
    char*       name;
    DbTypeExpr* pointee;
};

typedef struct {
    char*   name;
    DbExpr* value;
} DbFieldInit;

typedef struct {
    DbExpr* cond; /* nullptr for (default) */
    bool    is_default;
    size_t  line;
    DbStmt* body; /* block or single EXPR statement */
} DbMatchArm;

typedef enum {
    DB_EXPR_INT = 0,
    DB_EXPR_FLOAT,
    DB_EXPR_BOOL,
    DB_EXPR_STRING,
    DB_EXPR_IDENT,
    DB_EXPR_ENUM_LIT,
    DB_EXPR_MEMBER,
    DB_EXPR_CALL,
    DB_EXPR_STRUCT_LIT,
    DB_EXPR_NEW,
    DB_EXPR_ARRAY_LIT,
    DB_EXPR_MATCH,
} DbExprKind;

struct DbExpr {
    DbExprKind kind;
    size_t     line;
    union {
        char* literal; /* int / float / string (raw token lexeme) / ident */
        bool  boolean;
        struct {
            char* enum_name;
            char* variant;
        } enum_lit;
        struct {
            DbExpr* base;
            char*   field;
        } member;
        struct {
            char*    callee;
            DbExpr** args;
            size_t   arg_count;
        } call;
        struct {
            char*        type_name;
            DbFieldInit* fields;
            size_t       field_count;
        } struct_lit;
        struct {
            DbExpr** items;
            size_t   item_count;
        } array_lit;
        struct {
            DbMatchArm* arms;
            size_t      arm_count;
        } match;
    } as;
};

typedef enum {
    DB_STMT_BIND = 0, /* let / mut */
    DB_STMT_SET,
    DB_STMT_RETURN,
    DB_STMT_EXPR,
    DB_STMT_BLOCK,
} DbStmtKind;

struct DbStmt {
    DbStmtKind kind;
    size_t     line;
    union {
        struct {
            bool        is_mut;
            char*       name;
            DbTypeExpr* type; /* optional */
            DbExpr*     value;
        } bind;
        struct {
            char*   target;
            DbExpr* value;
        } set;
        DbExpr* expr;
        struct {
            DbStmt** items;
            size_t   count;
        } block;
    } as;
};

typedef struct {
    char*       name;
    DbTypeExpr* type;
} DbParam;

typedef struct {
    char*   name;
    DbExpr* value; /* optional for enum variants */
    bool    has_value;
} DbEnumVariant;

typedef enum {
    DB_DECL_IMPORT = 0,
    DB_DECL_IMPORTC,
    DB_DECL_STRUCT,
    DB_DECL_UNION,
    DB_DECL_ENUM,
    DB_DECL_BIND,
    DB_DECL_FUN,
} DbDeclKind;

struct DbDecl {
    DbDeclKind kind;
    size_t     line;
    union {
        char* path;
        struct {
            char*    name;
            DbParam* fields;
            size_t   field_count;
        } record;
        struct {
            char*          name;
            DbEnumVariant* variants;
            size_t         variant_count;
        } enum_decl;
        struct {
            bool        is_mut;
            char*       name;
            DbTypeExpr* type;
            DbExpr*     value;
        } bind;
        struct {
            char*       name;
            DbParam*    params;
            size_t      param_count;
            DbTypeExpr* ret_type;
            DbStmt*     body;
        } fun;
    } as;
};

typedef struct {
    DbDecl** decls;
    size_t   count;
} DbProgram;

void db_program_free(DbProgram* prog);
void db_type_free(DbTypeExpr* t);
void db_expr_free(DbExpr* e);
void db_stmt_free(DbStmt* s);
void db_decl_free(DbDecl* d);

#endif /* DAYBREAK_DB_AST_H */
