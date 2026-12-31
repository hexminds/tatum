/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "link_internal.h"

#include "alloc.h"
#include "diag.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* link_script.c: declarative linker script subset and --keep-section
 * (ADR-0279 / TC-463). Supports ENTRY, SECTIONS with explicit VMA/AT(LMA)/
 * ALIGN(N), input patterns, location-counter and symbol assignments, plus
 * script ELF64/ELF32 and flat-binary output paths. */

enum {
    SHF_WRITE = 0x1,
    SHF_ALLOC = 0x2,
    SHF_EXECINSTR = 0x4,
    PT_LOAD = 1,
    PT_GNU_STACK = 0x6474E551,
    PF_X = 0x1,
    PF_W = 0x2,
    PF_R = 0x4,
    SHT_PROGBITS = 1,
    SHT_STRTAB = 3,
    SHT_NOBITS = 8
};

/* ---------------- AST ---------------- */

static void *script_alloc(size_t n) {
    void *p = tatum_xmalloc(n);
    memset(p, 0, n);
    return p;
}

typedef enum { EX_NUM, EX_DOT, EX_SYM, EX_UNARY, EX_BIN, EX_ALIGN } ExprKind;

typedef struct Expr {
    ExprKind kind;
    uint64_t op; /* EX_NUM / EX_UNARY / EX_BIN */
    char *sym;
    struct Expr *a, *b;
} Expr;

typedef struct {
    char *name;
    uint64_t value;
} ScriptSym;

typedef struct {
    Expr *vma;
    Expr *lma;
    Expr *align;
    int vma_line, lma_line, align_line;
} OutAttr;

typedef enum { IT_INPUT, IT_ASSIGN } ItemKind;

typedef struct ScriptItem {
    ItemKind kind;
    int line;
    char **patterns;
    size_t n_patterns;
    char *sym; /* NULL = "." */
    Expr *expr;
    struct ScriptItem *next;
} ScriptItem;

typedef struct ScriptStmt {
    bool is_assign;
    int line;
    char *sym; /* NULL = "." for assignments */
    Expr *expr;
    char *name; /* output section name */
    OutAttr attr;
    ScriptItem *items;
    int out_idx; /* -1 until pre-created */
    struct ScriptStmt *next;
} ScriptStmt;

struct LinkScript {
    char *path;
    char *entry;
    int entry_line;
    bool has_sections;
    ScriptStmt *stmts, *stmts_tail;
    ScriptSym *syms;
    size_t n_syms, cap_syms;
};

/* ---------------- Lexer ---------------- */

typedef enum {
    TK_EOF,
    TK_NUM,
    TK_IDENT,
    TK_STAR,
    TK_SLASH,
    TK_PERCENT,
    TK_PLUS,
    TK_MINUS,
    TK_SHL,
    TK_SHR,
    TK_AMP,
    TK_CARET,
    TK_PIPE,
    TK_LPAREN,
    TK_RPAREN,
    TK_LBRACE,
    TK_RBRACE,
    TK_COLON,
    TK_SEMI,
    TK_EQ
} TokKind;

typedef struct {
    TokKind kind;
    uint64_t num;
    char *text;
    int line;
} Token;

typedef struct {
    Token *toks;
    size_t n, cap;
    const char *path;
} TokList;

static void tok_add(TokList *t, TokKind kind, const char *text, size_t len, uint64_t num,
                    int line) {
    if (t->n == t->cap) {
        size_t cap = t->cap ? t->cap * 2 : 64;
        t->toks = (Token *)tatum_xrealloc(t->toks, cap * sizeof *t->toks);
        t->cap = cap;
    }
    Token *tk = &t->toks[t->n++];
    memset(tk, 0, sizeof *tk);
    tk->kind = kind;
    tk->num = num;
    tk->line = line;
    if (text && len) {
        tk->text = (char *)tatum_xmalloc(len + 1);
        memcpy(tk->text, text, len);
        tk->text[len] = '\0';
    }
}

static void tok_free(TokList *t) {
    for (size_t i = 0; i < t->n; i++) {
        free(t->toks[i].text);
    }
    free(t->toks);
    memset(t, 0, sizeof *t);
}

static bool is_ident_start(unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' || c == '.';
}

static bool is_ident_cont(unsigned char c) { return is_ident_start(c) || (c >= '0' && c <= '9'); }

static bool script_lex(const char *path, const char *text, TokList *out) {
    out->path = path;
    size_t i = 0;
    int line = 1;
    while (text[i]) {
        unsigned char c = (unsigned char)text[i];
        if (c == '\n') {
            line++;
            i++;
            continue;
        }
        if (c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v') {
            i++;
            continue;
        }
        if (c == '/' && text[i + 1] == '*') {
            i += 2;
            bool closed = false;
            while (text[i]) {
                if (text[i] == '\n') {
                    line++;
                }
                if (text[i] == '*' && text[i + 1] == '/') {
                    i += 2;
                    closed = true;
                    break;
                }
                i++;
            }
            if (!closed) {
                diag_error_c("LK031", path, line, "unterminated comment in linker script");
                return false;
            }
            continue;
        }
        if (c >= '0' && c <= '9') {
            size_t start = i;
            int base = 10;
            if (c == '0' && (text[i + 1] == 'x' || text[i + 1] == 'X')) {
                base = 16;
                i += 2;
                if (!isxdigit((unsigned char)text[i])) {
                    diag_error_c("LK031", path, line, "invalid hexadecimal literal");
                    return false;
                }
            }
            while (isalnum((unsigned char)text[i])) {
                i++;
            }
            errno = 0;
            char *end = NULL;
            uint64_t v = strtoull(text + start, &end, base);
            if (errno == ERANGE || end != text + i ||
                (base == 10 && (text[start] == '0' && i - start > 1))) {
                diag_error_c("LK031", path, line, "invalid integer literal in linker script");
                return false;
            }
            tok_add(out, TK_NUM, NULL, 0, v, line);
            continue;
        }
        if (is_ident_start(c)) {
            size_t start = i;
            while (is_ident_cont((unsigned char)text[i])) {
                i++;
            }
            tok_add(out, TK_IDENT, text + start, i - start, 0, line);
            continue;
        }
        TokKind kind = TK_EOF;
        size_t len = 1;
        switch (c) {
        case '*':
            kind = TK_STAR;
            break;
        case '/':
            kind = TK_SLASH;
            break;
        case '%':
            kind = TK_PERCENT;
            break;
        case '+':
            kind = TK_PLUS;
            break;
        case '-':
            kind = TK_MINUS;
            break;
        case '<':
            if (text[i + 1] == '<') {
                kind = TK_SHL;
                len = 2;
            }
            break;
        case '>':
            if (text[i + 1] == '>') {
                kind = TK_SHR;
                len = 2;
            }
            break;
        case '&':
            kind = TK_AMP;
            break;
        case '^':
            kind = TK_CARET;
            break;
        case '|':
            kind = TK_PIPE;
            break;
        case '(':
            kind = TK_LPAREN;
            break;
        case ')':
            kind = TK_RPAREN;
            break;
        case '{':
            kind = TK_LBRACE;
            break;
        case '}':
            kind = TK_RBRACE;
            break;
        case ':':
            kind = TK_COLON;
            break;
        case ';':
            kind = TK_SEMI;
            break;
        case '=':
            kind = TK_EQ;
            break;
        default:
            break;
        }
        if (kind == TK_EOF) {
            diag_error_c("LK031", path, line, "unexpected character '%c' in linker script", c);
            return false;
        }
        tok_add(out, kind, NULL, 0, 0, line);
        i += len;
    }
    tok_add(out, TK_EOF, NULL, 0, 0, line);
    return true;
}

/* ---------------- AST helpers ---------------- */

