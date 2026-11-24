#include "lang_exec.h"

#include "compat.h"
#include "diag.h"
#include "lang_eval.h"
#include "lang_parser.h"
#include "strutil.h"

#include <inttypes.h>
#include <limits.h>
#include <stdarg.h>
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
 * v 随 xrealloc 搬家时下标不受影响。 */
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
 * 前向声明
 * ================================================================ */

static bool exec_list(Exec *ex, const LangStmtList *list, Scope *scope,
                      Ctrl *ctrl);
static bool exec_stmt(Exec *ex, const LangStmt *s, Scope *scope, Ctrl *ctrl);
static bool exec_block(Exec *ex, const LangStmtList *list, Scope *parent,
                       Ctrl *ctrl);
static bool eval_expr(Exec *ex, const LangExpr *e, Scope *scope,
                      int64_t *out);

/* ================================================================
 * 诊断与内存
 * ================================================================ */

/* 执行期错误出口：所有调用点都必须给出码（TC-075）。 */
static bool exec_fail(Exec *ex, int line, int col, const char *code,
                      const char *fmt, ...) {
    char    buf[512];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    diag_error_c_at(code, ex->file, line, col, "%s", buf);
    return false;
}

static void *xmalloc(size_t n) {
    void *p = malloc(n ? n : 1);
    if (!p) {
        diag_oom();
    }
    return p;
}

static void *xrealloc(void *p, size_t n) {
    void *r = realloc(p, n ? n : 1);
    if (!r) {
        diag_oom();
    }
    return r;
}

/* ================================================================
 * 值生命周期
 * ================================================================ */

static void lval_free(LVal *v) {
    switch (v->kind) {
    case LVAL_TOKENS:
        if (v->toks_owned) {
            lang_toklist_free((LangTok *)v->toks, v->n_toks);
        }
        break;
    case LVAL_EXPR:
        if (v->expr_owned) {
            lang_expr_free((LangExpr *)v->expr);
        }
        break;
    case LVAL_NAME:
    case LVAL_LOCAL: /* text 借用池，不释放 */
        break;
    case LVAL_STMT:
        if (v->stmt_owned) {
            lang_stmt_free(v->stmt);
        }
        break;
    default:
        break;
    }
    memset(v, 0, sizeof *v);
}

/* ================================================================
 * 作用域
 * ================================================================ */

/* 少于这么多绑定就保持线性扫：宏/表达式调用帧是 1–5 项，建表（一次
 * malloc + 哈希取模）比几个 strcmp 贵，而且 `#macro` 在循环里会调到上千次
 * （ADR-0035 D1）。全局作用域才是唯一会长大的那个，它只分配一次。 */
#define SCOPE_MAX_LINEAR 16
#define SCOPE_MIN_BUCKETS 32u

static uint64_t scope_hash(const char *s) {
    uint64_t h = 1469598103934665603ULL; /* FNV-1a */
    for (; *s; s++) {
        h ^= (unsigned char)*s;
        h *= 1099511628211ULL;
    }
    return h;
}

/* 探测：命中返回该槽，未命中返回可用的空槽。 */
static ScopeSlot *scope_tab_probe(Scope *s, const char *name, uint64_t h) {
    size_t mask = s->nbuckets - 1;
    size_t j = (size_t)(h & (uint64_t)mask);
    while (s->tab[j].name) {
        if (s->tab[j].hash == h && strcmp(s->tab[j].name, name) == 0) {
            return &s->tab[j];
        }
        j = (j + 1) & mask;
    }
    return &s->tab[j];
}

static const ScopeSlot *scope_tab_find(const Scope *s, const char *name) {
    uint64_t h = scope_hash(name);
    size_t   mask = s->nbuckets - 1;
    size_t   j = (size_t)(h & (uint64_t)mask);
    while (s->tab[j].name) {
        if (s->tab[j].hash == h && strcmp(s->tab[j].name, name) == 0) {
            return &s->tab[j];
        }
        j = (j + 1) & mask;
    }
    return NULL;
}

static void scope_tab_grow(Scope *s, size_t ns) {
    ScopeSlot *slots = (ScopeSlot *)calloc(ns, sizeof *slots);
    if (!slots) {
        diag_oom();
    }
    for (size_t k = 0; k < s->nbuckets; k++) {
        ScopeSlot *old = &s->tab[k];
        if (!old->name) {
            continue;
        }
        size_t j = (size_t)(old->hash & (uint64_t)(ns - 1));
        while (slots[j].name) {
            j = (j + 1) & (ns - 1);
        }
        slots[j] = *old;
    }
    free(s->tab);
    s->tab = slots;
    s->nbuckets = ns;
}

/* 建表并把已有绑定全部登记进去（从第 17 项起走这条路）。 */
static void scope_tab_build(Scope *s) {
    s->tab = NULL;
    s->nbuckets = 0;
    scope_tab_grow(s, SCOPE_MIN_BUCKETS);
    for (size_t i = 0; i < s->n; i++) {
        uint64_t   h = scope_hash(s->v[i].name);
        ScopeSlot *p = scope_tab_probe(s, s->v[i].name, h);
        p->name = s->v[i].name;
        p->slot = (uint32_t)i;
        p->hash = h;
    }
}

static void scope_tab_put(Scope *s, size_t idx) {
    uint64_t   h = scope_hash(s->v[idx].name);
    ScopeSlot *p = scope_tab_probe(s, s->v[idx].name, h);
    p->name = s->v[idx].name;
    p->slot = (uint32_t)idx;
    p->hash = h;
    if (s->n * 10 > s->nbuckets * 7) { /* 装载因子 0.7 */
        scope_tab_grow(s, s->nbuckets * 2);
    }
}

static void scope_init(Scope *s, Scope *parent) {
    s->parent = parent;
    s->v = NULL;
    s->n = 0;
    s->cap = 0;
    s->tab = NULL;
    s->nbuckets = 0;
}

static void scope_free(Scope *s) {
    for (size_t i = 0; i < s->n; i++) {
        lval_free(&s->v[i].val); /* name 借用池，不释放 */
    }
    free(s->v);
    free(s->tab); /* 槽只存名字指针，名字归 v[] */
    s->v = NULL;
    s->n = 0;
    s->cap = 0;
    s->tab = NULL;
    s->nbuckets = 0;
}

static const Binding *scope_lookup(const Scope *s, const char *name) {
    for (; s; s = s->parent) {
        if (s->tab) {
            const ScopeSlot *p = scope_tab_find(s, name);
            if (p) {
                return &s->v[p->slot];
            }
            continue;
        }
        for (size_t i = 0; i < s->n; i++) {
            if (strcmp(s->v[i].name, name) == 0) {
                return &s->v[i];
            }
        }
    }
    return NULL;
}

static Binding *scope_find(Scope *s, const char *name) {
    for (; s; s = s->parent) {
        if (s->tab) {
            const ScopeSlot *p = scope_tab_find(s, name);
            if (p) {
                return &s->v[p->slot];
            }
            continue;
        }
        for (size_t i = 0; i < s->n; i++) {
            if (strcmp(s->v[i].name, name) == 0) {
                return &s->v[i];
            }
        }
    }
    return NULL;
}

/* 仅在本作用域内查找，用于重复定义检测。 */
static bool scope_has_local(const Scope *s, const char *name) {
    if (s->tab) {
        return scope_tab_find(s, name) != NULL;
    }
    for (size_t i = 0; i < s->n; i++) {
        if (strcmp(s->v[i].name, name) == 0) {
            return true;
        }
    }
    return false;
}

static bool scope_define(Scope *s, const char *name, bool is_const, LVal val) {
    if (scope_has_local(s, name)) {
        return false;
    }
    if (s->n == s->cap) {
        size_t ncap = s->cap ? s->cap * 2 : 8;
        s->v = (Binding *)xrealloc(s->v, ncap * sizeof *s->v);
        s->cap = ncap;
    }
    s->v[s->n].name = name; /* 调用方给的都是驻留过的文本 */
    s->v[s->n].is_const = is_const;
    s->v[s->n].val = val;
    s->n++;
    if (s->tab) {
        scope_tab_put(s, s->n - 1);
    } else if (s->n > SCOPE_MAX_LINEAR) {
        scope_tab_build(s); /* 第 17 项起建表，此后全部走哈希 */
    }
    return true;
}

