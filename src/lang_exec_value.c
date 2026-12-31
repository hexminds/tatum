/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "lang_exec_internal.h"

#include "alloc.h"

/* lang_exec_value.c: 值生命周期、作用域哈希、记号缓冲与定义查找。 */

void *exec_xmalloc(size_t n) { return tatum_xmalloc(n); }

void *exec_xrealloc(void *p, size_t n) { return tatum_xrealloc(p, n); }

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
    case LVAL_STR:   /* str 借用池，不释放 */
    case LVAL_IMPORT:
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
    size_t mask = s->nbuckets - 1;
    size_t j = (size_t)(h & (uint64_t)mask);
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
        uint64_t h = scope_hash(s->v[i].name);
        ScopeSlot *p = scope_tab_probe(s, s->v[i].name, h);
        p->name = s->v[i].name;
        p->slot = (uint32_t)i;
        p->hash = h;
    }
}

static void scope_tab_put(Scope *s, size_t idx) {
    uint64_t h = scope_hash(s->v[idx].name);
    ScopeSlot *p = scope_tab_probe(s, s->v[idx].name, h);
    p->name = s->v[idx].name;
    p->slot = (uint32_t)idx;
    p->hash = h;
    if (s->n * 10 > s->nbuckets * 7) { /* 装载因子 0.7 */
        scope_tab_grow(s, s->nbuckets * 2);
    }
}

void scope_init(Scope *s, Scope *parent) {
    s->parent = parent;
    s->v = NULL;
    s->n = 0;
    s->cap = 0;
    s->tab = NULL;
    s->nbuckets = 0;
}

void scope_free(Scope *s) {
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

const Binding *scope_lookup(const Scope *s, const char *name) {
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

Binding *scope_find(Scope *s, const char *name) {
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

/* 仅在本作用域内查找（不沿 parent 链），供别名冲突检测等使用。 */
Binding *scope_find_local(Scope *s, const char *name) {
    if (scope_has_local(s, name)) {
        if (s->tab) {
            const ScopeSlot *p = scope_tab_find(s, name);
            return p ? &s->v[p->slot] : NULL;
        }
        for (size_t i = 0; i < s->n; i++) {
            if (strcmp(s->v[i].name, name) == 0) {
                return &s->v[i];
            }
        }
        return NULL;
    }
    return NULL;
}

const Binding *scope_find_local_const(const Scope *s, const char *name) {
    if (s->tab) {
        const ScopeSlot *p = scope_tab_find(s, name);
        return p ? &s->v[p->slot] : NULL;
    }
    for (size_t i = 0; i < s->n; i++) {
        if (strcmp(s->v[i].name, name) == 0) {
            return &s->v[i];
        }
    }
    return NULL;
}

ImportMod *scope_lookup_alias(Scope *scope, const char *name) {
    const Binding *b = scope_lookup(scope, name);
    if (b && b->val.kind == LVAL_IMPORT) {
        return b->val.import;
    }
    return NULL;
}

bool scope_define(Scope *s, const char *name, bool is_const, LVal val) {
    if (scope_has_local(s, name)) {
        return false;
    }
    if (s->n == s->cap) {
        size_t ncap = s->cap ? s->cap * 2 : 8;
        s->v = (Binding *)exec_xrealloc(s->v, ncap * sizeof *s->v);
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

bool define_value(Exec *ex, Scope *scope, const char *name, bool is_const, LVal val, int line,
                  int col) {
    if (!scope_define(scope, name, is_const, val)) {
        lval_free(&val);
        return exec_fail(ex, line, col, "EX016", "redefinition of '%s'", name);
    }
    return true;
}

/* ================================================================
 * 记号缓冲区
 * ================================================================ */

void tb_push(TokBuf *b, LangTokKind kind, const char *text, int line, int col) {
    if (b->n == b->cap) {
        size_t ncap = b->cap ? b->cap * 2 : 8;
        b->v = (LangTok *)exec_xrealloc(b->v, ncap * sizeof *b->v);
        b->cap = ncap;
    }
    b->v[b->n].kind = kind;
    b->v[b->n].text = lang_pool_intern(b->pool, text, strlen(text));
    b->v[b->n].line = line;
    b->v[b->n].col = col;
    b->n++;
}

void tb_push_clone(TokBuf *b, const LangTok *t, int line, int col) {
    tb_push(b, t->kind, t->text, line, col);
}

void tb_free(TokBuf *b) {
    lang_toklist_free(b->v, b->n);
    b->v = NULL;
    b->n = 0;
    b->cap = 0;
}

/* ================================================================
 * 定义查找
 * ================================================================ */

const MacroDef *module_find_macro(const ImportMod *m, const char *name) {
    for (const MacroDefNode *n = m ? m->macros : NULL; n; n = n->next) {
        if (strcmp(n->d.name, name) == 0) {
            return &n->d;
        }
    }
    return NULL;
}

const ExprDef *module_find_expr(const ImportMod *m, const char *name) {
    for (const ExprDefNode *n = m ? m->exprs : NULL; n; n = n->next) {
        if (strcmp(n->d.name, name) == 0) {
            return &n->d;
        }
    }
    return NULL;
}

const Binding *module_find_const(const ImportMod *m, const char *name) {
    if (!m) {
        return NULL;
    }
    const Binding *b = scope_find_local_const(&m->scope, name);
    /* ADR-0278 D1：导出的常量也可以是浮点值。 */
    if (b && b->is_const && (b->val.kind == LVAL_INT || b->val.kind == LVAL_FLOAT)) {
        return b;
    }
    return NULL;
}

const MacroDef *find_macro(const Exec *ex, const char *name) {
    for (const MacroDefNode *n = ex->cur_mod ? ex->cur_mod->macros : ex->macros; n; n = n->next) {
        if (strcmp(n->d.name, name) == 0) {
            return &n->d;
        }
    }
    return NULL;
}

const ExprDef *find_expr(const Exec *ex, const char *name) {
    for (const ExprDefNode *n = ex->cur_mod ? ex->cur_mod->exprs : ex->exprs; n; n = n->next) {
        if (strcmp(n->d.name, name) == 0) {
            return &n->d;
        }
    }
    return NULL;
}

/* ================================================================
 * 表达式求值（运算语义见 lang_eval.c，与汇编器共享）
 * ================================================================ */

bool binding_as_value(Exec *ex, const Binding *b, int line, int col, LVal *out) {
    switch (b->val.kind) {
    case LVAL_INT:
        *out = b->val;
        return true;
    case LVAL_FLOAT: /* ADR-0278 D1 */
        *out = b->val;
        return true;
    case LVAL_STR:
        *out = b->val;
        return true;
    case LVAL_EXPR:
        return eval_expr(ex, b->val.expr, b->val.env, out);
    case LVAL_NAME: {
        const Binding *t = b->val.env ? scope_lookup(b->val.env, b->val.text) : NULL;
        if (!t) {
            return exec_fail(ex, line, col, "EX007", "undefined identifier '%s'", b->val.text);
        }
        if (t->val.kind != LVAL_INT && t->val.kind != LVAL_STR && t->val.kind != LVAL_FLOAT) {
            return exec_fail(ex, line, col, "EX017", "'%s' is not a compile-time value",
                             b->val.text);
        }
        *out = t->val;
        return true;
    }
    default:
        return exec_fail(ex, line, col, "EX017", "'%s' is not a compile-time value", b->name);
    }
}

const LocalDecl *find_local(const MacroDef *m, const char *name) {
    return exec_decl_find(m->locals, m->n_locals, name);
}
