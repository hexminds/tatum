/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TATUM_LANG_EXEC_INTERNAL_H
#define TATUM_LANG_EXEC_INTERNAL_H

/* 执行器内部共享模型与跨模块原型（TC-264 拆分后的单一内部头）。
 * 仅供 src/lang_exec*.c 使用；公共契约仍由 lang_exec.h 提供。 */

#include "lang_exec.h"

#include "compat.h"
#include "diag.h"
#include "lang_eval.h"
#include "lang_parser.h"
#include "strutil.h"

#include <inttypes.h>
#include <limits.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ================================================================
 * 基础数据结构
 * ================================================================ */

typedef struct Scope Scope;
typedef struct ImportMod ImportMod;

typedef enum {
    LVAL_INT,    /* 编译期整数：const/var/value 参数/循环变量 */
    LVAL_FLOAT,  /* ADR-0278 D1：编译期浮点值（binary64，val.f） */
    LVAL_STR,    /* ADR-0261 D2：编译期字符串（val.str/val.str_len） */
    LVAL_TOKENS, /* 记号序列：tokens 参数/列表元素 */
    LVAL_EXPR,   /* 未求值的表达式：tokens 参数的实参 */
    LVAL_NAME,   /* 单个标识符：ident 参数 */
    LVAL_LOCAL,  /* #local 的新鲜名 */
    LVAL_STMT,   /* 单条语句：stmt 参数 */
    LVAL_IMPORT  /* #import 别名绑定（val.import） */
} LValKind;

typedef struct {
    LValKind kind;
    int64_t i;
    double f;        /* LVAL_FLOAT：ADR-0278 D1 的 binary64 值 */
    const char *str; /* LVAL_STR：驻留池里的原始内容（无引号，字节安全） */
    size_t str_len;  /* LVAL_STR：str 的字节长度 */
    const LangTok *toks;
    size_t n_toks;
    bool toks_owned;
    const LangExpr *expr;
    Scope *env; /* LVAL_EXPR / LVAL_NAME 的解析环境 */
    bool expr_owned;
    const char *text; /* LVAL_NAME / LVAL_LOCAL，借用驻留池 */
    LangStmt *stmt;
    bool stmt_owned;
    ImportMod *import; /* LVAL_IMPORT */
} LVal;

typedef struct {
    const char *name; /* 借用驻留池（记为 AST 名字或新鲜名） */
    bool is_const;
    LVal val;
} Binding;

/* 作用域索引槽（ADR-0035）：开放寻址，键 = 名字。
 * name 指向 Binding.name（字符串归 Binding），slot 是 v[] 的下标——
 * v 随 exec_xrealloc 搬家时下标不受影响。 */
typedef struct {
    const char *name; /* NULL = 空槽 */
    uint32_t slot;
    uint64_t hash;
} ScopeSlot;

struct Scope {
    Scope *parent;
    Binding *v;
    size_t n, cap;
    ScopeSlot *tab; /* 长度 nbuckets（2 的幂）；NULL 表示还没建表 */
    size_t nbuckets;
};

typedef struct {
    const char *name; /* 借用 AST 的 #local 名字 */
    int id;
    int line, col;
    bool seen;
} LocalDecl;

typedef struct {
    const char *name;
    const LangStmt *def;
    LocalDecl *locals;
    size_t n_locals;
    const char *def_file; /* defining file (ADR-0242 D1), interned in LangPool */
    Scope *home_scope;    /* defining file's top scope (ADR-0241 D3.3) */
    ImportMod *owner;     /* imported module, NULL for the primary input */
} MacroDef;

typedef struct MacroDefNode {
    MacroDef d;
    struct MacroDefNode *next;
} MacroDefNode;

typedef struct {
    const char *name;
    const LangStmt *def;
    Scope *home_scope; /* defining file's top scope (ADR-0241 D3.3) */
    ImportMod *owner;  /* imported module, NULL for the primary input */
} ExprDef;

typedef struct ExprDefNode {
    ExprDef d;
    struct ExprDefNode *next;
} ExprDefNode;

/* 一个已加载的 #import 模块：独立顶层作用域 + 自己的宏/表达式定义 + 存活到
 * lang_exec 返回的 AST（宏定义体指向它）。缓存键为规范化路径。 */
