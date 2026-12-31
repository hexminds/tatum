/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "lang_parser.h"

#include "compat.h"
#include "diag.h"
#include "strutil.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------------- 解析器状态与内部向量 ---------------- */

typedef struct {
    const char *file;
    const LangTok *v;
    size_t n;
    size_t i;
    /* true = 普通语句的记号直接别名词法向量（模块解析）；
     * false = 切片解析（记号实参），语句必须自己复制（ADR-0038 D1/D4）。 */
    bool borrow_raw;
    /* true = ASM86 方言切片：把 `OFFSET expr` 解析成一元运算
     * op="offset"（ADR-0162）。模块解析恒为 false。 */
    bool asm86;
    /* true = MASM 方言切片：额外解析 `SEG/TYPE/LENGTH/SIZE` 一元运算
     * （ADR-0217）。asm86 同时为 true。 */
    bool masm;
    /* true = NASM 方言切片：解析 `SEG` 一元运算（ADR-0223 D7）。 */
    bool nasm;
    /* true = allow dotted qualified names `A.b.c` (ADR-0276 D2). Enabled only
     * in the native macro layer: module parsing (lang_parse) and macro-slice
     * parsing (lang_parse_expr_tokens_tatum) set it, while assembler-level
     * expression parsing leaves it clear so `A.b` keeps its existing meaning. */
    bool dotted_names;
} Parser;

typedef struct {
    LangStmt **v;
    size_t n;
    size_t cap;
} StmtVec;

typedef struct {
    LangExpr **v;
    size_t n;
    size_t cap;
} ExprVec;

static bool parse_stmt_list(Parser *p, StmtVec *out, bool in_block);
static bool parse_block(Parser *p, LangStmtList *out);
static bool parse_expr(Parser *p, LangExpr **out);
static bool parse_unary(Parser *p, LangExpr **out);
static bool parse_params(Parser *p, bool allow_operand, LangParam **out, size_t *out_n);
static bool parse_if_tail(Parser *p, LangStmt *node);

/* ---------------- 记号访问与诊断 ---------------- */

static const LangTok *cur(const Parser *p) { return &p->v[p->i]; }

/* 前看 k 个记号；越界时返回末尾的 EOF 记号。 */
static const LangTok *peek(const Parser *p, size_t k) {
    size_t j = p->i + k;
    return j < p->n ? &p->v[j] : &p->v[p->n - 1];
}

static bool is_punct(const LangTok *t, const char *text) {
    return t->kind == LANG_TOK_PUNCT && strcmp(t->text, text) == 0;
}

static bool is_ident(const LangTok *t, const char *text) {
    return t->kind == LANG_TOK_IDENT && strcmp(t->text, text) == 0;
}

static bool is_sep(const LangTok *t) {
    return t->kind == LANG_TOK_NEWLINE || t->kind == LANG_TOK_SEMI;
}

static void skip_seps(Parser *p) {
    while (is_sep(cur(p))) {
        p->i++;
    }
}

/* 普通语句的结束位置：换行、';' 或所在块的 '}'。 */
static bool at_stmt_end(const Parser *p) {
    const LangTok *t = cur(p);
    return t->kind == LANG_TOK_EOF || is_sep(t) || is_punct(t, "}");
}

/* 语法错误出口：所有调用点都必须给出码（TC-075）。文案仍是格式串，
 * 码只是前缀，渲染由 diag 统一负责。 */
static bool fail(const Parser *p, const LangTok *t, const char *code, const char *fmt, ...) {
    char buf[256];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    diag_error_c_at(code, p->file, t->line, t->col, "%s", buf);
    return false;
}

static bool expect_punct(Parser *p, const char *text) {
    if (!is_punct(cur(p), text)) {
        return fail(p, cur(p), "PA004", "expected '%s'", text);
    }
    p->i++;
    return true;
}

static bool expect_stmt_end(Parser *p) {
    if (at_stmt_end(p)) {
        return true;
    }
    return fail(p, cur(p), "PA005", "unexpected token '%s' after statement", cur(p)->text);
}

/* ---------------- 节点与记号构造 ---------------- */

static LangExpr *new_expr(LangExprKind kind, int line, int col) {
    LangExpr *e = (LangExpr *)calloc(1, sizeof *e);
    if (!e) {
        diag_oom();
    }
    e->kind = kind;
    e->line = line;
    e->col = col;
    return e;
}

static LangStmt *new_stmt(LangStmtKind kind, int line, int col) {
    LangStmt *s = (LangStmt *)calloc(1, sizeof *s);
    if (!s) {
        diag_oom();
    }
    s->kind = kind;
    s->line = line;
    s->col = col;
    return s;
}

/* 记号切片只复制结构：文本借用驻留池，直接复制指针（ADR-0037）。 */
static void clone_tok(LangTok *dst, const LangTok *src) {
    dst->kind = src->kind;
    dst->text = src->text;
    dst->line = src->line;
    dst->col = src->col;
}

static void tokvec_push(LangTok **v, size_t *n, size_t *cap, const LangTok *src) {
    if (*n == *cap) {
        size_t ncap = *cap ? *cap * 2 : 8;
        LangTok *nv = (LangTok *)realloc(*v, ncap * sizeof *nv);
        if (!nv) {
            diag_oom();
        }
        *v = nv;
        *cap = ncap;
    }
    clone_tok(&(*v)[*n], src);
    (*n)++;
}

static void stmtvec_push(StmtVec *vec, LangStmt *s) {
    if (vec->n == vec->cap) {
        size_t ncap = vec->cap ? vec->cap * 2 : 8;
        LangStmt **nv = (LangStmt **)realloc(vec->v, ncap * sizeof *nv);
        if (!nv) {
            diag_oom();
        }
        vec->v = nv;
        vec->cap = ncap;
    }
    vec->v[vec->n++] = s;
}

static void stmtvec_free(StmtVec *vec) {
    for (size_t i = 0; i < vec->n; i++) {
        lang_stmt_free(vec->v[i]);
    }
    free(vec->v);
    vec->v = NULL;
    vec->n = 0;
    vec->cap = 0;
}

static void exprvec_push(ExprVec *vec, LangExpr *e) {
    if (vec->n == vec->cap) {
        size_t ncap = vec->cap ? vec->cap * 2 : 4;
        LangExpr **nv = (LangExpr **)realloc(vec->v, ncap * sizeof *nv);
        if (!nv) {
            diag_oom();
        }
        vec->v = nv;
        vec->cap = ncap;
    }
    vec->v[vec->n++] = e;
}

static void exprvec_free(ExprVec *vec) {
    for (size_t i = 0; i < vec->n; i++) {
        lang_expr_free(vec->v[i]);
    }
    free(vec->v);
    vec->v = NULL;
    vec->n = 0;
    vec->cap = 0;
}

static bool stmtlist_append(LangStmtList *list, LangStmt *s) {
    LangStmt **nv = (LangStmt **)realloc(list->v, (list->n + 1) * sizeof *nv);
    if (!nv) {
        diag_oom();
    }
    list->v = nv;
    list->v[list->n++] = s;
    return true;
}

/* ---------------- 表达式 ---------------- */

static bool parse_call_args(Parser *p, LangExpr ***out_args, size_t *out_n) {
    ExprVec vec = {NULL, 0, 0};

    if (is_punct(cur(p), ")")) {
        p->i++;
        *out_args = NULL;
        *out_n = 0;
        return true;
    }
    for (;;) {
        LangExpr *arg = NULL;
        if (!parse_expr(p, &arg)) {
            exprvec_free(&vec);
            return false;
        }
        exprvec_push(&vec, arg);
        if (is_punct(cur(p), ",")) {
            p->i++;
            if (is_punct(cur(p), ")")) {
                exprvec_free(&vec);
                return fail(p, cur(p), "PA002", "expected expression");
            }
            continue;
        }
        if (is_punct(cur(p), ")")) {
            p->i++;
            break;
        }
        exprvec_free(&vec);
        return fail(p, cur(p), "PA007", "expected ',' or ')'");
    }
    *out_args = vec.v;
    *out_n = vec.n;
    return true;
}

