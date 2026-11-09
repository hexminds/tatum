#include "lang_asm.h"

#include "compat.h"
#include "diag.h"
#include "lang_eval.h"
#include "lang_parser.h"
#include "lang_symbol.h"

#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ================================================================
 * 数据结构与工具
 * ================================================================ */

typedef struct {
    char    *name;     /* 段名，拥有所有权 */
    uint64_t size;     /* 第一趟累计的字节数 */
    uint64_t file_off; /* 输出拼接偏移（第二趟开始前分配） */
    SBuf     bytes;    /* 第二趟写出的字节 */
} Section;

typedef struct {
    const char *file;
    Section    *secs;
    size_t      n_secs, cap_secs;
    int         cur;        /* 当前段下标；-1 表示尚未进入任何段 */
    uint64_t    org_base;   /* org 设置的起始地址，默认 0 */
    char       *last_label; /* 局部标签归属基，拥有所有权 */
    LangSymtab  syms;
    int         pass;       /* 1 或 2 */
    bool        seen_org;
    bool        seen_stmt;  /* 已处理过汇编语句（org 位置检查用） */
} Asm;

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

static bool is_punct(const LangTok *t, const char *text) {
    return t->kind == LANG_TOK_PUNCT && strcmp(t->text, text) == 0;
}

/* ================================================================
 * 段管理
 * ================================================================ */

static int sec_find(const Asm *a, const char *name) {
    for (size_t i = 0; i < a->n_secs; i++) {
        if (strcmp(a->secs[i].name, name) == 0) {
            return (int)i;
        }
    }
    return -1;
}

static int sec_ensure(Asm *a, const char *name) {
    int idx = sec_find(a, name);
    if (idx >= 0) {
        return idx;
    }
    if (a->n_secs == a->cap_secs) {
        size_t  ncap = a->cap_secs ? a->cap_secs * 2 : 8;
        Section *nv = (Section *)xrealloc(a->secs, ncap * sizeof *nv);
        a->secs = nv;
        a->cap_secs = ncap;
    }
    Section *s = &a->secs[a->n_secs];
    s->name = (char *)xmalloc(strlen(name) + 1);
    strcpy(s->name, name);
    s->size = 0;
    s->file_off = 0;
    sbuf_init(&s->bytes);
    return (int)a->n_secs++;
}

/* 返回当前段下标；尚未进入任何段时创建默认段 .text。 */
static int sec_current(Asm *a) {
    if (a->cur < 0) {
        a->cur = sec_ensure(a, ".text");
    }
    return a->cur;
}

/* ================================================================
 * 标签
 * ================================================================ */

static bool set_last_label(Asm *a, const char *name) {
    char *copy = (char *)xmalloc(strlen(name) + 1);
    strcpy(copy, name);
    free(a->last_label);
    a->last_label = copy;
    return true;
}

/* 处理语句的标签前缀链，返回首个非标签记号的下标。两趟都会更新
 * 归属基；只有第一趟真正定义符号。失败时 *ok 为 false。 */
static size_t asm_labels(Asm *a, const LangIrStmt *s, bool *ok) {
    const LangTok *v = s->v;
    size_t         n = s->n;
    size_t         i = 0;

    *ok = true;
    for (;;) {
        if (i + 1 < n && v[i].kind == LANG_TOK_IDENT &&
            is_punct(&v[i + 1], ":")) {
            /* name: 或 ..@N.name:（新鲜名按完整名处理） */
            const char *name = v[i].text;
            bool        fresh = strncmp(name, "..@", 3) == 0;
            if (a->pass == 1) {
                int sec = sec_current(a);
                if (!lang_symtab_define(&a->syms, a->file, name, sec,
                                        a->org_base, a->secs[sec].size,
                                        v[i].line, v[i].col)) {
                    *ok = false;
                    return i;
                }
            }
            if (!fresh) {
                set_last_label(a, name);
            }
            i += 2;
        } else if (i + 2 < n && is_punct(&v[i], ".") &&
                   v[i + 1].kind == LANG_TOK_IDENT &&
                   is_punct(&v[i + 2], ":")) {
            /* .name:：局部标签，完整名 <归属基>.name */
            if (!a->last_label) {
                diag_error_at(a->file, v[i].line, v[i].col,
                              "local label '.%s' without preceding "
                              "non-local label",
                              v[i + 1].text);
                *ok = false;
                return i;
            }
            size_t len = strlen(a->last_label) + 1 + strlen(v[i + 1].text) + 1;
            char  *full = (char *)xmalloc(len);
            snprintf(full, len, "%s.%s", a->last_label, v[i + 1].text);
            if (a->pass == 1) {
                int sec = sec_current(a);
                if (!lang_symtab_define(&a->syms, a->file, full, sec,
                                        a->org_base, a->secs[sec].size,
                                        v[i].line, v[i].col)) {
                    free(full);
                    *ok = false;
                    return i;
                }
            }
            free(full);
            i += 3;
        } else {
            break;
        }
    }
    return i;
}