static bool define_value(Exec *ex, Scope *scope, const char *name,
                         bool is_const, LVal val, int line, int col) {
    if (!scope_define(scope, name, is_const, val)) {
        lval_free(&val);
        return exec_fail(ex, line, col, "EX016", "redefinition of '%s'", name);
    }
    return true;
}

/* ================================================================
 * 记号缓冲区
 * ================================================================ */

static void tb_push(TokBuf *b, LangTokKind kind, const char *text, int line,
                    int col) {
    if (b->n == b->cap) {
        size_t ncap = b->cap ? b->cap * 2 : 8;
        b->v = (LangTok *)xrealloc(b->v, ncap * sizeof *b->v);
        b->cap = ncap;
    }
    b->v[b->n].kind = kind;
    b->v[b->n].text = lang_pool_intern(b->pool, text, strlen(text));
    b->v[b->n].line = line;
    b->v[b->n].col = col;
    b->n++;
}

static void tb_push_clone(TokBuf *b, const LangTok *t, int line, int col) {
    tb_push(b, t->kind, t->text, line, col);
}

static void tb_free(TokBuf *b) {
    lang_toklist_free(b->v, b->n);
    b->v = NULL;
    b->n = 0;
    b->cap = 0;
}

/* ================================================================
 * 定义查找
 * ================================================================ */

static const MacroDef *find_macro(const Exec *ex, const char *name) {
    for (const MacroDefNode *n = ex->macros; n; n = n->next) {
        if (strcmp(n->d.name, name) == 0) {
            return &n->d;
        }
    }
    return NULL;
}

static const ExprDef *find_expr(const Exec *ex, const char *name) {
    for (const ExprDefNode *n = ex->exprs; n; n = n->next) {
        if (strcmp(n->d.name, name) == 0) {
            return &n->d;
        }
    }
    return NULL;
}

/* ================================================================
 * 表达式求值（运算语义见 lang_eval.c，与汇编器共享）
 * ================================================================ */

static bool binding_as_value(Exec *ex, const Binding *b, int line, int col,
                             int64_t *out) {
    switch (b->val.kind) {
    case LVAL_INT:
        *out = b->val.i;
        return true;
    case LVAL_EXPR:
        return eval_expr(ex, b->val.expr, b->val.env, out);
    case LVAL_NAME: {
        const Binding *t = b->val.env ? scope_lookup(b->val.env, b->val.text)
                                      : NULL;
        if (!t) {
            return exec_fail(ex, line, col, "EX007", "undefined identifier '%s'",
                             b->val.text);
        }
        if (t->val.kind != LVAL_INT) {
            return exec_fail(ex, line, col, "EX017",
                             "'%s' is not a compile-time value", b->val.text);
        }
        *out = t->val.i;
        return true;
    }
    default:
        return exec_fail(ex, line, col, "EX017", "'%s' is not a compile-time value",
                         b->name);
    }
}

static bool eval_call(Exec *ex, const LangExpr *e, Scope *scope, int64_t *out);

static bool eval_expr(Exec *ex, const LangExpr *e, Scope *scope,
                      int64_t *out) {
    switch (e->kind) {
    case LANG_EXPR_NUMBER:
        if (!lang_parse_int(e->u.text, out)) {
            return exec_fail(ex, e->line, e->col, "EX018",
                             "invalid integer literal '%s'", e->u.text);
        }
        return true;

    case LANG_EXPR_FLOAT:
        return exec_fail(ex, e->line, e->col, "EX019",
                         "floating-point literal is only allowed in data "
                         "initializers");

    case LANG_EXPR_STRING:
        return exec_fail(ex, e->line, e->col, "EX020",
                         "string literal is not a compile-time value");

    case LANG_EXPR_CURRENT:
        return exec_fail(ex, e->line, e->col, "EX021",
                         "'$' is only available during assembly");

    case LANG_EXPR_IDENT: {
        const Binding *b = scope_lookup(scope, e->u.text);
        if (!b) {
            return exec_fail(ex, e->line, e->col, "EX007",
                             "undefined identifier '%s'", e->u.text);
        }
        return binding_as_value(ex, b, e->line, e->col, out);
    }

    case LANG_EXPR_CALL:
        return eval_call(ex, e, scope, out);

    case LANG_EXPR_WRT:
        return exec_fail(ex, e->line, e->col, "EX022",
                         "'wrt' modifier is only available in the assembler");

    case LANG_EXPR_UNARY: {
        int64_t v;
        if (!eval_expr(ex, e->u.unary.operand, scope, &v)) {
            return false;
        }
        return lang_eval_unary(e->u.unary.op, v, out);
    }

    case LANG_EXPR_BINARY: {
        const char *op = e->u.binary.op;
        int64_t     l, r;

        if (!eval_expr(ex, e->u.binary.lhs, scope, &l)) {
            return false;
        }
        /* 逻辑运算短路求值 */
        if (strcmp(op, "&&") == 0) {
            if (l == 0) {
                *out = 0;
                return true;
            }
            if (!eval_expr(ex, e->u.binary.rhs, scope, &r)) {
                return false;
            }
            *out = r != 0 ? 1 : 0;
            return true;
        }
        if (strcmp(op, "||") == 0) {
            if (l != 0) {
                *out = 1;
                return true;
            }
            if (!eval_expr(ex, e->u.binary.rhs, scope, &r)) {
                return false;
            }
            *out = r != 0 ? 1 : 0;
            return true;
        }
        if (!eval_expr(ex, e->u.binary.rhs, scope, &r)) {
            return false;
        }
        return lang_eval_binary(ex->file, e->line, e->col, op, l, r, out);
    }
    }

    return exec_fail(ex, e->line, e->col, "EX022", "unsupported expression");
}

/* ================================================================
 * 展开栈
 * ================================================================ */

static bool push_frame(Exec *ex, const char *name, bool is_expr, int line,
                       int col) {
    if (ex->n_stack >= (size_t)ex->max_depth) {
        SBuf chain;
        sbuf_init(&chain);
        for (size_t i = 0; i < ex->n_stack; i++) {
            if (i) {
                sbuf_puts(&chain, " -> ");
            }
            sbuf_puts(&chain, ex->stack[i].name);
        }
        if (ex->n_stack) {
            sbuf_puts(&chain, " -> ");
        }
        sbuf_puts(&chain, name);
        bool ok = exec_fail(ex, line, col, "EX023",
                            "%s expansion depth exceeds limit %d: %s",
                            is_expr ? "expression" : "macro", ex->max_depth,
                            chain.data ? chain.data : "");
        sbuf_free(&chain);
        return ok;
    }
    if (ex->n_stack == ex->cap_stack) {
        size_t ncap = ex->cap_stack ? ex->cap_stack * 2 : 16;
        ex->stack = (CallFrame *)xrealloc(ex->stack, ncap * sizeof *ex->stack);
        ex->cap_stack = ncap;
    }
    ex->stack[ex->n_stack].name = name;
    ex->stack[ex->n_stack].file = ex->file;
    ex->stack[ex->n_stack].line = line;
    ex->stack[ex->n_stack].col = col;
    ex->stack[ex->n_stack].is_expr = is_expr;
    ex->n_stack++;
    return true;
}

static void pop_frame(Exec *ex) {
    if (ex->n_stack > 0) {
        ex->n_stack--;
    }
}

static void exec_trace(void *user) {
    Exec *ex = (Exec *)user;
    for (size_t i = ex->n_stack; i > 0; i--) {
        const CallFrame *f = &ex->stack[i - 1];
        diag_note_c_at("EX015", f->file, f->line, f->col, "in expansion of %s '%s'",
                     f->is_expr ? "#expr" : "#macro", f->name);
    }
}

/* ================================================================
 * #expr 调用
 * ================================================================ */

static bool eval_special_form(Exec *ex, const LangExpr *e, Scope *scope,
                              int64_t *out) {
    const char *name = e->u.call.name;

    if (strcmp(name, "defined") != 0 && strcmp(name, "is_macro") != 0) {
        return false;
    }
    if (e->u.call.n_args != 1 ||
        e->u.call.args[0]->kind != LANG_EXPR_IDENT) {
        return exec_fail(ex, e->line, e->col, "EX024",
                         "%s() expects one identifier", name);
    }
    const char *arg = e->u.call.args[0]->u.text;
    if (strcmp(name, "defined") == 0) {
        const Binding *b = scope_lookup(scope, arg);
        *out = (b && b->val.kind == LVAL_INT) || find_expr(ex, arg) ? 1 : 0;
    } else {
        *out = find_macro(ex, arg) ? 1 : 0;
    }
    return true;
}