/* ADR-0243 D3 / ADR-0250 D1: reserved operand predicates and query builtins
 * capture their raw token operand so the executor can classify it without
 * evaluating the slice as an integer expression. */
static bool is_operand_predicate(const char *name) {
    return !strcmp(name, "is_reg") || !strcmp(name, "is_mem") || !strcmp(name, "is_imm") ||
           !strcmp(name, "is_label") || !strcmp(name, "op_size") || !strcmp(name, "reg_class") ||
           !strcmp(name, "reg_id") || !strcmp(name, "is_mnemonic") ||
           !strcmp(name, "is_segment_register");
}

#define PRED_OPERAND_MAX_DEPTH 64

/* Captures tokens up to the closing ')' that matches the already-consumed
 * '('. Nested () and [] are balanced; the ')' at depth zero ends the capture.
 * An empty operand yields n_raw == 0 (reported as EX067 at evaluation). */
static bool parse_predicate_operand(Parser *p, LangTok **out, size_t *out_n) {
    LangTok *v = NULL;
    size_t n = 0;
    size_t cap = 0;
    char stack[PRED_OPERAND_MAX_DEPTH];
    size_t depth = 0;

    for (;;) {
        const LangTok *t = cur(p);

        if (t->kind == LANG_TOK_EOF || is_sep(t)) {
            lang_toklist_free(v, n);
            return fail(p, t, "PA009", "unterminated predicate operand");
        }
        if (is_punct(t, "(") || is_punct(t, "[")) {
            if (depth == PRED_OPERAND_MAX_DEPTH) {
                lang_toklist_free(v, n);
                return fail(p, t, "PA009", "predicate operand nesting too deep");
            }
            stack[depth++] = t->text[0];
            tokvec_push(&v, &n, &cap, t);
            p->i++;
            continue;
        }
        if (is_punct(t, ")") || is_punct(t, "]")) {
            if (depth == 0) {
                if (t->text[0] == ']') {
                    lang_toklist_free(v, n);
                    return fail(p, t, "PA007", "expected ')'");
                }
                p->i++;
                *out = v;
                *out_n = n;
                return true;
            }
            char want = t->text[0] == ')' ? '(' : '[';
            if (stack[depth - 1] != want) {
                lang_toklist_free(v, n);
                return fail(p, t, "PA007", "mismatched '%s' in predicate operand", t->text);
            }
            depth--;
            tokvec_push(&v, &n, &cap, t);
            p->i++;
            continue;
        }
        tokvec_push(&v, &n, &cap, t);
        p->i++;
    }
}

static bool parse_atom(Parser *p, LangExpr **out) {
    const LangTok *t = cur(p);

    if (t->kind == LANG_TOK_NUMBER || t->kind == LANG_TOK_FLOAT || t->kind == LANG_TOK_STRING) {
        LangExprKind kind = LANG_EXPR_NUMBER;
        if (t->kind == LANG_TOK_FLOAT) {
            kind = LANG_EXPR_FLOAT;
        } else if (t->kind == LANG_TOK_STRING) {
            kind = LANG_EXPR_STRING;
        }
        LangExpr *e = new_expr(kind, t->line, t->col);
        e->u.text = t->text;
        p->i++;
        *out = e;
        return true;
    }

    if (p->asm86 && t->kind == LANG_TOK_IDENT && strcasecmp(t->text, "not") == 0) {
        /* MASM 的 `NOT expr` 是逐位取反（不是 NOT 指令），映射到既有的
         * 一元 `~`（ADR-0162 D2）。 */
        LangExpr *e = new_expr(LANG_EXPR_UNARY, t->line, t->col);
        e->u.unary.op = "~";
        p->i++;
        if (!parse_unary(p, &e->u.unary.operand)) {
            lang_expr_free(e);
            return false;
        }
        *out = e;
        return true;
    }

    if (p->asm86 && t->kind == LANG_TOK_IDENT && strcasecmp(t->text, "offset") == 0) {
        /* ASM86 的 `OFFSET sym`（ADR-0162 D2）：一元 op，值由汇编器
         * 取符号的段内偏移。绑定比加减更紧，与 MASM 一致。 */
        LangExpr *e = new_expr(LANG_EXPR_UNARY, t->line, t->col);
        e->u.unary.op = "offset";
        p->i++;
        if (!parse_unary(p, &e->u.unary.operand)) {
            lang_expr_free(e);
            return false;
        }
        *out = e;
        return true;
    }

    if ((p->masm || p->nasm) && t->kind == LANG_TOK_IDENT) {
        const char *op = NULL;
        if (strcasecmp(t->text, "seg") == 0) {
            op = "seg";
        } else if (p->masm && strcasecmp(t->text, "type") == 0) {
            op = "type";
        } else if (p->masm && strcasecmp(t->text, "length") == 0) {
            op = "length";
        } else if (p->masm && strcasecmp(t->text, "size") == 0) {
            op = "size";
        } else if (p->masm && strcasecmp(t->text, "mask") == 0) {
            op = "mask";
        } else if (p->masm && strcasecmp(t->text, "width") == 0) {
            op = "width";
        }
        if (op) {
            LangExpr *e = new_expr(LANG_EXPR_UNARY, t->line, t->col);
            e->u.unary.op = op;
            p->i++;
            if (!parse_unary(p, &e->u.unary.operand)) {
                lang_expr_free(e);
                return false;
            }
            *out = e;
            return true;
        }
    }

    if (t->kind == LANG_TOK_IDENT) {
        if (peek(p, 1)->kind == LANG_TOK_SCOPE) {
            /* alias::NAME / alias::f(args) (ADR-0241 D3.3) */
            const LangTok *member = peek(p, 2);
            if (member->kind != LANG_TOK_IDENT) {
                return fail(p, member, "PA002", "expected identifier after '::'");
            }
            const char *ns = t->text;
            const char *name = member->text;
            p->i += 3;
            bool chained = false;
            while (cur(p)->kind == LANG_TOK_SCOPE) {
                const LangTok *next = peek(p, 1);
                if (next->kind != LANG_TOK_IDENT) {
                    return fail(p, next, "PA002", "expected identifier after '::'");
                }
                chained = true;
                p->i += 2;
            }
            if (is_punct(cur(p), "(")) {
                LangExpr *e = new_expr(LANG_EXPR_CALL, t->line, t->col);
                e->u.call.ns = ns;
                e->u.call.name = name;
                e->u.call.chained = chained;
                p->i++; /* '(' */
                if (!parse_call_args(p, &e->u.call.args, &e->u.call.n_args)) {
                    lang_expr_free(e);
                    return false;
                }
                *out = e;
                return true;
            }
            LangExpr *e = new_expr(LANG_EXPR_SCOPE, t->line, t->col);
            e->u.scope.ns = ns;
            e->u.scope.name = name;
            e->u.scope.chained = chained;
            *out = e;
            return true;
        }
        if (is_punct(peek(p, 1), "(")) {
            LangExpr *e = new_expr(LANG_EXPR_CALL, t->line, t->col);
            e->u.call.ns = NULL;
            e->u.call.name = t->text;
            p->i += 2; /* 标识符与 '(' */
            if (is_operand_predicate(t->text)) {
                if (!parse_predicate_operand(p, &e->u.call.raw, &e->u.call.n_raw)) {
                    lang_expr_free(e);
                    return false;
                }
            } else if (!parse_call_args(p, &e->u.call.args, &e->u.call.n_args)) {
                lang_expr_free(e);
                return false;
            }
            *out = e;
            return true;
        }
        /* ADR-0276 D2: dotted qualified name `A.b.c`. The lexer emits '.' as a
         * separate token and float literals only follow numbers, so `IDENT '.' IDENT`
         * is unambiguous in the native dialect. The whole qualified name is one scope key
         * ("A.b.c"). */
        if (p->dotted_names && is_punct(peek(p, 1), ".") && peek(p, 2)->kind == LANG_TOK_IDENT) {
            const char **parts = NULL;
            size_t n_parts = 0, cap = 0;
            LangExpr *e;

            for (;;) {
                if (n_parts == cap) {
                    size_t ncap = cap ? cap * 2 : 4;
                    const char **np = (const char **)realloc(parts, ncap * sizeof *np);
                    if (!np) {
                        diag_oom();
                    }
                    parts = np;
                    cap = ncap;
                }
                parts[n_parts++] = cur(p)->text;
                p->i++;
                if (!is_punct(cur(p), ".") || peek(p, 1)->kind != LANG_TOK_IDENT) {
                    break;
                }
                p->i++; /* '.' */
            }
            e = new_expr(LANG_EXPR_QUALIFIED, t->line, t->col);
            e->u.qualified.parts = parts;
            e->u.qualified.n_parts = n_parts;
            *out = e;
            return true;
        }
        {
            LangExpr *e = new_expr(LANG_EXPR_IDENT, t->line, t->col);
            e->u.text = t->text;
            p->i++;
            *out = e;
            return true;
        }
    }

    if (is_punct(t, "$")) {
        /* `$$` 是当前节的起始地址（ADR-0073 D2）。词法器把每个 `$` 切成
         * 独立的单字符标点，所以这里按「相邻两个 `$`」识别：紧跟着第二个
         * `$` 才是节起始，否则仍是当前地址。 */
        bool secbase = is_punct(peek(p, 1), "$");
        LangExpr *e = new_expr(secbase ? LANG_EXPR_SECBASE : LANG_EXPR_CURRENT, t->line, t->col);
        p->i += secbase ? 2 : 1;
        *out = e;
        return true;
    }

    if (is_punct(t, "(")) {
        LangExpr *inner = NULL;
        p->i++;
        if (!parse_expr(p, &inner)) {
            return false;
        }
        if (!is_punct(cur(p), ")")) {
            lang_expr_free(inner);
            return fail(p, cur(p), "PA007", "expected ')'");
        }
        p->i++;
        *out = inner;
        return true;
    }

    return fail(p, t, "PA002", "expected expression");
}

