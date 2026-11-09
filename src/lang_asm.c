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

/* 直接分支记录：用于第一趟布局后的松弛判定。 */
typedef struct {
    size_t    stmt;   /* 语句下标，对应 branch_near 数组 */
    int       cc;     /* -1：jmp；0..15：jcc 条件码 */
    LangExpr *target; /* 目标表达式，拥有所有权 */
    int       sec;    /* 段下标 */
    uint64_t  off;    /* 段内起始偏移 */
    uint32_t  size;   /* 当前编码长度 */
} BranchRec;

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

    int        *branch_near; /* 每条语句的分支是否固定 near（1） */
    size_t      cur_index;   /* 当前语句下标（编码分支时使用） */
    bool        collect_branches; /* 第一趟布局时收集 BranchRec */
    BranchRec  *branches;
    size_t      n_branches, cap_branches;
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

static void set_last_label(Asm *a, const char *name) {
    char *copy = (char *)xmalloc(strlen(name) + 1);
    strcpy(copy, name);
    free(a->last_label);
    a->last_label = copy;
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
                      "string literal is not supported in assembly operands");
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
                      "function calls are not supported in assembly operands");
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

/* 判断表达式是否引用符号：引用时第一趟无法求值，只能按最宽形式估计。 */
static bool expr_has_symbol(const LangExpr *e) {
    switch (e->kind) {
    case LANG_EXPR_IDENT:
    case LANG_EXPR_CALL:
        return true;
    case LANG_EXPR_UNARY:
        return expr_has_symbol(e->u.unary.operand);
    case LANG_EXPR_BINARY:
        return expr_has_symbol(e->u.binary.lhs) ||
               expr_has_symbol(e->u.binary.rhs);
    default:
        return false;
    }
}

/* 值域判断：signed_only 为真时要求可表示为有符号 bits 位。 */
static bool value_fits(int64_t v, int bits, bool signed_only) {
    if (bits >= 64) {
        return true;
    }
    int64_t lim = (int64_t)1 << (bits - 1);
    if (v < -lim) {
        return false;
    }
    if (v < 0) {
        return true;
    }
    if (signed_only) {
        return v < lim;
    }
    uint64_t hi = (1ULL << bits) - 1;
    return (uint64_t)v <= hi;
}

/* 第一趟遇到符号引用时以 0 占位，第二趟才真正求值。 */
static bool eval_maybe_symbol(Asm *a, const LangExpr *e, int64_t *out) {
    if (a->pass == 1 && e && expr_has_symbol(e)) {
        *out = 0;
        return true;
    }
    if (!e) {
        *out = 0;
        return true;
    }
    return asm_eval(a, e, out);
}

/* 第二趟做值域检查；第一趟只确定编码长度。 */
static bool check_value(Asm *a, int64_t v, int bits, bool signed_only,
                        int line, int col, const char *what) {
    if (a->pass != 2) {
        return true;
    }
    if (!value_fits(v, bits, signed_only)) {
        diag_error_at(a->file, line, col,
                      "value %" PRId64 " out of range for %s", v, what);
        return false;
    }
    return true;
}

/* ================================================================
 * 操作数切分
 * ================================================================ */

typedef struct {
    size_t start;
    size_t len;
} Slice;

/* 把 [start, n) 按顶层逗号切分；空切片报错。成功时 *out 为 malloc
 * 分配的切片数组（调用方负责 free），*out_n 为切片数。 */