/* 把 #expr 的实参/默认值绑定到参数。默认值在调用点求值。 */
static bool bind_expr_param(Exec *ex, Scope *frame, Scope *caller,
                            const LangParam *p, const LangExpr *arg,
                            int line, int col) {
    LVal     val;
    bool     owns_arg = false;

    memset(&val, 0, sizeof val);
    if (!arg) {
        LangExpr *def_expr = NULL;
        if (p->n_defaults == 0) {
            return exec_fail(ex, line, col, "EX025",
                             "missing argument for parameter '%s'", p->name);
        }
        if (!lang_parse_expr_tokens(ex->file, p->defaults, p->n_defaults,
                                    &def_expr)) {
            return false;
        }
        arg = def_expr;
        owns_arg = true;
    }

    switch (p->cls) {
    case LANG_PARAM_VALUE: {
        int64_t v;
        bool ok = eval_expr(ex, arg, caller, &v);
        if (owns_arg) {
            lang_expr_free((LangExpr *)arg);
        }
        if (!ok) {
            return false;
        }
        val.kind = LVAL_INT;
        val.i = v;
        break;
    }
    case LANG_PARAM_TOKENS:
        val.kind = LVAL_EXPR;
        val.expr = arg;
        val.env = caller;
        val.expr_owned = owns_arg;
        break;
    case LANG_PARAM_IDENT:
        if (arg->kind != LANG_EXPR_IDENT) {
            if (owns_arg) {
                lang_expr_free((LangExpr *)arg);
            }
            return exec_fail(ex, line, col, "EX026",
                             "parameter '%s' expects an identifier", p->name);
        }
        val.kind = LVAL_NAME;
        val.text = arg->u.text;
        val.env = caller;
        if (owns_arg) {
            lang_expr_free((LangExpr *)arg);
        }
        break;
    case LANG_PARAM_STMT:
        if (owns_arg) {
            lang_expr_free((LangExpr *)arg);
        }
        return exec_fail(ex, line, col, "EX027",
                         "parameter '%s' expects a statement, which is not "
                         "valid in an expression",
                         p->name);
    }
    return define_value(ex, frame, p->name, true, val, line, col);
}

static bool eval_call(Exec *ex, const LangExpr *e, Scope *scope, int64_t *out) {
    const char     *name = e->u.call.name;
    const LangParam *params;
    size_t          n_params;
    size_t          n_required = 0;
    size_t          n_fixed;
    bool            variadic = false;
    const LangStmt *def;
    size_t          n_args = e->u.call.n_args;

    if (strcmp(name, "defined") == 0 || strcmp(name, "is_macro") == 0) {
        return eval_special_form(ex, e, scope, out);
    }

    const ExprDef *d = find_expr(ex, name);
    if (!d) {
        return exec_fail(ex, e->line, e->col, "EX028",
                         "undefined function '%s'", name);
    }
    def = d->def;
    params = def->u.expr_def.params;
    n_params = def->u.expr_def.n_params;
    n_fixed = n_params;
    for (size_t i = 0; i < n_params; i++) {
        if (params[i].variadic) {
            variadic = true;
            n_fixed = i;
        } else if (params[i].n_defaults == 0) {
            n_required++;
        }
    }
    if (variadic) {
        if (n_args < n_required) {
            return exec_fail(ex, e->line, e->col, "EX029",
                             "#expr '%s' expects at least %zu argument(s), "
                             "got %zu",
                             name, n_required, n_args);
        }
    } else if (n_args < n_required || n_args > n_fixed) {
        return exec_fail(ex, e->line, e->col, "EX029",
                         "#expr '%s' expects %zu..%zu argument(s), got %zu",
                         name, n_required, n_fixed, n_args);
    }

    if (!push_frame(ex, name, true, e->line, e->col)) {
        return false;
    }

    Scope frame;
    scope_init(&frame, &ex->global);
    bool ok = true;
    for (size_t i = 0; i < n_fixed && ok; i++) {
        const LangExpr *arg = i < n_args ? e->u.call.args[i] : NULL;
        ok = bind_expr_param(ex, &frame, scope, &params[i], arg, e->line,
                             e->col);
    }
    if (ok && variadic) {
        ok = exec_fail(ex, e->line, e->col, "EX030",
                       "variadic parameter '%s' is not supported in #expr",
                       params[n_fixed].name);
    }

    if (ok) {
        ok = eval_expr(ex, def->u.expr_def.value, &frame, out);
    }
    scope_free(&frame);
    pop_frame(ex);
    return ok;
}

/* ================================================================
 * 记号替换
 * ================================================================ */

/* 把记号流按当前作用域重写一遍。changed 非 NULL 时置位「确实发生过
 * 替换」——exec_raw 用它在零改动时直接别名 AST 切片（ADR-0038 D3）。 */
static bool subst_tokens(Exec *ex, Scope *scope, const LangTok *in, size_t n,
                         LangTok **out, size_t *out_n, bool *changed) {
    TokBuf b;

    memset(&b, 0, sizeof b);
    b.pool = ex->pool;
    for (size_t i = 0; i < n; i++) {
        const LangTok *t = &in[i];
        if (t->kind != LANG_TOK_IDENT) {
            tb_push_clone(&b, t, t->line, t->col);
            continue;
        }
        const Binding *bd = scope_lookup(scope, t->text);
        if (!bd) {
            tb_push_clone(&b, t, t->line, t->col);
            continue;
        }
        switch (bd->val.kind) {
        case LVAL_INT: {
            char tmp[32];
            snprintf(tmp, sizeof tmp, "%lld", (long long)bd->val.i);
            tb_push(&b, LANG_TOK_NUMBER, tmp, t->line, t->col);
            if (changed) {
                *changed = true;
            }
            break;
        }
        case LVAL_TOKENS:
            for (size_t j = 0; j < bd->val.n_toks; j++) {
                tb_push_clone(&b, &bd->val.toks[j], t->line, t->col);
            }
            if (changed) {
                *changed = true;
            }
            break;
        case LVAL_NAME:
        case LVAL_LOCAL:
            tb_push(&b, LANG_TOK_IDENT, bd->val.text, t->line, t->col);
            if (changed) {
                *changed = true;
            }
            break;
        case LVAL_STMT:
            tb_free(&b);
            return exec_fail(ex, t->line, t->col, "EX031",
                             "statement parameter '%s' cannot be used inside "
                             "a statement",
                             t->text);
        default:
            tb_free(&b);
            return exec_fail(ex, t->line, t->col, "EX032",
                             "'%s' cannot be substituted as tokens", t->text);
        }
    }
    *out = b.v;
    *out_n = b.n;
    return true;
}

/* ================================================================
 * 宏定义校验
 * ================================================================ */

typedef struct {
    LocalDecl *v;
    size_t     n, cap;
} DeclVec;

static LocalDecl *decl_find(LocalDecl *v, size_t n, const char *name) {
    for (size_t i = 0; i < n; i++) {
        if (strcmp(v[i].name, name) == 0) {
            return &v[i];
        }
    }
    return NULL;
}

static bool is_macro_param(const LangStmt *def, const char *name) {
    for (size_t i = 0; i < def->u.macro_def.n_params; i++) {
        if (strcmp(def->u.macro_def.params[i].name, name) == 0) {
            return true;
        }
    }
    return false;
}