static Expr *expr_new(ExprKind kind) {
    Expr *e = (Expr *)script_alloc(sizeof *e);
    e->kind = kind;
    return e;
}

static void expr_free(Expr *e) {
    if (!e) {
        return;
    }
    free(e->sym);
    expr_free(e->a);
    expr_free(e->b);
    free(e);
}

static void item_free(ScriptItem *it) {
    while (it) {
        ScriptItem *next = it->next;
        for (size_t i = 0; i < it->n_patterns; i++) {
            free(it->patterns[i]);
        }
        free(it->patterns);
        free(it->sym);
        expr_free(it->expr);
        free(it);
        it = next;
    }
}

static void stmt_free(ScriptStmt *st) {
    while (st) {
        ScriptStmt *next = st->next;
        free(st->sym);
        free(st->name);
        expr_free(st->attr.vma);
        expr_free(st->attr.lma);
        expr_free(st->attr.align);
        item_free(st->items);
        free(st);
        st = next;
    }
}

void link_script_free(LinkScript *s) {
    if (!s) {
        return;
    }
    free(s->path);
    free(s->entry);
    stmt_free(s->stmts);
    for (size_t i = 0; i < s->n_syms; i++) {
        free(s->syms[i].name);
    }
    free(s->syms);
    free(s);
}

static void script_sym_set(LinkScript *s, const char *name, uint64_t value) {
    for (size_t i = 0; i < s->n_syms; i++) {
        if (strcmp(s->syms[i].name, name) == 0) {
            s->syms[i].value = value;
            return;
        }
    }
    if (s->n_syms == s->cap_syms) {
        size_t cap = s->cap_syms ? s->cap_syms * 2 : 16;
        s->syms = (ScriptSym *)tatum_xrealloc(s->syms, cap * sizeof *s->syms);
        s->cap_syms = cap;
    }
    s->syms[s->n_syms].name = str_dup(name);
    s->syms[s->n_syms].value = value;
    s->n_syms++;
}

static bool script_sym_get(const LinkScript *s, const char *name, uint64_t *out) {
    for (size_t i = 0; i < s->n_syms; i++) {
        if (strcmp(s->syms[i].name, name) == 0) {
            *out = s->syms[i].value;
            return true;
        }
    }
    return false;
}

/* ---------------- Expression evaluator ---------------- */

static uint64_t align_up64(uint64_t v, uint64_t a) {
    if (a <= 1) {
        return v;
    }
    uint64_t r = v % a;
    return r ? v + (a - r) : v;
}

static bool eval_expr(const LinkScript *s, const Expr *e, uint64_t dot, int line, uint64_t *out) {
    uint64_t a = 0, b = 0;
    switch (e->kind) {
    case EX_NUM:
        *out = e->op;
        return true;
    case EX_DOT:
        *out = dot;
        return true;
    case EX_SYM:
        if (!script_sym_get(s, e->sym, out)) {
            diag_error_c("LK032", s->path, line, "undefined script symbol '%s'", e->sym);
            return false;
        }
        return true;
    case EX_UNARY:
        if (!eval_expr(s, e->a, dot, line, &a)) {
            return false;
        }
        *out = e->op == TK_MINUS ? (uint64_t)0 - a : a;
        return true;
    case EX_ALIGN:
        if (!eval_expr(s, e->a, dot, line, &a)) {
            return false;
        }
        if (a == 0 || (a & (a - 1)) != 0) {
            diag_error_c("LK032", s->path, line, "ALIGN requires a positive power of two");
            return false;
        }
        *out = align_up64(dot, a);
        return true;
    case EX_BIN:
        if (!eval_expr(s, e->a, dot, line, &a) || !eval_expr(s, e->b, dot, line, &b)) {
            return false;
        }
        switch ((TokKind)e->op) {
        case TK_PLUS:
            *out = a + b;
            return true;
        case TK_MINUS:
            *out = a - b;
            return true;
        case TK_STAR:
            *out = a * b;
            return true;
        case TK_SLASH:
            if (!b) {
                diag_error_c("LK032", s->path, line,
                             "division by zero in linker script expression");
                return false;
            }
            *out = a / b;
            return true;
        case TK_PERCENT:
            if (!b) {
                diag_error_c("LK032", s->path, line, "modulo by zero in linker script expression");
                return false;
            }
            *out = a % b;
            return true;
        case TK_SHL:
            *out = b >= 64 ? 0 : a << b;
            return true;
        case TK_SHR:
            *out = b >= 64 ? 0 : a >> b;
            return true;
        case TK_AMP:
            *out = a & b;
            return true;
        case TK_CARET:
            *out = a ^ b;
            return true;
        case TK_PIPE:
            *out = a | b;
            return true;
        default:
            break;
        }
        break;
    default:
        break;
    }
    diag_error_c("LK031", s->path, line, "invalid linker script expression");
    return false;
}

/* 常量折叠（不报诊断）：仅当表达式完全由字面量组成时成功。 */
static bool const_fold(const Expr *e, uint64_t *out) {
    uint64_t a = 0, b = 0;
    if (!e) {
        return false;
    }
    switch (e->kind) {
    case EX_NUM:
        *out = e->op;
        return true;
    case EX_UNARY:
        if (!const_fold(e->a, &a)) {
            return false;
        }
        *out = e->op == TK_MINUS ? (uint64_t)0 - a : a;
        return true;
    case EX_BIN:
        if (!const_fold(e->a, &a) || !const_fold(e->b, &b)) {
            return false;
        }
        switch ((TokKind)e->op) {
        case TK_PLUS:
            *out = a + b;
            return true;
        case TK_MINUS:
            *out = a - b;
            return true;
        case TK_STAR:
            *out = a * b;
            return true;
        case TK_SLASH:
            if (!b) {
                return false;
            }
            *out = a / b;
            return true;
        case TK_PERCENT:
            if (!b) {
                return false;
            }
            *out = a % b;
            return true;
        case TK_SHL:
            *out = b >= 64 ? 0 : a << b;
            return true;
        case TK_SHR:
            *out = b >= 64 ? 0 : a >> b;
            return true;
        case TK_AMP:
            *out = a & b;
            return true;
        case TK_CARET:
            *out = a ^ b;
            return true;
        case TK_PIPE:
            *out = a | b;
            return true;
        default:
            return false;
        }
    default:
        return false;
    }
}

/* ---------------- Parser ---------------- */

typedef struct {
    TokList *toks;
    size_t pos;
    const char *path;
} Parser;

static Token *peek(Parser *p) { return &p->toks->toks[p->pos]; }
static Token *peek2(Parser *p) {
    return p->pos + 1 < p->toks->n ? &p->toks->toks[p->pos + 1] : peek(p);
}
static Token *next(Parser *p) {
    Token *t = peek(p);
    if (t->kind != TK_EOF) {
        p->pos++;
    }
    return t;
}

static bool expect(Parser *p, TokKind kind, const char *what) {
    Token *t = peek(p);
    if (t->kind != kind) {
        diag_error_c("LK031", p->path, t->line, "expected %s in linker script", what);
        return false;
    }
    next(p);
    return true;
}

static int bin_prec(TokKind k) {
    switch (k) {
    case TK_PIPE:
        return 1;
    case TK_CARET:
        return 2;
    case TK_AMP:
        return 3;
    case TK_SHL:
    case TK_SHR:
        return 4;
    case TK_PLUS:
    case TK_MINUS:
        return 5;
    case TK_STAR:
    case TK_SLASH:
    case TK_PERCENT:
        return 6;
    default:
        return 0;
    }
}

static Expr *parse_expr(Parser *p, int min_prec);