static bool split_operands(Asm *a, const LangTok *v, size_t n, size_t start,
                           int line, int col, Slice **out, size_t *out_n) {
    Slice *slices = NULL;
    size_t count = 0, cap = 0;
    size_t piece = start;
    int    depth = 0;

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
                diag_error_at(a->file, line, col, "empty operand");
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

/* 求值一段操作数表达式（数据伪指令使用）。 */
static bool eval_operand(Asm *a, const LangTok *v, size_t n, int64_t *out) {
    LangTok *merged = NULL;
    size_t   m = 0;
    if (!merge_local_refs(a, v, n, &merged, &m)) {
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
 * 寄存器表
 * ================================================================ */

typedef struct {
    const char *name;
    int         code;      /* 0..15 */
    int         width;     /* 字节数：1/2/4/8 */
    bool        high8;     /* ah/ch/dh/bh：不允许 REX */
    bool        force_rex; /* spl/bpl/sil/dil：必须带 REX */
} RegDef;

static const RegDef REGS[] = {
    {"rax", 0, 8, false, false}, {"rcx", 1, 8, false, false},
    {"rdx", 2, 8, false, false}, {"rbx", 3, 8, false, false},
    {"rsp", 4, 8, false, false}, {"rbp", 5, 8, false, false},
    {"rsi", 6, 8, false, false}, {"rdi", 7, 8, false, false},
    {"r8", 8, 8, false, false},  {"r9", 9, 8, false, false},
    {"r10", 10, 8, false, false}, {"r11", 11, 8, false, false},
    {"r12", 12, 8, false, false}, {"r13", 13, 8, false, false},
    {"r14", 14, 8, false, false}, {"r15", 15, 8, false, false},

    {"eax", 0, 4, false, false}, {"ecx", 1, 4, false, false},
    {"edx", 2, 4, false, false}, {"ebx", 3, 4, false, false},
    {"esp", 4, 4, false, false}, {"ebp", 5, 4, false, false},
    {"esi", 6, 4, false, false}, {"edi", 7, 4, false, false},
    {"r8d", 8, 4, false, false}, {"r9d", 9, 4, false, false},
    {"r10d", 10, 4, false, false}, {"r11d", 11, 4, false, false},
    {"r12d", 12, 4, false, false}, {"r13d", 13, 4, false, false},
    {"r14d", 14, 4, false, false}, {"r15d", 15, 4, false, false},

    {"ax", 0, 2, false, false},  {"cx", 1, 2, false, false},
    {"dx", 2, 2, false, false},  {"bx", 3, 2, false, false},
    {"sp", 4, 2, false, false},  {"bp", 5, 2, false, false},
    {"si", 6, 2, false, false},  {"di", 7, 2, false, false},
    {"r8w", 8, 2, false, false}, {"r9w", 9, 2, false, false},
    {"r10w", 10, 2, false, false}, {"r11w", 11, 2, false, false},
    {"r12w", 12, 2, false, false}, {"r13w", 13, 2, false, false},
    {"r14w", 14, 2, false, false}, {"r15w", 15, 2, false, false},

    {"al", 0, 1, false, false},  {"cl", 1, 1, false, false},
    {"dl", 2, 1, false, false},  {"bl", 3, 1, false, false},
    {"spl", 4, 1, false, true},  {"bpl", 5, 1, false, true},
    {"sil", 6, 1, false, true},  {"dil", 7, 1, false, true},
    {"r8b", 8, 1, false, false}, {"r9b", 9, 1, false, false},
    {"r10b", 10, 1, false, false}, {"r11b", 11, 1, false, false},
    {"r12b", 12, 1, false, false}, {"r13b", 13, 1, false, false},
    {"r14b", 14, 1, false, false}, {"r15b", 15, 1, false, false},
    {"ah", 4, 1, true, false},   {"ch", 5, 1, true, false},
    {"dh", 6, 1, true, false},   {"bh", 7, 1, true, false},
};

static const RegDef *reg_lookup(const char *name) {
    for (size_t i = 0; i < sizeof REGS / sizeof REGS[0]; i++) {
        if (strcasecmp(REGS[i].name, name) == 0) {
            return &REGS[i];
        }
    }
    return NULL;
}

/* ================================================================
 * 操作数模型与解析
 * ================================================================ */

typedef enum { OP_REG, OP_MEM, OP_IMM } OpKind;

typedef struct {
    OpKind        kind;
    int           width;   /* 显式宽度前缀（字节），0 表示未给 */
    const RegDef *reg;     /* OP_REG */
    bool          rip_rel; /* [rel ...] */
    const RegDef *base;
    const RegDef *index;
    int           scale;
    LangExpr     *disp;    /* OP_MEM 位移表达式，拥有所有权 */
    bool          disp_has_symbol;
    LangExpr     *imm;     /* OP_IMM，拥有所有权 */
    int           line, col;
} Operand;

/* 一条指令的操作数列表；最多三个（用于 x87 风格的预留，当前指令
 * 子集最多两个）。 */
typedef struct {
    Operand ops[3];
    int     n;
} OperandList;

static void operand_free(Operand *op) {
    if (op->disp) {
        lang_expr_free(op->disp);
        op->disp = NULL;
    }
    if (op->imm) {
        lang_expr_free(op->imm);
        op->imm = NULL;
    }
}

static int width_prefix(const char *s) {
    if (strcasecmp(s, "byte") == 0) {
        return 1;
    }
    if (strcasecmp(s, "word") == 0) {
        return 2;
    }
    if (strcasecmp(s, "dword") == 0) {
        return 4;
    }
    if (strcasecmp(s, "qword") == 0) {
        return 8;
    }
    return 0;
}

static bool slice_single_reg(const LangTok *v, size_t n, const RegDef **out) {
    if (n == 1 && v[0].kind == LANG_TOK_IDENT) {
        const RegDef *r = reg_lookup(v[0].text);
        if (r) {
            if (out) {
                *out = r;
            }
            return true;
        }
    }
    return false;
}

static bool slice_has_reg(const LangTok *v, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (v[i].kind == LANG_TOK_IDENT && reg_lookup(v[i].text)) {
            return true;
        }
    }
    return false;
}

typedef struct {
    size_t start;
    size_t len;
    int    sign;
} Term;

static bool eval_scale(Asm *a, const LangTok *v, size_t n, int *scale) {
    LangExpr *e = NULL;
    if (!lang_parse_expr_tokens(a->file, v, n, &e)) {
        return false;
    }
    if (expr_has_symbol(e)) {
        diag_error_at(a->file, v[0].line, v[0].col,
                      "address scale must be a constant");
        lang_expr_free(e);
        return false;
    }
    int64_t val;
    bool    ok = asm_eval(a, e, &val);
    lang_expr_free(e);
    if (!ok) {
        return false;
    }
    if (val != 1 && val != 2 && val != 4 && val != 8) {
        diag_error_at(a->file, v[0].line, v[0].col,
                      "address scale must be 1, 2, 4 or 8");
        return false;
    }
    *scale = (int)val;
    return true;
}

static void push_punct(LangTok *v, size_t *n, const char *text, int line,
                       int col) {
    v[*n].kind = LANG_TOK_PUNCT;
    v[*n].text = (char *)text;
    v[*n].line = line;
    v[*n].col = col;
    (*n)++;
}

static bool parse_mem(Asm *a, const LangTok *v, size_t n, Operand *op) {
    if (n == 0) {
        diag_error_at(a->file, op->line, op->col, "empty memory operand");
        return false;
    }
    op->kind = OP_MEM;
    op->scale = 1;

    if (v[0].kind == LANG_TOK_IDENT && strcasecmp(v[0].text, "rel") == 0) {
        if (n == 1) {
            diag_error_at(a->file, v[0].line, v[0].col,
                          "'rel' requires an address expression");
            return false;
        }
        for (size_t k = 1; k < n; k++) {
            if (v[k].kind == LANG_TOK_IDENT && reg_lookup(v[k].text)) {
                diag_error_at(a->file, v[k].line, v[k].col,
                              "registers are not allowed with 'rel'");
                return false;
            }
        }
        LangExpr *e = NULL;
        if (!lang_parse_expr_tokens(a->file, v + 1, n - 1, &e)) {
            return false;
        }
        op->rip_rel = true;
        op->disp = e;
        op->disp_has_symbol = expr_has_symbol(e);
        return true;
    }

    Term *terms = (Term *)xmalloc((n + 1) * sizeof *terms);
    size_t nt = 0, ts = 0;
    int    sign = 1, depth = 0;

    for (size_t k = 0; k <= n; k++) {
        if (k == n) {
            if (k > ts) {
                terms[nt].start = ts;
                terms[nt].len = k - ts;
                terms[nt].sign = sign;
                nt++;
            } else {
                diag_error_at(a->file, v[0].line, v[0].col,
                              "incomplete memory operand");
                free(terms);
                return false;
            }
            break;
        }
        if (is_punct(&v[k], "(") || is_punct(&v[k], "[")) {
            depth++;
            continue;
        }
        if (is_punct(&v[k], ")") || is_punct(&v[k], "]")) {
            if (depth > 0) {
                depth--;
            }
            continue;
        }
        if (depth == 0 && k > ts &&
            (is_punct(&v[k], "+") || is_punct(&v[k], "-"))) {
            terms[nt].start = ts;
            terms[nt].len = k - ts;
            terms[nt].sign = sign;
            nt++;
            sign = is_punct(&v[k], "-") ? -1 : 1;
            ts = k + 1;
        }
    }

    LangTok *dt = (LangTok *)xmalloc((2 * n + 2) * sizeof *dt);
    size_t   dn = 0;
    bool     first_const = true;

    for (size_t t = 0; t < nt; t++) {
        const LangTok *tv = v + terms[t].start;
        size_t         tn = terms[t].len;

        size_t star = SIZE_MAX;
        int    d = 0;
        bool   multi_star = false;
        for (size_t k = 0; k < tn; k++) {
            if (is_punct(&tv[k], "(") || is_punct(&tv[k], "[")) {
                d++;
            } else if (is_punct(&tv[k], ")") || is_punct(&tv[k], "]")) {
                if (d > 0) {
                    d--;
                }
            } else if (d == 0 && is_punct(&tv[k], "*")) {
                if (star != SIZE_MAX) {
                    multi_star = true;
                } else {
                    star = k;
                }
            }
        }

        const RegDef *r = NULL;
        int           scale = 1;
        bool          is_reg = false;
        bool          has_scale = false;

        if (star != SIZE_MAX && !multi_star) {
            const RegDef *rl = NULL, *rr = NULL;
            if (slice_single_reg(tv, star, &rl) && tn - star - 1 > 0) {
                if (!eval_scale(a, tv + star + 1, tn - star - 1, &scale)) {
                    free(dt);
                    free(terms);
                    return false;
                }
                r = rl;
                is_reg = true;
                has_scale = true;
            } else if (slice_single_reg(tv + star + 1, tn - star - 1, &rr) &&
                       star > 0) {
                if (!eval_scale(a, tv, star, &scale)) {
                    free(dt);
                    free(terms);
                    return false;
                }
                r = rr;
                is_reg = true;
                has_scale = true;
            } else if (slice_has_reg(tv, tn)) {
                diag_error_at(a->file, tv[0].line, tv[0].col,
                              "unsupported register expression in memory "
                              "operand");
                free(dt);
                free(terms);
                return false;
            }
        } else if (slice_single_reg(tv, tn, &r)) {
            is_reg = true;
        } else if (slice_has_reg(tv, tn)) {
            diag_error_at(a->file, tv[0].line, tv[0].col,
                          "unsupported register expression in memory operand");
            free(dt);
            free(terms);
            return false;
        }

        if (is_reg) {
            if (terms[t].sign < 0) {
                diag_error_at(a->file, tv[0].line, tv[0].col,
                              "address register cannot be negated");
                free(dt);
                free(terms);
                return false;
            }
            if (r->width != 8) {
                diag_error_at(a->file, tv[0].line, tv[0].col,
                              "address register must be 64-bit");
                free(dt);
                free(terms);
                return false;
            }
            if (has_scale) {
                if ((r->code & 7) == 4) {
                    diag_error_at(a->file, tv[0].line, tv[0].col,
                                  "rsp/r12 cannot be an index register");
                    free(dt);
                    free(terms);
                    return false;
                }
                if (op->index) {
                    diag_error_at(a->file, tv[0].line, tv[0].col,
                                  "too many registers in memory operand");
                    free(dt);
                    free(terms);
                    return false;
                }
                op->index = r;
                op->scale = scale;
            } else if (!op->base) {
                op->base = r;
            } else if (!op->index) {
                op->index = r;
            } else {
                diag_error_at(a->file, tv[0].line, tv[0].col,
                              "too many registers in memory operand");
                free(dt);
                free(terms);
                return false;
            }
        } else {
            if (!first_const) {
                push_punct(dt, &dn, terms[t].sign < 0 ? "-" : "+",
                           tv[0].line, tv[0].col);
            } else if (terms[t].sign < 0) {
                push_punct(dt, &dn, "-", tv[0].line, tv[0].col);
            }
            for (size_t k = 0; k < tn; k++) {
                dt[dn++] = tv[k]; /* 借用记号原文 */
            }
            first_const = false;
        }
    }

    if (dn > 0) {
        LangExpr *e = NULL;
        if (!lang_parse_expr_tokens(a->file, dt, dn, &e)) {
            free(dt);
            free(terms);
            return false;
        }
        op->disp = e;
        op->disp_has_symbol = expr_has_symbol(e);
    }
    free(dt);
    free(terms);
    return true;
}

static bool parse_operand(Asm *a, const LangTok *v, size_t n, Operand *op) {
    memset(op, 0, sizeof *op);
    if (n == 0) {
        diag_error_at(a->file, 0, 0, "missing operand");
        return false;
    }
    op->line = v[0].line;
    op->col = v[0].col;

    size_t i = 0;
    if (v[0].kind == LANG_TOK_IDENT) {
        int w = width_prefix(v[0].text);
        if (w) {
            op->width = w;
            i = 1;
        }
    }
    if (i >= n) {
        diag_error_at(a->file, v[0].line, v[0].col,
                      "size prefix requires a memory operand");
        return false;
    }
    if (is_punct(&v[i], "[")) {
        if (!is_punct(&v[n - 1], "]")) {
            diag_error_at(a->file, v[i].line, v[i].col,
                          "unterminated memory operand");
            return false;
        }
        int depth = 0;
        for (size_t k = i; k < n; k++) {
            if (is_punct(&v[k], "(") || is_punct(&v[k], "[")) {
                depth++;
            } else if (is_punct(&v[k], ")") || is_punct(&v[k], "]")) {
                depth--;
                if (depth == 0 && k != n - 1) {
                    diag_error_at(a->file, v[k].line, v[k].col,
                                  "unexpected token after memory operand");
                    return false;
                }
            }
        }
        return parse_mem(a, v + i + 1, n - i - 2, op);
    }
    if (op->width) {
        diag_error_at(a->file, v[0].line, v[0].col,
                      "size prefix requires a memory operand");
        return false;
    }
    if (n == 1 && v[0].kind == LANG_TOK_IDENT) {
        const RegDef *r = reg_lookup(v[0].text);
        if (r) {
            op->kind = OP_REG;
            op->reg = r;
            return true;
        }
    }
    LangExpr *e = NULL;
    if (!lang_parse_expr_tokens(a->file, v, n, &e)) {
        return false;
    }
    op->kind = OP_IMM;
    op->imm = e;
    return true;
}

/* ================================================================
 * 内存操作数编码分析
 * ================================================================ */

typedef struct {
    int      mod, rm;
    bool     has_sib;
    int      sib_scale, sib_index, sib_base;
    int      disp_len;
    uint64_t disp;
    bool     rex_x, rex_b;
} MemEnc;

/* 解析 [base + index*scale + disp]，确定 ModRM/SIB 形态与位移长度。
 * 含符号引用的位移固定使用 32 位，保证两趟长度一致。 */
static bool mem_analyze(Asm *a, const Operand *m, MemEnc *me) {
    memset(me, 0, sizeof *me);
    bool pass2 = a->pass == 2;
    bool has_sym = m->disp && m->disp_has_symbol;
    int64_t v = 0;

    if (m->disp) {
        if (!has_sym || pass2) {
            if (!asm_eval(a, m->disp, &v)) {
                return false;
            }
        }
    }

    me->rex_b = m->base && m->base->code >= 8;
    me->rex_x = m->index && m->index->code >= 8;

    if (!m->base) {
        /* 无基址：SIB base=101 + disp32（绝对地址） */
        me->mod = 0;
        me->rm = 4;
        me->has_sib = true;
        me->sib_base = 5;
        me->sib_index = m->index ? (m->index->code & 7) : 4;
        me->sib_scale = m->scale ? m->scale : 1;
        me->disp_len = 4;
        me->disp = (uint64_t)v;
        if (pass2 || !has_sym) {
            if (!value_fits(v, 32, true)) {
                diag_error_at(a->file, m->line, m->col,
                              "address %" PRId64 " is not 32-bit", v);
                return false;
            }
        }
        return true;
    }

    int b3 = m->base->code & 7;
    int dl;
    if (has_sym) {
        dl = 4;
    } else if (b3 == 5) {
        /* rbp/r13 的 mod=00 表示 RIP 相对，必须显式位移 */
        dl = value_fits(v, 8, true) ? 1 : 4;
    } else if (v == 0) {
        dl = 0;
    } else if (value_fits(v, 8, true)) {
        dl = 1;
    } else {
        dl = 4;
    }

    if (dl == 1 && !value_fits(v, 8, true)) {
        diag_error_at(a->file, m->line, m->col,
                      "displacement %" PRId64 " out of range for disp8", v);
        return false;
    }
    if (dl == 4 && (!has_sym || pass2) && !value_fits(v, 32, true)) {
        diag_error_at(a->file, m->line, m->col,
                      "displacement %" PRId64 " out of range for disp32", v);
        return false;
    }

    me->disp_len = dl;
    me->mod = dl == 0 ? 0 : (dl == 1 ? 1 : 2);
    me->has_sib = (m->index != NULL) || b3 == 4;
    if (me->has_sib) {
        me->rm = 4;
        me->sib_base = b3;
        me->sib_index = m->index ? (m->index->code & 7) : 4;
        me->sib_scale = m->scale ? m->scale : 1;
    } else {
        me->rm = b3;
    }
    me->disp = (uint64_t)v;
    return true;
}

/* ================================================================
 * 基础编码工具
 * ================================================================ */

static void put8(SBuf *b, unsigned v) {
    sbuf_putc(b, (char)(v & 0xFF));
}

static void put_le(SBuf *b, uint64_t v, int n) {
    for (int i = 0; i < n; i++) {
        sbuf_putc(b, (char)((v >> (8 * i)) & 0xFF));
    }
}

static bool expect_nops(Asm *a, const char *mn, int got, int want, int line,
                        int col) {
    if (got == want) {
        return true;
    }
    diag_error_at(a->file, line, col,
                  "instruction '%s' expects %d operand%s, got %d", mn, want,
                  want == 1 ? "" : "s", got);
    return false;
}

/* 从寄存器/内存操作数推导统一的操作数宽度（字节）。 */
static bool operand_width(Asm *a, const Operand *ops, int n, int *width,
                          const char *mn, int line, int col) {
    int w = 0;
    for (int i = 0; i < n; i++) {
        if (ops[i].kind == OP_REG) {
            if (w && w != ops[i].reg->width) {
                diag_error_at(a->file, line, col,
                              "operand size mismatch in '%s'", mn);
                return false;
            }
            w = ops[i].reg->width;
        } else if (ops[i].kind == OP_MEM && ops[i].width) {
            if (w && w != ops[i].width) {
                diag_error_at(a->file, line, col,
                              "operand size mismatch in '%s'", mn);
                return false;
            }
            w = ops[i].width;
        }
    }
    if (!w) {
        diag_error_at(a->file, line, col,
                      "operand size required for '%s' "
                      "(add byte/word/dword/qword)",
                      mn);
        return false;
    }
    *width = w;
    return true;
}

/* 计算 REX 字节并判断是否需要写出。 */
static bool build_rex(Asm *a, bool w, int reg_field, const Operand *rmop,
                      const MemEnc *me, const Operand *ops, int nops, int line,
                      int col, int *rex_out, bool *need_out) {
    bool r = reg_field >= 8;
    bool x = false, b = false;
    if (rmop && rmop->kind == OP_MEM && me) {
        x = me->rex_x;
        b = me->rex_b;
    }
    if (rmop && rmop->kind == OP_REG && rmop->reg->code >= 8) {
        b = true;
    }
    bool        need = w || r || x || b;
    bool        high8 = false;
    const char *high_name = NULL;

    for (int i = 0; i < nops; i++) {
        const Operand *op = &ops[i];
        if (op->kind != OP_REG) {
            continue;
        }
        if (op->reg->high8) {
            high8 = true;
            high_name = op->reg->name;
        }
        if (op->reg->force_rex) {
            need = true;
        }
        if (op->reg->code >= 8) {
            need = true;
        }
    }
    if (high8 && need) {
        diag_error_at(a->file, line, col,
                      "high-byte register '%s' cannot be used with a REX "
                      "prefix",
                      high_name ? high_name : "?");
        return false;
    }
    *rex_out = 0x40 | (w ? 8 : 0) | (r ? 4 : 0) | (x ? 2 : 0) | (b ? 1 : 0);
    *need_out = need;
    return true;
}

/* 写出 ModRM/SIB/位移。me 为 NULL 表示操作数是寄存器或 RIP 相对。 */
static bool emit_modrm(Asm *a, SBuf *b, const Operand *rmop, int reg_field,
                       const MemEnc *me) {
    if (rmop->kind == OP_REG) {
        put8(b, 0xC0 | ((reg_field & 7) << 3) | (rmop->reg->code & 7));
        return true;
    }
    if (rmop->rip_rel) {
        put8(b, 0x05 | ((reg_field & 7) << 3));
        uint32_t d = 0;
        if (a->pass == 2) {
            int64_t target;
            if (!asm_eval(a, rmop->disp, &target)) {
                return false;
            }
            uint64_t insn_addr = a->org_base +
                                 a->secs[a->cur].file_off +
                                 a->secs[a->cur].bytes.len;
            int64_t next = (int64_t)insn_addr + (int64_t)b->len + 4;
            int64_t disp = target - next;
            if (!value_fits(disp, 32, true)) {
                diag_error_at(a->file, rmop->line, rmop->col,
                              "RIP-relative displacement out of range");
                return false;
            }
            d = (uint32_t)disp;
        }
        put_le(b, d, 4);
        return true;
    }
    put8(b, (me->mod << 6) | ((reg_field & 7) << 3) | (me->rm & 7));
    if (me->has_sib) {
        int ss = me->sib_scale == 1   ? 0
                 : me->sib_scale == 2 ? 1
                 : me->sib_scale == 4 ? 2
                                      : 3;
        put8(b, (ss << 6) | ((me->sib_index & 7) << 3) |
                    (me->sib_base & 7));
    }
    put_le(b, me->disp, me->disp_len);
    return true;
}

/* 通用 r/m, reg 或 reg, r/m 编码。 */
static bool emit_binary(Asm *a, SBuf *b, int width, const Operand *rmop,
                        int reg_field, unsigned opc8, unsigned opcw,
                        const Operand *ops, int nops, int line, int col) {
    if (rmop->kind != OP_REG && rmop->kind != OP_MEM) {
        diag_error_at(a->file, rmop->line, rmop->col,
                      "expected register or memory operand");
        return false;
    }
    MemEnc me;
    bool   use_me = false;
    if (rmop->kind == OP_MEM && !rmop->rip_rel) {
        if (!mem_analyze(a, rmop, &me)) {
            return false;
        }
        use_me = true;
    }
    int  rex = 0;
    bool need = false;
    if (!build_rex(a, width == 8, reg_field, rmop, use_me ? &me : NULL, ops,
                   nops, line, col, &rex, &need)) {
        return false;
    }
    if (width == 2) {
        put8(b, 0x66);
    }
    if (need) {
        put8(b, rex);
    }
    put8(b, width == 1 ? opc8 : opcw);
    return emit_modrm(a, b, rmop, reg_field, use_me ? &me : NULL);
}

/* 形如 C6/C7、80/81、F6/F7 的 r/m, imm 编码；imm 为 NULL 时无立即数。 */
static bool emit_imm_rm(Asm *a, SBuf *b, int width, const Operand *dst,
                        int ext, const LangExpr *imm, unsigned opc8,
                        unsigned opcw, const char *mn, int line, int col) {
    if (dst->kind != OP_REG && dst->kind != OP_MEM) {
        diag_error_at(a->file, dst->line, dst->col, "invalid destination");
        return false;
    }
    MemEnc me;
    bool   use_me = false;
    if (dst->kind == OP_MEM && !dst->rip_rel) {
        if (!mem_analyze(a, dst, &me)) {
            return false;
        }
        use_me = true;
    }
    int  rex = 0;
    bool need = false;
    if (!build_rex(a, width == 8, ext, dst, use_me ? &me : NULL, dst, 1, line,
                   col, &rex, &need)) {
        return false;
    }
    if (width == 2) {
        put8(b, 0x66);
    }
    if (need) {
        put8(b, rex);
    }
    put8(b, width == 1 ? opc8 : opcw);
    if (!emit_modrm(a, b, dst, ext, use_me ? &me : NULL)) {
        return false;
    }
    if (imm) {
        int64_t v;
        if (!eval_maybe_symbol(a, imm, &v)) {
            return false;
        }
        int ilen = width == 1 ? 1 : (width == 2 ? 2 : 4);
        int bits = width == 1 ? 8 : (width == 8 ? 32 : width * 8);
        if (!check_value(a, v, bits, width == 8, line, col, mn)) {
            return false;
        }
        put_le(b, (uint64_t)v, ilen);
    }
    return true;
}

/* mov reg, imm：8/16/32 位用 B0/B8+rd，64 位用 C7 /0 符号扩展 imm32。 */
static bool emit_mov_reg_imm(Asm *a, SBuf *b, int width, const Operand *reg,
                             const LangExpr *imm, int line, int col) {
    int     code = reg->reg->code;
    bool    high8 = reg->reg->high8;
    bool    force = reg->reg->force_rex;
    int64_t v;

    if (!eval_maybe_symbol(a, imm, &v)) {
        return false;
    }

    if (width == 1) {
        bool need = force || code >= 8;
        if (high8 && need) {
            diag_error_at(a->file, line, col,
                          "high-byte register '%s' cannot be used with a REX "
                          "prefix",
                          reg->reg->name);
            return false;
        }
        if (need) {
            put8(b, 0x40 | (code >= 8 ? 1 : 0));
        }
        put8(b, 0xB0 | (code & 7));
        if (!check_value(a, v, 8, false, line, col, "mov immediate")) {
            return false;
        }
        put_le(b, (uint64_t)v, 1);
        return true;
    }
    if (width == 2) {
        bool need = code >= 8;
        put8(b, 0x66);
        if (need) {
            put8(b, 0x40 | (code >= 8 ? 1 : 0));
        }
        put8(b, 0xB8 | (code & 7));
        if (!check_value(a, v, 16, false, line, col, "mov immediate")) {
            return false;
        }
        put_le(b, (uint64_t)v, 2);
        return true;
    }
    if (width == 4) {
        bool need = code >= 8;
        if (need) {
            put8(b, 0x40 | (code >= 8 ? 1 : 0));
        }
        put8(b, 0xB8 | (code & 7));
        if (!check_value(a, v, 32, false, line, col, "mov immediate")) {
            return false;
        }
        put_le(b, (uint64_t)v, 4);
        return true;
    }
    put8(b, 0x48 | (code >= 8 ? 1 : 0));
    put8(b, 0xC7);
    put8(b, 0xC0 | (code & 7));
    if (!check_value(a, v, 32, true, line, col, "mov immediate")) {
        return false;
    }
    put_le(b, (uint64_t)v, 4);
    return true;
}

/* ================================================================
 * 指令编码
 * ================================================================ */

static bool enc_mov(Asm *a, OperandList *ol, const char *mn, SBuf *b,
                    int line, int col) {
    if (!expect_nops(a, mn, ol->n, 2, line, col)) {
        return false;
    }
    Operand *x = &ol->ops[0];
    Operand *y = &ol->ops[1];

    if (x->kind == OP_IMM) {
        diag_error_at(a->file, x->line, x->col,
                      "destination of 'mov' cannot be an immediate");
        return false;
    }
    if (y->kind == OP_IMM) {
        if (x->kind == OP_REG) {
            return emit_mov_reg_imm(a, b, x->reg->width, x, y->imm, line, col);
        }
        if (x->kind == OP_MEM) {
            if (!x->width) {
                diag_error_at(a->file, line, col,
                              "operand size required for 'mov' "
                              "(add byte/word/dword/qword)");
                return false;
            }
            return emit_imm_rm(a, b, x->width, x, 0, y->imm, 0xC6, 0xC7, mn,
                               line, col);
        }
    }

    int width;
    if (!operand_width(a, ol->ops, 2, &width, mn, line, col)) {
        return false;
    }
    if (x->kind == OP_REG && y->kind == OP_MEM) {
        return emit_binary(a, b, width, y, x->reg->code, 0x8A, 0x8B, ol->ops,
                           2, line, col);
    }
    if (x->kind == OP_MEM && y->kind == OP_REG) {
        return emit_binary(a, b, width, x, y->reg->code, 0x88, 0x89, ol->ops,
                           2, line, col);
    }
    if (x->kind == OP_REG && y->kind == OP_REG) {
        return emit_binary(a, b, width, x, y->reg->code, 0x88, 0x89, ol->ops,
                           2, line, col);
    }
    if (x->kind == OP_MEM && y->kind == OP_MEM) {
        diag_error_at(a->file, line, col,
                      "'mov' does not support memory-to-memory operands");
        return false;
    }
    diag_error_at(a->file, line, col, "invalid operands for 'mov'");
    return false;
}

static bool enc_movabs(Asm *a, OperandList *ol, const char *mn, SBuf *b,
                       int line, int col) {
    if (!expect_nops(a, mn, ol->n, 2, line, col)) {
        return false;
    }
    Operand *x = &ol->ops[0];
    Operand *y = &ol->ops[1];
    if (x->kind != OP_REG || x->reg->width != 8) {
        diag_error_at(a->file, line, col,
                      "'movabs' requires a 64-bit register destination");
        return false;
    }
    if (y->kind != OP_IMM) {
        diag_error_at(a->file, line, col,
                      "'movabs' requires an immediate source");
        return false;
    }
    int code = x->reg->code;
    put8(b, 0x48 | (code >= 8 ? 1 : 0));
    put8(b, 0xB8 | (code & 7));
    int64_t v;
    if (!eval_maybe_symbol(a, y->imm, &v)) {
        return false;
    }
    put_le(b, (uint64_t)v, 8);
    return true;
}

static bool enc_lea(Asm *a, OperandList *ol, const char *mn, SBuf *b, int line,
                    int col) {
    if (!expect_nops(a, mn, ol->n, 2, line, col)) {
        return false;
    }
    Operand *x = &ol->ops[0];
    Operand *y = &ol->ops[1];
    if (x->kind != OP_REG || y->kind != OP_MEM) {
        diag_error_at(a->file, line, col,
                      "'lea' requires a register and a memory operand");
        return false;
    }
    int width = x->reg->width;
    if (width == 1) {
        diag_error_at(a->file, line, col,
                      "'lea' does not support an 8-bit destination");
        return false;
    }
    if (y->width && y->width != width) {
        diag_error_at(a->file, line, col, "operand size mismatch in 'lea'");
        return false;
    }
    return emit_binary(a, b, width, y, x->reg->code, 0x8D, 0x8D, ol->ops, 2,
                       line, col);
}

typedef struct {
    const char *mn;
    unsigned    rr8, rrW; /* r/m, reg */
    unsigned    r8, rW;   /* reg, r/m */
    int         ext;      /* group-1 立即数扩展号 */
} AluDef;

static const AluDef ALU[] = {
    {"add", 0x00, 0x01, 0x02, 0x03, 0},
    {"or", 0x08, 0x09, 0x0A, 0x0B, 1},
    {"and", 0x20, 0x21, 0x22, 0x23, 4},
    {"sub", 0x28, 0x29, 0x2A, 0x2B, 5},
    {"xor", 0x30, 0x31, 0x32, 0x33, 6},
    {"cmp", 0x38, 0x39, 0x3A, 0x3B, 7},
};

static const AluDef *alu_lookup(const char *mn) {
    for (size_t i = 0; i < sizeof ALU / sizeof ALU[0]; i++) {
        if (strcasecmp(ALU[i].mn, mn) == 0) {
            return &ALU[i];
        }
    }
    return NULL;
}

static bool enc_alu(Asm *a, OperandList *ol, const AluDef *d, SBuf *b, int line,
                    int col) {
    if (!expect_nops(a, d->mn, ol->n, 2, line, col)) {
        return false;
    }
    Operand *x = &ol->ops[0];
    Operand *y = &ol->ops[1];
    int      width;
    if (!operand_width(a, ol->ops, 2, &width, d->mn, line, col)) {
        return false;
    }
    if (y->kind == OP_IMM) {
        if (x->kind == OP_IMM) {
            diag_error_at(a->file, line, col, "both operands are immediates");
            return false;
        }
        return emit_imm_rm(a, b, width, x, d->ext, y->imm, 0x80, 0x81, d->mn,
                           line, col);
    }
    if (x->kind == OP_IMM) {
        diag_error_at(a->file, line, col,
                      "destination cannot be an immediate");
        return false;
    }
    if (x->kind == OP_MEM && y->kind == OP_MEM) {
        diag_error_at(a->file, line, col,
                      "memory-to-memory operands are not supported");
        return false;
    }
    if (x->kind == OP_MEM) {
        return emit_binary(a, b, width, x, y->reg->code, d->rr8, d->rrW,
                           ol->ops, 2, line, col);
    }
    if (y->kind == OP_REG) {
        return emit_binary(a, b, width, x, y->reg->code, d->rr8, d->rrW,
                           ol->ops, 2, line, col);
    }
    return emit_binary(a, b, width, y, x->reg->code, d->r8, d->rW, ol->ops, 2,
                       line, col);
}

static bool enc_test(Asm *a, OperandList *ol, const char *mn, SBuf *b, int line,
                     int col) {
    if (!expect_nops(a, mn, ol->n, 2, line, col)) {
        return false;
    }
    Operand *x = &ol->ops[0];
    Operand *y = &ol->ops[1];
    int      width;
    if (!operand_width(a, ol->ops, 2, &width, mn, line, col)) {
        return false;
    }
    if (y->kind == OP_IMM) {
        if (x->kind == OP_IMM) {
            diag_error_at(a->file, line, col, "both operands are immediates");
            return false;
        }
        return emit_imm_rm(a, b, width, x, 0, y->imm, 0xF6, 0xF7, mn, line,
                           col);
    }
    if (x->kind == OP_IMM || y->kind != OP_REG) {
        diag_error_at(a->file, line, col, "invalid operands for 'test'");
        return false;
    }
    if (x->kind == OP_MEM && y->kind == OP_MEM) {
        diag_error_at(a->file, line, col,
                      "'test' does not support memory-to-memory operands");
        return false;
    }
    return emit_binary(a, b, width, x, y->reg->code, 0x84, 0x85, ol->ops, 2,
                       line, col);
}

static bool enc_unary(Asm *a, OperandList *ol, const char *mn, unsigned opc8,
                      unsigned opcw, int ext, SBuf *b, int line, int col) {
    if (!expect_nops(a, mn, ol->n, 1, line, col)) {
        return false;
    }
    int width;
    if (!operand_width(a, ol->ops, 1, &width, mn, line, col)) {
        return false;
    }
    return emit_imm_rm(a, b, width, &ol->ops[0], ext, NULL, opc8, opcw, mn,
                       line, col);
}

static bool enc_push(Asm *a, OperandList *ol, SBuf *b, int line, int col) {
    const char *mn = "push";
    if (!expect_nops(a, mn, ol->n, 1, line, col)) {
        return false;
    }
    Operand *x = &ol->ops[0];

    if (x->kind == OP_REG) {
        int w = x->reg->width;
        if (w != 2 && w != 8) {
            diag_error_at(a->file, line, col,
                          "'push' requires a 16- or 64-bit register");
            return false;
        }
        bool need = x->reg->code >= 8;
        if (w == 2) {
            put8(b, 0x66);
        }
        if (need) {
            put8(b, 0x40 | (x->reg->code >= 8 ? 1 : 0));
        }
        put8(b, 0x50 | (x->reg->code & 7));
        return true;
    }
    if (x->kind == OP_IMM) {
        int64_t v;
        if (!eval_maybe_symbol(a, x->imm, &v)) {
            return false;
        }
        if (!check_value(a, v, 32, true, line, col, "push immediate")) {
            return false;
        }
        put8(b, 0x68);
        put_le(b, (uint64_t)v, 4);
        return true;
    }
    if (x->kind == OP_MEM) {
        int w = x->width ? x->width : 8;
        if (w != 2 && w != 8) {
            diag_error_at(a->file, line, col,
                          "'push' requires a word or qword memory operand");
            return false;
        }
        if (w == 2) {
            put8(b, 0x66);
        }
        MemEnc me;
        bool   use_me = false;
        if (!x->rip_rel) {
            if (!mem_analyze(a, x, &me)) {
                return false;
            }
            use_me = true;
        }
        int  rex = 0;
        bool need = false;
        if (!build_rex(a, false, 6, x, use_me ? &me : NULL, ol->ops, 1, line,
                       col, &rex, &need)) {
            return false;
        }
        if (need) {
            put8(b, rex);
        }
        put8(b, 0xFF);
        return emit_modrm(a, b, x, 6, use_me ? &me : NULL);
    }
    diag_error_at(a->file, line, col, "invalid operand for 'push'");
    return false;
}

static bool enc_pop(Asm *a, OperandList *ol, SBuf *b, int line, int col) {
    const char *mn = "pop";
    if (!expect_nops(a, mn, ol->n, 1, line, col)) {
        return false;
    }
    Operand *x = &ol->ops[0];

    if (x->kind == OP_REG) {
        int w = x->reg->width;
        if (w != 2 && w != 8) {
            diag_error_at(a->file, line, col,
                          "'pop' requires a 16- or 64-bit register");
            return false;
        }
        bool need = x->reg->code >= 8;
        if (w == 2) {
            put8(b, 0x66);
        }
        if (need) {
            put8(b, 0x40 | (x->reg->code >= 8 ? 1 : 0));
        }
        put8(b, 0x58 | (x->reg->code & 7));
        return true;
    }
    if (x->kind == OP_MEM) {
        int w = x->width ? x->width : 8;
        if (w != 2 && w != 8) {
            diag_error_at(a->file, line, col,
                          "'pop' requires a word or qword memory operand");
            return false;
        }
        if (w == 2) {
            put8(b, 0x66);
        }
        MemEnc me;
        bool   use_me = false;
        if (!x->rip_rel) {
            if (!mem_analyze(a, x, &me)) {
                return false;
            }
            use_me = true;
        }
        int  rex = 0;
        bool need = false;
        if (!build_rex(a, false, 0, x, use_me ? &me : NULL, ol->ops, 1, line,
                       col, &rex, &need)) {
            return false;
        }
        if (need) {
            put8(b, rex);
        }
        put8(b, 0x8F);
        return emit_modrm(a, b, x, 0, use_me ? &me : NULL);
    }
    diag_error_at(a->file, line, col, "invalid operand for 'pop'");
    return false;
}

static int jcc_code(const char *mn) {
    static const struct {
        const char *n;
        int         c;
    } T[] = {
        {"jo", 0},    {"jno", 1},  {"jb", 2},   {"jc", 2},   {"jnae", 2},
        {"jae", 3},   {"jnb", 3},  {"jnc", 3},  {"je", 4},   {"jz", 4},
        {"jne", 5},   {"jnz", 5},  {"jbe", 6},  {"jna", 6},  {"ja", 7},
        {"jnbe", 7},  {"js", 8},   {"jns", 9},  {"jp", 10},  {"jpe", 10},
        {"jnp", 11},  {"jpo", 11}, {"jl", 12},  {"jnge", 12}, {"jge", 13},
        {"jnl", 13},  {"jle", 14}, {"jng", 14}, {"jg", 15},  {"jnle", 15},
    };
    for (size_t i = 0; i < sizeof T / sizeof T[0]; i++) {
        if (strcasecmp(T[i].n, mn) == 0) {
            return T[i].c;
        }
    }
    return -1;
}

/* 直接跳转/调用：记录第一趟布局，第二趟回填位移。 */
static bool emit_direct_branch(Asm *a, SBuf *b, bool is_call, int cc,
                               OperandList *ol, int line, int col) {
    bool near = true;
    if (!is_call && a->branch_near) {
        near = a->branch_near[a->cur_index] != 0;
    }
    int rel = (!is_call && !near) ? 1 : 4;

    if (is_call) {
        put8(b, 0xE8);
    } else if (cc < 0) {
        put8(b, near ? 0xE9 : 0xEB);
    } else if (near) {
        put8(b, 0x0F);
        put8(b, (unsigned)(0x80 + cc));
    } else {
        put8(b, (unsigned)(0x70 + cc));
    }

    int64_t disp = 0;
    if (a->pass == 2) {
        int64_t target;
        if (!asm_eval(a, ol->ops[0].imm, &target)) {
            return false;
        }
        uint64_t insn_addr = a->org_base + a->secs[a->cur].file_off +
                             a->secs[a->cur].bytes.len;
        int64_t next = (int64_t)insn_addr + (int64_t)b->len + rel;
        disp = target - next;
        if (!value_fits(disp, rel == 1 ? 8 : 32, true)) {
            diag_error_at(a->file, line, col, "branch target out of range");
            return false;
        }
    }
    put_le(b, (uint64_t)disp, rel);

    if (a->pass == 1 && a->collect_branches && !is_call) {
        if (a->n_branches == a->cap_branches) {
            size_t ncap = a->cap_branches ? a->cap_branches * 2 : 8;
            a->branches = (BranchRec *)xrealloc(
                a->branches, ncap * sizeof *a->branches);
            a->cap_branches = ncap;
        }
        BranchRec *rec = &a->branches[a->n_branches++];
        rec->stmt = a->cur_index;
        rec->cc = cc;
        rec->target = ol->ops[0].imm;
        ol->ops[0].imm = NULL; /* 所有权转移给 BranchRec */
        rec->sec = a->cur;
        rec->off = a->secs[a->cur].size;
        rec->size = (uint32_t)b->len;
    }
    return true;
}

static bool enc_indirect(Asm *a, OperandList *ol, int ext, const char *mn,
                         SBuf *b, int line, int col) {
    Operand *x = &ol->ops[0];
    if (x->kind == OP_REG && x->reg->width != 8) {
        diag_error_at(a->file, line, col,
                      "indirect '%s' requires a 64-bit operand", mn);
        return false;
    }
    if (x->kind == OP_MEM && x->width && x->width != 8) {
        diag_error_at(a->file, line, col,
                      "indirect '%s' requires a 64-bit operand", mn);
        return false;
    }
    MemEnc me;
    bool   use_me = false;
    if (x->kind == OP_MEM && !x->rip_rel) {
        if (!mem_analyze(a, x, &me)) {
            return false;
        }
        use_me = true;
    }
    int  rex = 0;
    bool need = false;
    if (!build_rex(a, false, ext, x, use_me ? &me : NULL, ol->ops, 1, line,
                   col, &rex, &need)) {
        return false;
    }
    if (need) {
        put8(b, rex);
    }
    put8(b, 0xFF);
    return emit_modrm(a, b, x, ext, use_me ? &me : NULL);
}

static bool enc_jmp(Asm *a, OperandList *ol, SBuf *b, int line, int col) {
    if (!expect_nops(a, "jmp", ol->n, 1, line, col)) {
        return false;
    }
    if (ol->ops[0].kind == OP_IMM) {
        return emit_direct_branch(a, b, false, -1, ol, line, col);
    }
    if (ol->ops[0].kind == OP_REG || ol->ops[0].kind == OP_MEM) {
        return enc_indirect(a, ol, 4, "jmp", b, line, col);
    }
    diag_error_at(a->file, line, col, "invalid operand for 'jmp'");
    return false;
}

static bool enc_jcc(Asm *a, OperandList *ol, int cc, const char *mn, SBuf *b,
                    int line, int col) {
    if (!expect_nops(a, mn, ol->n, 1, line, col)) {
        return false;
    }
    if (ol->ops[0].kind != OP_IMM) {
        diag_error_at(a->file, line, col,
                      "'%s' requires a label or constant target", mn);
        return false;
    }
    return emit_direct_branch(a, b, false, cc, ol, line, col);
}

static bool enc_call(Asm *a, OperandList *ol, SBuf *b, int line, int col) {
    if (!expect_nops(a, "call", ol->n, 1, line, col)) {
        return false;
    }
    if (ol->ops[0].kind == OP_IMM) {
        return emit_direct_branch(a, b, true, -1, ol, line, col);
    }
    if (ol->ops[0].kind == OP_REG || ol->ops[0].kind == OP_MEM) {
        return enc_indirect(a, ol, 2, "call", b, line, col);
    }
    diag_error_at(a->file, line, col, "invalid operand for 'call'");
    return false;
}

static bool enc_ret(Asm *a, OperandList *ol, SBuf *b, int line, int col) {
    if (ol->n == 0) {
        put8(b, 0xC3);
        return true;
    }
    if (ol->n == 1 && ol->ops[0].kind == OP_IMM) {
        int64_t v;
        if (!eval_maybe_symbol(a, ol->ops[0].imm, &v)) {
            return false;
        }
        if (!check_value(a, v, 16, false, line, col, "ret immediate")) {
            return false;
        }
        put8(b, 0xC2);
        put_le(b, (uint64_t)v, 2);
        return true;
    }
    diag_error_at(a->file, line, col,
                  "'ret' expects no operand or an immediate");
    return false;
}

static bool enc_nop(Asm *a, OperandList *ol, SBuf *b, int line, int col) {
    if (!expect_nops(a, "nop", ol->n, 0, line, col)) {
        return false;
    }
    put8(b, 0x90);
    return true;
}

static bool enc_int(Asm *a, OperandList *ol, SBuf *b, int line, int col) {
    if (!expect_nops(a, "int", ol->n, 1, line, col)) {
        return false;
    }
    if (ol->ops[0].kind != OP_IMM) {
        diag_error_at(a->file, line, col,
                      "'int' requires an immediate operand");
        return false;
    }
    int64_t v;
    if (!eval_maybe_symbol(a, ol->ops[0].imm, &v)) {
        return false;
    }
    if (!check_value(a, v, 8, false, line, col, "int immediate")) {
        return false;
    }
    put8(b, 0xCD);
    put_le(b, (uint64_t)v, 1);
    return true;
}

static bool enc_syscall(Asm *a, OperandList *ol, SBuf *b, int line, int col) {
    if (!expect_nops(a, "syscall", ol->n, 0, line, col)) {
        return false;
    }
    put8(b, 0x0F);
    put8(b, 0x05);
    return true;
}

static bool dispatch_insn(Asm *a, const char *mn, int mline, int mcol,
                          OperandList *ol, SBuf *b) {
    int line = mline, col = mcol;

    if (strcasecmp(mn, "mov") == 0) {
        return enc_mov(a, ol, mn, b, line, col);
    }
    if (strcasecmp(mn, "movabs") == 0) {
        return enc_movabs(a, ol, mn, b, line, col);
    }
    if (strcasecmp(mn, "lea") == 0) {
        return enc_lea(a, ol, mn, b, line, col);
    }
    const AluDef *alu = alu_lookup(mn);
    if (alu) {
        return enc_alu(a, ol, alu, b, line, col);
    }
    if (strcasecmp(mn, "test") == 0) {
        return enc_test(a, ol, mn, b, line, col);
    }
    if (strcasecmp(mn, "inc") == 0) {
        return enc_unary(a, ol, mn, 0xFE, 0xFF, 0, b, line, col);
    }
    if (strcasecmp(mn, "dec") == 0) {
        return enc_unary(a, ol, mn, 0xFE, 0xFF, 1, b, line, col);
    }
    if (strcasecmp(mn, "neg") == 0) {
        return enc_unary(a, ol, mn, 0xF6, 0xF7, 3, b, line, col);
    }
    if (strcasecmp(mn, "not") == 0) {
        return enc_unary(a, ol, mn, 0xF6, 0xF7, 2, b, line, col);
    }
    if (strcasecmp(mn, "push") == 0) {
        return enc_push(a, ol, b, line, col);
    }
    if (strcasecmp(mn, "pop") == 0) {
        return enc_pop(a, ol, b, line, col);
    }
    if (strcasecmp(mn, "jmp") == 0) {
        return enc_jmp(a, ol, b, line, col);
    }
    if (strcasecmp(mn, "call") == 0) {
        return enc_call(a, ol, b, line, col);
    }
    int cc = jcc_code(mn);
    if (cc >= 0) {
        return enc_jcc(a, ol, cc, mn, b, line, col);
    }
    if (strcasecmp(mn, "ret") == 0) {
        return enc_ret(a, ol, b, line, col);
    }
    if (strcasecmp(mn, "nop") == 0) {
        return enc_nop(a, ol, b, line, col);
    }
    if (strcasecmp(mn, "int") == 0) {
        return enc_int(a, ol, b, line, col);
    }
    if (strcasecmp(mn, "syscall") == 0) {
        return enc_syscall(a, ol, b, line, col);
    }
    diag_error_at(a->file, mline, mcol, "unsupported instruction '%s'", mn);
    return false;
}

static bool parse_operands(Asm *a, const LangIrStmt *s, size_t body,
                           OperandList *out) {
    out->n = 0;
    if (body >= s->n) {
        return true;
    }
    LangTok *merged = NULL;
    size_t   m = 0;
    if (!merge_local_refs(a, s->v + body, s->n - body, &merged, &m)) {
        return false;
    }
    Slice *slices = NULL;
    size_t count = 0;
    bool   ok = split_operands(a, merged, m, 0, s->line, s->col, &slices,
                               &count);
    if (ok && count > 3) {
        diag_error_at(a->file, s->line, s->col, "too many operands");
        ok = false;
    }
    if (ok) {
        for (size_t k = 0; k < count; k++) {
            if (!parse_operand(a, merged + slices[k].start, slices[k].len,
                               &out->ops[out->n])) {
                ok = false;
                break;
            }
            out->n++;
        }
    }
    if (!ok) {
        for (int k = 0; k < out->n; k++) {
            operand_free(&out->ops[k]);
        }
        out->n = 0;
    }
    free(slices);
    lang_toklist_free(merged, m);
    return ok;
}

static bool encode_insn(Asm *a, const LangIrStmt *s, size_t body, SBuf *b) {
    const LangTok *head = &s->v[body];
    OperandList    ol;
    ol.n = 0;
    bool ok = parse_operands(a, s, body + 1, &ol);
    if (ok) {
        ok = dispatch_insn(a, head->text, head->line, head->col, &ol, b);
    }
    for (int i = 0; i < ol.n; i++) {
        operand_free(&ol.ops[i]);
    }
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

static bool asm_data(Asm *a, const LangIrStmt *s, size_t body, const char *dir,
                     int width) {
    Slice *slices = NULL;
    size_t count = 0;

    if (body >= s->n) {
        diag_error_at(a->file, s->line, s->col,
                      "%s requires at least one operand", dir);
        return false;
    }
    if (!split_operands(a, s->v, s->n, body, s->line, s->col, &slices,
                        &count)) {
        return false;
    }
    int sec = sec_current(a);
    if (a->pass == 1) {
        a->secs[sec].size += (uint64_t)(count * (size_t)width);
    } else {
        for (size_t k = 0; k < count; k++) {
            int64_t val;
            if (!eval_operand(a, s->v + slices[k].start, slices[k].len,
                              &val) ||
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

static void asm_init(Asm *a, const char *file, int *branch_near) {
    a->file = file;
    a->secs = NULL;
    a->n_secs = 0;
    a->cap_secs = 0;
    a->cur = -1;
    a->org_base = 0;
    a->last_label = NULL;
    lang_symtab_init(&a->syms);
    a->pass = 1;
    a->seen_org = false;
    a->seen_stmt = false;
    a->branch_near = branch_near;
    a->cur_index = 0;
    a->collect_branches = false;
    a->branches = NULL;
    a->n_branches = 0;
    a->cap_branches = 0;
}

static void asm_dispose(Asm *a) {
    for (size_t k = 0; k < a->n_secs; k++) {
        free(a->secs[k].name);
        sbuf_free(&a->secs[k].bytes);
    }
    free(a->secs);
    free(a->last_label);
    lang_symtab_free(&a->syms);
    for (size_t k = 0; k < a->n_branches; k++) {
        lang_expr_free(a->branches[k].target);
    }
    free(a->branches);
    a->secs = NULL;
    a->n_secs = a->cap_secs = 0;
    a->last_label = NULL;
    a->branches = NULL;
    a->n_branches = a->cap_branches = 0;
}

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
        bool ok2 = asm_data(a, s, body + 1, canon, data_width(head->text));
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

    int sec = sec_current(a);
    SBuf tmp;
    sbuf_init(&tmp);
    bool ok2 = encode_insn(a, s, body, &tmp);
    if (ok2) {
        if (a->pass == 1) {
            a->secs[sec].size += (uint64_t)tmp.len;
        } else if (tmp.len > 0) {
            sbuf_putn(&a->secs[sec].bytes, tmp.data, tmp.len);
        }
    }
    sbuf_free(&tmp);
    a->seen_stmt = true;
    return ok2;
}

static bool asm_pass(Asm *a, const LangIr *ir) {
    for (size_t i = 0; i < ir->n; i++) {
        a->cur_index = i;
        if (!asm_stmt(a, &ir->v[i])) {
            return false;
        }
    }
    return true;
}

/* 分配段输出偏移（按首次出现顺序拼接）。 */
static void assign_file_off(Asm *a) {
    uint64_t off = 0;
    for (size_t k = 0; k < a->n_secs; k++) {
        a->secs[k].file_off = off;
        off += a->secs[k].size;
    }
}

/* 松弛一轮：按当前 branch_near 布局，再检查每个 short 分支的位移是否
 * 落在 rel8 内；放不下则标记 near（单调增长，保证收敛）。成功时
 * *changed 表示本轮是否新增了 near 分支。 */
static bool relax_step(const char *file, const LangIr *ir, int *branch_near,
                       bool *changed) {
    Asm a;
    asm_init(&a, file, branch_near);
    a.collect_branches = true;
    a.pass = 1;

    bool ok = asm_pass(&a, ir);
    if (ok) {
        assign_file_off(&a);
    }

    *changed = false;
    for (size_t k = 0; ok && k < a.n_branches; k++) {
        const BranchRec *rec = &a.branches[k];
        if (branch_near[rec->stmt]) {
            continue;
        }
        int64_t target;
        if (!asm_eval(&a, rec->target, &target)) {
            ok = false;
            break;
        }
        uint64_t insn_addr =
            a.org_base + a.secs[rec->sec].file_off + rec->off;
        int64_t next = (int64_t)insn_addr + (int64_t)rec->size;
        int64_t disp = target - next;
        if (!value_fits(disp, 8, true)) {
            branch_near[rec->stmt] = 1;
            *changed = true;
        }
    }
    asm_dispose(&a);
    return ok;
}

bool lang_asm_assemble(const char *file, const LangIr *ir,
                       const LangAsmOptions *opt, SBuf *out) {
    size_t nstmt = ir->n ? ir->n : 1;
    int   *branch_near = (int *)xmalloc(nstmt * sizeof *branch_near);
    memset(branch_near, 0, nstmt * sizeof *branch_near);

    bool relax = !(opt && opt->branch_relax == 1);
    bool ok = true;

    if (relax) {
        bool changed = false;
        int  rounds = 0;
        do {
            if (rounds++ >= 1000) {
                diag_error(file, 0, "branch relaxation did not converge");
                ok = false;
                break;
            }
            if (!relax_step(file, ir, branch_near, &changed)) {
                ok = false;
                break;
            }
        } while (changed);
    }

    Asm a;
    asm_init(&a, file, relax ? branch_near : NULL);

    if (ok) {
        a.pass = 1;
        ok = asm_pass(&a, ir);
    }
    if (ok) {
        assign_file_off(&a);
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

    asm_dispose(&a);
    free(branch_near);
    return ok;
}