static bool collect_decls(Exec *ex, const LangStmt *def,
                          const LangStmtList *list, DeclVec *dv) {
    for (size_t i = 0; i < list->n; i++) {
        const LangStmt *st = list->v[i];
        switch (st->kind) {
        case LANG_STMT_LOCAL:
            for (size_t j = 0; j < st->u.local.n_names; j++) {
                const char *name = st->u.local.names[j];
                if (is_macro_param(def, name)) {
                    return exec_fail(ex, st->line, st->col, "EX033",
                                     "local '%s' conflicts with a parameter",
                                     name);
                }
                if (decl_find(dv->v, dv->n, name)) {
                    return exec_fail(ex, st->line, st->col, "EX034",
                                     "duplicate local '%s'", name);
                }
                if (dv->n == dv->cap) {
                    size_t ncap = dv->cap ? dv->cap * 2 : 8;
                    dv->v = (LocalDecl *)xrealloc(dv->v,
                                                  ncap * sizeof *dv->v);
                    dv->cap = ncap;
                }
                dv->v[dv->n].name = name;
                dv->v[dv->n].id = (int)dv->n;
                dv->v[dv->n].line = st->line;
                dv->v[dv->n].col = st->col;
                dv->v[dv->n].seen = false;
                dv->n++;
            }
            break;
        case LANG_STMT_IF:
            if (!collect_decls(ex, def, &st->u.if_stmt.then_body, dv) ||
                !collect_decls(ex, def, &st->u.if_stmt.else_body, dv)) {
                return false;
            }
            break;
        case LANG_STMT_WHILE:
            if (!collect_decls(ex, def, &st->u.while_stmt.body, dv)) {
                return false;
            }
            break;
        case LANG_STMT_REPEAT:
            if (!collect_decls(ex, def, &st->u.repeat_stmt.body, dv)) {
                return false;
            }
            break;
        case LANG_STMT_FOR:
            if (!collect_decls(ex, def, &st->u.for_stmt.body, dv)) {
                return false;
            }
            break;
        default:
            /* 嵌套 #macro 在执行时报错，此处不分析其内部 */
            break;
        }
    }
    return true;
}

static bool active_contains(const int *v, size_t n, int id) {
    for (size_t i = 0; i < n; i++) {
        if (v[i] == id) {
            return true;
        }
    }
    return false;
}

static bool check_occurrences(Exec *ex, const LangStmtList *list,
                              LocalDecl *dv, size_t n_dv, bool *seen,
                              int **active, size_t *n_active,
                              size_t *cap_active) {
    size_t base = *n_active;
    bool   ok = true;

    for (size_t i = 0; i < list->n && ok; i++) {
        const LangStmt *st = list->v[i];
        switch (st->kind) {
        case LANG_STMT_LOCAL:
            for (size_t j = 0; j < st->u.local.n_names; j++) {
                LocalDecl *d = decl_find(dv, n_dv, st->u.local.names[j]);
                if (!d) {
                    continue; /* collect_decls 已保证存在 */
                }
                seen[d->id] = true;
                if (*n_active == *cap_active) {
                    size_t ncap = *cap_active ? *cap_active * 2 : 8;
                    *active = (int *)xrealloc(*active, ncap * sizeof **active);
                    *cap_active = ncap;
                }
                (*active)[(*n_active)++] = d->id;
            }
            break;
        case LANG_STMT_IF:
            ok = check_occurrences(ex, &st->u.if_stmt.then_body, dv, n_dv,
                                   seen, active, n_active, cap_active) &&
                 check_occurrences(ex, &st->u.if_stmt.else_body, dv, n_dv,
                                   seen, active, n_active, cap_active);
            break;
        case LANG_STMT_WHILE:
            ok = check_occurrences(ex, &st->u.while_stmt.body, dv, n_dv, seen,
                                   active, n_active, cap_active);
            break;
        case LANG_STMT_REPEAT:
            ok = check_occurrences(ex, &st->u.repeat_stmt.body, dv, n_dv, seen,
                                   active, n_active, cap_active);
            break;
        case LANG_STMT_FOR:
            ok = check_occurrences(ex, &st->u.for_stmt.body, dv, n_dv, seen,
                                   active, n_active, cap_active);
            break;
        case LANG_STMT_RAW:
            for (size_t j = 0; j < st->u.raw.n && ok; j++) {
                const LangTok *t = &st->u.raw.v[j];
                if (t->kind != LANG_TOK_IDENT) {
                    continue;
                }
                LocalDecl *d = decl_find(dv, n_dv, t->text);
                if (!d) {
                    continue;
                }
                if (!seen[d->id]) {
                    ok = exec_fail(ex, t->line, t->col, "EX035",
                                   "local '%s' is used before its declaration",
                                   t->text);
                } else if (!active_contains(*active, *n_active, d->id)) {
                    ok = exec_fail(ex, t->line, t->col, "EX036",
                                   "local '%s' escapes its block", t->text);
                }
            }
            break;
        default:
            break;
        }
    }
    *n_active = base;
    return ok;
}

static void declvec_free(DeclVec *dv) {
    free(dv->v);
    dv->v = NULL;
    dv->n = 0;
    dv->cap = 0;
}

static bool validate_macro(Exec *ex, const LangStmt *def, MacroDef *out) {
    DeclVec dv = {NULL, 0, 0};
    bool    ok;

    ok = collect_decls(ex, def, &def->u.macro_def.body, &dv);
    if (!ok) {
        declvec_free(&dv);
        return false;
    }

    bool *seen = NULL;
    if (dv.n > 0) {
        seen = (bool *)xmalloc(dv.n * sizeof *seen);
        for (size_t i = 0; i < dv.n; i++) {
            seen[i] = false;
        }
    }
    int   *active = NULL;
    size_t n_active = 0, cap_active = 0;
    ok = check_occurrences(ex, &def->u.macro_def.body, dv.v, dv.n, seen,
                           &active, &n_active, &cap_active);
    free(active);
    free(seen);

    if (!ok) {
        declvec_free(&dv);
        return false;
    }
    out->locals = dv.v;
    out->n_locals = dv.n;
    return true;
}

static bool register_macro(Exec *ex, const LangStmt *def) {
    MacroDefNode *n = (MacroDefNode *)xmalloc(sizeof *n);

    n->d.name = def->u.macro_def.name;
    n->d.def = def;
    n->d.locals = NULL;
    n->d.n_locals = 0;
    if (!validate_macro(ex, def, &n->d)) {
        free(n);
        return false;
    }
    n->next = ex->macros;
    ex->macros = n;
    return true;
}

static void register_expr(Exec *ex, const LangStmt *def) {
    ExprDefNode *n = (ExprDefNode *)xmalloc(sizeof *n);

    n->d.name = def->u.expr_def.name;
    n->d.def = def;
    n->next = ex->exprs;
    ex->exprs = n;
}

static const LocalDecl *find_local(const MacroDef *m, const char *name) {
    return decl_find(m->locals, m->n_locals, name);
}

/* ================================================================
 * 宏调用
 * ================================================================ */

static bool macro_call_span(const LangTok *v, size_t n, size_t *close) {
    int depth = 0;

    if (n < 3 || v[0].kind != LANG_TOK_IDENT) {
        return false;
    }
    if (v[1].kind != LANG_TOK_PUNCT || strcmp(v[1].text, "(") != 0) {
        return false;
    }
    for (size_t i = 1; i < n; i++) {
        if (v[i].kind != LANG_TOK_PUNCT) {
            continue;
        }
        if (strcmp(v[i].text, "(") == 0) {
            depth++;
        } else if (strcmp(v[i].text, ")") == 0) {
            depth--;
            if (depth == 0) {
                *close = i;
                return i == n - 1;
            }
            if (depth < 0) {
                return false;
            }
        }
    }
    return false;
}

/* 按顶层逗号切分 [v, v+n)。trailing 表示末尾存在多余逗号。 */
static TokSlice *split_args(const LangTok *v, size_t n, size_t *out_n,
                            bool *trailing) {
    TokSlice *out = NULL;
    size_t    n_out = 0, cap = 0;
    size_t    start = 0;
    int       depth = 0;

    *trailing = false;
    if (n == 0) {
        *out_n = 0;
        return NULL;
    }
    for (size_t i = 0; i <= n; i++) {
        bool at_end = i == n;
        bool at_comma = false;
        if (!at_end) {
            if (v[i].kind == LANG_TOK_PUNCT) {
                if (strcmp(v[i].text, "(") == 0 ||
                    strcmp(v[i].text, "[") == 0 ||
                    strcmp(v[i].text, "{") == 0) {
                    depth++;
                } else if (strcmp(v[i].text, ")") == 0 ||
                           strcmp(v[i].text, "]") == 0 ||
                           strcmp(v[i].text, "}") == 0) {
                    if (depth > 0) {
                        depth--;
                    }
                } else if (depth == 0 && strcmp(v[i].text, ",") == 0) {
                    at_comma = true;
                }
            }
        }
        if (at_end || at_comma) {
            if (n_out == cap) {
                cap = cap ? cap * 2 : 8;
                out = (TokSlice *)xrealloc(out, cap * sizeof *out);
            }
            out[n_out].v = v + start;
            out[n_out].n = i - start;
            n_out++;
            start = i + 1;
            if (at_comma && i == n - 1) {
                *trailing = true;
            }
        }
    }
    *out_n = n_out;
    return out;
}