static Expr *parse_primary(Parser *p) {
    Token *t = peek(p);
    if (t->kind == TK_NUM) {
        next(p);
        Expr *e = expr_new(EX_NUM);
        e->op = t->num;
        return e;
    }
    if (t->kind == TK_LPAREN) {
        next(p);
        Expr *e = parse_expr(p, 1);
        if (!e || !expect(p, TK_RPAREN, "')'")) {
            expr_free(e);
            return NULL;
        }
        return e;
    }
    if (t->kind == TK_IDENT) {
        if (strcmp(t->text, "ALIGN") == 0 && peek2(p)->kind == TK_LPAREN) {
            next(p);
            next(p);
            Expr *inner = parse_expr(p, 1);
            if (!inner || !expect(p, TK_RPAREN, "')'")) {
                expr_free(inner);
                return NULL;
            }
            Expr *e = expr_new(EX_ALIGN);
            e->a = inner;
            return e;
        }
        next(p);
        Expr *e = expr_new(strcmp(t->text, ".") == 0 ? EX_DOT : EX_SYM);
        if (e->kind == EX_SYM) {
            e->sym = str_dup(t->text);
        }
        return e;
    }
    diag_error_c("LK031", p->path, t->line, "unexpected token in linker script expression");
    return NULL;
}

static Expr *parse_unary(Parser *p) {
    Token *t = peek(p);
    if (t->kind == TK_PLUS || t->kind == TK_MINUS) {
        TokKind op = t->kind;
        next(p);
        Expr *a = parse_unary(p);
        if (!a) {
            return NULL;
        }
        Expr *e = expr_new(EX_UNARY);
        e->op = (uint64_t)op;
        e->a = a;
        return e;
    }
    return parse_primary(p);
}

static Expr *parse_expr(Parser *p, int min_prec) {
    Expr *lhs = parse_unary(p);
    if (!lhs) {
        return NULL;
    }
    for (;;) {
        TokKind op = peek(p)->kind;
        int prec = bin_prec(op);
        if (prec < min_prec) {
            break;
        }
        int line = peek(p)->line;
        next(p);
        Expr *rhs = parse_expr(p, prec + 1);
        if (!rhs) {
            expr_free(lhs);
            return NULL;
        }
        Expr *e = expr_new(EX_BIN);
        e->op = (uint64_t)op;
        e->a = lhs;
        e->b = rhs;
        lhs = e;
        (void)line;
    }
    return lhs;
}

static bool is_assign_start(const Parser *p) {
    const Token *t = peek((Parser *)p);
    if (t->kind != TK_IDENT) {
        return false;
    }
    return peek2((Parser *)p)->kind == TK_EQ;
}

static bool parse_assignment(Parser *p, char **sym_out, Expr **expr_out, int *line_out) {
    Token *t = next(p);
    *line_out = t->line;
    *sym_out = strcmp(t->text, ".") == 0 ? NULL : str_dup(t->text);
    if (!expect(p, TK_EQ, "'='")) {
        free(*sym_out);
        *sym_out = NULL;
        return false;
    }
    *expr_out = parse_expr(p, 1);
    if (!*expr_out || !expect(p, TK_SEMI, "';'")) {
        free(*sym_out);
        *sym_out = NULL;
        expr_free(*expr_out);
        *expr_out = NULL;
        return false;
    }
    return true;
}

static bool parse_pattern_list(Parser *p, ScriptItem *it) {
    /* Already consumed '*' and '('; parse patterns until ')'. */
    for (;;) {
        Token *t = peek(p);
        if (t->kind == TK_STAR && peek2(p)->kind == TK_RPAREN) {
            next(p);
            if (it->n_patterns == it->n_patterns) {
                /* append "*" below */
            }
            char **arr = (char **)tatum_xrealloc(it->patterns, (it->n_patterns + 1) * sizeof *arr);
            it->patterns = arr;
            it->patterns[it->n_patterns++] = str_dup("*");
            if (!expect(p, TK_RPAREN, "')'")) {
                return false;
            }
            return true;
        }
        if (t->kind != TK_IDENT) {
            diag_error_c("LK031", p->path, t->line, "expected input section pattern");
            return false;
        }
        size_t len = strlen(t->text);
        bool wildcard = peek2(p)->kind == TK_STAR;
        char *pat = (char *)tatum_xmalloc(len + (wildcard ? 2 : 1));
        memcpy(pat, t->text, len);
        if (wildcard) {
            pat[len] = '*';
            pat[len + 1] = '\0';
        } else {
            pat[len] = '\0';
        }
        next(p);
        if (wildcard) {
            next(p);
        }
        char **arr = (char **)tatum_xrealloc(it->patterns, (it->n_patterns + 1) * sizeof *arr);
        it->patterns = arr;
        it->patterns[it->n_patterns++] = pat;
        if (peek(p)->kind == TK_RPAREN) {
            next(p);
            return true;
        }
    }
}

static bool parse_items(Parser *p, ScriptStmt *st) {
    ScriptItem **tail = &st->items;
    for (;;) {
        Token *t = peek(p);
        if (t->kind == TK_RBRACE) {
            next(p);
            return true;
        }
        if (t->kind == TK_EOF) {
            diag_error_c("LK031", p->path, t->line, "unterminated output section block");
            return false;
        }
        ScriptItem *it = (ScriptItem *)script_alloc(sizeof *it);
        it->line = t->line;
        if (t->kind == TK_STAR && peek2(p)->kind == TK_LPAREN) {
            it->kind = IT_INPUT;
            next(p);
            next(p);
            if (!parse_pattern_list(p, it)) {
                item_free(it);
                return false;
            }
        } else if (is_assign_start(p)) {
            it->kind = IT_ASSIGN;
            if (!parse_assignment(p, &it->sym, &it->expr, &it->line)) {
                item_free(it);
                return false;
            }
        } else {
            diag_error_c("LK031", p->path, t->line, "unexpected item in output section");
            item_free(it);
            return false;
        }
        *tail = it;
        tail = &it->next;
    }
}

static bool parse_outsec(Parser *p, ScriptStmt *st) {
    st->line = peek(p)->line;
    Token *name = next(p);
    st->name = str_dup(name->text);
    for (;;) {
        Token *t = peek(p);
        if (t->kind == TK_COLON) {
            next(p);
            break;
        }
        if (t->kind == TK_IDENT && strcmp(t->text, "AT") == 0 && peek2(p)->kind == TK_LPAREN) {
            if (st->attr.lma) {
                diag_error_c("LK032", p->path, t->line, "duplicate AT() attribute");
                return false;
            }
            st->attr.lma_line = t->line;
            next(p);
            next(p);
            st->attr.lma = parse_expr(p, 1);
            if (!st->attr.lma || !expect(p, TK_RPAREN, "')'")) {
                return false;
            }
            continue;
        }
        if (t->kind == TK_IDENT && strcmp(t->text, "ALIGN") == 0 && peek2(p)->kind == TK_LPAREN) {
            if (st->attr.align) {
                diag_error_c("LK032", p->path, t->line, "duplicate ALIGN() attribute");
                return false;
            }
            st->attr.align_line = t->line;
            next(p);
            next(p);
            st->attr.align = parse_expr(p, 1);
            if (!st->attr.align || !expect(p, TK_RPAREN, "')'")) {
                return false;
            }
            uint64_t av = 0;
            if (const_fold(st->attr.align, &av) && (av == 0 || (av & (av - 1)) != 0)) {
                diag_error_c("LK032", p->path, st->attr.align_line,
                             "ALIGN requires a positive power of two");
                return false;
            }
            continue;
        }
        if (st->attr.vma) {
            diag_error_c("LK032", p->path, t->line, "duplicate VMA expression in output section");
            return false;
        }
        st->attr.vma_line = t->line;
        st->attr.vma = parse_expr(p, 1);
        if (!st->attr.vma) {
            return false;
        }
    }
    if (!expect(p, TK_LBRACE, "'{'")) {
        return false;
    }
    return parse_items(p, st);
}