/* ================================================================
 * 汇编期表达式求值（原子只允许数字与符号引用）
 * ================================================================ */

static bool asm_eval(Asm *a, const LangExpr *e, int64_t *out) {
    switch (e->kind) {
    case LANG_EXPR_NUMBER:
        if (!lang_parse_int(e->u.text, out)) {
            diag_error_at(a->file, e->line, e->col,
                          "invalid integer literal '%s'", e->u.text);
            return false;
        }
        return true;

    case LANG_EXPR_STRING:
        diag_error_at(a->file, e->line, e->col,
                      "string literal is not supported in data operands");
        return false;

    case LANG_EXPR_IDENT: {
        const LangSymbol *sym = lang_symtab_find(&a->syms, e->u.text);
        if (!sym) {
            diag_error_at(a->file, e->line, e->col, "undefined symbol '%s'",
                          e->u.text);
            return false;
        }
        *out = (int64_t)(sym->base + a->secs[sym->section].file_off +
                         sym->offset);
        return true;
    }

    case LANG_EXPR_CALL:
        diag_error_at(a->file, e->line, e->col,
                      "function calls are not supported in data operands");
        return false;

    case LANG_EXPR_UNARY: {
        int64_t v;
        if (!asm_eval(a, e->u.unary.operand, &v)) {
            return false;
        }
        return lang_eval_unary(e->u.unary.op, v, out);
    }

    case LANG_EXPR_BINARY: {
        const char *op = e->u.binary.op;
        int64_t     l, r;

        if (!asm_eval(a, e->u.binary.lhs, &l)) {
            return false;
        }
        /* 逻辑运算短路求值 */
        if (strcmp(op, "&&") == 0) {
            if (l == 0) {
                *out = 0;
                return true;
            }
            if (!asm_eval(a, e->u.binary.rhs, &r)) {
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
            if (!asm_eval(a, e->u.binary.rhs, &r)) {
                return false;
            }
            *out = r != 0 ? 1 : 0;
            return true;
        }
        if (!asm_eval(a, e->u.binary.rhs, &r)) {
            return false;
        }
        return lang_eval_binary(a->file, e->line, e->col, op, l, r, out);
    }
    }
    diag_error_at(a->file, e->line, e->col, "unsupported expression");
    return false;
}

/* ================================================================
 * 操作数处理
 * ================================================================ */

typedef struct {
    size_t start;
    size_t len;
} Slice;

/* 把 [start, n) 按顶层逗号切分；空切片报错。成功时 *out 为 malloc
 * 分配的切片数组（调用方负责 free），*out_n 为切片数。 */
static bool split_operands(Asm *a, const LangIrStmt *s, size_t start,
                           Slice **out, size_t *out_n) {
    const LangTok *v = s->v;
    size_t         n = s->n;
    Slice         *slices = NULL;
    size_t         count = 0, cap = 0;
    size_t         piece = start;
    int            depth = 0;

    for (size_t j = start; j <= n; j++) {
        bool at_end = j == n;
        bool split = false;
        if (!at_end) {
            if (is_punct(&v[j], "(") || is_punct(&v[j], "[")) {
                depth++;
            } else if (is_punct(&v[j], ")") || is_punct(&v[j], "]")) {
                if (depth > 0) {
                    depth--;
                }
            } else if (depth == 0 && is_punct(&v[j], ",")) {
                split = true;
            }
        }
        if (at_end || split) {
            if (j == piece) {
                diag_error_at(a->file, s->line, s->col,
                              "empty operand in data directive");
                free(slices);
                return false;
            }
            if (count == cap) {
                size_t ncap = cap ? cap * 2 : 8;
                slices = (Slice *)xrealloc(slices, ncap * sizeof *slices);
                cap = ncap;
            }
            slices[count].start = piece;
            slices[count].len = j - piece;
            count++;
            piece = j + 1;
        }
    }
    *out = slices;
    *out_n = count;
    return true;
}

/* 把操作数记号切片中的 `.name` 引用（PUNCT "." + IDENT）合并为完整名
 * 的标识符记号；其余记号原样复制。返回的数组由调用方用
 * lang_toklist_free 释放。 */
static bool merge_local_refs(Asm *a, const LangTok *v, size_t n,
                             LangTok **out, size_t *out_n) {
    LangTok *nv = (LangTok *)xmalloc((n ? n : 1) * sizeof *nv);
    size_t   m = 0;

    for (size_t i = 0; i < n; i++) {
        if (is_punct(&v[i], ".") && i + 1 < n &&
            v[i + 1].kind == LANG_TOK_IDENT) {
            if (!a->last_label) {
                diag_error_at(a->file, v[i].line, v[i].col,
                              "local label reference '.%s' without preceding "
                              "non-local label",
                              v[i + 1].text);
                lang_toklist_free(nv, m);
                return false;
            }
            size_t len = strlen(a->last_label) + 1 + strlen(v[i + 1].text) + 1;
            char  *full = (char *)xmalloc(len);
            snprintf(full, len, "%s.%s", a->last_label, v[i + 1].text);
            nv[m].kind = LANG_TOK_IDENT;
            nv[m].text = full;
            nv[m].line = v[i].line;
            nv[m].col = v[i].col;
            m++;
            i++;
        } else {
            nv[m].kind = v[i].kind;
            nv[m].text = (char *)xmalloc(strlen(v[i].text) + 1);
            strcpy(nv[m].text, v[i].text);
            nv[m].line = v[i].line;
            nv[m].col = v[i].col;
            m++;
        }
    }
    *out = nv;
    *out_n = m;
    return true;
}

/* 求值一段操作数表达式。 */
static bool eval_operand(Asm *a, const LangIrStmt *s, const Slice *slice,
                         int64_t *out) {
    LangTok *merged = NULL;
    size_t   m = 0;
    if (!merge_local_refs(a, s->v + slice->start, slice->len, &merged, &m)) {
        return false;
    }
    LangExpr *expr = NULL;
    bool      ok = lang_parse_expr_tokens(a->file, merged, m, &expr);
    lang_toklist_free(merged, m);
    if (!ok) {
        return false;
    }
    ok = asm_eval(a, expr, out);
    lang_expr_free(expr);
    return ok;
}

/* ================================================================
 * 数据伪指令
 * ================================================================ */

static int data_width(const char *head) {
    if (strcasecmp(head, "db") == 0) {
        return 1;
    }
    if (strcasecmp(head, "dw") == 0) {
        return 2;
    }
    if (strcasecmp(head, "dd") == 0) {
        return 4;
    }
    return 8; /* dq */
}

static bool is_data_directive(const char *head) {
    return strcasecmp(head, "db") == 0 || strcasecmp(head, "dw") == 0 ||
           strcasecmp(head, "dd") == 0 || strcasecmp(head, "dq") == 0;
}

/* 值域检查并小端写出 width 字节（仅第二趟调用）。 */
static bool emit_value(Asm *a, int64_t v, int width, const char *dir,
                       int line, int col) {
    int bits = width * 8;
    if (bits < 64) {
        int64_t  lo = -(int64_t)(1ULL << (bits - 1));
        uint64_t hi = (1ULL << bits) - 1;
        if (v < lo || (v >= 0 && (uint64_t)v > hi)) {
            diag_error_at(a->file, line, col,
                          "value %" PRId64 " out of range for %s", v, dir);
            return false;
        }
    }
    uint64_t u = (uint64_t)v;
    SBuf    *bytes = &a->secs[a->cur].bytes;
    for (int k = 0; k < width; k++) {
        sbuf_putc(bytes, (char)((u >> (8 * k)) & 0xFF));
    }
    return true;
}

static bool asm_data(Asm *a, const LangIrStmt *s, size_t body,
                     const char *dir, int width) {
    Slice *slices = NULL;
    size_t count = 0;

    if (body >= s->n) {
        diag_error_at(a->file, s->line, s->col,
                      "%s requires at least one operand", dir);
        return false;
    }
    if (!split_operands(a, s, body, &slices, &count)) {
        return false;
    }
    int sec = sec_current(a);
    if (a->pass == 1) {
        a->secs[sec].size += (uint64_t)(count * (size_t)width);
    } else {
        for (size_t k = 0; k < count; k++) {
            int64_t val;
            if (!eval_operand(a, s, &slices[k], &val) ||
                !emit_value(a, val, width, dir, s->line, s->col)) {
                free(slices);
                return false;
            }
        }
    }
    free(slices);
    return true;
}

/* ================================================================
 * org 与 section
 * ================================================================ */

static bool asm_org(Asm *a, const LangIrStmt *s, size_t body) {
    if (a->pass == 2) {
        return true; /* org 已在第一趟处理 */
    }
    if (a->seen_org) {
        diag_error_at(a->file, s->line, s->col, "duplicate org directive");
        return false;
    }
    if (a->seen_stmt) {
        diag_error_at(a->file, s->line, s->col,
                      "org must be the first assembly statement");
        return false;
    }
    if (body >= s->n) {
        diag_error_at(a->file, s->line, s->col,
                      "org requires an expression");
        return false;
    }
    LangExpr *expr = NULL;
    if (!lang_parse_expr_tokens(a->file, s->v + body, s->n - body, &expr)) {
        return false;
    }
    int64_t val;
    bool    ok = asm_eval(a, expr, &val);
    lang_expr_free(expr);
    if (!ok) {
        return false;
    }
    a->org_base = (uint64_t)val;
    a->seen_org = true;
    return true;
}

static bool asm_section(Asm *a, const LangIrStmt *s, size_t body) {
    const LangTok *v = s->v;
    size_t         n = s->n;
    char           namebuf[256];
    const char    *name = NULL;

    if (body < n && v[body].kind == LANG_TOK_IDENT) {
        name = v[body].text;
        body++;
    } else if (body + 1 < n && is_punct(&v[body], ".") &&
               v[body + 1].kind == LANG_TOK_IDENT) {
        snprintf(namebuf, sizeof namebuf, ".%s", v[body + 1].text);
        name = namebuf;
        body += 2;
    } else {
        diag_error_at(a->file, s->line, s->col, "section requires a name");
        return false;
    }
    if (body != n) {
        diag_error_at(a->file, v[body].line, v[body].col,
                      "unexpected token after section name");
        return false;
    }
    a->cur = sec_ensure(a, name);
    return true;
}

/* ================================================================
 * 两趟汇编
 * ================================================================ */

static bool asm_stmt(Asm *a, const LangIrStmt *s) {
    bool   ok = true;
    size_t body = asm_labels(a, s, &ok);
    if (!ok) {
        return false;
    }
    if (body == s->n) {
        a->seen_stmt = true; /* 纯标签语句 */
        return true;
    }

    const LangTok *head = &s->v[body];
    if (head->kind != LANG_TOK_IDENT) {
        diag_error_at(a->file, head->line, head->col,
                      "expected label, directive or instruction, got '%s'",
                      head->text);
        return false;
    }
    if (is_data_directive(head->text)) {
        /* 错误信息使用小写规范名 */
        char canon[3];
        canon[0] = 'd';
        canon[1] = (char)(head->text[1] | 0x20);
        canon[2] = '\0';
        bool ok2 = asm_data(a, s, body + 1, canon,
                            data_width(head->text));
        a->seen_stmt = true;
        return ok2;
    }
    if (strcasecmp(head->text, "org") == 0) {
        bool ok2 = asm_org(a, s, body + 1);
        a->seen_stmt = true;
        return ok2;
    }
    if (strcasecmp(head->text, "section") == 0) {
        bool ok2 = asm_section(a, s, body + 1);
        a->seen_stmt = true;
        return ok2;
    }
    diag_error_at(a->file, head->line, head->col,
                  "unsupported instruction '%s' "
                  "(instruction encoding is not implemented)",
                  head->text);
    return false;
}

static bool asm_pass(Asm *a, const LangIr *ir) {
    for (size_t i = 0; i < ir->n; i++) {
        if (!asm_stmt(a, &ir->v[i])) {
            return false;
        }
    }
    return true;
}

bool lang_asm_assemble(const char *file, const LangIr *ir, SBuf *out) {
    Asm a;
    a.file = file;
    a.secs = NULL;
    a.n_secs = 0;
    a.cap_secs = 0;
    a.cur = -1;
    a.org_base = 0;
    a.last_label = NULL;
    lang_symtab_init(&a.syms);
    a.seen_org = false;
    a.seen_stmt = false;

    a.pass = 1;
    bool ok = asm_pass(&a, ir);
    if (ok) {
        /* 段按首次出现顺序拼接 */
        uint64_t off = 0;
        for (size_t k = 0; k < a.n_secs; k++) {
            a.secs[k].file_off = off;
            off += a.secs[k].size;
        }
        a.cur = -1;
        free(a.last_label);
        a.last_label = NULL;
        a.pass = 2;
        ok = asm_pass(&a, ir);
    }
    if (ok) {
        for (size_t k = 0; k < a.n_secs; k++) {
            if (a.secs[k].bytes.len > 0) {
                sbuf_putn(out, a.secs[k].bytes.data, a.secs[k].bytes.len);
            }
        }
    }

    for (size_t k = 0; k < a.n_secs; k++) {
        free(a.secs[k].name);
        sbuf_free(&a.secs[k].bytes);
    }
    free(a.secs);
    free(a.last_label);
    lang_symtab_free(&a.syms);
    return ok;
}