/* 收集宏调用的实参切片。
 *
 * 一般情况下按顶层逗号切分；但当最后一个形参是 stmt 时，它需要吃掉
 * 剩余全部记号（语句本身可以包含逗号，例如 emit(mov rax, 1)）。 */
static bool collect_macro_args(Exec *ex, const LangParam *params,
                               size_t n_fixed, bool variadic,
                               const LangTok *toks, size_t open, size_t close,
                               TokSlice **out_args, size_t *out_n, int line,
                               int col) {
    size_t         region = close - open - 1;
    const LangTok *v = toks + open + 1;
    bool           last_stmt = !variadic && n_fixed > 0 &&
                     params[n_fixed - 1].cls == LANG_PARAM_STMT;

    *out_args = NULL;
    *out_n = 0;

    if (last_stmt) {
        size_t k = n_fixed - 1;
        size_t boundary = 0;
        bool   found = (k == 0 && region > 0);

        if (k > 0) {
            int    depth = 0;
            size_t seen = 0;
            for (size_t i = 0; i < region; i++) {
                if (v[i].kind != LANG_TOK_PUNCT) {
                    continue;
                }
                if (strcmp(v[i].text, "(") == 0 ||
                    strcmp(v[i].text, "[") == 0 ||
                    strcmp(v[i].text, "{") == 0) {
                    depth++;
                } else if (strcmp(v[i].text, ")") == 0 ||
                           strcmp(v[i].text, "]") == 0 ||
                           strcmp(v[i].text, "}") == 0) {
                    if (depth > 0) {
                        depth--;
                    }
                } else if (depth == 0 && strcmp(v[i].text, ",") == 0) {
                    if (seen == k - 1) {
                        boundary = i;
                        found = true;
                        break;
                    }
                    seen++;
                }
            }
        }
        if (found) {
            TokSlice *prefix = NULL;
            size_t    n_prefix = 0;
            if (k > 0) {
                bool trailing = false;
                prefix = split_args(v, boundary, &n_prefix, &trailing);
                if (trailing || n_prefix != k) {
                    free(prefix);
                    return exec_fail(ex, line, col, "EX037",
                                     "malformed argument list");
                }
            }
            TokSlice *args = (TokSlice *)xmalloc((k + 1) * sizeof *args);
            for (size_t i = 0; i < k; i++) {
                args[i] = prefix[i];
            }
            free(prefix);
            args[k].v = v + (k == 0 ? 0 : boundary + 1);
            args[k].n = region - (k == 0 ? 0 : boundary + 1);
            *out_args = args;
            *out_n = k + 1;
            return true;
        }
    }

    bool      trailing = false;
    TokSlice *args = split_args(v, region, out_n, &trailing);
    if (trailing) {
        free(args);
        return exec_fail(ex, line, col, "EX038", "expected argument after ','");
    }
    *out_args = args;
    return true;
}

static bool bind_macro_arg(Exec *ex, Scope *frame, Scope *caller,
                           const LangParam *p, const LangTok *v, size_t n,
                           bool has_arg, int line, int col) {
    if (!has_arg) {
        if (p->n_defaults == 0) {
            return exec_fail(ex, line, col, "EX025",
                             "missing argument for parameter '%s'", p->name);
        }
        v = p->defaults;
        n = p->n_defaults;
    }

    switch (p->cls) {
    case LANG_PARAM_TOKENS: {
        LangTok *sub = NULL;
        size_t   sn = 0;
        LVal     val;

        if (!subst_tokens(ex, caller, v, n, &sub, &sn, NULL)) {
            return false;
        }
        memset(&val, 0, sizeof val);
        val.kind = LVAL_TOKENS;
        val.toks = sub;
        val.n_toks = sn;
        val.toks_owned = true;
        return define_value(ex, frame, p->name, true, val, line, col);
    }

    case LANG_PARAM_IDENT: {
        LangTok *sub = NULL;
        size_t   sn = 0;
        LVal     val;

        if (!subst_tokens(ex, caller, v, n, &sub, &sn, NULL)) {
            return false;
        }
        if (sn != 1 || sub[0].kind != LANG_TOK_IDENT) {
            lang_toklist_free(sub, sn);
            return exec_fail(ex, line, col, "EX026",
                             "parameter '%s' expects an identifier", p->name);
        }
        memset(&val, 0, sizeof val);
        val.kind = LVAL_NAME;
        val.text = sub[0].text;
        val.env = caller;
        lang_toklist_free(sub, sn);
        return define_value(ex, frame, p->name, true, val, line, col);
    }

    case LANG_PARAM_VALUE: {
        LangTok  *sub = NULL;
        size_t    sn = 0;
        LangExpr *e = NULL;
        int64_t   iv = 0;
        LVal      val;

        if (!subst_tokens(ex, caller, v, n, &sub, &sn, NULL)) {
            return false;
        }
        if (!lang_parse_expr_tokens(ex->file, sub, sn, &e)) {
            lang_toklist_free(sub, sn);
            return false;
        }
        bool ok = eval_expr(ex, e, caller, &iv);
        lang_expr_free(e);
        lang_toklist_free(sub, sn);
        if (!ok) {
            return false;
        }
        memset(&val, 0, sizeof val);
        val.kind = LVAL_INT;
        val.i = iv;
        return define_value(ex, frame, p->name, true, val, line, col);
    }

    case LANG_PARAM_STMT: {
        /* 允许把外层 stmt 参数原样转发，避免无意义的重新解析 */
        if (has_arg && n == 1 && v[0].kind == LANG_TOK_IDENT) {
            const Binding *b = scope_lookup(caller, v[0].text);
            if (b && b->val.kind == LVAL_STMT) {
                LVal val;
                memset(&val, 0, sizeof val);
                val.kind = LVAL_STMT;
                val.stmt = b->val.stmt;
                val.stmt_owned = false;
                return define_value(ex, frame, p->name, true, val, line, col);
            }
        }
        LangTok  *sub = NULL;
        size_t    sn = 0;
        LangStmt *st = NULL;
        LVal      val;

        if (!subst_tokens(ex, caller, v, n, &sub, &sn, NULL)) {
            return false;
        }
        if (!lang_parse_stmt_tokens(ex->file, sub, sn, &st)) {
            lang_toklist_free(sub, sn);
            return false;
        }
        lang_toklist_free(sub, sn);
        memset(&val, 0, sizeof val);
        val.kind = LVAL_STMT;
        val.stmt = st;
        val.stmt_owned = true;
        return define_value(ex, frame, p->name, true, val, line, col);
    }
    }

    return exec_fail(ex, line, col, "EX022", "unsupported parameter class");
}

static bool bind_variadic(Exec *ex, Scope *frame, Scope *caller,
                          const LangParam *p, const TokSlice *args,
                          size_t n_args, size_t first, int line, int col) {
    TokBuf b;
    LVal   val;

    memset(&b, 0, sizeof b);
    b.pool = ex->pool;
    for (size_t i = first; i < n_args; i++) {
        if (i > first) {
            tb_push(&b, LANG_TOK_PUNCT, ",", line, col);
        }
        LangTok *sub = NULL;
        size_t   sn = 0;
        if (!subst_tokens(ex, caller, args[i].v, args[i].n, &sub, &sn,
                              NULL)) {
            tb_free(&b);
            return false;
        }
        for (size_t j = 0; j < sn; j++) {
            tb_push_clone(&b, &sub[j], sub[j].line, sub[j].col);
        }
        lang_toklist_free(sub, sn);
    }
    memset(&val, 0, sizeof val);
    val.kind = LVAL_TOKENS;
    val.toks = b.v;
    val.n_toks = b.n;
    val.toks_owned = true;
    return define_value(ex, frame, p->name, true, val, line, col);
}