static bool parse_sections(Parser *p, LinkScript *s) {
    if (s->has_sections) {
        diag_error_c("LK032", p->path, peek(p)->line, "duplicate SECTIONS command");
        return false;
    }
    s->has_sections = true;
    next(p); /* SECTIONS */
    if (!expect(p, TK_LBRACE, "'{'")) {
        return false;
    }
    for (;;) {
        Token *t = peek(p);
        if (t->kind == TK_RBRACE) {
            next(p);
            return true;
        }
        if (t->kind == TK_EOF) {
            diag_error_c("LK031", p->path, t->line, "unterminated SECTIONS block");
            return false;
        }
        ScriptStmt *st = (ScriptStmt *)script_alloc(sizeof *st);
        st->line = t->line;
        st->out_idx = -1;
        if (is_assign_start(p)) {
            st->is_assign = true;
            if (!parse_assignment(p, &st->sym, &st->expr, &st->line)) {
                stmt_free(st);
                return false;
            }
        } else if (t->kind == TK_IDENT) {
            st->is_assign = false;
            if (!parse_outsec(p, st)) {
                stmt_free(st);
                return false;
            }
            for (ScriptStmt *o = s->stmts; o; o = o->next) {
                if (!o->is_assign && strcmp(o->name, st->name) == 0) {
                    diag_error_c("LK032", p->path, st->line, "duplicate output section '%s'",
                                 st->name);
                    stmt_free(st);
                    return false;
                }
            }
        } else {
            diag_error_c("LK031", p->path, t->line, "unexpected token in SECTIONS block");
            stmt_free(st);
            return false;
        }
        if (s->stmts_tail) {
            s->stmts_tail->next = st;
        } else {
            s->stmts = st;
        }
        s->stmts_tail = st;
    }
}

static bool parse_script(Parser *p, LinkScript *s) {
    for (;;) {
        Token *t = peek(p);
        if (t->kind == TK_EOF) {
            break;
        }
        if (t->kind != TK_IDENT) {
            diag_error_c("LK031", p->path, t->line, "unexpected top-level token in linker script");
            return false;
        }
        if (strcmp(t->text, "ENTRY") == 0) {
            if (s->entry) {
                diag_error_c("LK032", p->path, t->line, "duplicate ENTRY command");
                return false;
            }
            s->entry_line = t->line;
            next(p);
            if (!expect(p, TK_LPAREN, "'(' after ENTRY")) {
                return false;
            }
            Token *sym = peek(p);
            if (sym->kind != TK_IDENT) {
                diag_error_c("LK031", p->path, sym->line, "expected symbol in ENTRY()");
                return false;
            }
            s->entry = str_dup(sym->text);
            next(p);
            if (!expect(p, TK_RPAREN, "')' after ENTRY")) {
                return false;
            }
        } else if (strcmp(t->text, "SECTIONS") == 0) {
            if (!parse_sections(p, s)) {
                return false;
            }
        } else {
            diag_error_c("LK031", p->path, t->line, "unknown top-level command '%s'", t->text);
            return false;
        }
    }
    if (!s->has_sections) {
        diag_error_c("LK032", p->path, peek(p)->line, "missing SECTIONS command in linker script");
        return false;
    }
    return true;
}

bool link_script_parse_mem(const char *path, const char *text, LinkScript **out) {
    *out = NULL;
    LinkScript *s = (LinkScript *)script_alloc(sizeof *s);
    s->path = str_dup(path ? path : "<script>");
    TokList toks;
    memset(&toks, 0, sizeof toks);
    Parser p;
    memset(&p, 0, sizeof p);
    bool ok = script_lex(s->path, text ? text : "", &toks) && (p.toks = &toks, true);
    if (ok) {
        p.path = s->path;
        ok = parse_script(&p, s);
    }
    tok_free(&toks);
    if (!ok) {
        link_script_free(s);
        return false;
    }
    *out = s;
    return true;
}

bool link_script_load(const char *path, LinkImage *img) {
    FILE *f = fopen_utf8(path, "rb");
    if (!f) {
        diag_error_c("LK031", path, 0, "cannot open linker script");
        return false;
    }
    size_t cap = 4096, len = 0;
    char *buf = (char *)tatum_xmalloc(cap);
    for (;;) {
        if (len + 4096 + 1 > cap) {
            cap *= 2;
            buf = (char *)tatum_xrealloc(buf, cap);
        }
        size_t got = fread(buf + len, 1, cap - len - 1, f);
        len += got;
        if (got == 0) {
            break;
        }
    }
    bool ferr = ferror(f) != 0;
    fclose(f);
    buf[len] = '\0';
    LinkScript *s = NULL;
    bool ok = !ferr && link_script_parse_mem(path, buf, &s);
    free(buf);
    if (!ok) {
        return false;
    }
    link_script_attach(img, s);
    return true;
}

void link_script_attach(LinkImage *img, LinkScript *s) {
    link_script_free(img->script);
    img->script = s;
    img->script_mode = s != NULL;
}

const char *link_script_entry(const LinkScript *s) { return s ? s->entry : NULL; }
bool link_script_has_entry(const LinkScript *s) { return s && s->entry != NULL; }
size_t link_script_outsec_count(const LinkScript *s) {
    size_t n = 0;
    for (ScriptStmt *st = s ? s->stmts : NULL; st; st = st->next) {
        if (!st->is_assign) {
            n++;
        }
    }
    return n;
}

const char *link_script_outsec_name(const LinkScript *s, size_t idx) {
    size_t n = 0;
    for (ScriptStmt *st = s ? s->stmts : NULL; st; st = st->next) {
        if (!st->is_assign) {
            if (n == idx) {
                return st->name;
            }
            n++;
        }
    }
    return NULL;
}

bool link_script_eval(const LinkScript *s, const char *expr, uint64_t dot, uint64_t *out) {
    if (!s || !expr) {
        return false;
    }
    TokList toks;
    memset(&toks, 0, sizeof toks);
    Parser p;
    memset(&p, 0, sizeof p);
    p.path = s->path;
    bool ok = script_lex(s->path, expr, &toks);
    if (ok) {
        p.toks = &toks;
        Expr *e = parse_expr(&p, 1);
        ok = e != NULL && peek(&p)->kind == TK_EOF;
        if (ok) {
            ok = eval_expr(s, e, dot, peek(&p)->line, out);
        }
        expr_free(e);
    }
    tok_free(&toks);
    return ok;
}

/* ---------------- --keep-section and routing ---------------- */

bool link_keep_stem(const char *name, char *out, size_t cap) {
    if (!name || !cap) {
        return false;
    }
    size_t pos = 0;
    size_t start = name[0] == '.' ? 1 : 0;
    for (size_t i = start; name[i] && pos + 1 < cap; i++) {
        unsigned char c = (unsigned char)name[i];
        out[pos++] =
            ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')
                ? (char)c
                : '_';
    }
    out[pos] = '\0';
    return pos > 0;
}

bool link_keep_validate_stems(const LinkImage *img) {
    char stems[64][256];
    for (size_t i = 0; i < img->n_keep_section; i++) {
        char stem[256];
        if (!link_keep_stem(img->keep_section[i], stem, sizeof stem)) {
            diag_error_c("LK032", "tatum-link", 0, "invalid --keep-section name '%s'",
                         img->keep_section[i]);
            return false;
        }
        for (size_t k = 0; k < i && k < 64; k++) {
            if (strcmp(stems[k], stem) == 0) {
                diag_error_c("LK032", "tatum-link", 0,
                             "--keep-section names '%s' and '%s' share boundary stem '%s'",
                             img->keep_section[k], img->keep_section[i], stem);
                return false;
            }
        }
        if (i < 64) {
            strcpy(stems[i], stem);
        }
    }
    return true;
}