static bool is_unary_op(const LangTok *t) {
    return t->kind == LANG_TOK_PUNCT && (!strcmp(t->text, "+") || !strcmp(t->text, "-") ||
                                         !strcmp(t->text, "~") || !strcmp(t->text, "!"));
}

static bool parse_unary(Parser *p, LangExpr **out) {
    const LangTok *t = cur(p);

    if (is_unary_op(t)) {
        LangExpr *e = new_expr(LANG_EXPR_UNARY, t->line, t->col);
        e->u.unary.op = t->text;
        p->i++;
        if (!parse_unary(p, &e->u.unary.operand)) {
            lang_expr_free(e);
            return false;
        }
        *out = e;
        return true;
    }
    return parse_atom(p, out);
}

/* C 风格优先级：|| < && < | < ^ < & < 相等 < 关系 < 移位 < 加减 < 乘除模。 */
static int bin_prec(const char *op) {
    if (!strcmp(op, "||")) {
        return 1;
    }
    if (!strcmp(op, "&&")) {
        return 2;
    }
    if (!strcmp(op, "|")) {
        return 3;
    }
    if (!strcmp(op, "^")) {
        return 4;
    }
    if (!strcmp(op, "&")) {
        return 5;
    }
    /* 单 `=` 与 `==` 同义、`<>` 与 `!=` 同义（NASM 语义，判据是
     * `db 3=1+2` → 01）。都放在相等层级。 */
    if (!strcmp(op, "==") || !strcmp(op, "!=") || !strcmp(op, "=") || !strcmp(op, "<>")) {
        return 6;
    }
    if (!strcmp(op, "<") || !strcmp(op, "<=") || !strcmp(op, ">") || !strcmp(op, ">=")) {
        return 7;
    }
    if (!strcmp(op, "<<") || !strcmp(op, ">>")) {
        return 8;
    }
    if (!strcmp(op, "+") || !strcmp(op, "-")) {
        return 9;
    }
    if (!strcmp(op, "*") || !strcmp(op, "/") || !strcmp(op, "%")) {
        return 10;
    }
    return 0;
}

static bool parse_expr_prec(Parser *p, int min_prec, LangExpr **out) {
    LangExpr *lhs = NULL;

    if (!parse_unary(p, &lhs)) {
        return false;
    }

    /* MASM 后缀成员访问 `base.field`（ADR-0231 B4）：绑定比一切二元运算
     * 都紧。`.` 后必须紧跟标识符；单个 `.name` 是局部标号引用，不属于
     * 这里（MASM 无此形式，见 merge_local_refs）。 */
    if (p->masm) {
        for (;;) {
            const LangTok *t = cur(p);
            if (!is_punct(t, ".") || peek(p, 1)->kind != LANG_TOK_IDENT) {
                break;
            }
            p->i++; /* 跳过 '.' */
            LangExpr *e = new_expr(LANG_EXPR_MEMBER, t->line, t->col);
            e->u.member.base = lhs;
            e->u.member.field = cur(p)->text;
            p->i++; /* 跳过字段名 */
            lhs = e;
        }
    }

    for (;;) {
        const LangTok *t = cur(p);
        int prec;

        if (t->kind != LANG_TOK_PUNCT) {
            break;
        }
        prec = bin_prec(t->text);
        if (prec < min_prec) {
            break;
        }
        p->i++;
        {
            LangExpr *rhs = NULL;
            LangExpr *e;

            if (!parse_expr_prec(p, prec + 1, &rhs)) {
                lang_expr_free(lhs);
                return false;
            }
            e = new_expr(LANG_EXPR_BINARY, t->line, t->col);
            e->u.binary.op = t->text;
            e->u.binary.lhs = lhs;
            e->u.binary.rhs = rhs;
            lhs = e;
        }
    }
    *out = lhs;
    return true;
}

static bool parse_expr(Parser *p, LangExpr **out) { return parse_expr_prec(p, 1, out); }

/* 解析必须带括号的头部条件：'(' expr ')'。 */
static bool parse_paren_expr(Parser *p, LangExpr **out) {
    if (!expect_punct(p, "(")) {
        return false;
    }
    if (!parse_expr(p, out)) {
        return false;
    }
    return expect_punct(p, ")");
}

/* ---------------- 形参列表 ---------------- */

static bool param_class(const char *name, LangParamClass *out) {
    if (!strcmp(name, "tokens")) {
        *out = LANG_PARAM_TOKENS;
        return true;
    }
    if (!strcmp(name, "ident")) {
        *out = LANG_PARAM_IDENT;
        return true;
    }
    if (!strcmp(name, "value")) {
        *out = LANG_PARAM_VALUE;
        return true;
    }
    if (!strcmp(name, "stmt")) {
        *out = LANG_PARAM_STMT;
        return true;
    }
    if (!strcmp(name, "reg")) {
        *out = LANG_PARAM_REG;
        return true;
    }
    if (!strcmp(name, "mem")) {
        *out = LANG_PARAM_MEM;
        return true;
    }
    if (!strcmp(name, "imm")) {
        *out = LANG_PARAM_IMM;
        return true;
    }
    return false;
}