static bool macro_arity(Exec *ex, const MacroDef *m,
                        const LangParam *params, size_t n_params, size_t n_args,
                        int line, int col, size_t *n_fixed) {
    size_t n_required = 0;
    bool   variadic = false;

    *n_fixed = n_params;
    for (size_t i = 0; i < n_params; i++) {
        if (params[i].variadic) {
            variadic = true;
            *n_fixed = i;
        } else if (params[i].n_defaults == 0) {
            n_required++;
        }
    }
    if (variadic) {
        if (n_args < n_required) {
            return exec_fail(ex, line, col, "EX039",
                             "macro '%s' expects at least %zu argument(s), "
                             "got %zu",
                             m->name, n_required, n_args);
        }
    } else if (n_args < n_required || n_args > *n_fixed) {
        return exec_fail(ex, line, col, "EX039",
                         "macro '%s' expects %zu..%zu argument(s), got %zu",
                         m->name, n_required, *n_fixed, n_args);
    }
    return true;
}

static bool call_macro(Exec *ex, const MacroDef *m, Scope *caller,
                       const LangTok *toks, size_t open, size_t close,
                       int line, int col) {
    const LangStmt  *def = m->def;
    const LangParam *params = def->u.macro_def.params;
    size_t           n_params = def->u.macro_def.n_params;
    size_t           n_fixed = 0;
    size_t           n_args = 0;
    TokSlice        *args = NULL;
    /* 变参存在时，最后一个形参不参与 stmt 的“吃掉剩余记号”规则 */
    bool has_variadic = n_params > 0 && params[n_params - 1].variadic;

    if (!collect_macro_args(ex, params,
                            has_variadic ? n_params - 1 : n_params,
                            has_variadic, toks, open, close, &args, &n_args,
                            line, col)) {
        return false;
    }
    if (!macro_arity(ex, m, params, n_params, n_args, line, col, &n_fixed)) {
        free(args);
        return false;
    }
    if (!push_frame(ex, m->name, false, line, col)) {
        free(args);
        return false;
    }

    Scope frame;
    scope_init(&frame, &ex->global);
    bool ok = true;
    for (size_t i = 0; i < n_fixed && ok; i++) {
        ok = bind_macro_arg(ex, &frame, caller, &params[i],
                            i < n_args ? args[i].v : NULL,
                            i < n_args ? args[i].n : 0, i < n_args, line, col);
    }
    if (ok && n_params > n_fixed) {
        ok = bind_variadic(ex, &frame, caller, &params[n_fixed], args, n_args,
                           n_fixed, line, col);
    }
    free(args);
    if (!ok) {
        scope_free(&frame);
        pop_frame(ex);
        return false;
    }

    MacroCtx ctx;
    ctx.def = m;
    ctx.prev = ex->mctx;
    ctx.fresh = NULL;
    if (m->n_locals > 0) {
        ctx.fresh = (const char **)xmalloc(m->n_locals * sizeof *ctx.fresh);
        for (size_t i = 0; i < m->n_locals; i++) {
            SBuf b;
            sbuf_init(&b);
            sbuf_printf(&b, "..@%lu.%s", ex->serial, m->locals[i].name);
            /* 新鲜名唯一，但仍从池里取：省掉逐串 malloc 头与随后的 free */
            ctx.fresh[i] = lang_pool_intern(ex->pool, b.data ? b.data : "",
                                            b.len);
            sbuf_free(&b);
        }
    }
    ex->serial++;
    ex->mctx = &ctx;

    int  saved_loop = ex->loop_depth;
    Ctrl ctrl = CTRL_NORMAL;
    ex->loop_depth = 0;
    ok = exec_block(ex, &def->u.macro_def.body, &frame, &ctrl);
    ex->loop_depth = saved_loop;
    ex->mctx = ctx.prev;

    free(ctx.fresh); /* 名字借用池 */
    scope_free(&frame);
    pop_frame(ex);
    (void)ctrl; /* #return 到此为止；#break/#continue 无法越出宏体 */
    return ok;
}

/* ================================================================
 * 语句执行
 * ================================================================ */

static bool exec_local(Exec *ex, const LangStmt *s, Scope *scope) {
    if (!ex->mctx) {
        return exec_fail(ex, s->line, s->col, "EX040",
                         "#local is only allowed inside #macro");
    }
    for (size_t i = 0; i < s->u.local.n_names; i++) {
        const char    *name = s->u.local.names[i];
        const LocalDecl *d = find_local(ex->mctx->def, name);
        if (!d) {
            return exec_fail(ex, s->line, s->col, "EX041",
                             "unknown local '%s'", name);
        }
        LVal val;
        memset(&val, 0, sizeof val);
        val.kind = LVAL_LOCAL;
        val.text = ex->mctx->fresh[d->id];
        if (!define_value(ex, scope, name, true, val, s->line, s->col)) {
            return false;
        }
    }
    return true;
}

/* ---------------- 源位置标记（ADR-0063 D4） ----------------
 * preproc 的 --line-markers 产物是 `%line <行> "<文件>" ["<宏名>"]`。
 * lang 侧把它当**位置指令**消费：不产生语句、不进 IR、不进清单统计
 * （否则 `stmts` 会多算一条）。手写同样接受——`%` 不是合法标识符字符，
 * 与既有语句不冲突。 */

/* 链深上限：与 preproc 的 MARK_CHAIN_MAX 一致。标记里已经被截断过，这里是
 * 防御性的第二次截断（手写标记可能超长）。 */
#define SRC_CHAIN_MAX 8
#define SRC_CHAIN_DOTS " <- ..."

static bool is_src_marker(const LangStmt *s) {
    const LangTok *v = s->u.raw.v;
    return s->u.raw.n >= 2 && v[0].kind == LANG_TOK_PUNCT &&
           strcmp(v[0].text, "%") == 0 && v[1].kind == LANG_TOK_IDENT &&
           strcasecmp(v[1].text, "line") == 0;
}

/* 标记里的字符串：剥外层引号后驻留。preproc 写的是原样路径、不做转义，
 * 这里也不解转义——两边保持对称，写进去什么就读回什么。 */
static const char *marker_text(Exec *ex, const LangTok *t) {
    const char *s = t->text;
    size_t      n = strlen(s);
    if (n >= 2 && s[0] == '"' && s[n - 1] == '"') {
        return lang_pool_intern(ex->pool, s + 1, n - 2);
    }
    return lang_pool_intern(ex->pool, s, n);
}

/* 校验并登记一条位置标记；任何形态不对都报 AS240（一类一文案）。 */
static bool exec_src_marker(Exec *ex, const LangStmt *s) {
    const LangTok *v = s->u.raw.v;
    const size_t   n = s->u.raw.n;

    if (n < 4) {
        return exec_fail(ex, s->line, s->col, "AS240",
                         "malformed source marker: expected "
                         "%%line <line> \"<file>\" [\"<macro>\"...]");
    }
    const char *num = v[2].text;
    long        line = 0;
    for (const char *p = num; *p; p++) {
        if (*p < '0' || *p > '9') {
            return exec_fail(ex, v[2].line, v[2].col, "AS240",
                             "malformed source marker: line number must be "
                             "decimal, got '%s'",
                             num);
        }
        line = line * 10 + (*p - '0');
        if (line > INT_MAX) {
            return exec_fail(ex, v[2].line, v[2].col, "AS240",
                             "malformed source marker: line number out of "
                             "range, got '%s'",
                             num);
        }
    }
    if (line <= 0) {
        return exec_fail(ex, v[2].line, v[2].col, "AS240",
                         "malformed source marker: line numbers start at 1, "
                         "got '%s'",
                         num);
    }
    if (v[3].kind != LANG_TOK_STRING) {
        return exec_fail(ex, v[3].line, v[3].col, "AS240",
                         "malformed source marker: file name must be a quoted "
                         "string, got '%s'",
                         v[3].text);
    }
    /* 尾随字段：任意多个引号串，每个要么是宏名、要么是 `@<轮次>`（ADR-0064
     * D1/D4）。拼成一条**显示串**存进标记表——清单只负责印出来，不需要
     * 保留结构化链条。`in_macro` 单独记：顶层 `%rep` 的链里只有 `@n`，
     * 它的列号在源里有意义，不能像宏体那样丢掉（D4）。 */
    SBuf   chain;
    bool   in_macro = false;
    size_t shown = 0;
    sbuf_init(&chain);
    for (size_t i = 4; i < n; i++) {
        if (v[i].kind != LANG_TOK_STRING) {
            sbuf_free(&chain);
            return exec_fail(ex, v[i].line, v[i].col, "AS240",
                             "malformed source marker: macro name must be a "
                             "quoted string, got '%s'",
                             v[i].text);
        }
        const char *raw = marker_text(ex, &v[i]);
        const bool  rep = raw[0] == '@';
        if (rep) {
            const char *p = raw + 1;
            if (!*p) {
                sbuf_free(&chain);
                return exec_fail(ex, v[i].line, v[i].col, "AS240",
                                 "malformed source marker: %%rep iteration "
                                 "must be \"@<n>\" with n >= 1, got '%s'",
                                 raw);
            }
            for (; *p; p++) {
                if (*p < '0' || *p > '9') {
                    sbuf_free(&chain);
                    return exec_fail(ex, v[i].line, v[i].col, "AS240",
                                     "malformed source marker: %%rep iteration "
                                     "must be \"@<n>\" with n >= 1, got '%s'",
                                     raw);
                }
            }
            if (raw[1] == '0' && raw[2] == '\0') {
                sbuf_free(&chain);
                return exec_fail(ex, v[i].line, v[i].col, "AS240",
                                 "malformed source marker: %%rep iteration "
                                 "starts at 1, got '%s'",
                                 raw);
            }
        } else {
            in_macro = true;
        }
        if (shown == SRC_CHAIN_MAX) {
            sbuf_puts(&chain, SRC_CHAIN_DOTS);
            break;
        }
        if (shown++) {
            sbuf_puts(&chain, " <- ");
        }
        sbuf_printf(&chain, rep ? "@%s" : "%%%s", raw + (rep ? 1 : 0));
    }
    const char *chain_text =
        chain.len ? lang_pool_intern(ex->pool, chain.data, chain.len) : NULL;
    sbuf_free(&chain);
    lang_srcmap_push(&ex->ir->srcmap, s->line, (int)line,
                     marker_text(ex, &v[3]), chain_text, in_macro);
    return true;
}