bool link_keep_section_add(LinkImage *img, const char *name) {
    if (!name || !name[0] || strlen(name) > 255) {
        diag_error_c("LK009", "tatum-link", 0, "invalid --keep-section name");
        return false;
    }
    for (const char *p = name; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c <= ' ' || c == 0x7F) {
            diag_error_c("LK009", "tatum-link", 0, "invalid --keep-section name '%s'", name);
            return false;
        }
    }
    for (size_t i = 0; i < img->n_keep_section; i++) {
        if (strcmp(img->keep_section[i], name) == 0) {
            return true;
        }
    }
    char **arr =
        (char **)tatum_xrealloc(img->keep_section, (img->n_keep_section + 1) * sizeof *arr);
    img->keep_section = arr;
    img->keep_section[img->n_keep_section++] = str_dup(name);
    return true;
}

bool link_keep_boundary_name(const LinkImage *img, const char *name) {
    if (!img || !name) {
        return false;
    }
    const char *dir = NULL;
    if (strncmp(name, "__start_", 8) == 0) {
        dir = name + 8;
    } else if (strncmp(name, "__stop_", 7) == 0) {
        dir = name + 7;
    } else {
        return false;
    }
    char stem[256];
    for (size_t i = 0; i < img->n_keep_section; i++) {
        if (link_keep_stem(img->keep_section[i], stem, sizeof stem) && strcmp(stem, dir) == 0) {
            return true;
        }
    }
    return false;
}

bool link_sec_keep_name(const LinkImage *img, const char *name) {
    if (!name) {
        return false;
    }
    if (strcmp(name, ".tatum.symtab") == 0 || strcmp(name, ".tatum.strtab") == 0 ||
        strcmp(name, ".eh_frame") == 0) {
        return true;
    }
    for (size_t i = 0; i < img->n_section_first; i++) {
        if (strcmp(img->section_first[i], name) == 0) {
            return true;
        }
    }
    for (size_t i = 0; i < img->n_keep_section; i++) {
        if (strcmp(img->keep_section[i], name) == 0) {
            return true;
        }
    }
    return false;
}

static bool pattern_match(const char *pat, const char *name) {
    if (!pat || !name) {
        return false;
    }
    size_t n = strlen(pat);
    if (n == 1 && pat[0] == '*') {
        return true;
    }
    if (n > 1 && pat[n - 1] == '*') {
        return strncmp(name, pat, n - 1) == 0;
    }
    return strcmp(name, pat) == 0;
}

int link_script_route(const LinkImage *img, const char *in_name, const char *canon) {
    if (!img || !img->script) {
        return -1;
    }
    for (ScriptStmt *st = img->script->stmts; st; st = st->next) {
        if (st->is_assign) {
            continue;
        }
        for (ScriptItem *it = st->items; it; it = it->next) {
            if (it->kind != IT_INPUT) {
                continue;
            }
            for (size_t k = 0; k < it->n_patterns; k++) {
                if (pattern_match(it->patterns[k], in_name)) {
                    return st->out_idx;
                }
            }
        }
    }
    if (canon) {
        for (ScriptStmt *st = img->script->stmts; st; st = st->next) {
            if (!st->is_assign && strcmp(st->name, canon) == 0) {
                return st->out_idx;
            }
        }
    }
    return -1;
}

bool link_script_claim(LinkImage *img, int out_idx, uint32_t flags, uint32_t align, bool bss) {
    if (out_idx < 0 || (size_t)out_idx >= img->n_secs) {
        return false;
    }
    LinkOutSection *s = &img->secs[out_idx];
    uint8_t kind = bss ? 2 : 1;
    if (s->claimed != 0 && s->claimed != kind) {
        diag_error_c("LK032", "tatum-link", 0,
                     "output section '%s' mixes PROGBITS and NOBITS inputs", s->name);
        return false;
    }
    s->claimed = kind;
    s->bss = bss;
    s->flags |= flags | SHF_ALLOC;
    if (align > s->align) {
        s->align = align;
    }
    return true;
}

bool link_script_precreate(LinkImage *img) {
    if (!img->script) {
        return true;
    }
    for (ScriptStmt *st = img->script->stmts; st; st = st->next) {
        if (st->is_assign) {
            continue;
        }
        st->out_idx = link_section_find_or_add(img, st->name, SHF_ALLOC, 1, false);
        if (st->out_idx < 0) {
            return false;
        }
        img->secs[st->out_idx].vma = 0;
        img->secs[st->out_idx].lma = 0;
    }
    return true;
}

uint64_t link_sec_vma(const LinkImage *img, int sec) {
    if (!img || sec < 0 || (size_t)sec >= img->n_secs) {
        return 0;
    }
    return img->script_mode ? img->secs[sec].vma : img->image_base + img->secs[sec].rva;
}

uint64_t link_sec_lma(const LinkImage *img, int sec) {
    if (!img || sec < 0 || (size_t)sec >= img->n_secs) {
        return 0;
    }
    return img->script_mode ? img->secs[sec].lma
                            : (img->has_lma ? img->lma_base : img->image_base) + img->secs[sec].rva;
}

uint64_t link_sym_vma(const LinkImage *img, const LinkSym *sym) {
    if (!sym || sym->sec == -2) {
        return sym ? sym->off : 0;
    }
    return sym && sym->sec >= 0 ? link_sec_vma(img, sym->sec) + sym->off : 0;
}

/* ---------------- Script layout ---------------- */

static bool is_script_outsec(const LinkImage *img, int idx) {
    for (ScriptStmt *st = img->script->stmts; st; st = st->next) {
        if (!st->is_assign && st->out_idx == idx) {
            return true;
        }
    }
    return false;
}

static bool script_range_ok(const LinkOutSection *a, const LinkOutSection *b) {
    if (a->size == 0 || b->size == 0) {
        return true;
    }
    if (a->vma < b->vma) {
        return b->vma - a->vma >= a->size;
    }
    return a->vma - b->vma >= b->size;
}

static bool script_lma_ok(const LinkOutSection *a, const LinkOutSection *b) {
    if (a->size == 0 || b->size == 0) {
        return true;
    }
    if (a->lma < b->lma) {
        return b->lma - a->lma >= a->size;
    }
    return a->lma - b->lma >= b->size;
}

static int find_outsec_stmt(const LinkScript *s, const char *name) {
    for (ScriptStmt *st = s->stmts; st; st = st->next) {
        if (!st->is_assign && strcmp(st->name, name) == 0) {
            return st->out_idx;
        }
    }
    return -1;
}

static bool script_assign_sym(LinkImage *img, LinkScript *s, const char *name, uint64_t value,
                              int line) {
    if (!name) {
        return true;
    }
    script_sym_set(s, name, value);
    if (link_sym_add(img, name, -2, value, 1, true) < 0) {
        diag_error_c("LK004", s->path, line, "script symbol '%s' conflicts with input definition",
                     name);
        return false;
    }
    return true;
}

static void script_add_keep_boundary_candidates(LinkImage *img) {
    char buf[300];
    for (size_t i = 0; i < img->n_keep_section; i++) {
        char stem[256];
        if (!link_keep_stem(img->keep_section[i], stem, sizeof stem)) {
            continue;
        }
        snprintf(buf, sizeof buf, "__start_%s", stem);
        link_sym_add(img, buf, -1, 0, 1, false);
        snprintf(buf, sizeof buf, "__stop_%s", stem);
        link_sym_add(img, buf, -1, 0, 1, false);
    }
}