/* 收集默认值记号，直到顶层 ',' 或 ')'；括号类记号内的逗号不结束。 */
static bool parse_default_tokens(Parser *p, LangTok **out, size_t *out_n) {
    LangTok *v = NULL;
    size_t n = 0;
    size_t cap = 0;
    int depth = 0;

    *out = NULL;
    *out_n = 0;

    for (;;) {
        const LangTok *t = cur(p);

        if (t->kind == LANG_TOK_EOF || is_sep(t)) {
            lang_toklist_free(v, n);
            return fail(p, t, "PA009", "unterminated parameter list");
        }
        if (depth == 0 && (is_punct(t, ",") || is_punct(t, ")"))) {
            break;
        }
        if (is_punct(t, "(") || is_punct(t, "[") || is_punct(t, "{")) {
            depth++;
        } else if ((is_punct(t, ")") || is_punct(t, "]") || is_punct(t, "}")) && depth > 0) {
            depth--;
        }
        tokvec_push(&v, &n, &cap, t);
        p->i++;
    }

    if (n == 0) {
        lang_toklist_free(v, n);
        return fail(p, cur(p), "PA012", "expected default value");
    }
    *out = v;
    *out_n = n;
    return true;
}

static bool parse_params(Parser *p, bool allow_operand, LangParam **out, size_t *out_n) {
    LangParam *arr = NULL;
    size_t n = 0;
    bool seen_default = false;
    bool seen_variadic = false;

    if (!expect_punct(p, "(")) {
        return false;
    }
    if (is_punct(cur(p), ")")) {
        p->i++;
        *out = NULL;
        *out_n = 0;
        return true;
    }

    for (;;) {
        const LangTok *name_tok = cur(p);
        LangParam prm;

        memset(&prm, 0, sizeof prm);
        if (name_tok->kind != LANG_TOK_IDENT) {
            lang_params_free(arr, n);
            return fail(p, name_tok, "PA013", "expected parameter name");
        }
        prm.name = name_tok->text;
        prm.cls = LANG_PARAM_TOKENS;
        prm.line = name_tok->line;
        prm.col = name_tok->col;
        p->i++;

        if (is_punct(cur(p), "...")) {
            p->i++;
            prm.variadic = true;
            seen_variadic = true;
            if (is_punct(cur(p), ":") || is_punct(cur(p), "=")) {
                lang_params_free(arr, n);
                return fail(p, cur(p), "PA014",
                            "variadic parameter cannot have a class or "
                            "default");
            }
        } else {
            if (is_punct(cur(p), ":")) {
                const LangTok *cls_tok;
                p->i++;
                cls_tok = cur(p);
                if (cls_tok->kind != LANG_TOK_IDENT || !param_class(cls_tok->text, &prm.cls)) {
                    lang_params_free(arr, n);
                    return fail(p, cls_tok, "PA017", "unknown parameter class '%s'", cls_tok->text);
                }
                if (!allow_operand && prm.cls >= LANG_PARAM_REG) {
                    lang_params_free(arr, n);
                    return fail(p, cls_tok, "PA026",
                                "operand parameter class '%s' is only allowed on #macro",
                                cls_tok->text);
                }
                p->i++;
            }
            if (is_punct(cur(p), "=")) {
                p->i++;
                if (!parse_default_tokens(p, &prm.defaults, &prm.n_defaults)) {
                    lang_params_free(arr, n);
                    return false;
                }
                seen_default = true;
            } else if (seen_default) {
                lang_params_free(arr, n);
                return fail(p, name_tok, "PA015",
                            "parameter without default follows parameter "
                            "with default");
            }
        }

        {
            LangParam *nv = (LangParam *)realloc(arr, (n + 1) * sizeof *nv);
            if (!nv) {
                diag_oom();
            }
            arr = nv;
            arr[n++] = prm;
        }

        if (is_punct(cur(p), ",")) {
            if (seen_variadic) {
                lang_params_free(arr, n);
                return fail(p, cur(p), "PA016", "variadic parameter must be last");
            }
            p->i++;
            continue;
        }
        if (is_punct(cur(p), ")")) {
            p->i++;
            break;
        }
        lang_params_free(arr, n);
        return fail(p, cur(p), "PA007", "expected ',' or ')' in parameter list");
    }

    *out = arr;
    *out_n = n;
    return true;
}

/* ---------------- 语句 ---------------- */

static bool parse_block(Parser *p, LangStmtList *out) {
    StmtVec vec = {NULL, 0, 0};

    out->v = NULL;
    out->n = 0;
    skip_seps(p);
    if (!expect_punct(p, "{")) {
        return false;
    }
    if (!parse_stmt_list(p, &vec, true)) {
        stmtvec_free(&vec);
        return false;
    }
    p->i++; /* 消费 '}' */
    out->v = vec.v;
    out->n = vec.n;
    return true;
}

/* 处理 '}' 之后的 #elseif / #else；#elseif 表示为 else 体中的嵌套 IF。 */
static bool parse_if_tail(Parser *p, LangStmt *node) {
    skip_seps(p);
    if (cur(p)->kind == LANG_TOK_META && peek(p, 1)->kind == LANG_TOK_IDENT) {
        const LangTok *meta = cur(p);
        const char *kw = peek(p, 1)->text;

        if (!strcmp(kw, "elseif")) {
            LangStmt *child = new_stmt(LANG_STMT_IF, meta->line, meta->col);
            p->i += 2;
            if (!parse_paren_expr(p, &child->u.if_stmt.cond) ||
                !parse_block(p, &child->u.if_stmt.then_body) || !parse_if_tail(p, child)) {
                lang_stmt_free(child);
                return false;
            }
            return stmtlist_append(&node->u.if_stmt.else_body, child);
        }
        if (!strcmp(kw, "else")) {
            p->i += 2;
            skip_seps(p);
            return parse_block(p, &node->u.if_stmt.else_body);
        }
    }
    return true;
}

static LangStmt *parse_if(Parser *p, const LangTok *kw) {
    LangStmt *s = new_stmt(LANG_STMT_IF, kw->line, kw->col);

    if (!parse_paren_expr(p, &s->u.if_stmt.cond) || !parse_block(p, &s->u.if_stmt.then_body) ||
        !parse_if_tail(p, s)) {
        lang_stmt_free(s);
        return NULL;
    }
    return s;
}

static LangStmt *parse_while(Parser *p, const LangTok *kw) {
    LangStmt *s = new_stmt(LANG_STMT_WHILE, kw->line, kw->col);

    if (!parse_paren_expr(p, &s->u.while_stmt.cond) || !parse_block(p, &s->u.while_stmt.body)) {
        lang_stmt_free(s);
        return NULL;
    }
    return s;
}

static LangStmt *parse_repeat(Parser *p, const LangTok *kw) {
    LangStmt *s = new_stmt(LANG_STMT_REPEAT, kw->line, kw->col);

    if (!parse_paren_expr(p, &s->u.repeat_stmt.count) || !parse_block(p, &s->u.repeat_stmt.body)) {
        lang_stmt_free(s);
        return NULL;
    }
    return s;
}

static void seq_push(LangSeq *seq, LangTokSeq elem) {
    LangTokSeq *nv = (LangTokSeq *)realloc(seq->elems, (seq->n_elems + 1) * sizeof *nv);
    if (!nv) {
        diag_oom();
    }
    seq->elems = nv;
    seq->elems[seq->n_elems++] = elem;
}

