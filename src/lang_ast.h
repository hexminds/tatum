/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TATUM_LANG_AST_H
#define TATUM_LANG_AST_H

/* tatum 新语言（docs/syntax-v0.1.md）的抽象语法树。
 *
 * 由解析器（lang_parser.c）产出；执行与编码阶段尚未实现。树里的所有
 * 文本（记号原文、名字、运算符）都**借用**驻留池（docs/design-text-pool.md
 * 、ADR-0037），节点只拥有结构与数组，`lang_module_free` 释放整棵树但
 * 不释放任何文本。新增节点时只需同步 lang_ast.c 的数组释放逻辑。
 */

#include "lang_lexer.h"

#include <stdbool.h>
#include <stddef.h>

/* ---------------- 表达式 ---------------- */

typedef struct LangExpr LangExpr;

typedef enum {
    LANG_EXPR_NUMBER,   /* 整数字面量（原文） */
    LANG_EXPR_FLOAT,    /* 浮点字面量（原文；仅数据伪指令接受） */
    LANG_EXPR_STRING,   /* 字符串字面量（含引号原文） */
    LANG_EXPR_IDENT,    /* 标识符 */
    LANG_EXPR_CURRENT,  /* $：当前地址（仅在汇编期求值） */
    LANG_EXPR_SECBASE,  /* $$：当前节的起始地址（仅在汇编期求值） */
    LANG_EXPR_CALL,     /* NAME(args)；零参调用写作 NAME() */
    LANG_EXPR_WRT,      /* NASM 后缀修饰 expr wrt ..gotpc（仅汇编层构造） */
    LANG_EXPR_UNARY,    /* 一元 + - ~ ! */
    LANG_EXPR_BINARY,   /* 二元运算，u.binary.op 保存运算符原文 */
    LANG_EXPR_MEMBER,   /* MASM 后缀 base.field（ADR-0231 B4） */
    LANG_EXPR_SCOPE,    /* alias::NAME 命名空间成员（ADR-0241 D3.3） */
    LANG_EXPR_QUALIFIED /* dotted qualified name IDENT ('.' IDENT)+ (ADR-0276 D2) */
} LangExprKind;

struct LangExpr {
    LangExprKind kind;
    int line;
    int col;
    union {
        const char *text; /* NUMBER / FLOAT / STRING / IDENT（借用池） */
        struct {
            const char *ns; /* NULL = 非限定；否则为 #import 别名 */
            const char *name;
            LangExpr **args;
            size_t n_args;
            bool chained; /* a::b::c transitive access: report EX063 at evaluation */
            LangTok *raw; /* predicate raw operand tokens (ADR-0243 D3); AST-owned */
            size_t n_raw; /* token texts borrow from the pool */
        } call;
        struct {
            const char *special; /* 特殊符号名（借用记号池） */
            LangExpr *expr;
        } wrt;
        struct {
            const char *op;
            LangExpr *operand;
        } unary;
        struct {
            const char *op;
            LangExpr *lhs;
            LangExpr *rhs;
        } binary;
        struct {
            LangExpr *base;    /* 成员归属：变量或类型名 */
            const char *field; /* 字段名（借用池） */
        } member;
        struct {
            const char *ns;   /* 别名；chained 时可为首个别名 */
            const char *name; /* 成员名 */
            bool chained;     /* 出现多于一段 ::：求值期报 EX063 */
        } scope;
        struct {
            const char **parts; /* segment names (interned pool borrow; array owned by this node) */
            size_t n_parts;
        } qualified;
    } u;
};

/* ---------------- 语句 ---------------- */

typedef struct LangStmt LangStmt;

typedef enum {
    LANG_STMT_CONST,     /* #const NAME = expr */
    LANG_STMT_EXPR_DEF,  /* #expr NAME(params) = expr */
    LANG_STMT_MACRO_DEF, /* #macro NAME(params) { ... } */
    LANG_STMT_VAR,       /* #var NAME = expr */
    LANG_STMT_ASSIGN,    /* NAME = expr */
    LANG_STMT_LOCAL,     /* #local NAME, ... */
    LANG_STMT_IF,        /* #if / #elseif / #else */
    LANG_STMT_WHILE,     /* #while (cond) { ... } */
    LANG_STMT_REPEAT,    /* #repeat (n) { ... } */
    LANG_STMT_FOR,       /* #for (x in seq) { ... } */
    LANG_STMT_BREAK,     /* #break */
    LANG_STMT_CONTINUE,  /* #continue */
    LANG_STMT_RETURN,    /* #return（不带值） */
    LANG_STMT_INCLUDE,   /* #include "path" (ADR-0241 D1) */
    LANG_STMT_IMPORT,    /* #import "path" [as alias] (ADR-0241 D3.1) */
    LANG_STMT_ASSERT,    /* #assert (cond, "message") (ADR-0250 D3) */
    LANG_STMT_STRUCT,    /* #struct [packed] [align(N)] Name { f: type, ... }（ADR-0276） */
    LANG_STMT_RAW        /* 普通语句：记号序列 */
} LangStmtKind;