bool link_script_layout(LinkImage *img, const char *entry) {
    LinkScript *s = img->script;
    if (!s) {
        return true;
    }
    const char *src = s->path;

    /* Stem collision check (ADR-0279 D5). */
    if (!link_keep_validate_stems(img)) {
        return false;
    }
    script_add_keep_boundary_candidates(img);

    /* No silent orphans (ADR-0279 D3). */
    for (size_t i = 0; i < img->n_secs; i++) {
        if (img->secs[i].size > 0 && !is_script_outsec(img, (int)i)) {
            diag_error_c("LK032", src, 0, "input section '%s' is not claimed by the linker script",
                         img->secs[i].name);
            return false;
        }
    }

    /* With -T, --keep-section names must be routed to a same-named output
     * section via an exact pattern (ADR-0279 D5). */
    for (size_t k = 0; k < img->n_keep_section; k++) {
        const char *kn = img->keep_section[k];
        bool ok = false;
        for (ScriptStmt *st = s->stmts; st && !ok; st = st->next) {
            if (st->is_assign || strcmp(st->name, kn) != 0) {
                continue;
            }
            for (ScriptItem *it = st->items; it; it = it->next) {
                if (it->kind != IT_INPUT) {
                    continue;
                }
                for (size_t p = 0; p < it->n_patterns; p++) {
                    const char *pat = it->patterns[p];
                    size_t plen = strlen(pat);
                    if (plen > 1 && pat[plen - 1] != '*' && strcmp(pat, kn) == 0) {
                        ok = true;
                        break;
                    }
                }
            }
        }
        if (!ok) {
            diag_error_c("LK032", src, 0,
                         "--keep-section '%s' must be routed to an output section of the same name",
                         kn);
            return false;
        }
    }

    uint64_t limit = img->bits == 32 ? 0xFFFFFFFFull : UINT64_MAX;
    uint64_t cursor = img->image_base;
    for (ScriptStmt *st = s->stmts; st; st = st->next) {
        if (st->is_assign) {
            uint64_t val = 0;
            if (!eval_expr(s, st->expr, cursor, st->line, &val)) {
                return false;
            }
            if (st->sym == NULL) {
                cursor = val;
            } else if (!script_assign_sym(img, s, st->sym, val, st->line)) {
                return false;
            }
            continue;
        }
        LinkOutSection *sec = &img->secs[st->out_idx];
        uint64_t align_val = 1;
        if (st->attr.align) {
            if (!eval_expr(s, st->attr.align, cursor, st->attr.align_line, &align_val)) {
                return false;
            }
            if (align_val == 0 || (align_val & (align_val - 1)) != 0 || align_val > UINT32_MAX) {
                diag_error_c("LK032", src, st->attr.align_line,
                             "ALIGN requires a positive power of two");
                return false;
            }
            if (align_val > sec->align) {
                sec->align = (uint32_t)align_val;
            }
        }
        uint64_t eff_align = sec->align ? sec->align : 1;
        uint64_t vma;
        if (st->attr.vma) {
            if (!eval_expr(s, st->attr.vma, cursor, st->attr.vma_line, &vma)) {
                return false;
            }
            if (vma % eff_align != 0) {
                diag_error_c("LK033", src, st->attr.vma_line,
                             "explicit VMA 0x%llX is not aligned to %llu for '%s'",
                             (unsigned long long)vma, (unsigned long long)eff_align, st->name);
                return false;
            }
        } else {
            vma = align_up64(cursor, eff_align);
        }
        uint64_t lma = vma;
        if (st->attr.lma) {
            if (!eval_expr(s, st->attr.lma, cursor, st->attr.lma_line, &lma)) {
                return false;
            }
        }
        if (sec->size > limit || vma > limit - sec->size || lma > limit - sec->size) {
            diag_error_c("LK008", src, st->line, "section '%s' address overflows %u bits", st->name,
                         img->bits);
            return false;
        }
        sec->vma = vma;
        sec->lma = lma;
        uint64_t sec_size = sec->size;
        for (ScriptItem *it = st->items; it; it = it->next) {
            if (it->kind != IT_ASSIGN) {
                continue;
            }
            uint64_t here = vma + sec_size;
            uint64_t val = 0;
            if (!eval_expr(s, it->expr, here, it->line, &val)) {
                return false;
            }
            if (it->sym == NULL) {
                if (val < here) {
                    diag_error_c("LK033", src, it->line,
                                 "location counter moves backwards inside '%s'", st->name);
                    return false;
                }
                uint64_t delta = val - here;
                if (delta > limit - vma || delta > UINT32_MAX - sec_size) {
                    diag_error_c("LK008", src, it->line, "section '%s' exceeds 32-bit size",
                                 st->name);
                    return false;
                }
                if (delta > 0 && !link_section_append(img, st->out_idx, NULL, (size_t)delta, 1)) {
                    diag_error_c("LK032", src, it->line, "cannot pad output section '%s'",
                                 st->name);
                    return false;
                }
                sec_size += delta;
            } else if (!script_assign_sym(img, s, it->sym, val, it->line)) {
                return false;
            }
        }
        cursor = vma + sec_size;
    }

    /* Pairwise VMA/LMA overlap checks (ADR-0279 D4). */
    for (size_t i = 0; i < img->n_secs; i++) {
        for (size_t k = i + 1; k < img->n_secs; k++) {
            if (!script_range_ok(&img->secs[i], &img->secs[k])) {
                diag_error_c("LK033", src, 0, "VMA ranges of '%s' and '%s' overlap",
                             img->secs[i].name, img->secs[k].name);
                return false;
            }
            if (!script_lma_ok(&img->secs[i], &img->secs[k])) {
                diag_error_c("LK033", src, 0, "LMA ranges of '%s' and '%s' overlap",
                             img->secs[i].name, img->secs[k].name);
                return false;
            }
        }
    }

    /* Merge reflect metadata and resolve boundary symbols after layout
     * (called by the link driver, which owns link_merge.c). */
    const char *entry_sym = entry ? entry : s->entry;
    if (entry_sym) {
        int si = link_sym_find(img, entry_sym);
        if (si < 0 || img->syms[si].sec < 0) {
            diag_error_c("LK010", src, 0, "entry symbol '%s' is not defined", entry_sym);
            return false;
        }
        uint64_t addr = link_sym_vma(img, &img->syms[si]);
        if (img->bits == 32 && addr > 0xFFFFFFFFull) {
            diag_error_c("LK008", src, 0, "entry address overflows 32 bits");
            return false;
        }
        img->entry_vma = addr;
        img->entry_rva = (uint32_t)addr;
    }
    return true;
}

/* ---------------- Boundary symbols ---------------- */

static void set_synth(LinkImage *img, const char *name, uint64_t v) {
    int si = link_sym_find(img, name);
    if (si >= 0 && img->syms[si].synth && !img->syms[si].common) {
        img->syms[si].sec = -2;
        img->syms[si].off = v;
    }
}