static bool exec_raw(Exec *ex, const LangStmt *s, Scope *scope, Ctrl *ctrl) {
    const LangTok *v = s->u.raw.v;
    size_t         n = s->u.raw.n;
    size_t         close = 0;

    if (is_src_marker(s)) {
        return exec_src_marker(ex, s);
    }

    /* stmt 参数作为整条语句替换 */
    if (n == 1 && v[0].kind == LANG_TOK_IDENT) {
        const Binding *b = scope_lookup(scope, v[0].text);
        if (b && b->val.kind == LVAL_STMT) {
            return exec_stmt(ex, b->val.stmt, scope, ctrl);
        }
    }

    /* 宏调用：NAME(...)，且右括号位于语句末尾；被同名绑定遮蔽时不展开 */
    if (macro_call_span(v, n, &close) &&
        scope_lookup(scope, v[0].text) == NULL) {
        const MacroDef *m = find_macro(ex, v[0].text);
        if (m) {
            return call_macro(ex, m, scope, v, 1, close, s->line, s->col);
        }
    }

    LangTok *out = NULL;
    size_t   on = 0;
    bool     changed = false;
    if (!subst_tokens(ex, scope, v, n, &out, &on, &changed)) {
        return false;
    }
    if (!changed && on == n && !s->u.raw.owned) {
        /* 一个标识符都没被替换：结果与输入逐记号相同，直接别名 AST 切片，
         * 不再为这条语句持有一份副本（ADR-0038 D3）。
         *
         * 只对**模块解析出的**语句成立：语句实参（宏的 `stmt` 参数）的数组
         * 归 LangStmt 自己，宏帧结束就释放，IR 不能借用。 */
        free(out);
        lang_ir_push_slice(ex->ir, v, n, s->line, s->col);
        return true;
    }
    lang_ir_push(ex->ir, out, on, s->line, s->col);
    return true;
}

static bool exec_while(Exec *ex, const LangStmt *s, Scope *scope,
                       Ctrl *ctrl) {
    size_t count = 0;

    ex->loop_depth++;
    for (;;) {
        int64_t cond;
        if (!eval_expr(ex, s->u.while_stmt.cond, scope, &cond)) {
            ex->loop_depth--;
            return false;
        }
        if (!cond) {
            break;
        }
        if (count >= (size_t)ex->max_rep) {
            ex->loop_depth--;
            return exec_fail(ex, s->line, s->col, "EX042",
                             "loop iteration count exceeds limit %d",
                             ex->max_rep);
        }
        count++;
        Ctrl c;
        if (!exec_block(ex, &s->u.while_stmt.body, scope, &c)) {
            ex->loop_depth--;
            return false;
        }
        if (c == CTRL_BREAK) {
            break;
        }
        if (c == CTRL_RETURN) {
            *ctrl = CTRL_RETURN;
            break;
        }
    }
    ex->loop_depth--;
    return true;
}

static bool exec_repeat(Exec *ex, const LangStmt *s, Scope *scope,
                        Ctrl *ctrl) {
    int64_t n;

    if (!eval_expr(ex, s->u.repeat_stmt.count, scope, &n)) {
        return false;
    }
    if (n < 0) {
        return exec_fail(ex, s->line, s->col, "EX043",
                         "repeat count must be non-negative (got %lld)",
                         (long long)n);
    }
    if (n > (int64_t)ex->max_rep) {
        return exec_fail(ex, s->line, s->col, "EX042",
                         "repeat count %lld exceeds limit %d", (long long)n,
                         ex->max_rep);
    }

    ex->loop_depth++;
    for (int64_t i = 0; i < n; i++) {
        Ctrl c;
        if (!exec_block(ex, &s->u.repeat_stmt.body, scope, &c)) {
            ex->loop_depth--;
            return false;
        }
        if (c == CTRL_BREAK) {
            break;
        }
        if (c == CTRL_RETURN) {
            *ctrl = CTRL_RETURN;
            break;
        }
    }
    ex->loop_depth--;
    return true;
}

static bool exec_for_iter(Exec *ex, const LangStmt *s, Scope *scope, LVal val,
                          Ctrl *ctrl) {
    Scope iter;
    scope_init(&iter, scope);
    bool ok = define_value(ex, &iter, s->u.for_stmt.var, true, val, s->line,
                           s->col);
    if (ok) {
        ok = exec_block(ex, &s->u.for_stmt.body, &iter, ctrl);
    }
    scope_free(&iter);
    return ok;
}

static bool exec_for(Exec *ex, const LangStmt *s, Scope *scope, Ctrl *ctrl) {
    const LangSeq *seq = &s->u.for_stmt.seq;
    size_t         count = 0;

    ex->loop_depth++;
    if (seq->kind == LANG_SEQ_LIST) {
        for (size_t i = 0; i < seq->n_elems; i++) {
            if (count >= (size_t)ex->max_rep) {
                ex->loop_depth--;
                return exec_fail(ex, s->line, s->col, "EX042",
                                 "loop iteration count exceeds limit %d",
                                 ex->max_rep);
            }
            count++;
            LVal val;
            memset(&val, 0, sizeof val);
            val.kind = LVAL_TOKENS;
            val.toks = seq->elems[i].v;
            val.n_toks = seq->elems[i].n;
            Ctrl c;
            if (!exec_for_iter(ex, s, scope, val, &c)) {
                ex->loop_depth--;
                return false;
            }
            if (c == CTRL_BREAK) {
                break;
            }
            if (c == CTRL_RETURN) {
                *ctrl = CTRL_RETURN;
                break;
            }
        }
    } else if (seq->kind == LANG_SEQ_RANGE) {
        int64_t start, stop, step = 1;
        if (!eval_expr(ex, seq->start, scope, &start) ||
            !eval_expr(ex, seq->stop, scope, &stop)) {
            ex->loop_depth--;
            return false;
        }
        if (seq->step && !eval_expr(ex, seq->step, scope, &step)) {
            ex->loop_depth--;
            return false;
        }
        if (step == 0) {
            ex->loop_depth--;
            return exec_fail(ex, s->line, s->col, "EX044",
                             "for step must not be zero");
        }
        int64_t v = start;
        for (;;) {
            if (step > 0 ? v >= stop : v <= stop) {
                break;
            }
            if (count >= (size_t)ex->max_rep) {
                ex->loop_depth--;
                return exec_fail(ex, s->line, s->col, "EX042",
                                 "loop iteration count exceeds limit %d",
                                 ex->max_rep);
            }
            count++;
            LVal val;
            memset(&val, 0, sizeof val);
            val.kind = LVAL_INT;
            val.i = v;
            Ctrl c;
            if (!exec_for_iter(ex, s, scope, val, &c)) {
                ex->loop_depth--;
                return false;
            }
            if (c == CTRL_BREAK) {
                break;
            }
            if (c == CTRL_RETURN) {
                *ctrl = CTRL_RETURN;
                break;
            }
            if (step > 0) {
                if (v > INT64_MAX - step) {
                    break;
                }
            } else if (v < INT64_MIN - step) {
                break;
            }
            v += step;
        }
    } else { /* LANG_SEQ_SOURCE */
        const LangExpr *src = seq->source;
        if (!src || src->kind != LANG_EXPR_IDENT) {
            ex->loop_depth--;
            return exec_fail(ex, s->line, s->col, "EX045",
                             "for sequence must be a token list or a range");
        }
        const Binding *b = scope_lookup(scope, src->u.text);
        if (!b || b->val.kind != LVAL_TOKENS) {
            ex->loop_depth--;
            return exec_fail(ex, s->line, s->col, "EX045",
                             "for sequence '%s' is not a token list",
                             src->u.text);
        }
        bool     trailing = false;
        size_t   n_elems = 0;
        TokSlice *elems = split_args(b->val.toks, b->val.n_toks, &n_elems,
                                     &trailing);
        (void)trailing;
        for (size_t i = 0; i < n_elems; i++) {
            if (count >= (size_t)ex->max_rep) {
                free(elems);
                ex->loop_depth--;
                return exec_fail(ex, s->line, s->col, "EX042",
                                 "loop iteration count exceeds limit %d",
                                 ex->max_rep);
            }
            count++;
            LVal val;
            memset(&val, 0, sizeof val);
            val.kind = LVAL_TOKENS;
            val.toks = elems[i].v;
            val.n_toks = elems[i].n;
            Ctrl c;
            if (!exec_for_iter(ex, s, scope, val, &c)) {
                free(elems);
                ex->loop_depth--;
                return false;
            }
            if (c == CTRL_BREAK) {
                break;
            }
            if (c == CTRL_RETURN) {
                *ctrl = CTRL_RETURN;
                break;
            }
        }
        free(elems);
    }
    ex->loop_depth--;
    return true;
}