/* One #struct field (ADR-0276 D2). Name and type name borrow the intern pool. */
typedef struct {
    const char *name;
    const char *type;
} LangStructField;

/* 参数类别（docs/syntax-v0.1.md 4.4）；未标注为 tokens。 */
typedef enum {
    LANG_PARAM_TOKENS,
    LANG_PARAM_IDENT,
    LANG_PARAM_VALUE,
    LANG_PARAM_STMT,
    LANG_PARAM_REG, /* operand semantic categories (ADR-0243 D1, macro-only) */
    LANG_PARAM_MEM,
    LANG_PARAM_IMM
} LangParamClass;

typedef struct {
    const char *name;
    LangParamClass cls;
    bool variadic;
    LangTok *defaults; /* 默认值记号序列；无默认值时为 NULL */
    size_t n_defaults;
    int line;
    int col;
} LangParam;

typedef struct {
    LangStmt **v;
    size_t n;
} LangStmtList;

/* #for 的序列来源。 */
typedef enum {
    LANG_SEQ_LIST,  /* [a, b, c]：元素为记号序列 */
    LANG_SEQ_RANGE, /* a..b [step n]：元素为整数 */
    LANG_SEQ_SOURCE /* 表达式，执行时按顶层逗号切分 */
} LangSeqKind;

typedef struct {
    LangTok *v;
    size_t n;
} LangTokSeq;

typedef struct {
    LangSeqKind kind;
    /* LANG_SEQ_LIST */
    LangTokSeq *elems;
    size_t n_elems;
    /* LANG_SEQ_RANGE */
    LangExpr *start;
    LangExpr *stop;
    LangExpr *step; /* 未写 step 时为 NULL */
    /* LANG_SEQ_SOURCE */
    LangExpr *source;
} LangSeq;

struct LangStmt {
    LangStmtKind kind;
    int line;
    int col;
    union {
        struct { /* CONST / VAR / ASSIGN */
            const char *name;
            LangExpr *value;
        } binding;
        struct { /* EXPR_DEF */
            const char *name;
            LangParam *params;
            size_t n_params;
            LangExpr *value;
        } expr_def;
        struct { /* MACRO_DEF */
            const char *name;
            LangParam *params;
            size_t n_params;
            LangStmtList body;
        } macro_def;
        struct { /* LOCAL */
            const char **names;
            size_t n_names;
        } local;
        struct { /* IF */
            LangExpr *cond;
            LangStmtList then_body;
            LangStmtList else_body; /* #elseif 是 else_body 中的嵌套 IF */
        } if_stmt;
        struct { /* WHILE */
            LangExpr *cond;
            LangStmtList body;
        } while_stmt;
        struct { /* REPEAT */
            LangExpr *count;
            LangStmtList body;
        } repeat_stmt;
        struct { /* FOR */
            const char *var;
            LangSeq seq;
            LangStmtList body;
        } for_stmt;
        struct {              /* INCLUDE (ADR-0241 D1) */
            const char *path; /* raw double-quoted token text, interned in LangPool */
        } include;
        struct {               /* IMPORT (ADR-0241 D3.1) */
            const char *path;  /* raw double-quoted token text, interned in LangPool */
            const char *alias; /* interned alias identifier, or NULL for default stem */
        } import;
        struct {           /* ASSERT (ADR-0250 D3) */
            LangTok *cond; /* 条件记号切片；数组归本条语句，文本借用池 */
            size_t n_cond;
            const char *msg; /* raw double-quoted token text, interned in LangPool */
        } assert_stmt;
        struct {                     /* STRUCT (ADR-0276 D2) */
            const char *name;        /* struct name (interned pool borrow) */
            bool packed;             /* packed: no inter-field padding */
            bool has_align;          /* whether align(N) was written */
            LangExpr *align_expr;    /* align(N) expression (NULL = absent) */
            LangStructField *fields; /* field array (owned by this statement) */
            size_t n_fields;
        } struct_decl;
        struct { /* RAW */
            LangTok *v;
            size_t n;
            /* true = 数组归本条语句（heap，来自 lang_parse_stmt_tokens）；
             * false = 别名模块词法向量的连续切片（ADR-0038 D1/D4）。 */
            bool owned;
        } raw;
    } u;
};

typedef struct {
    LangStmt **v;
    size_t n;
    /* 词法向量：由模块接管，AST 的普通语句是它的连续切片（ADR-0038）。
     * 必须晚于所有语句与 IR 释放。 */
    LangTok *toks;
    size_t n_toks;
} LangModule;

/* ---------------- 生命周期 ---------------- */

void lang_module_init(LangModule *m);
void lang_module_free(LangModule *m);

void lang_expr_free(LangExpr *e);
void lang_stmt_free(LangStmt *s);
void lang_params_free(LangParam *params, size_t n);

/* 释放记号序列中每个记号的文本与数组本身。 */
void lang_toklist_free(LangTok *v, size_t n);

#endif /* TATUM_LANG_AST_H */