void link_script_synth_resolve(LinkImage *img) {
    uint64_t start = img->image_base;
    uint64_t end = img->image_base;
    bool any = false;
    for (size_t i = 0; i < img->n_secs; i++) {
        const LinkOutSection *s = &img->secs[i];
        if (s->size == 0) {
            continue;
        }
        if (!any || s->vma < start) {
            start = s->vma;
        }
        if (!any || s->vma + s->size > end) {
            end = s->vma + s->size;
        }
        any = true;
    }
    int canon_idx[4];
    canon_idx[0] = find_outsec_stmt(img->script, ".text");
    canon_idx[1] = find_outsec_stmt(img->script, ".rodata");
    if (canon_idx[1] < 0) {
        canon_idx[1] = find_outsec_stmt(img->script, ".rdata");
    }
    canon_idx[2] = find_outsec_stmt(img->script, ".data");
    canon_idx[3] = find_outsec_stmt(img->script, ".bss");
    static const char *const canon_names[4] = {"__text", "__rodata", "__data", "__bss"};

    for (size_t i = 0; i < img->n_syms; i++) {
        LinkSym *sym = &img->syms[i];
        if (!sym->synth || sym->common) {
            continue;
        }
        const char *n = sym->name;
        uint64_t v = end;
        if (strcmp(n, "__image_start") == 0) {
            v = start;
        } else if (strcmp(n, "_end") == 0 || strcmp(n, "__kernel_end") == 0) {
            v = end;
        } else if (strcmp(n, "__tatum_symtab_start") == 0 || strcmp(n, "__tatum_symtab_end") == 0 ||
                   strcmp(n, "__tatum_strtab_start") == 0 || strcmp(n, "__tatum_strtab_end") == 0) {
            const char *secname = strstr(n, "symtab") ? ".tatum.symtab" : ".tatum.strtab";
            int idx = find_outsec_stmt(img->script, secname);
            bool is_end = strstr(n, "_end") != NULL;
            if (idx >= 0 && img->secs[idx].size > 0) {
                v = img->secs[idx].vma + (is_end ? img->secs[idx].size : 0);
            } else {
                v = 0;
            }
        } else {
            bool matched = false;
            for (int k = 0; k < 4; k++) {
                size_t nl = strlen(canon_names[k]);
                if (strncmp(n, canon_names[k], nl) == 0 &&
                    (strcmp(n + nl, "_start") == 0 || strcmp(n + nl, "_end") == 0)) {
                    bool is_end = strcmp(n + nl, "_end") == 0;
                    int idx = canon_idx[k];
                    v = (idx >= 0 && img->secs[idx].size > 0)
                            ? img->secs[idx].vma + (is_end ? img->secs[idx].size : 0)
                            : end;
                    matched = true;
                    break;
                }
            }
            if (!matched) {
                for (size_t k = 0; k < img->n_keep_section; k++) {
                    char stem[256], b[300];
                    if (!link_keep_stem(img->keep_section[k], stem, sizeof stem)) {
                        continue;
                    }
                    snprintf(b, sizeof b, "__start_%s", stem);
                    if (strcmp(n, b) == 0) {
                        int idx = find_outsec_stmt(img->script, img->keep_section[k]);
                        v = idx >= 0 ? img->secs[idx].vma : end;
                        matched = true;
                        break;
                    }
                    snprintf(b, sizeof b, "__stop_%s", stem);
                    if (strcmp(n, b) == 0) {
                        int idx = find_outsec_stmt(img->script, img->keep_section[k]);
                        v = idx >= 0 ? img->secs[idx].vma + img->secs[idx].size : end;
                        matched = true;
                        break;
                    }
                }
            }
        }
        sym->sec = -2;
        sym->off = v;
    }
    (void)set_synth;
}

/* ---------------- Script ELF output ---------------- */

static void put_zero(SBuf *out, size_t n) {
    static const char zeros[16] = {0};
    while (n > 0) {
        size_t k = n > sizeof zeros ? sizeof zeros : n;
        sbuf_putn(out, zeros, k);
        n -= k;
    }
}

static void put_ph_any(SBuf *b, bool is32, uint32_t type, uint32_t flags, uint64_t off,
                       uint64_t vaddr, uint64_t paddr, uint64_t filesz, uint64_t memsz,
                       uint64_t align) {
    uint8_t ph[56];
    memset(ph, 0, sizeof ph);
    if (is32) {
        link_wr32(ph + 0, type);
        link_wr32(ph + 4, off);
        link_wr32(ph + 8, vaddr);
        link_wr32(ph + 12, paddr);
        link_wr32(ph + 16, filesz);
        link_wr32(ph + 20, memsz);
        link_wr32(ph + 24, flags);
        link_wr32(ph + 28, align);
        sbuf_putn(b, (const char *)ph, 32);
    } else {
        link_wr32(ph + 0, type);
        link_wr32(ph + 4, flags);
        link_wr64(ph + 8, off);
        link_wr64(ph + 16, vaddr);
        link_wr64(ph + 24, paddr);
        link_wr64(ph + 32, filesz);
        link_wr64(ph + 40, memsz);
        link_wr64(ph + 48, align);
        sbuf_putn(b, (const char *)ph, 56);
    }
}