/* 解析 #for 的序列：列表字面量、范围或普通表达式。 */
static bool parse_seq(Parser *p, LangSeq *seq) {
    if (is_punct(cur(p), "[")) {
        seq->kind = LANG_SEQ_LIST;
        p->i++;
        if (is_punct(cur(p), "]")) {
            p->i++;
            return true;
        }
        for (;;) {
            LangTok *v = NULL;
            size_t n = 0;
            size_t cap = 0;
            int depth = 0;
            LangTokSeq elem;

            for (;;) {
                const LangTok *t = cur(p);

                if (t->kind == LANG_TOK_EOF || is_sep(t)) {
                    lang_toklist_free(v, n);
                    return fail(p, t, "PA010", "unterminated sequence list");
                }
                if (depth == 0 && (is_punct(t, ",") || is_punct(t, "]"))) {
                    break;
                }
                if (is_punct(t, "(") || is_punct(t, "[") || is_punct(t, "{")) {
                    depth++;
                } else if ((is_punct(t, ")") || is_punct(t, "]") || is_punct(t, "}")) &&
                           depth > 0) {
                    depth--;
                }
                tokvec_push(&v, &n, &cap, t);
                p->i++;
            }
            if (n == 0) {
                lang_toklist_free(v, n);
                return fail(p, cur(p), "PA018", "expected sequence element");
            }
            elem.v = v;
            elem.n = n;
            seq_push(seq, elem);

            if (is_punct(cur(p), ",")) {
                p->i++;
                if (is_punct(cur(p), "]")) {
                    return fail(p, cur(p), "PA018", "expected sequence element");
                }
                continue;
            }
            if (is_punct(cur(p), "]")) {
                p->i++;
                return true;
            }
            return fail(p, cur(p), "PA008", "expected ',' or ']' in sequence list");
        }
    }

    seq->kind = LANG_SEQ_RANGE;
    {
        LangExpr *first = NULL;

        if (!parse_expr(p, &first)) {
            return false;
        }
        if (is_punct(cur(p), "..")) {
            p->i++;
            seq->start = first;
            if (!parse_expr(p, &seq->stop)) {
                return false;
            }
            if (is_ident(cur(p), "step")) {
                p->i++;
                if (!parse_expr(p, &seq->step)) {
                    return false;
                }
            }
            return true;
        }
        seq->kind = LANG_SEQ_SOURCE;
        seq->source = first;
        return true;
    }
}

static LangStmt *parse_for(Parser *p, const LangTok *kw) {
    LangStmt *s = new_stmt(LANG_STMT_FOR, kw->line, kw->col);
    const LangTok *var;

    if (!expect_punct(p, "(")) {
        lang_stmt_free(s);
        return NULL;
    }
    var = cur(p);
    if (var->kind != LANG_TOK_IDENT) {
        lang_stmt_free(s);
        fail(p, var, "PA019", "expected identifier");
        return NULL;
    }
    s->u.for_stmt.var = var->text;
    p->i++;
    if (!is_ident(cur(p), "in")) {
        lang_stmt_free(s);
        fail(p, cur(p), "PA020", "expected 'in'");
        return NULL;
    }
    p->i++;
    if (!parse_seq(p, &s->u.for_stmt.seq) || !expect_punct(p, ")") ||
        !parse_block(p, &s->u.for_stmt.body)) {
        lang_stmt_free(s);
        return NULL;
    }
    return s;
}

static LangStmt *parse_local(Parser *p, const LangTok *kw) {
    LangStmt *s = new_stmt(LANG_STMT_LOCAL, kw->line, kw->col);

    for (;;) {
        const LangTok *t = cur(p);
        const char **nv;
        size_t n;

        if (t->kind != LANG_TOK_IDENT) {
            lang_stmt_free(s);
            fail(p, t, "PA019", "expected identifier");
            return NULL;
        }
        n = s->u.local.n_names;
        nv = (const char **)realloc(s->u.local.names, (n + 1) * sizeof *nv);
        if (!nv) {
            diag_oom();
        }
        s->u.local.names = nv;
        nv[n] = t->text;
        s->u.local.n_names = n + 1;
        p->i++;

        if (is_punct(cur(p), ",")) {
            p->i++;
            continue;
        }
        break;
    }

    if (!expect_stmt_end(p)) {
        lang_stmt_free(s);
        return NULL;
    }
    return s;
}

static LangStmt *parse_binding(Parser *p, const LangTok *kw, LangStmtKind kind) {
    const LangTok *name_tok = cur(p);
    LangStmt *s;

    if (name_tok->kind != LANG_TOK_IDENT) {
        fail(p, name_tok, "PA019", "expected identifier");
        return NULL;
    }
    p->i++;
    if (!expect_punct(p, "=")) {
        return NULL;
    }
    s = new_stmt(kind, kw->line, kw->col);
    s->u.binding.name = name_tok->text;
    if (!parse_expr(p, &s->u.binding.value) || !expect_stmt_end(p)) {
        lang_stmt_free(s);
        return NULL;
    }
    return s;
}

static LangStmt *parse_expr_def(Parser *p, const LangTok *kw) {
    const LangTok *name_tok = cur(p);
    LangStmt *s;

    if (name_tok->kind != LANG_TOK_IDENT) {
        fail(p, name_tok, "PA019", "expected identifier");
        return NULL;
    }
    p->i++;
    s = new_stmt(LANG_STMT_EXPR_DEF, kw->line, kw->col);
    s->u.expr_def.name = name_tok->text;
    if (!parse_params(p, false, &s->u.expr_def.params, &s->u.expr_def.n_params) ||
        !expect_punct(p, "=") || !parse_expr(p, &s->u.expr_def.value) || !expect_stmt_end(p)) {
        lang_stmt_free(s);
        return NULL;
    }
    return s;
}

static LangStmt *parse_macro_def(Parser *p, const LangTok *kw) {
    const LangTok *name_tok = cur(p);
    LangStmt *s;

    if (name_tok->kind != LANG_TOK_IDENT) {
        fail(p, name_tok, "PA019", "expected identifier");
        return NULL;
    }
    p->i++;
    s = new_stmt(LANG_STMT_MACRO_DEF, kw->line, kw->col);
    s->u.macro_def.name = name_tok->text;
    if (!parse_params(p, true, &s->u.macro_def.params, &s->u.macro_def.n_params) ||
        !parse_block(p, &s->u.macro_def.body)) {
        lang_stmt_free(s);
        return NULL;
    }
    return s;
}

static LangStmt *parse_simple(Parser *p, const LangTok *kw, LangStmtKind kind) {
    LangStmt *s = new_stmt(kind, kw->line, kw->col);

    if (!expect_stmt_end(p)) {
        lang_stmt_free(s);
        return NULL;
    }
    return s;
}

static LangStmt *parse_assign(Parser *p) {
    const LangTok *name_tok = cur(p);
    LangStmt *s;

    p->i++; /* 标识符 */
    p->i++; /* '='（调用方已确认） */
    s = new_stmt(LANG_STMT_ASSIGN, name_tok->line, name_tok->col);
    s->u.binding.name = name_tok->text;
    if (!parse_expr(p, &s->u.binding.value) || !expect_stmt_end(p)) {
        lang_stmt_free(s);
        return NULL;
    }
    return s;
}

