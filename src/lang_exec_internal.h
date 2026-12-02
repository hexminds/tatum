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

typedef enum {
    LVAL_INT,    /* 编译期整数：const/var/value 参数/循环变量 */
    LVAL_TOKENS, /* 记号序列：tokens 参数/列表元素 */
    LVAL_EXPR,   /* 未求值的表达式：tokens 参数的实参 */
    LVAL_NAME,   /* 单个标识符：ident 参数 */
    LVAL_LOCAL,  /* #local 的新鲜名 */
    LVAL_STMT    /* 单条语句：stmt 参数 */
} LValKind;

typedef struct {
    LValKind        kind;
    int64_t         i;
    const LangTok  *toks;
    size_t          n_toks;
    bool            toks_owned;
    const LangExpr *expr;
    Scope          *env; /* LVAL_EXPR / LVAL_NAME 的解析环境 */
    bool            expr_owned;
    const char     *text; /* LVAL_NAME / LVAL_LOCAL，借用驻留池 */
    LangStmt       *stmt;
    bool            stmt_owned;
} LVal;

typedef struct {
    const char *name; /* 借用驻留池（记为 AST 名字或新鲜名） */
    bool        is_const;
    LVal        val;
} Binding;


/* 作用域索引槽（ADR-0035）：开放寻址，键 = 名字。
 * name 指向 Binding.name（字符串归 Binding），slot 是 v[] 的下标——
 * v 随 exec_xrealloc 搬家时下标不受影响。 */
typedef struct {
    const char *name; /* NULL = 空槽 */
    uint32_t    slot;
    uint64_t    hash;
} ScopeSlot;

struct Scope {
    Scope     *parent;
    Binding   *v;
    size_t     n, cap;
    ScopeSlot *tab;      /* 长度 nbuckets（2 的幂）；NULL 表示还没建表 */
    size_t     nbuckets;
};

typedef struct {
    const char *name; /* 借用 AST 的 #local 名字 */
    int         id;
    int         line, col;
    bool        seen;
} LocalDecl;

typedef struct {
    const char     *name;
    const LangStmt *def;
    LocalDecl      *locals;
    size_t          n_locals;
} MacroDef;

typedef struct MacroDefNode {
    MacroDef             d;
    struct MacroDefNode *next;
} MacroDefNode;

typedef struct {
    const char     *name;
    const LangStmt *def;
} ExprDef;

typedef struct ExprDefNode {
    ExprDef             d;
    struct ExprDefNode *next;
} ExprDefNode;

typedef struct MacroCtx {
    const MacroDef   *def;
    const char      **fresh; /* 每个声明点的新鲜名，借用驻留池 */
    struct MacroCtx *prev;
} MacroCtx;

typedef struct {
    const char *name;
    const char *file;
    int         line;
    int         col;
    bool        is_expr;
} CallFrame;

typedef struct {
    const char      *file;
    const TatumOptions *opt;
    LangPool        *pool; /* 文本驻留池，借用其文本（ADR-0037） */
    LangIr          *ir;
    /* 位置表由谁建（ADR-0095 D2）：`lang_run` 在 parse 之前就建好了（表非空
     * → 这里不重复建）；直接调 `lang_exec` 的调用方（单测、嵌入式）拿到的是
     * 空表，由 exec 自己兜底——「产出的 IR 总带位置表」这条契约不能破。 */
    bool             own_srcmap;
    Scope            global;
    MacroDefNode    *macros;
    ExprDefNode     *exprs;
    MacroCtx        *mctx;
    CallFrame       *stack;
    size_t           n_stack, cap_stack;
    int              max_depth;
    int              max_rep;
    int              loop_depth;
    unsigned long    serial;
} Exec;

typedef enum {
    CTRL_NORMAL,
    CTRL_BREAK,
    CTRL_CONTINUE,
    CTRL_RETURN
} Ctrl;

typedef struct {
    LangPool *pool; /* 记号文本驻留于此 */
    LangTok  *v;
    size_t    n, cap;
} TokBuf;

typedef struct {
    const LangTok *v;
    size_t         n;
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
    size_t     n, cap;
} DeclVec;

/* ---- lang_exec.c ---- */
bool exec_fail(Exec *ex, int line, int col, const char *code,
                      const char *fmt, ...);
bool exec_block(Exec *ex, const LangStmtList *list, Scope *parent,
                       Ctrl *ctrl);

/* ---- lang_exec_value.c ---- */
void *exec_xmalloc(size_t n);
void *exec_xrealloc(void *p, size_t n);
void scope_init(Scope *s, Scope *parent);
void scope_free(Scope *s);
const Binding *scope_lookup(const Scope *s, const char *name);
Binding *scope_find(Scope *s, const char *name);
bool scope_define(Scope *s, const char *name, bool is_const, LVal val);
bool define_value(Exec *ex, Scope *scope, const char *name,
                         bool is_const, LVal val, int line, int col);
void tb_push(TokBuf *b, LangTokKind kind, const char *text, int line,
                    int col);
void tb_push_clone(TokBuf *b, const LangTok *t, int line, int col);
void tb_free(TokBuf *b);
const MacroDef *find_macro(const Exec *ex, const char *name);
const ExprDef *find_expr(const Exec *ex, const char *name);
bool binding_as_value(Exec *ex, const Binding *b, int line, int col,
                             int64_t *out);
const LocalDecl *find_local(const MacroDef *m, const char *name);

/* ---- lang_exec_expr.c ---- */
bool eval_expr(Exec *ex, const LangExpr *e, Scope *scope,
                      int64_t *out);

/* ---- lang_exec_macro.c ---- */
bool push_frame(Exec *ex, const char *name, bool is_expr, int line,
                       int col);
void pop_frame(Exec *ex);
void exec_trace(void *user);
bool subst_tokens(Exec *ex, Scope *scope, const LangTok *in, size_t n,
                         LangTok **out, size_t *out_n, bool *changed);
LocalDecl *exec_decl_find(LocalDecl *v, size_t n, const char *name);
bool register_macro(Exec *ex, const LangStmt *def);
void register_expr(Exec *ex, const LangStmt *def);
bool macro_call_span(const LangTok *v, size_t n, size_t *close);
TokSlice *exec_split_args(const LangTok *v, size_t n, size_t *out_n,
                            bool *trailing);
bool call_macro(Exec *ex, const MacroDef *m, Scope *caller,
                       const LangTok *toks, size_t open, size_t close,
                       int line, int col);

#endif /* TATUM_LANG_EXEC_INTERNAL_H */