static bool exec_stmt(Exec *ex, const LangStmt *s, Scope *scope, Ctrl *ctrl) {
    *ctrl = CTRL_NORMAL;

    switch (s->kind) {
    case LANG_STMT_CONST:
    case LANG_STMT_VAR: {
        int64_t v;
        LVal    val;

        if (!eval_expr(ex, s->u.binding.value, scope, &v)) {
            return false;
        }
        memset(&val, 0, sizeof val);
        val.kind = LVAL_INT;
        val.i = v;
        if (!scope_define(scope, s->u.binding.name,
                          s->kind == LANG_STMT_CONST, val)) {
            return exec_fail(ex, s->line, s->col, "EX016", "redefinition of '%s'",
                             s->u.binding.name);
        }
        return true;
    }

    case LANG_STMT_ASSIGN: {
        Binding *b = scope_find(scope, s->u.binding.name);
        if (!b) {
            return exec_fail(ex, s->line, s->col, "EX046",
                             "assignment to undefined name '%s'",
                             s->u.binding.name);
        }
        if (b->is_const) {
            return exec_fail(ex, s->line, s->col, "EX047", "cannot assign to '%s'",
                             s->u.binding.name);
        }
        if (b->val.kind != LVAL_INT) {
            return exec_fail(ex, s->line, s->col, "EX047", "cannot assign to '%s'",
                             s->u.binding.name);
        }
        int64_t v;
        if (!eval_expr(ex, s->u.binding.value, scope, &v)) {
            return false;
        }
        b->val.i = v;
        return true;
    }

    case LANG_STMT_EXPR_DEF:
        register_expr(ex, s);
        return true;

    case LANG_STMT_MACRO_DEF:
        if (ex->mctx) {
            return exec_fail(ex, s->line, s->col, "EX048",
                             "nested #macro definition is not allowed");
        }
        return register_macro(ex, s);

    case LANG_STMT_LOCAL:
        return exec_local(ex, s, scope);

    case LANG_STMT_IF: {
        int64_t cond;
        if (!eval_expr(ex, s->u.if_stmt.cond, scope, &cond)) {
            return false;
        }
        if (cond) {
            return exec_block(ex, &s->u.if_stmt.then_body, scope, ctrl);
        }
        return exec_block(ex, &s->u.if_stmt.else_body, scope, ctrl);
    }

    case LANG_STMT_WHILE:
        return exec_while(ex, s, scope, ctrl);

    case LANG_STMT_REPEAT:
        return exec_repeat(ex, s, scope, ctrl);

    case LANG_STMT_FOR:
        return exec_for(ex, s, scope, ctrl);

    case LANG_STMT_BREAK:
        if (ex->loop_depth == 0) {
            return exec_fail(ex, s->line, s->col, "EX049", "#break outside loop");
        }
        *ctrl = CTRL_BREAK;
        return true;

    case LANG_STMT_CONTINUE:
        if (ex->loop_depth == 0) {
            return exec_fail(ex, s->line, s->col, "EX050",
                             "#continue outside loop");
        }
        *ctrl = CTRL_CONTINUE;
        return true;

    case LANG_STMT_RETURN:
        if (!ex->mctx) {
            return exec_fail(ex, s->line, s->col, "EX051",
                             "#return outside #macro");
        }
        *ctrl = CTRL_RETURN;
        return true;

    case LANG_STMT_RAW:
        return exec_raw(ex, s, scope, ctrl);
    }

    return exec_fail(ex, s->line, s->col, "EX022", "unsupported statement");
}

static bool exec_list(Exec *ex, const LangStmtList *list, Scope *scope,
                      Ctrl *ctrl) {
    *ctrl = CTRL_NORMAL;
    for (size_t i = 0; i < list->n; i++) {
        Ctrl c;
        if (!exec_stmt(ex, list->v[i], scope, &c)) {
            /* 恢复（ADR-0039 D4）：跳过这条语句继续。可行前提是失败路径
             * 都已 scope_free/pop_frame 解退（call_macro 逐路径检查）。 */
            if (diag_over_limit()) {
                return false;
            }
            continue;
        }
        if (c != CTRL_NORMAL) {
            *ctrl = c;
            return true;
        }
    }
    return true;
}

static bool exec_block(Exec *ex, const LangStmtList *list, Scope *parent,
                       Ctrl *ctrl) {
    Scope scope;
    scope_init(&scope, parent);
    bool ok = exec_list(ex, list, &scope, ctrl);
    scope_free(&scope);
    return ok;
}

/* ================================================================
 * 入口与清理
 * ================================================================ */

static void free_defs(Exec *ex) {
    MacroDefNode *m = ex->macros;
    while (m) {
        MacroDefNode *next = m->next;
        free(m->d.locals); /* 名字全部借用池 */
        free(m);
        m = next;
    }
    ex->macros = NULL;

    ExprDefNode *e = ex->exprs;
    while (e) {
        ExprDefNode *next = e->next;
        free(e); /* 名字借用池 */
        e = next;
    }
    ex->exprs = NULL;
}

bool lang_exec(const char *file, const LangModule *mod,
               const TatumOptions *opt, LangPool *pool, LangIr *out) {
    Exec ex;
    LangStmtList top;

    memset(&ex, 0, sizeof ex);
    ex.file = file ? file : "<input>";
    ex.opt = opt;
    ex.pool = pool;
    ex.ir = out;
    ex.max_depth = (opt && opt->max_depth > 0) ? opt->max_depth
                                               : TATUM_DEFAULT_MAX_DEPTH;
    ex.max_rep = (opt && opt->max_rep > 0) ? opt->max_rep
                                           : TATUM_DEFAULT_MAX_REP;
    ex.serial = 1;
    scope_init(&ex.global, NULL);

    top.v = mod->v;
    top.n = mod->n;

    diag_set_trace(exec_trace, &ex);
    Ctrl ctrl = CTRL_NORMAL;
    int  before = diag_error_count();
    bool ok = exec_list(&ex, &top, &ex.global, &ctrl);
    diag_set_trace(NULL, NULL);

    scope_free(&ex.global);
    free_defs(&ex);
    free(ex.stack);
    /* 恢复后 IR 缺语句、结构不再可信，有错即失败，不交给汇编（D1）。 */
    return ok && diag_error_count() == before;
}