static LangStmt *parse_raw(Parser *p) {
    const LangTok *first = cur(p);
    LangStmt *s = new_stmt(LANG_STMT_RAW, first->line, first->col);
    const size_t start = p->i;
    int depth = 0; /* () / [] / {} 嵌套深度 */

    for (;;) {
        const LangTok *t = cur(p);

        if (t->kind == LANG_TOK_EOF) {
            break;
        }
        /* 分隔符只在分组之外结束普通语句；与词法层对括号内换行的
         * 处理保持一致，使宏调用的 `stmt` 实参可作为完整记号序列
         * 交给调用点校验。 */
        if (depth == 0 && (is_sep(t) || is_punct(t, "}"))) {
            break;
        }
        /* 大括号作为分组参与深度配对：允许 {k1}{z} 等操作数装饰符
         * 出现在语句内（由汇编器的操作数解析处理）。 */
        if (is_punct(t, "(") || is_punct(t, "[") || is_punct(t, "{")) {
            depth++;
        } else if (depth > 0 && (is_punct(t, ")") || is_punct(t, "]") || is_punct(t, "}"))) {
            depth--;
        }
        p->i++;
    }

    /* 语句内允许平衡的 {..} 分组（操作数装饰符），未闭合时报错。 */
    if (depth > 0) {
        lang_stmt_free(s);
        fail(p, first, "PA011", "unterminated '{' in statement");
        return NULL;
    }

    const size_t n = p->i - start;
    if (p->borrow_raw) {
        /* 别名词法向量的连续切片，零复制（ADR-0038 D1）。数组归
         * LangModule.toks，本节点只在 owned 为真的路径上释放。 */
        s->u.raw.v = (LangTok *)(p->v + start);
        s->u.raw.n = n;
        s->u.raw.owned = false;
        return s;
    }

    /* 切片解析：记号来自调用方的临时缓冲，必须自己复制一份。 */
    LangTok *v = n ? (LangTok *)malloc(n * sizeof *v) : NULL;
    if (n > 0 && !v) {
        diag_oom();
    }
    for (size_t k = 0; k < n; k++) {
        clone_tok(&v[k], &p->v[start + k]);
    }
    s->u.raw.v = v;
    s->u.raw.n = n;
    s->u.raw.owned = true;
    return s;
}

/* #include "<path>" (ADR-0241 D1): double-quoted string literal only. */
static LangStmt *parse_include(Parser *p, const LangTok *kw) {
    const LangTok *path = cur(p);
    if (path->kind != LANG_TOK_STRING || !path->text || path->text[0] != '"') {
        fail(p, path, "PA024", "expected double-quoted path string after '#include'");
        return NULL;
    }
    p->i++;
    if (!expect_stmt_end(p)) {
        return NULL;
    }
    LangStmt *s = new_stmt(LANG_STMT_INCLUDE, kw->line, kw->col);
    s->u.include.path = path->text;
    return s;
}

/* #import "<path>" [as <alias>] (ADR-0241 D3.1): double-quoted path only. */
static LangStmt *parse_import(Parser *p, const LangTok *kw) {
    const LangTok *path = cur(p);
    if (path->kind != LANG_TOK_STRING || !path->text || path->text[0] != '"') {
        fail(p, path, "PA024", "expected double-quoted path string after '#import'");
        return NULL;
    }
    p->i++;
    const char *alias = NULL;
    if (!at_stmt_end(p)) {
        if (!is_ident(cur(p), "as")) {
            fail(p, cur(p), "PA025", "unexpected token '%s' after '#import' path", cur(p)->text);
            return NULL;
        }
        p->i++;
        const LangTok *alias_tok = cur(p);
        if (alias_tok->kind != LANG_TOK_IDENT) {
            fail(p, alias_tok, "PA025", "expected identifier after '#import ... as'");
            return NULL;
        }
        alias = alias_tok->text;
        p->i++;
        if (!at_stmt_end(p)) {
            fail(p, cur(p), "PA025", "unexpected token '%s' after '#import' alias", cur(p)->text);
            return NULL;
        }
    }
    LangStmt *s = new_stmt(LANG_STMT_IMPORT, kw->line, kw->col);
    s->u.import.path = path->text;
    s->u.import.alias = alias;
    return s;
}

/* #assert (cond, "message") (ADR-0250 D3): 条件以记号切片原样保留，由执行期
 * 做绑定替换后作为断言节点下沉 IR；消息必须是双引号字符串。 */
static LangStmt *parse_assert(Parser *p, const LangTok *kw) {
    LangStmt *s = new_stmt(LANG_STMT_ASSERT, kw->line, kw->col);

    if (!expect_punct(p, "(")) {
        lang_stmt_free(s);
        return NULL;
    }
    const size_t start = p->i;
    int depth = 0; /* () / [] / {} 嵌套深度；顶层逗号是条件与消息的分界 */
    for (;;) {
        const LangTok *t = cur(p);
        if (t->kind == LANG_TOK_EOF || (is_sep(t) && depth == 0)) {
            fail(p, t, "PA024", "expected ',' and a message string in '#assert'");
            lang_stmt_free(s);
            return NULL;
        }
        if (depth == 0 && is_punct(t, ",")) {
            break;
        }
        if (depth == 0 && is_punct(t, ")")) {
            fail(p, t, "PA024", "expected ',' and a message string in '#assert'");
            lang_stmt_free(s);
            return NULL;
        }
        if (is_punct(t, "(") || is_punct(t, "[") || is_punct(t, "{")) {
            depth++;
        } else if (depth > 0 && (is_punct(t, ")") || is_punct(t, "]") || is_punct(t, "}"))) {
            depth--;
        }
        p->i++;
    }

    const size_t n_cond = p->i - start;
    if (n_cond == 0) {
        fail(p, cur(p), "PA002", "expected expression in '#assert'");
        lang_stmt_free(s);
        return NULL;
    }
    LangTok *cond = (LangTok *)malloc(n_cond * sizeof *cond);
    if (!cond) {
        diag_oom();
    }
    for (size_t k = 0; k < n_cond; k++) {
        clone_tok(&cond[k], &p->v[start + k]);
    }
    s->u.assert_stmt.cond = cond;
    s->u.assert_stmt.n_cond = n_cond;

    p->i++; /* 消费 ',' */
    const LangTok *msg = cur(p);
    if (msg->kind != LANG_TOK_STRING || !msg->text || msg->text[0] != '"') {
        fail(p, msg, "PA024", "expected double-quoted message string in '#assert'");
        lang_stmt_free(s);
        return NULL;
    }
    p->i++;
    s->u.assert_stmt.msg = msg->text;

    if (!expect_punct(p, ")") || !expect_stmt_end(p)) {
        lang_stmt_free(s);
        return NULL;
    }
    return s;
}

/* ADR-0276 D2: `#struct [packed] [align(N)] Name { f: type, ... }`.
 * Modifier vs struct-name rule: `packed` is a modifier only when immediately
 * followed by an identifier, and `align` only when immediately followed by '('.
 * A struct may therefore itself be named packed or align (with '{' following directly). */