struct ImportMod {
    const char *canon; /* canonical dedup key (interned) */
    const char *path;  /* resolved display path (interned) */
    Scope scope;       /* isolated module top-level scope */
    MacroDefNode *macros;
    ExprDefNode *exprs;
    LangModule module; /* owns parsed AST/token vector for macro bodies */
};

typedef struct MacroCtx {
    const MacroDef *def;
    const char **fresh; /* 每个声明点的新鲜名，借用驻留池 */
    struct MacroCtx *prev;
    /* ADR-0261 D1：本次展开的序号（`#local` 新鲜名所用、尚未自增的值）。
     * `#ident(...)` 的结果拼写为 `..@<serial>.<parts>`，与 `#local` 共享
     * 卫生命名空间，且同一次展开内相同 parts 产生相同名字。 */
    unsigned long serial;
} MacroCtx;

typedef struct {
    const char *name;
    const char *file;
    int line;
    int col;
    bool is_expr;
} CallFrame;

/* A defined struct (ADR-0276 D2). The field list borrows the defining AST
 * statement's u.struct_decl.fields, so only a pointer is stored here. */
typedef struct LangStructInfo {
    const char *name;    /* struct name (interned pool borrow) */
    const LangStmt *def; /* defining statement (AST borrow) */
    int64_t size;        /* struct size in bytes */
    int64_t align;       /* struct alignment in bytes */
    int64_t *offsets;    /* field offsets in bytes (heap-allocated, owned by this record) */
    bool complete;       /* false = currently being defined (cycle detection) */
    struct LangStructInfo *next;
} LangStructInfo;

typedef struct {
    const char *file;
    const char *canon; /* canonical key for active #import frames; NULL for #include */
    bool is_import;
    int line;
    int col;
} IncludeFrame;

typedef struct {
    const char *file;
    const TatumOptions *opt;
    LangPool *pool; /* 文本驻留池，借用其文本（ADR-0037） */
    LangIr *ir;
    /* 位置表由谁建（ADR-0095 D2）：`lang_run` 在 parse 之前就建好了（表非空
     * → 这里不重复建）；直接调 `lang_exec` 的调用方（单测、嵌入式）拿到的是
     * 空表，由 exec 自己兜底——「产出的 IR 总带位置表」这条契约不能破。 */
    bool own_srcmap;
    Scope global;
    MacroDefNode *macros;
    ExprDefNode *exprs;
    MacroCtx *mctx;
    CallFrame *stack;
    size_t n_stack, cap_stack;
    IncludeFrame *inc_stack;
    size_t n_inc_stack, cap_inc_stack;
    LangModule *children;
    size_t n_children, cap_children;
    ImportMod **imports; /* loaded #import modules, freed at lang_exec end */
    size_t n_imports, cap_imports;
    ImportMod *cur_mod;  /* active module for unqualified macro/expr lookup */
    bool loading_import; /* executing an #import'ed module's top level (EX061 guard) */
    int max_depth;
    int max_rep;
    int max_include;
    int loop_depth;
    unsigned long serial;
    int exp_cur;             /* ADR-0242 D1: innermost active LangExpNode id (0 = none) */
    LangStructInfo *structs; /* ADR-0276 D2: defined structs (compile-time layout) */
} Exec;

typedef enum { CTRL_NORMAL, CTRL_BREAK, CTRL_CONTINUE, CTRL_RETURN } Ctrl;

typedef struct {
    LangPool *pool; /* 记号文本驻留于此 */
    LangTok *v;
    size_t n, cap;
} TokBuf;

typedef struct {
    const LangTok *v;
    size_t n;
} TokSlice;

/* ================================================================
 * 作用域
 * ================================================================ */

/* 少于这么多绑定就保持线性扫：宏/表达式调用帧是 1–5 项，建表（一次
 * malloc + 哈希取模）比几个 strcmp 贵，而且 `#macro` 在循环里会调到上千次
 * （ADR-0035 D1）。全局作用域才是唯一会长大的那个，它只分配一次。 */
#define SCOPE_MAX_LINEAR 16

#define SCOPE_MIN_BUCKETS 32u

/* ================================================================
 * 宏定义校验
 * ================================================================ */

typedef struct {
    LocalDecl *v;
    size_t n, cap;
} DeclVec;

/* ---- lang_exec.c ---- */
bool exec_fail(Exec *ex, int line, int col, const char *code, const char *fmt, ...);
bool exec_block(Exec *ex, const LangStmtList *list, Scope *parent, Ctrl *ctrl);