bool link_elf_build_script(const LinkImage *img, SBuf *out) {
    const LinkScript *s = img->script;
    if (!s) {
        return false;
    }
    bool is32 = img->bits == 32;
    uint64_t limit = is32 ? 0xFFFFFFFFull : UINT64_MAX;
    size_t ehsize = is32 ? 52 : 64;
    size_t phentsize = is32 ? 32 : 56;
    size_t shentsize = is32 ? 40 : 64;

    /* Collect script output sections in script order. */
    size_t cap = link_script_outsec_count(s) + 1;
    int *ord = (int *)tatum_xmalloc(cap * sizeof *ord);
    size_t n = 0;
    for (ScriptStmt *st = s->stmts; st; st = st->next) {
        if (!st->is_assign) {
            ord[n++] = st->out_idx;
        }
    }
    size_t nload = 0;
    for (size_t i = 0; i < n; i++) {
        if (img->secs[ord[i]].size > 0) {
            nload++;
        }
    }
    uint32_t phnum = (uint32_t)(nload + 1); /* + PT_GNU_STACK */
    uint64_t cursor = ehsize + (uint64_t)phnum * phentsize;

    /* Assign file offsets with page congruence (ADR-0279 D6). */
    for (size_t i = 0; i < n; i++) {
        LinkOutSection *sec = &img->secs[ord[i]];
        uint64_t a = sec->align ? sec->align : 1;
        uint64_t off;
        if (sec->size == 0) {
            off = align_up64(cursor, is32 ? 4 : 8);
        } else if (sec->bss) {
            off = align_up64(cursor, a);
        } else if (a > 0x1000) {
            off = align_up64(cursor, a);
        } else {
            off = align_up64(cursor, 0x1000) + (sec->vma & 0xFFF);
        }
        if (off > limit || (sec->size && off > limit - sec->size)) {
            diag_error_c("LK008", s->path, 0, "section '%s' file offset overflows", sec->name);
            free(ord);
            return false;
        }
        sec->file_off = (uint32_t)off;
        sec->raw_size = sec->bss ? 0 : (uint32_t)sec->size;
        if (!sec->bss && sec->size > 0) {
            cursor = off + sec->size;
        }
    }

    /* Section name table. */
    SBuf shstr;
    sbuf_init(&shstr);
    sbuf_putc(&shstr, '\0');
    uint32_t *name_off = (uint32_t *)tatum_xmalloc((n ? n : 1) * sizeof *name_off);
    for (size_t i = 0; i < n; i++) {
        name_off[i] = (uint32_t)shstr.len;
        sbuf_puts(&shstr, img->secs[ord[i]].name);
        sbuf_putc(&shstr, '\0');
    }
    uint32_t shstr_name = (uint32_t)shstr.len;
    sbuf_puts(&shstr, ".shstrtab");
    sbuf_putc(&shstr, '\0');
    uint64_t shstr_off = align_up64(cursor, is32 ? 4 : 8);
    uint64_t shoff = align_up64(shstr_off + shstr.len, is32 ? 4 : 8);
    uint16_t nsh = (uint16_t)(n + 2); /* NULL + script sections + .shstrtab */

    uint8_t eh[64];
    memset(eh, 0, sizeof eh);
    eh[0] = 0x7F;
    eh[1] = 'E';
    eh[2] = 'L';
    eh[3] = 'F';
    eh[4] = is32 ? 1 : 2;
    eh[5] = 1;
    eh[6] = 1;
    uint64_t entry = img->entry_vma;
    if (is32) {
        if (entry > 0xFFFFFFFFull || shoff > 0xFFFFFFFFull) {
            diag_error_c("LK008", s->path, 0, "ELF32 header address overflows");
            goto fail;
        }
        link_wr16(eh + 16, 2);
        link_wr16(eh + 18, 3);
        link_wr32(eh + 20, 1);
        link_wr32(eh + 24, (uint32_t)entry);
        link_wr32(eh + 28, 52);
        link_wr32(eh + 32, (uint32_t)shoff);
        link_wr16(eh + 40, 52);
        link_wr16(eh + 42, 32);
        link_wr16(eh + 44, phnum);
        link_wr16(eh + 46, 40);
        link_wr16(eh + 48, nsh);
        link_wr16(eh + 50, (uint16_t)(n + 1));
        sbuf_putn(out, (const char *)eh, 52);
    } else {
        link_wr16(eh + 16, 2);
        link_wr16(eh + 18, 62);
        link_wr32(eh + 20, 1);
        link_wr64(eh + 24, entry);
        link_wr64(eh + 32, 64);
        link_wr64(eh + 40, shoff);
        link_wr16(eh + 52, 64);
        link_wr16(eh + 54, 56);
        link_wr16(eh + 56, phnum);
        link_wr16(eh + 58, 64);
        link_wr16(eh + 60, nsh);
        link_wr16(eh + 62, (uint16_t)(n + 1));
        sbuf_putn(out, (const char *)eh, 64);
    }

    for (size_t i = 0; i < n; i++) {
        const LinkOutSection *sec = &img->secs[ord[i]];
        if (sec->size == 0) {
            continue;
        }
        uint32_t flags = PF_R | ((sec->flags & SHF_WRITE) ? PF_W : 0) |
                         ((sec->flags & SHF_EXECINSTR) ? PF_X : 0);
        put_ph_any(out, is32, PT_LOAD, flags, sec->file_off, sec->vma, sec->lma,
                   sec->bss ? 0 : sec->size, sec->size, 0x1000);
    }
    put_ph_any(out, is32, PT_GNU_STACK, PF_R | PF_W, 0, 0, 0, 0, 0, 0x10);

    /* Section contents. */
    for (size_t i = 0; i < n; i++) {
        const LinkOutSection *sec = &img->secs[ord[i]];
        if (sec->bss || sec->size == 0) {
            continue;
        }
        if (out->len > sec->file_off) {
            goto fail;
        }
        if (out->len < sec->file_off) {
            put_zero(out, (size_t)(sec->file_off - out->len));
        }
        sbuf_putn(out, (const char *)sec->data, sec->size);
    }
    if (out->len > shstr_off) {
        goto fail;
    }
    if (out->len < shstr_off) {
        put_zero(out, (size_t)(shstr_off - out->len));
    }
    sbuf_putn(out, shstr.data ? shstr.data : "", shstr.len);
    if (out->len > shoff) {
        goto fail;
    }
    if (out->len < shoff) {
        put_zero(out, (size_t)(shoff - out->len));
    }

    uint8_t sh[64];
    memset(sh, 0, sizeof sh);
    sbuf_putn(out, (const char *)sh, shentsize); /* NULL section header */
    for (size_t i = 0; i < n; i++) {
        const LinkOutSection *sec = &img->secs[ord[i]];
        memset(sh, 0, sizeof sh);
        link_wr32(sh + 0, name_off[i]);
        link_wr32(sh + 4, sec->bss ? SHT_NOBITS : SHT_PROGBITS);
        uint32_t flags = sec->flags ? sec->flags : SHF_ALLOC;
        uint32_t align = sec->align ? sec->align : 1;
        if (is32) {
            link_wr32(sh + 8, flags);
            link_wr32(sh + 12, (uint32_t)sec->vma);
            link_wr32(sh + 16, sec->file_off);
            link_wr32(sh + 20, (uint32_t)sec->size);
            link_wr32(sh + 32, align);
        } else {
            link_wr64(sh + 8, flags);
            link_wr64(sh + 16, sec->vma);
            link_wr64(sh + 24, sec->file_off);
            link_wr64(sh + 32, sec->size);
            link_wr64(sh + 48, align);
        }
        sbuf_putn(out, (const char *)sh, shentsize);
    }
    memset(sh, 0, sizeof sh);
    link_wr32(sh + 0, shstr_name);
    link_wr32(sh + 4, SHT_STRTAB);
    if (is32) {
        link_wr32(sh + 16, (uint32_t)shstr_off);
        link_wr32(sh + 20, (uint32_t)shstr.len);
        link_wr32(sh + 32, 1);
    } else {
        link_wr64(sh + 24, shstr_off);
        link_wr64(sh + 32, shstr.len);
        link_wr64(sh + 48, 1);
    }
    sbuf_putn(out, (const char *)sh, shentsize);

    free(name_off);
    free(ord);
    sbuf_free(&shstr);
    return true;

fail:
    free(name_off);
    free(ord);
    sbuf_free(&shstr);
    return false;
}

/* ---------------- Script flat-binary output ---------------- */

bool link_script_bin_layout(LinkImage *img, const char *entry) {
    if (!link_script_layout(img, entry)) {
        return false;
    }
    uint64_t base_lma = UINT64_MAX;
    uint64_t end = 0;
    for (size_t i = 0; i < img->n_secs; i++) {
        const LinkOutSection *s = &img->secs[i];
        if (s->bss || s->size == 0) {
            continue;
        }
        if (s->lma < base_lma) {
            base_lma = s->lma;
        }
        if (s->lma + s->size > end) {
            end = s->lma + s->size;
        }
    }
    if (base_lma == UINT64_MAX) {
        base_lma = 0;
        end = 0;
    }
    if (end - base_lma > 0xFFFFFFFFull) {
        diag_error_c("LK008", img->script ? img->script->path : "tatum-link", 0,
                     "binary image exceeds 32-bit file size");
        return false;
    }
    for (size_t i = 0; i < img->n_secs; i++) {
        LinkOutSection *s = &img->secs[i];
        if (s->bss || s->size == 0) {
            s->file_off = 0;
            s->raw_size = 0;
        } else {
            s->file_off = (uint32_t)(s->lma - base_lma);
            s->raw_size = (uint32_t)s->size;
        }
    }
    img->size_of_headers = 0;
    img->size_of_image = (uint32_t)(end - base_lma);
    return true;
}

bool link_script_bin_build(const LinkImage *img, SBuf *out) {
    size_t n = img->n_secs;
    int *ord = (int *)tatum_xmalloc((n ? n : 1) * sizeof *ord);
    size_t m = 0;
    for (size_t i = 0; i < n; i++) {
        if (!img->secs[i].bss && img->secs[i].size > 0) {
            ord[m++] = (int)i;
        }
    }
    /* Sort by ascending file offset (LMA order). */
    for (size_t i = 1; i < m; i++) {
        int key = ord[i];
        size_t k = i;
        while (k > 0 && img->secs[ord[k - 1]].file_off > img->secs[key].file_off) {
            ord[k] = ord[k - 1];
            k--;
        }
        ord[k] = key;
    }
    uint64_t written = 0;
    for (size_t i = 0; i < m; i++) {
        const LinkOutSection *s = &img->secs[ord[i]];
        if (s->file_off > written) {
            put_zero(out, (size_t)(s->file_off - written));
        }
        sbuf_putn(out, (const char *)s->data, s->size);
        written = (uint64_t)s->file_off + s->size;
    }
    free(ord);
    return true;
}