static LangStmt *parse_struct(Parser *p, const LangTok *kw) {
    LangStmt *s = new_stmt(LANG_STMT_STRUCT, kw->line, kw->col);
    const LangTok *name_tok;
    LangStructField *fields = NULL;
    size_t n_fields = 0, cap = 0;

    for (;;) {
        const LangTok *t = cur(p);
        if (t->kind == LANG_TOK_IDENT && strcmp(t->text, "packed") == 0 &&
            peek(p, 1)->kind == LANG_TOK_IDENT) {
            if (s->u.struct_decl.packed) {
                fail(p, t, "PA004", "duplicate 'packed' modifier");
                goto err;
            }
            s->u.struct_decl.packed = true;
            p->i++;
            continue;
        }
        if (t->kind == LANG_TOK_IDENT && strcmp(t->text, "align") == 0 &&
            is_punct(peek(p, 1), "(")) {
            if (s->u.struct_decl.has_align) {
                fail(p, t, "PA004", "duplicate 'align' modifier");
                goto err;
            }
            p->i++; /* 'align' */
            p->i++; /* '(' */
            if (!parse_expr(p, &s->u.struct_decl.align_expr)) {
                goto err;
            }
            if (!expect_punct(p, ")")) {
                goto err;
            }
            s->u.struct_decl.has_align = true;
            continue;
        }
        break;
    }

    name_tok = cur(p);
    if (name_tok->kind != LANG_TOK_IDENT) {
        fail(p, name_tok, "PA019", "expected struct name");
        goto err;
    }
    p->i++;
    s->u.struct_decl.name = name_tok->text;

    if (!expect_punct(p, "{")) {
        goto err;
    }
    for (;;) {
        const LangTok *fname;
        const LangTok *ftype;

        skip_seps(p);
        if (is_punct(cur(p), "}")) {
            break;
        }
        fname = cur(p);
        if (fname->kind != LANG_TOK_IDENT) {
            fail(p, fname, "PA019", "expected field name");
            goto err;
        }
        p->i++;
        if (!expect_punct(p, ":")) {
            goto err;
        }
        ftype = cur(p);
        if (ftype->kind != LANG_TOK_IDENT) {
            fail(p, ftype, "PA019", "expected field type");
            goto err;
        }
        p->i++;
        if (n_fields == cap) {
            size_t ncap = cap ? cap * 2 : 8;
            LangStructField *nf = (LangStructField *)realloc(fields, ncap * sizeof *nf);
            if (!nf) {
                diag_oom();
            }
            fields = nf;
            cap = ncap;
        }
        fields[n_fields].name = fname->text;
        fields[n_fields].type = ftype->text;
        n_fields++;
        skip_seps(p);
        if (is_punct(cur(p), ",")) {
            p->i++;
            continue;
        }
        if (is_punct(cur(p), "}")) {
            break;
        }
        fail(p, cur(p), "PA007", "expected ',' or '}' after field");
        goto err;
    }
    p->i++; /* '}' */
    s->u.struct_decl.fields = fields;
    s->u.struct_decl.n_fields = n_fields;
    if (!expect_stmt_end(p)) {
        lang_stmt_free(s);
        return NULL;
    }
    return s;

err:
    free(fields);
    lang_stmt_free(s);
    return NULL;
}

static bool parse_meta_stmt(Parser *p, LangStmt **out) {
    const LangTok *meta = cur(p);
    const LangTok *kw;
    LangStmt *s = NULL;

    p->i++;
    kw = cur(p);
    if (kw->kind != LANG_TOK_IDENT) {
        return fail(p, kw, "PA021", "expected directive name after '%s'", meta->text);
    }
    p->i++; /* 消费指令名 */

    if (!strcmp(kw->text, "const")) {
        s = parse_binding(p, kw, LANG_STMT_CONST);
    } else if (!strcmp(kw->text, "var")) {
        s = parse_binding(p, kw, LANG_STMT_VAR);
    } else if (!strcmp(kw->text, "expr")) {
        s = parse_expr_def(p, kw);
    } else if (!strcmp(kw->text, "macro")) {
        s = parse_macro_def(p, kw);
    } else if (!strcmp(kw->text, "local")) {
        s = parse_local(p, kw);
    } else if (!strcmp(kw->text, "if")) {
        s = parse_if(p, kw);
    } else if (!strcmp(kw->text, "while")) {
        s = parse_while(p, kw);
    } else if (!strcmp(kw->text, "repeat")) {
        s = parse_repeat(p, kw);
    } else if (!strcmp(kw->text, "for")) {
        s = parse_for(p, kw);
    } else if (!strcmp(kw->text, "break")) {
        s = parse_simple(p, kw, LANG_STMT_BREAK);
    } else if (!strcmp(kw->text, "continue")) {
        s = parse_simple(p, kw, LANG_STMT_CONTINUE);
    } else if (!strcmp(kw->text, "return")) {
        s = parse_simple(p, kw, LANG_STMT_RETURN);
    } else if (!strcmp(kw->text, "include")) {
        s = parse_include(p, kw);
    } else if (!strcmp(kw->text, "import")) {
        s = parse_import(p, kw);
    } else if (!strcmp(kw->text, "assert")) {
        s = parse_assert(p, kw);
    } else if (!strcmp(kw->text, "struct")) {
        s = parse_struct(p, kw);
    } else if (!strcmp(kw->text, "ident") || !strcmp(kw->text, "sym")) {
        /* ADR-0261 D1：`#ident(...)` / `#sym(...)` 是普通语句内的标识符
         * 合成（标签位、操作数位或助记符位），不是元语句。回退两个记号
         * （`#` 与指令名），交给 parse_raw 按普通语句整条收集，后续由
         * subst_tokens 在展开期识别并合成标识符。 */
        p->i -= 2;
        s = parse_raw(p);
    } else {
        return fail(p, kw, "PA022", "unknown directive '%s'", kw->text);
    }

    if (!s) {
        return false;
    }
    *out = s;
    return true;
}

static bool parse_stmt(Parser *p, LangStmt **out) {
    const LangTok *t = cur(p);

    if (t->kind == LANG_TOK_META) {
        return parse_meta_stmt(p, out);
    }
    /* MASM 的 `name = expr` 是等价伪指令，交给汇编层（ADR-0231 D2）；
     * 其它方言仍是 tatum 语言的赋值语句。 */
    if (!p->masm && t->kind == LANG_TOK_IDENT && is_punct(peek(p, 1), "=")) {
        LangStmt *s = parse_assign(p);
        if (!s) {
            return false;
        }
        *out = s;
        return true;
    }
    {
        LangStmt *s = parse_raw(p);
        if (!s) {
            return false;
        }
        *out = s;
        return true;
    }
}

/* 跳过配对的 { ... }（含起止括号）。未闭合时吞到 EOF——恢复必须在
 * 前进，不能指望后面的记号还在。返回 false 表示已达错误上限。 */
static bool skip_brace_group(Parser *p) {
    int depth = 0;

    for (;;) {
        const LangTok *t = cur(p);
        if (t->kind == LANG_TOK_EOF) {
            return true;
        }
        if (is_punct(t, "{")) {
            depth++;
        } else if (is_punct(t, "}")) {
            depth--;
            p->i++;
            if (depth <= 0) {
                return true;
            }
            continue;
        }
        p->i++;
        if (diag_over_limit()) {
            return false;
        }
    }
}

/* 语法错误恢复（ADR-0039 D3）：跳到下一条语句的边界。
 * 边界 = 分隔记号（换行/';'）、所在块的 '}' 或 EOF；'}' 不消耗，
 * 块配对仍由上层 parse_block 判断。失败构造的体（`{ ... }`）整段跳过，
 * 否则 `#if a {` 这种「一个笔误 + 一个体」会再报出一条 `unexpected '}'`。
 * 返回 false 表示已达错误上限。 */
static bool sync_stmt(Parser *p) {
    while (!at_stmt_end(p)) {
        if (is_punct(cur(p), "{")) {
            if (!skip_brace_group(p)) {
                return false;
            }
            continue;
        }
        p->i++;
        if (diag_over_limit()) {
            return false;
        }
    }
    return true;
}

static bool parse_stmt_list(Parser *p, StmtVec *out, bool in_block) {
    for (;;) {
        const LangTok *t;
        LangStmt *s = NULL;

        skip_seps(p);
        t = cur(p);
        if (t->kind == LANG_TOK_EOF) {
            if (in_block) {
                return fail(p, t, "PA011", "missing '}' at end of input");
            }
            return true;
        }
        if (is_punct(t, "}")) {
            if (!in_block) {
                return fail(p, t, "PA023", "unexpected '}'");
            }
            return true;
        }
        if (!parse_stmt(p, &s)) {
            /* 恢复（ADR-0039 D3）：同步到下一条语句的边界，丢弃这条失败
             * 语句后继续——一条失败语句只报一条错误。 */
            if (!sync_stmt(p)) {
                return false;
            }
            continue;
        }
        stmtvec_push(out, s);
    }
}