/* ---- lang_exec_value.c ---- */
void *exec_xmalloc(size_t n);
void *exec_xrealloc(void *p, size_t n);
void scope_init(Scope *s, Scope *parent);
void scope_free(Scope *s);
const Binding *scope_lookup(const Scope *s, const char *name);
Binding *scope_find(Scope *s, const char *name);
bool scope_define(Scope *s, const char *name, bool is_const, LVal val);
bool define_value(Exec *ex, Scope *scope, const char *name, bool is_const, LVal val, int line,
                  int col);
Binding *scope_find_local(Scope *s, const char *name);
const Binding *scope_find_local_const(const Scope *s, const char *name);
ImportMod *scope_lookup_alias(Scope *scope, const char *name);
const MacroDef *module_find_macro(const ImportMod *m, const char *name);
const ExprDef *module_find_expr(const ImportMod *m, const char *name);
const Binding *module_find_const(const ImportMod *m, const char *name);
void tb_push(TokBuf *b, LangTokKind kind, const char *text, int line, int col);
void tb_push_clone(TokBuf *b, const LangTok *t, int line, int col);
void tb_free(TokBuf *b);
const MacroDef *find_macro(const Exec *ex, const char *name);
const ExprDef *find_expr(const Exec *ex, const char *name);
bool binding_as_value(Exec *ex, const Binding *b, int line, int col, LVal *out);
const LocalDecl *find_local(const MacroDef *m, const char *name);

/* ---- lang_exec_expr.c ---- */
/* ADR-0276 D2: macro-layer-only expression slice entry (allows dotted names). */
bool lang_parse_expr_tokens_tatum(const char *file, const LangTok *v, size_t n, LangExpr **out);
bool eval_expr(Exec *ex, const LangExpr *e, Scope *scope, LVal *out);
/* 数值专用求值：结果必须是整数，否则报 EX074（#if/#while/#repeat/#for 范围）。 */
bool eval_expr_int(Exec *ex, const LangExpr *e, Scope *scope, int64_t *out);

/* ADR-0250 D1: Tier A introspection. `introspect_string` returns the immutable
 * value for `__FILE__`/`__ARCH__`/`__ENDIAN__`/`__ABI__` (caller supplies the
 * source file and format from `ex`), or NULL when the name is not a string
 * constant. `introspect_assembly_context` is true for Tier B/C names that are
 * rejected in expansion-time contexts with EX069. */
const char *introspect_string(const Exec *ex, const char *name);
bool introspect_assembly_context(const char *name);

/* ADR-0243 D2: syntactic operand categories shared by macro argument checks
 * and is_reg()/is_mem()/is_imm() predicates. */
typedef enum {
    LANG_OPERAND_NONE = 0,
    LANG_OPERAND_REG,
    LANG_OPERAND_MEM,
    LANG_OPERAND_IMM
} LangOperandClass;

/* ---- lang_exec_struct.c ---- */
LangStructInfo *struct_find(const Exec *ex, const char *name);
bool exec_struct_stmt(Exec *ex, const LangStmt *s, Scope *scope);
void exec_struct_free(Exec *ex);
/* ADR-0276 D2: join the segments of a qualified name into one scope key ("A.b.c"). */
void exec_qualified_key(SBuf *out, const char **parts, size_t n_parts);

/* ---- lang_exec_macro.c ---- */
LangOperandClass lang_operand_classify(const LangTok *v, size_t n);
bool push_frame(Exec *ex, const char *name, bool is_expr, int line, int col);
void pop_frame(Exec *ex);
void exec_trace(void *user);
bool subst_tokens(Exec *ex, Scope *scope, const LangTok *in, size_t n, LangTok **out, size_t *out_n,
                  bool *changed);
LocalDecl *exec_decl_find(LocalDecl *v, size_t n, const char *name);
bool register_macro(Exec *ex, const LangStmt *def);
void register_expr(Exec *ex, const LangStmt *def);
bool macro_call_span(const LangTok *v, size_t n, size_t *close);
bool macro_call_span_at(const LangTok *v, size_t n, size_t open, size_t *close);
TokSlice *exec_split_args(const LangTok *v, size_t n, size_t *out_n, bool *trailing);
bool call_macro(Exec *ex, const MacroDef *m, Scope *caller, const LangTok *toks, size_t open,
                size_t close, int line, int col);

#endif /* TATUM_LANG_EXEC_INTERNAL_H */