bool lang_parse(const char *file, LangTokVec *toks, LangModule *out) {
    Parser p;
    StmtVec vec = {NULL, 0, 0};

    lang_module_init(out);
    if (!toks || toks->n == 0) {
        diag_error_c_at("PA001", file, 1, 1, "empty token stream");
        return false;
    }

    /* 词法向量连同所有权移交给模块：AST 的普通语句是它的连续切片，
     * 因此它必须晚于所有语句与 IR 释放（ADR-0038 D1/D5）。调用方随后的
     * lang_tokvec_free 变成空操作，无需改动既有的释放序列。 */
    out->toks = toks->v;
    out->n_toks = toks->n;
    toks->v = NULL;
    toks->n = 0;
    toks->cap = 0;

    p.file = file ? file : "<input>";
    p.v = out->toks;
    p.n = out->n_toks;
    p.i = 0;
    p.borrow_raw = true;
    p.asm86 = false;
    p.nasm = false;
    p.masm = toks->masm != 0;
    /* ADR-0276 D2: module-level expressions only occur in meta-statements,
     * which only exist in the native dialect (ADR-0260 D2), so enabling dotted
     * qualified names here is safe. MASM `base.field` belongs to member-access
     * syntax (ADR-0231 B4) and must stay in the parser's member branch. */
    p.dotted_names = !p.masm;

    int before = diag_error_count();
    if (!parse_stmt_list(&p, &vec, false)) {
        stmtvec_free(&vec);
        return false;
    }

    out->v = vec.v;
    out->n = vec.n;
    /* 恢复后语句列表结构自洽，但只要有错误就不能据此执行（ADR-0039 D1）。 */
    return diag_error_count() == before;
}

/* ---------------- 记号切片入口（执行器使用） ---------------- */

/* 构造以 EOF 结尾的临时记号数组；只做浅拷贝，解析器不释放记号。 */
static void init_slice_parser(const char *file, const LangTok *v, size_t n, LangTok *buf,
                              Parser *p) {
    for (size_t i = 0; i < n; i++) {
        buf[i] = v[i];
    }
    buf[n].kind = LANG_TOK_EOF;
    buf[n].text = "";
    buf[n].line = n ? v[n - 1].line : 1;
    buf[n].col = n ? v[n - 1].col : 1;
    p->file = file ? file : "<input>";
    p->v = buf;
    p->n = n + 1;
    p->i = 0;
    p->borrow_raw = false; /* 切片缓冲是临时的，语句必须自己复制 */
    p->asm86 = false;
    p->masm = false;
    p->nasm = false;
    p->dotted_names = false; /* Slice parsing does not accept dotted qualified names by default (see
                                lang_parse) */
}

static bool parse_expr_slice(const char *file, const LangTok *v, size_t n, LangExpr **out,
                             bool asm86, bool masm, bool nasm) {
    LangTok *buf;
    Parser p;
    LangExpr *e = NULL;

    *out = NULL;
    if (n == 0) {
        diag_error_c_at("PA002", file, 1, 1, "expected expression");
        return false;
    }
    buf = (LangTok *)malloc((n + 1) * sizeof *buf);
    if (!buf) {
        diag_oom();
    }
    init_slice_parser(file, v, n, buf, &p);
    p.asm86 = asm86;
    p.masm = masm;
    p.nasm = nasm;
    if (!parse_expr(&p, &e)) {
        free(buf);
        return false;
    }
    if (cur(&p)->kind != LANG_TOK_EOF) {
        fail(&p, cur(&p), "PA006", "unexpected token '%s' after expression", cur(&p)->text);
        lang_expr_free(e);
        free(buf);
        return false;
    }
    free(buf);
    *out = e;
    return true;
}

bool lang_parse_expr_tokens(const char *file, const LangTok *v, size_t n, LangExpr **out) {
    return parse_expr_slice(file, v, n, out, false, false, false);
}

/* ADR-0276 D2: macro-layer-only expression slice entry point. Its sole
 * difference from lang_parse_expr_tokens is allowing dotted qualified names
 * `A.b.c`; the assembler keeps using the non-qualified entry point so its
 * existing interpretation of `A.b` is unchanged. */
bool lang_parse_expr_tokens_tatum(const char *file, const LangTok *v, size_t n, LangExpr **out) {
    LangTok *buf;
    Parser p;
    LangExpr *e = NULL;

    if (n == 0) {
        diag_error_c_at("PA002", file, 1, 1, "expected expression");
        return false;
    }
    buf = (LangTok *)malloc((n + 1) * sizeof *buf);
    if (!buf) {
        diag_oom();
    }
    init_slice_parser(file, v, n, buf, &p);
    p.dotted_names = true;
    if (!parse_expr(&p, &e)) {
        free(buf);
        return false;
    }
    if (cur(&p)->kind != LANG_TOK_EOF) {
        fail(&p, cur(&p), "PA006", "unexpected token '%s' after expression", cur(&p)->text);
        lang_expr_free(e);
        free(buf);
        return false;
    }
    free(buf);
    *out = e;
    return true;
}

bool lang_parse_expr_tokens_asm86(const char *file, const LangTok *v, size_t n, LangExpr **out) {
    return parse_expr_slice(file, v, n, out, true, false, false);
}

bool lang_parse_expr_tokens_masm(const char *file, const LangTok *v, size_t n, LangExpr **out) {
    return parse_expr_slice(file, v, n, out, true, true, false);
}

bool lang_parse_expr_tokens_nasm(const char *file, const LangTok *v, size_t n, LangExpr **out) {
    return parse_expr_slice(file, v, n, out, false, false, true);
}

/* 解析切片开头的**一个前缀表达式**，把「吃掉几个记号」写给 used，剩下的
 * 记号留给调用方（ADR-0073 D1：`times <count> <statement>` 需要在语句内部
 * 找 count 与 body 的分界）。与 lang_parse_expr_tokens 的差别只有一条：
 * 这里**不要求**吃完整个切片。
 *
 * 表达式解析天然在 body 的首记号处停下——`510 - ($ - $$) db 0` 里 `)`
 * 之后紧跟标识符 `db`，没有任何运算符把它接进表达式；`3 nop` 同理。 */
bool lang_parse_expr_prefix(const char *file, const LangTok *v, size_t n, LangExpr **out,
                            size_t *used) {
    LangTok *buf;
    Parser p;
    LangExpr *e = NULL;

    *out = NULL;
    if (used) {
        *used = 0;
    }
    if (n == 0) {
        diag_error_c_at("PA002", file, 1, 1, "expected expression");
        return false;
    }
    buf = (LangTok *)malloc((n + 1) * sizeof *buf);
    if (!buf) {
        diag_oom();
    }
    init_slice_parser(file, v, n, buf, &p);
    if (!parse_expr(&p, &e)) {
        free(buf);
        return false;
    }
    if (used) {
        *used = p.i;
    }
    free(buf);
    *out = e;
    return true;
}

bool lang_parse_stmt_tokens(const char *file, const LangTok *v, size_t n, LangStmt **out) {
    LangTok *buf;
    Parser p;
    LangStmt *s = NULL;

    *out = NULL;
    if (n == 0) {
        diag_error_c_at("PA003", file, 1, 1, "expected statement");
        return false;
    }
    buf = (LangTok *)malloc((n + 1) * sizeof *buf);
    if (!buf) {
        diag_oom();
    }
    init_slice_parser(file, v, n, buf, &p);
    if (!parse_stmt(&p, &s)) {
        free(buf);
        return false;
    }
    if (cur(&p)->kind != LANG_TOK_EOF) {
        fail(&p, cur(&p), "PA005", "unexpected token '%s' after statement", cur(&p)->text);
        lang_stmt_free(s);
        free(buf);
        return false;
    }
    free(buf);
    *out = s;
    return true;
}
