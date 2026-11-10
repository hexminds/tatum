#include "lang_asm.h"

#include "compat.h"
#include "diag.h"
#include "lang_cpu_tables.h"
#include "lang_eval.h"
#include "lang_insn_tables.h"
#include "lang_parser.h"
#include "lang_symbol.h"

#include <errno.h>
#include <float.h>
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

/* CPU 能力位、CPU 型号表与指令 -> 扩展映射由 lang_cpu_tables.h 提供，
 * 该文件由 tools/gen_cpu_tables.py 生成。 */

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

    bool        cpu_restricted; /* 是否由 cpu 伪指令限制能力 */
    CpuFeat     cpu_feat;       /* 当前允许的指令集扩展位 */
    const char *cpu_name;       /* 当前 cpu 名（静态表项或 "all"） */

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
 * 引号字面量
 * ================================================================ */

static int hex_val(int c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

/* 解码带引号的字面量（text 含首尾引号）。成功时 *bytes 为 malloc 分配
 * 的字节串（长度 0 时为 NULL），*n 为字节数，*quote 为引号字符。
 * 支持的转义：\\ \' \" \n \r \t \0 \xHH；其他转义报错。 */
static bool decode_quoted(Asm *a, const LangTok *t, unsigned char **bytes,
                          size_t *n, char *quote) {
    const char *s = t->text;
    size_t      len = strlen(s);
    SBuf        buf;

    sbuf_init(&buf);
    *quote = s[0];
    for (size_t i = 1; i + 1 < len; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c != '\\') {
            sbuf_putc(&buf, (char)c);
            continue;
        }
        i++;
        if (i + 1 >= len) {
            diag_error_at(a->file, t->line, t->col,
                          "unterminated escape sequence in string literal");
            sbuf_free(&buf);
            return false;
        }
        char e = s[i];
        switch (e) {
        case '\\':
            c = '\\';
            break;
        case '\'':
            c = '\'';
            break;
        case '"':
            c = '"';
            break;
        case 'n':
            c = '\n';
            break;
        case 'r':
            c = '\r';
            break;
        case 't':
            c = '\t';
            break;
        case '0':
            c = 0;
            break;
        case 'x': {
            int hi = (i + 2 < len) ? hex_val((unsigned char)s[i + 1]) : -1;
            int lo = (i + 3 < len) ? hex_val((unsigned char)s[i + 2]) : -1;
            if (hi < 0 || lo < 0) {
                diag_error_at(a->file, t->line, t->col,
                              "invalid \\x escape in string literal");
                sbuf_free(&buf);
                return false;
            }
            c = (unsigned char)(hi * 16 + lo);
            i += 2;
            break;
        }
        default:
            diag_error_at(a->file, t->line, t->col,
                          "unknown escape sequence '\\%c' in string literal",
                          e);
            sbuf_free(&buf);
            return false;
        }
        sbuf_putc(&buf, (char)c);
    }
    *n = buf.len;
    *bytes = (unsigned char *)sbuf_steal(&buf);
    return true;
}

/* 单引号字符常量：必须恰好解码出一个字节，返回其值。 */
static bool decode_char_const(Asm *a, const LangTok *t, int64_t *out) {
    unsigned char *bytes = NULL;
    size_t         n = 0;
    char           quote = 0;

    if (!decode_quoted(a, t, &bytes, &n, &quote)) {
        return false;
    }
    if (quote != '\'') {
        free(bytes);
        diag_error_at(a->file, t->line, t->col,
                      "string literal is only allowed in db");
        return false;
    }
    if (n != 1) {
        free(bytes);
        diag_error_at(a->file, t->line, t->col,
                      "character constant must contain exactly one byte");
        return false;
    }
    *out = (int64_t)bytes[0];
    free(bytes);
    return true;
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

    case LANG_EXPR_FLOAT:
        diag_error_at(a->file, e->line, e->col,
                      "floating-point literal is only allowed in float/double "
                      "initializers");
        return false;

    case LANG_EXPR_STRING: {
        /* asm_eval 只持有字面量原文，借用临时记号交给解码器。 */
        LangTok t;
        t.kind = LANG_TOK_STRING;
        t.text = e->u.text;
        t.line = e->line;
        t.col = e->col;
        return decode_char_const(a, &t, out);
    }

    case LANG_EXPR_CURRENT: {
        int      sec = sec_current(a);
        uint64_t off =
            (a->pass == 1) ? a->secs[sec].size : a->secs[sec].bytes.len;
        *out = (int64_t)(a->org_base + a->secs[sec].file_off + off);
        return true;
    }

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
    case LANG_EXPR_CURRENT:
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

    /* SSE 寄存器：width = 16，仅用于浮点/SIMD 指令，不能出现在地址中 */
    {"xmm0", 0, 16, false, false},  {"xmm1", 1, 16, false, false},
    {"xmm2", 2, 16, false, false},  {"xmm3", 3, 16, false, false},
    {"xmm4", 4, 16, false, false},  {"xmm5", 5, 16, false, false},
    {"xmm6", 6, 16, false, false},  {"xmm7", 7, 16, false, false},
    {"xmm8", 8, 16, false, false},  {"xmm9", 9, 16, false, false},
    {"xmm10", 10, 16, false, false}, {"xmm11", 11, 16, false, false},
    {"xmm12", 12, 16, false, false}, {"xmm13", 13, 16, false, false},
    {"xmm14", 14, 16, false, false}, {"xmm15", 15, 16, false, false},

    /* AVX 寄存器：width = 32，仅用于 VEX 编码的 256 位指令 */
    {"ymm0", 0, 32, false, false},  {"ymm1", 1, 32, false, false},
    {"ymm2", 2, 32, false, false},  {"ymm3", 3, 32, false, false},
    {"ymm4", 4, 32, false, false},  {"ymm5", 5, 32, false, false},
    {"ymm6", 6, 32, false, false},  {"ymm7", 7, 32, false, false},
    {"ymm8", 8, 32, false, false},  {"ymm9", 9, 32, false, false},
    {"ymm10", 10, 32, false, false}, {"ymm11", 11, 32, false, false},
    {"ymm12", 12, 32, false, false}, {"ymm13", 13, 32, false, false},
    {"ymm14", 14, 32, false, false}, {"ymm15", 15, 32, false, false},
};

/* x87 栈寄存器 st / st(i)。width 0 表示非通用宽度，仅由 x87 编码
 * 逻辑解释。不经 reg_lookup 查找，避免被当作地址寄存器或普通操作数。 */
static const RegDef ST_REGS[8] = {
    {"st(0)", 0, 0, false, false}, {"st(1)", 1, 0, false, false},
    {"st(2)", 2, 0, false, false}, {"st(3)", 3, 0, false, false},
    {"st(4)", 4, 0, false, false}, {"st(5)", 5, 0, false, false},
    {"st(6)", 6, 0, false, false}, {"st(7)", 7, 0, false, false},
};

static const RegDef *reg_lookup(const char *name) {
    for (size_t i = 0; i < sizeof REGS / sizeof REGS[0]; i++) {
        if (strcasecmp(REGS[i].name, name) == 0) {
            return &REGS[i];
        }
    }
    return NULL;
}

/* 通用寄存器：宽度 1/2/4/8。xmm（16）、ymm（32）与 st（0）不是地址寄存器。 */
static bool reg_is_gpr(const RegDef *r) {
    return r && r->width >= 1 && r->width <= 8;
}

/* ================================================================
 * 操作数模型与解析
 * ================================================================ */

typedef enum { OP_REG, OP_MEM, OP_IMM, OP_ST } OpKind;

typedef struct {
    OpKind        kind;
    int           width;   /* 显式宽度前缀（字节），0 表示未给 */
    const RegDef *reg;     /* OP_REG */
    int           st;      /* OP_ST：x87 栈寄存器下标 0..7 */
    bool          rip_rel; /* [rel ...] */
    const RegDef *base;
    const RegDef *index;
    int           scale;
    LangExpr     *disp;    /* OP_MEM 位移表达式，拥有所有权 */
    bool          disp_has_symbol;
    LangExpr     *imm;     /* OP_IMM，拥有所有权 */
    int           line, col;
} Operand;

/* 一条指令的操作数列表；最多四个（vinsertf128/vextractf128 等 AVX
 * 形式需要“目标、源、源、imm8”）。 */
typedef struct {
    Operand ops[4];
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
    if (strcasecmp(s, "tword") == 0) {
        return 10;
    }
    return 0;
}

static bool slice_single_reg(const LangTok *v, size_t n, const RegDef **out) {
    if (n == 1 && v[0].kind == LANG_TOK_IDENT) {
        const RegDef *r = reg_lookup(v[0].text);
        if (reg_is_gpr(r)) {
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
        if (v[i].kind == LANG_TOK_IDENT && reg_is_gpr(reg_lookup(v[i].text))) {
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
    /* x87 栈寄存器：st 等价于 st(0)，st(i) 的 i 为 0..7。 */
    if (v[i].kind == LANG_TOK_IDENT && strcasecmp(v[i].text, "st") == 0) {
        int idx = 0;
        if (i + 1 < n) {
            int64_t iv;
            if (i + 4 != n || !is_punct(&v[i + 1], "(") ||
                v[i + 2].kind != LANG_TOK_NUMBER || !is_punct(&v[i + 3], ")")) {
                diag_error_at(a->file, v[i].line, v[i].col,
                              "invalid x87 register; expected st or st(0) to "
                              "st(7)");
                return false;
            }
            if (!lang_parse_int(v[i + 2].text, &iv) || iv < 0 || iv > 7) {
                diag_error_at(a->file, v[i + 2].line, v[i + 2].col,
                              "x87 stack register index must be 0..7");
                return false;
            }
            idx = (int)iv;
        }
        op->kind = OP_ST;
        op->st = idx;
        return true;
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
            if (!reg_is_gpr(ops[i].reg)) {
                diag_error_at(a->file, line, col,
                              "instruction '%s' requires general-purpose "
                              "registers",
                              mn);
                return false;
            }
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

/* 双字节操作码（0F xx）的 r/m, reg 编码。 */
static bool emit_0f_binary(Asm *a, SBuf *b, int width, const Operand *rmop,
                           int reg_field, unsigned opcode, const Operand *ops,
                           int nops, int line, int col) {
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
    put8(b, 0x0F);
    put8(b, opcode);
    return emit_modrm(a, b, rmop, reg_field, use_me ? &me : NULL);
}

/* 0F xx /ext ib 形式，用于 bt/bts/btr/btc 的立即数形式。 */
static bool emit_0f_imm_rm(Asm *a, SBuf *b, int width, const Operand *dst,
                           int ext, const LangExpr *imm, unsigned opcode,
                           const char *mn, int line, int col) {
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
    put8(b, 0x0F);
    put8(b, opcode);
    if (!emit_modrm(a, b, dst, ext, use_me ? &me : NULL)) {
        return false;
    }
    int64_t v;
    if (!eval_maybe_symbol(a, imm, &v) ||
        !check_value(a, v, 8, false, line, col, mn)) {
        return false;
    }
    put8(b, (unsigned)v);
    return true;
}

/* bt/bts/btr/btc：r/m, reg 与 r/m, imm8 两种形式（16/32/64 位）。 */
static bool enc_bit_test(Asm *a, OperandList *ol, const char *mn,
                         unsigned opc_reg, int ext, SBuf *b, int line,
                         int col) {
    if (!expect_nops(a, mn, ol->n, 2, line, col)) {
        return false;
    }
    Operand *dst = &ol->ops[0];
    Operand *src = &ol->ops[1];
    int      width;
    if (!operand_width(a, ol->ops, 2, &width, mn, line, col)) {
        return false;
    }
    if (width == 1) {
        diag_error_at(a->file, line, col,
                      "'%s' requires a 16-, 32- or 64-bit operand", mn);
        return false;
    }
    if (dst->kind == OP_IMM) {
        diag_error_at(a->file, line, col,
                      "destination cannot be an immediate");
        return false;
    }
    if (src->kind == OP_IMM) {
        return emit_0f_imm_rm(a, b, width, dst, ext, src->imm, 0xBA, mn, line,
                              col);
    }
    if (src->kind != OP_REG || !reg_is_gpr(src->reg)) {
        diag_error_at(a->file, src->line, src->col,
                      "'%s' source must be a general-purpose register or an "
                      "immediate",
                      mn);
        return false;
    }
    return emit_0f_binary(a, b, width, dst, src->reg->code, opc_reg, ol->ops,
                          2, line, col);
}

/* bsf/bsr：reg, r/m（16/32/64 位）。 */
static bool enc_bit_scan(Asm *a, OperandList *ol, const char *mn,
                         unsigned opcode, SBuf *b, int line, int col) {
    if (!expect_nops(a, mn, ol->n, 2, line, col)) {
        return false;
    }
    Operand *dst = &ol->ops[0];
    Operand *src = &ol->ops[1];
    int      width;
    if (!operand_width(a, ol->ops, 2, &width, mn, line, col)) {
        return false;
    }
    if (width == 1) {
        diag_error_at(a->file, line, col,
                      "'%s' requires a 16-, 32- or 64-bit operand", mn);
        return false;
    }
    if (dst->kind != OP_REG || !reg_is_gpr(dst->reg)) {
        diag_error_at(a->file, dst->line, dst->col,
                      "'%s' destination must be a general-purpose register",
                      mn);
        return false;
    }
    return emit_0f_binary(a, b, width, src, dst->reg->code, opcode, ol->ops, 2,
                          line, col);
}

/* popcnt/lzcnt/tzcnt reg, r/m：F3 前缀 + 0F 8x。 */
static bool enc_bit_count(Asm *a, OperandList *ol, const char *mn,
                          unsigned opcode, SBuf *b, int line, int col) {
    if (!expect_nops(a, mn, ol->n, 2, line, col)) {
        return false;
    }
    Operand *dst = &ol->ops[0];
    Operand *src = &ol->ops[1];
    int      width;
    if (!operand_width(a, ol->ops, 2, &width, mn, line, col)) {
        return false;
    }
    if (width == 1) {
        diag_error_at(a->file, line, col,
                      "'%s' requires a 16-, 32- or 64-bit operand", mn);
        return false;
    }
    if (dst->kind != OP_REG || !reg_is_gpr(dst->reg)) {
        diag_error_at(a->file, dst->line, dst->col,
                      "'%s' destination must be a general-purpose register",
                      mn);
        return false;
    }
    put8(b, 0xF3);
    return emit_0f_binary(a, b, width, src, dst->reg->code, opcode, ol->ops, 2,
                          line, col);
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
 * cpu 能力设置
 * ================================================================ */

/* 把该语句剩余记号拼接并转小写；点为语句位置后的全部记号，允许
 * sse4.1、skylake-avx512 这类带标点的写法。 */
static bool cpu_name_from_stmt(const LangIrStmt *s, size_t body, char *buf,
                               size_t cap) {
    size_t k = 0;

    for (size_t i = body; i < s->n; i++) {
        const char *t = s->v[i].text;
        for (size_t j = 0; t[j]; j++) {
            if (k + 1 >= cap) {
                return false;
            }
            buf[k++] = cpu_fold(t[j]);
        }
    }
    buf[k] = '\0';
    return k > 0;
}

/* 检查指令所需扩展是否被当前 cpu 允许；未限制时一律通过。 */
static bool cpu_allows(const Asm *a, CpuFeat feat, const char *mn, int line,
                       int col) {
    if (feat == 0 || !a->cpu_restricted || (a->cpu_feat & feat) == feat) {
        return true;
    }
    diag_error_at(a->file, line, col,
                  "instruction '%s' requires %s, which is not enabled by cpu "
                  "'%s'",
                  mn, cpu_feat_name(feat), a->cpu_name);
    return false;
}

static bool asm_cpu(Asm *a, const LangIrStmt *s, size_t body) {
    char name[64];

    if (!cpu_name_from_stmt(s, body, name, sizeof name)) {
        diag_error_at(a->file, s->line, s->col, "cpu requires a name");
        return false;
    }
    if (cpu_name_eq(name, "all")) {
        a->cpu_restricted = false;
        a->cpu_feat = 0;
        a->cpu_name = "all";
        return true;
    }
    const CpuDef *d = cpu_lookup(name);
    if (!d) {
        d = cpu_isa_lookup(name);
    }
    if (!d) {
        diag_error_at(a->file, s->line, s->col, "unknown cpu name '%s'", name);
        return false;
    }
    if (d->max_bits < 64) {
        diag_error_at(a->file, s->line, s->col,
                      "cpu '%s' cannot execute 64-bit code; this assembler "
                      "only emits 64-bit output",
                      d->name);
        return false;
    }
    a->cpu_restricted = true;
    a->cpu_feat = d->feat;
    a->cpu_name = d->name;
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

    if (x->kind == OP_REG && !reg_is_gpr(x->reg)) {
        diag_error_at(a->file, x->line, x->col,
                      "'mov' requires general-purpose registers");
        return false;
    }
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
    if (!reg_is_gpr(x->reg)) {
        diag_error_at(a->file, x->line, x->col,
                      "'lea' requires a general-purpose register");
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
    {"adc", 0x10, 0x11, 0x12, 0x13, 2},
    {"sbb", 0x18, 0x19, 0x1A, 0x1B, 3},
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

/* 无操作数、固定字节的指令。 */
typedef struct {
    const char   *mn;
    unsigned char bytes[3];
    int           n;
} FixedDef;

static const FixedDef FIXED[] = {
    {"leave", {0xC9}, 1},
    {"int3", {0xCC}, 1},
    {"hlt", {0xF4}, 1},
    {"ud2", {0x0F, 0x0B}, 2},
    {"clc", {0xF8}, 1},
    {"stc", {0xF9}, 1},
    {"cmc", {0xF5}, 1},
    {"cld", {0xFC}, 1},
    {"std", {0xFD}, 1},
    {"lahf", {0x9F}, 1},
    {"sahf", {0x9E}, 1},
    {"cbw", {0x66, 0x98}, 2},
    {"cwde", {0x98}, 1},
    {"cdqe", {0x48, 0x98}, 2},
    {"cwd", {0x66, 0x99}, 2},
    {"cdq", {0x99}, 1},
    {"cqo", {0x48, 0x99}, 2},
    {"pause", {0xF3, 0x90}, 2},
    {"lfence", {0x0F, 0xAE, 0xE8}, 3},
    {"mfence", {0x0F, 0xAE, 0xF0}, 3},
    {"sfence", {0x0F, 0xAE, 0xF8}, 3},
    {"cpuid", {0x0F, 0xA2}, 2},
    {"rdtsc", {0x0F, 0x31}, 2},
    {"rdtscp", {0x0F, 0x01, 0xF9}, 3},
    {"rdpmc", {0x0F, 0x33}, 2},
    {"xgetbv", {0x0F, 0x01, 0xD0}, 3},
    {"xsetbv", {0x0F, 0x01, 0xD1}, 3},
    {"rdmsr", {0x0F, 0x32}, 2},
    {"wrmsr", {0x0F, 0x30}, 2},
    {"sysenter", {0x0F, 0x34}, 2},
    {"sysexit", {0x0F, 0x35}, 2},
    {"swapgs", {0x0F, 0x01, 0xF8}, 3},
    {"rdpkru", {0x0F, 0x01, 0xEE}, 3},
    {"wrpkru", {0x0F, 0x01, 0xEF}, 3},
    {"invd", {0x0F, 0x08}, 2},
    {"wbinvd", {0x0F, 0x09}, 2},
    {"clts", {0x0F, 0x06}, 2},
    {"cli", {0xFA}, 1},
    {"sti", {0xFB}, 1},
    {"monitor", {0x0F, 0x01, 0xC8}, 3},
    {"mwait", {0x0F, 0x01, 0xC9}, 3},
};

static const FixedDef *fixed_lookup(const char *mn) {
    for (size_t i = 0; i < sizeof FIXED / sizeof FIXED[0]; i++) {
        if (strcasecmp(FIXED[i].mn, mn) == 0) {
            return &FIXED[i];
        }
    }
    return NULL;
}

static bool enc_fixed(Asm *a, OperandList *ol, const FixedDef *d, SBuf *b,
                      int line, int col) {
    if (!expect_nops(a, d->mn, ol->n, 0, line, col)) {
        return false;
    }
    for (int i = 0; i < d->n; i++) {
        put8(b, d->bytes[i]);
    }
    return true;
}

/* ================================================================
 * 字符串指令与串前缀
 * ================================================================ */

/* cond 表示该指令与 repe/repne（F3/F2）搭配，否则只与 rep（F3）搭配。
 * movsd/cmpsd 与 SSE 指令同名：仅无操作数形式按字符串指令处理。 */
typedef struct {
    const char   *mn;
    int           width;
    unsigned char opc;
    bool          cond;
} StrInsnDef;

static const StrInsnDef STR_INSNS[] = {
    {"movsb", 1, 0xA4, false}, {"movsw", 2, 0xA5, false},
    {"movsd", 4, 0xA5, false}, {"movsq", 8, 0xA5, false},
    {"stosb", 1, 0xAA, false}, {"stosw", 2, 0xAB, false},
    {"stosd", 4, 0xAB, false}, {"stosq", 8, 0xAB, false},
    {"lodsb", 1, 0xAC, false}, {"lodsw", 2, 0xAD, false},
    {"lodsd", 4, 0xAD, false}, {"lodsq", 8, 0xAD, false},
    {"cmpsb", 1, 0xA6, true},  {"cmpsw", 2, 0xA7, true},
    {"cmpsd", 4, 0xA7, true},  {"cmpsq", 8, 0xA7, true},
    {"scasb", 1, 0xAE, true},  {"scasw", 2, 0xAF, true},
    {"scasd", 4, 0xAF, true},  {"scasq", 8, 0xAF, true},
};

static const StrInsnDef *string_lookup(const char *mn) {
    for (size_t i = 0; i < sizeof STR_INSNS / sizeof STR_INSNS[0]; i++) {
        if (strcasecmp(STR_INSNS[i].mn, mn) == 0) {
            return &STR_INSNS[i];
        }
    }
    return NULL;
}

static bool enc_string(Asm *a, OperandList *ol, const StrInsnDef *d, SBuf *b,
                       int line, int col) {
    if (!expect_nops(a, d->mn, ol->n, 0, line, col)) {
        return false;
    }
    if (d->width == 2) {
        put8(b, 0x66);
    } else if (d->width == 8) {
        put8(b, 0x48);
    }
    put8(b, d->opc);
    return true;
}

typedef enum { PFX_NONE, PFX_REP, PFX_REPE, PFX_REPNE, PFX_LOCK } PrefixKind;

static bool prefix_kind(const char *mn, PrefixKind *out) {
    if (strcasecmp(mn, "rep") == 0) {
        *out = PFX_REP;
    } else if (strcasecmp(mn, "repe") == 0) {
        *out = PFX_REPE;
    } else if (strcasecmp(mn, "repne") == 0) {
        *out = PFX_REPNE;
    } else if (strcasecmp(mn, "lock") == 0) {
        *out = PFX_LOCK;
    } else {
        return false;
    }
    return true;
}

static const char *prefix_name(PrefixKind pfx) {
    switch (pfx) {
    case PFX_REP:
        return "rep";
    case PFX_REPE:
        return "repe";
    case PFX_REPNE:
        return "repne";
    default:
        return "lock";
    }
}

/* lock 允许的指令集合。 */
static bool lock_allowed_mnemonic(const char *mn) {
    static const char *const ALLOWED[] = {
        "add",  "adc",  "and",        "btc",        "btr",
        "bts",  "cmpxchg", "cmpxchg8b", "cmpxchg16b", "dec",
        "inc",  "neg",  "not",        "or",         "sbb",
        "sub",  "xadd", "xchg",       "xor",
    };

    for (size_t i = 0; i < sizeof ALLOWED / sizeof ALLOWED[0]; i++) {
        if (strcasecmp(ALLOWED[i], mn) == 0) {
            return true;
        }
    }
    return false;
}

/* 前缀与指令组合的合法性检查。operands 已完成解析。 */
static bool validate_prefix(Asm *a, PrefixKind pfx, const LangTok *mn,
                            const OperandList *ol, int line, int col) {
    if (pfx == PFX_LOCK) {
        if (!lock_allowed_mnemonic(mn->text)) {
            diag_error_at(a->file, line, col,
                          "instruction '%s' cannot be used with 'lock'",
                          mn->text);
            return false;
        }
        if (ol->n < 1 || ol->ops[0].kind != OP_MEM) {
            diag_error_at(a->file, line, col,
                          "'lock' requires a memory destination operand");
            return false;
        }
        return true;
    }

    const StrInsnDef *d = string_lookup(mn->text);
    if (ol->n != 0) {
        diag_error_at(a->file, line, col,
                      "'%s' requires a string instruction without operands",
                      prefix_name(pfx));
        return false;
    }
    if (!d || (pfx == PFX_REP) == d->cond) {
        diag_error_at(a->file, line, col,
                      "'%s' cannot be used with instruction '%s'",
                      prefix_name(pfx), mn->text);
        return false;
    }
    return true;
}

/* 写出串前缀字节；rep/repe 均编码为 F3。 */
static unsigned prefix_byte(PrefixKind pfx) {
    return pfx == PFX_REPNE ? 0xF2 : (pfx == PFX_LOCK ? 0xF0 : 0xF3);
}

/* ================================================================
 * 浮点指令编码：SSE 标量 / 打包逻辑
 * ================================================================ */

/* 内存操作数的显式宽度检查；expect 为 0 表示不检查。 */
static bool check_mem_width(Asm *a, const Operand *op, int expect,
                            const char *mn, int line, int col) {
    if (op->kind != OP_MEM || op->width == 0 || expect == 0) {
        return true;
    }
    if (op->width != expect) {
        diag_error_at(a->file, line, col, "operand size mismatch in '%s'", mn);
        return false;
    }
    return true;
}

static bool need_xmm_reg(Asm *a, const Operand *op, const char *mn, int line,
                         int col, const char *what) {
    if (op->kind != OP_REG || op->reg->width != 16) {
        diag_error_at(a->file, line, col, "%s of '%s' must be an xmm register",
                      what, mn);
        return false;
    }
    return true;
}

/* xmm/m 形式的 SSE 编码：强制前缀 + REX + 1..3 字节操作码 + ModRM。 */
static bool emit_sse_modrm(Asm *a, SBuf *b, unsigned pfx, bool rexw,
                           const unsigned char *opc, int nopc, int reg_field,
                           const Operand *rm, bool rm_xmm, const char *mn,
                           int line, int col) {
    if (rm->kind == OP_REG) {
        if (rm_xmm && rm->reg->width != 16) {
            diag_error_at(a->file, rm->line, rm->col,
                          "'%s' requires an xmm register or memory operand",
                          mn);
            return false;
        }
        if (!rm_xmm && !reg_is_gpr(rm->reg)) {
            diag_error_at(a->file, rm->line, rm->col,
                          "'%s' requires a general-purpose register or memory "
                          "operand",
                          mn);
            return false;
        }
    } else if (rm->kind != OP_MEM) {
        diag_error_at(a->file, rm->line, rm->col,
                      "'%s' requires a register or memory operand", mn);
        return false;
    }

    MemEnc me = {0};
    bool   use_me = false;
    if (rm->kind == OP_MEM && !rm->rip_rel) {
        if (!mem_analyze(a, rm, &me)) {
            return false;
        }
        use_me = true;
    }
    int  rex = 0;
    bool need = false;
    if (!build_rex(a, rexw, reg_field, rm, use_me ? &me : NULL, rm, 1, line,
                   col, &rex, &need)) {
        return false;
    }
    if (pfx) {
        put8(b, pfx);
    }
    if (need) {
        put8(b, rex);
    }
    for (int i = 0; i < nopc; i++) {
        put8(b, opc[i]);
    }
    return emit_modrm(a, b, rm, reg_field, use_me ? &me : NULL);
}

typedef struct {
    const char *mn;
    unsigned    pfx;  /* 0、0x66、0xF2 或 0xF3 */
    unsigned    opc;  /* 0F 后的操作码 */
    int         mem_w; /* 期望内存宽度，0 表示不检查 */
} SseBinDef;

static const SseBinDef SSE_BIN[] = {
    {"addss", 0xF3, 0x58, 4},
    {"addsd", 0xF2, 0x58, 8},
    {"subss", 0xF3, 0x5C, 4},
    {"subsd", 0xF2, 0x5C, 8},
    {"mulss", 0xF3, 0x59, 4},
    {"mulsd", 0xF2, 0x59, 8},
    {"divss", 0xF3, 0x5E, 4},
    {"divsd", 0xF2, 0x5E, 8},
    {"sqrtss", 0xF3, 0x51, 4},
    {"sqrtsd", 0xF2, 0x51, 8},
    {"minss", 0xF3, 0x5D, 4},
    {"minsd", 0xF2, 0x5D, 8},
    {"maxss", 0xF3, 0x5F, 4},
    {"maxsd", 0xF2, 0x5F, 8},
    {"comiss", 0x00, 0x2F, 4},
    {"comisd", 0x66, 0x2F, 8},
    {"ucomiss", 0x00, 0x2E, 4},
    {"ucomisd", 0x66, 0x2E, 8},
    {"andps", 0x00, 0x54, 16},
    {"andnps", 0x00, 0x55, 16},
    {"orps", 0x00, 0x56, 16},
    {"xorps", 0x00, 0x57, 16},
    {"andpd", 0x66, 0x54, 16},
    {"andnpd", 0x66, 0x55, 16},
    {"orpd", 0x66, 0x56, 16},
    {"xorpd", 0x66, 0x57, 16},
    {"cvtss2sd", 0xF3, 0x5A, 4},
    {"cvtsd2ss", 0xF2, 0x5A, 8},
    /* 打包单精度 */
    {"addps", 0x00, 0x58, 16},
    {"subps", 0x00, 0x5C, 16},
    {"mulps", 0x00, 0x59, 16},
    {"divps", 0x00, 0x5E, 16},
    {"sqrtps", 0x00, 0x51, 16},
    {"minps", 0x00, 0x5D, 16},
    {"maxps", 0x00, 0x5F, 16},
    {"unpcklps", 0x00, 0x14, 16},
    {"unpckhps", 0x00, 0x15, 16},
    /* 打包双精度 */
    {"addpd", 0x66, 0x58, 16},
    {"subpd", 0x66, 0x5C, 16},
    {"mulpd", 0x66, 0x59, 16},
    {"divpd", 0x66, 0x5E, 16},
    {"sqrtpd", 0x66, 0x51, 16},
    {"minpd", 0x66, 0x5D, 16},
    {"maxpd", 0x66, 0x5F, 16},
    {"unpcklpd", 0x66, 0x14, 16},
    {"unpckhpd", 0x66, 0x15, 16},
    /* 打包整数/浮点转换 */
    {"cvtps2pd", 0x00, 0x5A, 8},
    {"cvtpd2ps", 0x66, 0x5A, 16},
    {"cvtdq2ps", 0x00, 0x5B, 16},
    {"cvtps2dq", 0x66, 0x5B, 16},
    {"cvttps2dq", 0xF3, 0x5B, 16},
    {"cvtdq2pd", 0xF3, 0xE6, 8},
    {"cvtpd2dq", 0xF2, 0xE6, 16},
    {"cvttpd2dq", 0x66, 0xE6, 16},
    /* SSE2 打包整数：算术 */
    {"paddb", 0x66, 0xFC, 16},
    {"paddw", 0x66, 0xFD, 16},
    {"paddd", 0x66, 0xFE, 16},
    {"paddq", 0x66, 0xD4, 16},
    {"psubb", 0x66, 0xF8, 16},
    {"psubw", 0x66, 0xF9, 16},
    {"psubd", 0x66, 0xFA, 16},
    {"psubq", 0x66, 0xFB, 16},
    {"paddsb", 0x66, 0xEC, 16},
    {"paddsw", 0x66, 0xED, 16},
    {"paddusb", 0x66, 0xDC, 16},
    {"paddusw", 0x66, 0xDD, 16},
    {"psubsb", 0x66, 0xE8, 16},
    {"psubsw", 0x66, 0xE9, 16},
    {"psubusb", 0x66, 0xD8, 16},
    {"psubusw", 0x66, 0xD9, 16},
    {"pmullw", 0x66, 0xD5, 16},
    {"pmulhw", 0x66, 0xE5, 16},
    {"pmulhuw", 0x66, 0xE4, 16},
    {"pmuludq", 0x66, 0xF4, 16},
    {"pmaddwd", 0x66, 0xF5, 16},
    {"psadbw", 0x66, 0xF6, 16},
    /* SSE2 打包整数：逻辑 */
    {"pand", 0x66, 0xDB, 16},
    {"pandn", 0x66, 0xDF, 16},
    {"por", 0x66, 0xEB, 16},
    {"pxor", 0x66, 0xEF, 16},
    /* SSE2 打包整数：比较 */
    {"pcmpeqb", 0x66, 0x74, 16},
    {"pcmpeqw", 0x66, 0x75, 16},
    {"pcmpeqd", 0x66, 0x76, 16},
    {"pcmpgtb", 0x66, 0x64, 16},
    {"pcmpgtw", 0x66, 0x65, 16},
    {"pcmpgtd", 0x66, 0x66, 16},
    /* SSE2 打包整数：解包 */
    {"punpcklbw", 0x66, 0x60, 16},
    {"punpcklwd", 0x66, 0x61, 16},
    {"punpckldq", 0x66, 0x62, 16},
    {"punpcklqdq", 0x66, 0x6C, 16},
    {"punpckhbw", 0x66, 0x68, 16},
    {"punpckhwd", 0x66, 0x69, 16},
    {"punpckhdq", 0x66, 0x6A, 16},
    {"punpckhqdq", 0x66, 0x6D, 16},
    /* SSE2 打包整数：打包 */
    {"packsswb", 0x66, 0x63, 16},
    {"packssdw", 0x66, 0x6B, 16},
    {"packuswb", 0x66, 0x67, 16},
    /* SSE2 打包整数：均值与最值 */
    {"pavgb", 0x66, 0xE0, 16},
    {"pavgw", 0x66, 0xE3, 16},
    {"pminsw", 0x66, 0xEA, 16},
    {"pmaxsw", 0x66, 0xEE, 16},
    {"pminub", 0x66, 0xDA, 16},
    {"pmaxub", 0x66, 0xDE, 16},
    /* SSE3 打包浮点与重复传送 */
    {"addsubps", 0xF2, 0xD0, 16},
    {"addsubpd", 0x66, 0xD0, 16},
    {"haddps", 0xF2, 0x7C, 16},
    {"haddpd", 0x66, 0x7C, 16},
    {"hsubps", 0xF2, 0x7D, 16},
    {"hsubpd", 0x66, 0x7D, 16},
    {"movsldup", 0xF3, 0x12, 16},
    {"movshdup", 0xF3, 0x16, 16},
    {"movddup", 0xF2, 0x12, 8},
};

static const SseBinDef *sse_bin_lookup(const char *mn) {
    for (size_t i = 0; i < sizeof SSE_BIN / sizeof SSE_BIN[0]; i++) {
        if (strcasecmp(SSE_BIN[i].mn, mn) == 0) {
            return &SSE_BIN[i];
        }
    }
    return NULL;
}

static bool enc_sse_bin(Asm *a, OperandList *ol, const SseBinDef *d, SBuf *b,
                        int line, int col) {
    if (!expect_nops(a, d->mn, ol->n, 2, line, col)) {
        return false;
    }
    Operand *dst = &ol->ops[0];
    Operand *src = &ol->ops[1];
    if (!need_xmm_reg(a, dst, d->mn, line, col, "destination") ||
        !check_mem_width(a, src, d->mem_w, d->mn, line, col)) {
        return false;
    }
    unsigned char opc[2] = {0x0F, (unsigned char)d->opc};
    return emit_sse_modrm(a, b, d->pfx, false, opc, 2, dst->reg->code, src,
                          true, d->mn, line, col);
}

/* ---------------- SSSE3/SSE4.1：66 0F 38 形式 ---------------- */

/* 两操作数形式：xmm, xmm/m。 */
typedef struct {
    const char *mn;
    unsigned    opc;   /* 0F 38 后的操作码 */
    int         mem_w; /* 期望内存宽度 */
} SseBin38Def;

static const SseBin38Def SSE_BIN38[] = {
    /* SSSE3 */
    {"pshufb", 0x00, 16},
    {"phaddw", 0x01, 16},
    {"phaddd", 0x02, 16},
    {"phaddsw", 0x03, 16},
    {"pmaddubsw", 0x04, 16},
    {"phsubw", 0x05, 16},
    {"phsubd", 0x06, 16},
    {"phsubsw", 0x07, 16},
    {"psignb", 0x08, 16},
    {"psignw", 0x09, 16},
    {"psignd", 0x0A, 16},
    {"pmulhrsw", 0x0B, 16},
    {"pabsb", 0x1C, 16},
    {"pabsw", 0x1D, 16},
    {"pabsd", 0x1E, 16},
    /* SSE4.1 */
    {"pblendvb", 0x10, 16},
    {"blendvps", 0x14, 16},
    {"blendvpd", 0x15, 16},
    {"ptest", 0x17, 16},
    {"pmovsxbw", 0x20, 8},
    {"pmovsxbd", 0x21, 4},
    {"pmovsxbq", 0x22, 2},
    {"pmovsxwd", 0x23, 8},
    {"pmovsxwq", 0x24, 4},
    {"pmovsxdq", 0x25, 8},
    {"pmuldq", 0x28, 16},
    {"pcmpeqq", 0x29, 16},
    {"packusdw", 0x2B, 16},
    {"pmovzxbw", 0x30, 8},
    {"pmovzxbd", 0x31, 4},
    {"pmovzxbq", 0x32, 2},
    {"pmovzxwd", 0x33, 8},
    {"pmovzxwq", 0x34, 4},
    {"pmovzxdq", 0x35, 8},
    {"pminsb", 0x38, 16},
    {"pminsd", 0x39, 16},
    {"pminuw", 0x3A, 16},
    {"pminud", 0x3B, 16},
    {"pmaxsb", 0x3C, 16},
    {"pmaxsd", 0x3D, 16},
    {"pmaxuw", 0x3E, 16},
    {"pmaxud", 0x3F, 16},
    {"pmulld", 0x40, 16},
    {"phminposuw", 0x41, 16},
};

static const SseBin38Def *sse_bin38_lookup(const char *mn) {
    for (size_t i = 0; i < sizeof SSE_BIN38 / sizeof SSE_BIN38[0]; i++) {
        if (strcasecmp(SSE_BIN38[i].mn, mn) == 0) {
            return &SSE_BIN38[i];
        }
    }
    return NULL;
}

static bool enc_sse_bin38(Asm *a, OperandList *ol, const SseBin38Def *d,
                          SBuf *b, int line, int col) {
    if (!expect_nops(a, d->mn, ol->n, 2, line, col)) {
        return false;
    }
    Operand *dst = &ol->ops[0];
    Operand *src = &ol->ops[1];
    if (!need_xmm_reg(a, dst, d->mn, line, col, "destination") ||
        !check_mem_width(a, src, d->mem_w, d->mn, line, col)) {
        return false;
    }
    unsigned char opc[3] = {0x0F, 0x38, (unsigned char)d->opc};
    return emit_sse_modrm(a, b, 0x66, false, opc, 3, dst->reg->code, src, true,
                          d->mn, line, col);
}

/* lddqu xmm, m128：F2 0F F0 /r，仅接受内存操作数。 */
static bool enc_lddqu(Asm *a, OperandList *ol, SBuf *b, int line, int col) {
    if (!expect_nops(a, "lddqu", ol->n, 2, line, col)) {
        return false;
    }
    Operand *dst = &ol->ops[0];
    Operand *src = &ol->ops[1];
    if (!need_xmm_reg(a, dst, "lddqu", line, col, "destination")) {
        return false;
    }
    if (src->kind != OP_MEM) {
        diag_error_at(a->file, src->line, src->col,
                      "'lddqu' requires a memory operand");
        return false;
    }
    if (!check_mem_width(a, src, 16, "lddqu", line, col)) {
        return false;
    }
    unsigned char opc[2] = {0x0F, 0xF0};
    return emit_sse_modrm(a, b, 0xF2, false, opc, 2, dst->reg->code, src, true,
                          "lddqu", line, col);
}

/* movntdqa xmm, m128：66 0F 38 2A /r，仅接受内存操作数。 */
static bool enc_movntdqa(Asm *a, OperandList *ol, SBuf *b, int line, int col) {
    if (!expect_nops(a, "movntdqa", ol->n, 2, line, col)) {
        return false;
    }
    Operand *dst = &ol->ops[0];
    Operand *src = &ol->ops[1];
    if (!need_xmm_reg(a, dst, "movntdqa", line, col, "destination")) {
        return false;
    }
    if (src->kind != OP_MEM) {
        diag_error_at(a->file, src->line, src->col,
                      "'movntdqa' requires a memory operand");
        return false;
    }
    if (!check_mem_width(a, src, 16, "movntdqa", line, col)) {
        return false;
    }
    unsigned char opc[3] = {0x0F, 0x38, 0x2A};
    return emit_sse_modrm(a, b, 0x66, false, opc, 3, dst->reg->code, src, true,
                          "movntdqa", line, col);
}

typedef struct {
    const char *mn;
    unsigned    pfx;
    unsigned    load;  /* xmm, xmm/m */
    unsigned    store; /* xmm/m, xmm */
    int         mem_w;
} SseMovDef;

static const SseMovDef SSE_MOV[] = {
    {"movss", 0xF3, 0x10, 0x11, 4},
    {"movsd", 0xF2, 0x10, 0x11, 8},
    {"movaps", 0x00, 0x28, 0x29, 16},
    {"movups", 0x00, 0x10, 0x11, 16},
    {"movapd", 0x66, 0x28, 0x29, 16},
    {"movupd", 0x66, 0x10, 0x11, 16},
    {"movdqa", 0x66, 0x6F, 0x7F, 16},
    {"movdqu", 0xF3, 0x6F, 0x7F, 16},
};

static const SseMovDef *sse_mov_lookup(const char *mn) {
    for (size_t i = 0; i < sizeof SSE_MOV / sizeof SSE_MOV[0]; i++) {
        if (strcasecmp(SSE_MOV[i].mn, mn) == 0) {
            return &SSE_MOV[i];
        }
    }
    return NULL;
}

static bool enc_sse_mov(Asm *a, OperandList *ol, const SseMovDef *d, SBuf *b,
                        int line, int col) {
    if (!expect_nops(a, d->mn, ol->n, 2, line, col)) {
        return false;
    }
    Operand *dst = &ol->ops[0];
    Operand *src = &ol->ops[1];

    if (dst->kind == OP_MEM && src->kind == OP_MEM) {
        diag_error_at(a->file, line, col,
                      "'%s' does not support memory-to-memory operands",
                      d->mn);
        return false;
    }
    if (dst->kind == OP_MEM) {
        unsigned char opc[2];
        if (!need_xmm_reg(a, src, d->mn, line, col, "source") ||
            !check_mem_width(a, dst, d->mem_w, d->mn, line, col)) {
            return false;
        }
        opc[0] = 0x0F;
        opc[1] = (unsigned char)d->store;
        return emit_sse_modrm(a, b, d->pfx, false, opc, 2, src->reg->code, dst,
                              true, d->mn, line, col);
    }
    unsigned char opc[2];
    if (!need_xmm_reg(a, dst, d->mn, line, col, "destination") ||
        !check_mem_width(a, src, d->mem_w, d->mn, line, col)) {
        return false;
    }
    opc[0] = 0x0F;
    opc[1] = (unsigned char)d->load;
    return emit_sse_modrm(a, b, d->pfx, false, opc, 2, dst->reg->code, src,
                          true, d->mn, line, col);
}

/* SSE 带 imm8 的三操作数形式：xmm, xmm/m, imm8。 */
static bool enc_sse_imm(Asm *a, OperandList *ol, const char *mn, unsigned pfx,
                        const unsigned char *opc, int nopc, int mem_w, SBuf *b,
                        int line, int col) {
    if (!expect_nops(a, mn, ol->n, 3, line, col)) {
        return false;
    }
    Operand *dst = &ol->ops[0];
    Operand *src = &ol->ops[1];
    Operand *imm = &ol->ops[2];
    if (!need_xmm_reg(a, dst, mn, line, col, "destination") ||
        !check_mem_width(a, src, mem_w, mn, line, col)) {
        return false;
    }
    if (imm->kind != OP_IMM) {
        diag_error_at(a->file, imm->line, imm->col,
                      "'%s' requires an 8-bit immediate", mn);
        return false;
    }
    int64_t v;
    if (!eval_maybe_symbol(a, imm->imm, &v) ||
        !check_value(a, v, 8, false, line, col, "immediate")) {
        return false;
    }
    if (!emit_sse_modrm(a, b, pfx, false, opc, nopc, dst->reg->code, src, true,
                        mn, line, col)) {
        return false;
    }
    put8(b, (unsigned)v);
    return true;
}

/* ---------------- SSSE3/SSE4：66 0F 3A 形式 ---------------- */

/* 三操作数形式：xmm, xmm/m, imm8。 */
typedef struct {
    const char *mn;
    unsigned    opc;   /* 0F 3A 后的操作码 */
    int         mem_w; /* 期望内存宽度 */
} SseImm3ADef;

static const SseImm3ADef SSE_IMM3A[] = {
    /* SSSE3 */
    {"palignr", 0x0F, 16},
    /* SSE4.1 */
    {"roundps", 0x08, 16},
    {"roundpd", 0x09, 16},
    {"blendps", 0x0C, 16},
    {"blendpd", 0x0D, 16},
    {"pblendw", 0x0E, 16},
    {"insertps", 0x21, 4},
    {"dpps", 0x40, 16},
    {"dppd", 0x41, 16},
    {"mpsadbw", 0x42, 16},
    /* SSE4.2 */
    {"pcmpestrm", 0x60, 16},
    {"pcmpestri", 0x61, 16},
    {"pcmpistrm", 0x62, 16},
    {"pcmpistri", 0x63, 16},
};

static const SseImm3ADef *sse_imm3a_lookup(const char *mn) {
    for (size_t i = 0; i < sizeof SSE_IMM3A / sizeof SSE_IMM3A[0]; i++) {
        if (strcasecmp(SSE_IMM3A[i].mn, mn) == 0) {
            return &SSE_IMM3A[i];
        }
    }
    return NULL;
}

static bool enc_sse_imm3a(Asm *a, OperandList *ol, const SseImm3ADef *d,
                          SBuf *b, int line, int col) {
    unsigned char opc[3] = {0x0F, 0x3A, (unsigned char)d->opc};
    return enc_sse_imm(a, ol, d->mn, 0x66, opc, 3, d->mem_w, b, line, col);
}

typedef struct {
    const char *mn;
    unsigned    pfx;
    unsigned    opc;
    int         mem_w;
} SseImmDef;

static const SseImmDef SSE_IMM[] = {
    {"cmpps", 0x00, 0xC2, 16},
    {"cmppd", 0x66, 0xC2, 16},
    {"cmpss", 0xF3, 0xC2, 4},
    {"cmpsd", 0xF2, 0xC2, 8},
    {"shufps", 0x00, 0xC6, 16},
    {"shufpd", 0x66, 0xC6, 16},
    {"pshufd", 0x66, 0x70, 16},
    {"pshuflw", 0xF2, 0x70, 16},
    {"pshufhw", 0xF3, 0x70, 16},
};

static const SseImmDef *sse_imm_lookup(const char *mn) {
    for (size_t i = 0; i < sizeof SSE_IMM / sizeof SSE_IMM[0]; i++) {
        if (strcasecmp(SSE_IMM[i].mn, mn) == 0) {
            return &SSE_IMM[i];
        }
    }
    return NULL;
}

static bool enc_sse_imm_def(Asm *a, OperandList *ol, const SseImmDef *d,
                            SBuf *b, int line, int col) {
    unsigned char opc[2] = {0x0F, (unsigned char)d->opc};
    return enc_sse_imm(a, ol, d->mn, d->pfx, opc, 2, d->mem_w, b, line, col);
}

/* ---------------- SSE2 打包整数 ---------------- */

/* 打包整数移位：xmm, xmm/m 与 xmm, imm8 两种形式。 */
typedef struct {
    const char *mn;
    unsigned    opc_rm;   /* xmm, xmm/m：66 0F xx /r */
    unsigned    opc_grp;  /* xmm, imm8：66 0F 71/72/73 /ext ib */
    int         ext;      /* 组形式的 /digit */
} PShiftDef;

static const PShiftDef PSHIFT[] = {
    {"psllw", 0xF1, 0x71, 6}, {"pslld", 0xF2, 0x72, 6},
    {"psllq", 0xF3, 0x73, 6}, {"psrlw", 0xD1, 0x71, 2},
    {"psrld", 0xD2, 0x72, 2}, {"psrlq", 0xD3, 0x73, 2},
    {"psraw", 0xE1, 0x71, 4}, {"psrad", 0xE2, 0x72, 4},
};

static const PShiftDef *pshift_lookup(const char *mn) {
    for (size_t i = 0; i < sizeof PSHIFT / sizeof PSHIFT[0]; i++) {
        if (strcasecmp(PSHIFT[i].mn, mn) == 0) {
            return &PSHIFT[i];
        }
    }
    return NULL;
}

/* 求 imm8 并写出组形式的 ModRM（rm 为目标 xmm）。 */
static bool pshift_emit_imm(Asm *a, SBuf *b, const Operand *dst,
                            const Operand *imm, const char *mn, unsigned grp,
                            int ext, int line, int col) {
    if (imm->kind != OP_IMM) {
        diag_error_at(a->file, imm->line, imm->col,
                      "'%s' requires an 8-bit immediate", mn);
        return false;
    }
    int64_t v;
    if (!eval_maybe_symbol(a, imm->imm, &v) ||
        !check_value(a, v, 8, false, line, col, "immediate")) {
        return false;
    }
    unsigned char opc[2] = {0x0F, (unsigned char)grp};
    if (!emit_sse_modrm(a, b, 0x66, false, opc, 2, ext, dst, true, mn, line,
                        col)) {
        return false;
    }
    put8(b, (unsigned)v);
    return true;
}

static bool enc_pshift(Asm *a, OperandList *ol, const PShiftDef *d, SBuf *b,
                       int line, int col) {
    if (!expect_nops(a, d->mn, ol->n, 2, line, col)) {
        return false;
    }
    Operand *dst = &ol->ops[0];
    Operand *src = &ol->ops[1];
    if (!need_xmm_reg(a, dst, d->mn, line, col, "destination")) {
        return false;
    }
    if (src->kind == OP_IMM) {
        return pshift_emit_imm(a, b, dst, src, d->mn, d->opc_grp, d->ext,
                               line, col);
    }
    if (!check_mem_width(a, src, 16, d->mn, line, col)) {
        return false;
    }
    unsigned char opc[2] = {0x0F, (unsigned char)d->opc_rm};
    return emit_sse_modrm(a, b, 0x66, false, opc, 2, dst->reg->code, src, true,
                          d->mn, line, col);
}

/* pslldq/psrldq xmm, imm8：66 0F 73 /ext ib。 */
static bool enc_pshift_dq(Asm *a, OperandList *ol, const char *mn, int ext,
                          SBuf *b, int line, int col) {
    if (!expect_nops(a, mn, ol->n, 2, line, col)) {
        return false;
    }
    Operand *dst = &ol->ops[0];
    Operand *imm = &ol->ops[1];
    if (!need_xmm_reg(a, dst, mn, line, col, "destination")) {
        return false;
    }
    return pshift_emit_imm(a, b, dst, imm, mn, 0x73, ext, line, col);
}

/* movd/movq：xmm 与通用寄存器/内存之间的 32/64 位传送。 */
static bool enc_movd_xmm(Asm *a, OperandList *ol, const char *mn, int width,
                         SBuf *b, int line, int col) {
    if (!expect_nops(a, mn, ol->n, 2, line, col)) {
        return false;
    }
    Operand *dst = &ol->ops[0];
    Operand *src = &ol->ops[1];
    unsigned char opc[2] = {0x0F, 0x6E};

    if (dst->kind == OP_REG && dst->reg->width == 16) {
        if (src->kind == OP_REG && src->reg->width == 16) {
            if (width != 8) {
                diag_error_at(a->file, src->line, src->col,
                              "'%s' source must be a 32-bit general-purpose "
                              "register or memory operand",
                              mn);
                return false;
            }
            /* movq xmm, xmm：F3 0F 7E */
            opc[1] = 0x7E;
            return emit_sse_modrm(a, b, 0xF3, false, opc, 2, dst->reg->code,
                                  src, true, mn, line, col);
        }
        if (src->kind == OP_REG) {
            if (!reg_is_gpr(src->reg) || src->reg->width != width) {
                diag_error_at(a->file, src->line, src->col,
                              "'%s' source must be a %d-bit general-purpose "
                              "register or memory operand",
                              mn, width * 8);
                return false;
            }
        } else if (src->kind == OP_MEM) {
            if (width == 8) {
                /* movq xmm, m64：F3 0F 7E */
                if (!check_mem_width(a, src, 8, mn, line, col)) {
                    return false;
                }
                opc[1] = 0x7E;
                return emit_sse_modrm(a, b, 0xF3, false, opc, 2,
                                      dst->reg->code, src, true, mn, line,
                                      col);
            }
            if (!check_mem_width(a, src, 4, mn, line, col)) {
                return false;
            }
        } else {
            diag_error_at(a->file, src->line, src->col,
                          "'%s' source must be a general-purpose register or "
                          "memory operand",
                          mn);
            return false;
        }
        return emit_sse_modrm(a, b, 0x66, width == 8, opc, 2, dst->reg->code,
                              src, false, mn, line, col);
    }

    /* 目标是通用寄存器或内存，源必须是 xmm。 */
    if (src->kind != OP_REG || src->reg->width != 16) {
        diag_error_at(a->file, src->line, src->col,
                      "'%s' source must be an xmm register", mn);
        return false;
    }
    if (dst->kind == OP_MEM) {
        if (width == 8) {
            /* movq m64, xmm：66 0F D6 */
            if (!check_mem_width(a, dst, 8, mn, line, col)) {
                return false;
            }
            opc[1] = 0xD6;
            return emit_sse_modrm(a, b, 0x66, false, opc, 2, src->reg->code,
                                  dst, true, mn, line, col);
        }
        if (!check_mem_width(a, dst, 4, mn, line, col)) {
            return false;
        }
    } else if (dst->kind == OP_REG) {
        if (!reg_is_gpr(dst->reg) || dst->reg->width != width) {
            diag_error_at(a->file, dst->line, dst->col,
                          "'%s' destination must be a %d-bit general-purpose "
                          "register or memory operand",
                          mn, width * 8);
            return false;
        }
    } else {
        diag_error_at(a->file, dst->line, dst->col,
                      "'%s' destination must be a general-purpose register or "
                      "memory operand",
                      mn);
        return false;
    }
    opc[1] = 0x7E;
    return emit_sse_modrm(a, b, 0x66, width == 8, opc, 2, src->reg->code, dst,
                          false, mn, line, col);
}

/* ---------------- SSE4.1：插入/提取 ---------------- */

/* 提取 8 位立即数并校验范围；成功时 *v 为值。 */
static bool sse_imm8_operand(Asm *a, const Operand *imm, int line, int col,
                             int64_t *v) {
    if (imm->kind != OP_IMM) {
        diag_error_at(a->file, imm->line, imm->col,
                      "instruction requires an 8-bit immediate operand");
        return false;
    }
    if (!eval_maybe_symbol(a, imm->imm, v) ||
        !check_value(a, *v, 8, false, line, col, "immediate")) {
        return false;
    }
    return true;
}

/* pextrb/pextrd/pextrq/extractps：r/m, xmm, imm8。
 * pextrb 的寄存器形式为 r32（零扩展），内存形式为 m8。 */
static bool enc_pextr(Asm *a, OperandList *ol, const char *mn, unsigned opc,
                      int width, SBuf *b, int line, int col) {
    if (!expect_nops(a, mn, ol->n, 3, line, col)) {
        return false;
    }
    Operand *dst = &ol->ops[0];
    Operand *src = &ol->ops[1];
    Operand *imm = &ol->ops[2];
    int      reg_w = width == 1 ? 4 : width;
    if (!need_xmm_reg(a, src, mn, line, col, "source")) {
        return false;
    }
    if (dst->kind == OP_REG) {
        if (!reg_is_gpr(dst->reg) || dst->reg->width != reg_w) {
            diag_error_at(a->file, dst->line, dst->col,
                          "'%s' destination must be a %d-bit general-purpose "
                          "register or memory operand",
                          mn, reg_w * 8);
            return false;
        }
    } else if (dst->kind == OP_MEM) {
        if (!check_mem_width(a, dst, width, mn, line, col)) {
            return false;
        }
    } else {
        diag_error_at(a->file, dst->line, dst->col,
                      "'%s' destination must be a general-purpose register or "
                      "memory operand",
                      mn);
        return false;
    }
    int64_t v;
    if (!sse_imm8_operand(a, imm, line, col, &v)) {
        return false;
    }
    unsigned char opc3[3] = {0x0F, 0x3A, (unsigned char)opc};
    if (!emit_sse_modrm(a, b, 0x66, width == 8, opc3, 3, src->reg->code, dst,
                        false, mn, line, col)) {
        return false;
    }
    put8(b, (unsigned)v);
    return true;
}

/* pinsrb/pinsrd/pinsrq：xmm, r/m, imm8。
 * pinsrb 的寄存器形式为 r32，内存形式为 m8。 */
static bool enc_pinsr(Asm *a, OperandList *ol, const char *mn, unsigned opc,
                      int width, SBuf *b, int line, int col) {
    if (!expect_nops(a, mn, ol->n, 3, line, col)) {
        return false;
    }
    Operand *dst = &ol->ops[0];
    Operand *src = &ol->ops[1];
    Operand *imm = &ol->ops[2];
    int      reg_w = width == 1 ? 4 : width;
    if (!need_xmm_reg(a, dst, mn, line, col, "destination")) {
        return false;
    }
    if (src->kind == OP_REG) {
        if (!reg_is_gpr(src->reg) || src->reg->width != reg_w) {
            diag_error_at(a->file, src->line, src->col,
                          "'%s' source must be a %d-bit general-purpose "
                          "register or memory operand",
                          mn, reg_w * 8);
            return false;
        }
    } else if (src->kind == OP_MEM) {
        if (!check_mem_width(a, src, width, mn, line, col)) {
            return false;
        }
    } else {
        diag_error_at(a->file, src->line, src->col,
                      "'%s' source must be a general-purpose register or "
                      "memory operand",
                      mn);
        return false;
    }
    int64_t v;
    if (!sse_imm8_operand(a, imm, line, col, &v)) {
        return false;
    }
    unsigned char opc3[3] = {0x0F, 0x3A, (unsigned char)opc};
    if (!emit_sse_modrm(a, b, 0x66, width == 8, opc3, 3, dst->reg->code, src,
                        false, mn, line, col)) {
        return false;
    }
    put8(b, (unsigned)v);
    return true;
}

/* movlps/movhps/movlpd/movhpd：xmm 与 m64 之间的半宽传送。 */
typedef struct {
    const char *mn;
    unsigned    pfx;
    unsigned    load_opc;  /* xmm, m64 */
    unsigned    store_opc; /* m64, xmm */
} SseHalfDef;

static const SseHalfDef SSE_HALF[] = {
    {"movlps", 0x00, 0x12, 0x13},
    {"movhps", 0x00, 0x16, 0x17},
    {"movlpd", 0x66, 0x12, 0x13},
    {"movhpd", 0x66, 0x16, 0x17},
};

static const SseHalfDef *sse_half_lookup(const char *mn) {
    for (size_t i = 0; i < sizeof SSE_HALF / sizeof SSE_HALF[0]; i++) {
        if (strcasecmp(SSE_HALF[i].mn, mn) == 0) {
            return &SSE_HALF[i];
        }
    }
    return NULL;
}

static bool enc_sse_half(Asm *a, OperandList *ol, const SseHalfDef *d,
                         SBuf *b, int line, int col) {
    if (!expect_nops(a, d->mn, ol->n, 2, line, col)) {
        return false;
    }
    Operand      *dst = &ol->ops[0];
    Operand      *src = &ol->ops[1];
    unsigned char opc[2] = {0x0F, 0};

    if (dst->kind == OP_MEM) {
        if (!need_xmm_reg(a, src, d->mn, line, col, "source")) {
            return false;
        }
        if (!check_mem_width(a, dst, 8, d->mn, line, col)) {
            return false;
        }
        opc[1] = (unsigned char)d->store_opc;
        return emit_sse_modrm(a, b, d->pfx, false, opc, 2, src->reg->code,
                              dst, true, d->mn, line, col);
    }
    if (!need_xmm_reg(a, dst, d->mn, line, col, "destination")) {
        return false;
    }
    if (src->kind != OP_MEM) {
        diag_error_at(a->file, src->line, src->col,
                      "'%s' requires a memory source", d->mn);
        return false;
    }
    if (!check_mem_width(a, src, 8, d->mn, line, col)) {
        return false;
    }
    opc[1] = (unsigned char)d->load_opc;
    return emit_sse_modrm(a, b, d->pfx, false, opc, 2, dst->reg->code, src,
                          true, d->mn, line, col);
}

/* movhlps/movlhps xmm, xmm */
typedef struct {
    const char *mn;
    unsigned    opc;
} SseHlDef;

static const SseHlDef SSE_HL[] = {
    {"movhlps", 0x12},
    {"movlhps", 0x16},
};

static const SseHlDef *sse_hl_lookup(const char *mn) {
    for (size_t i = 0; i < sizeof SSE_HL / sizeof SSE_HL[0]; i++) {
        if (strcasecmp(SSE_HL[i].mn, mn) == 0) {
            return &SSE_HL[i];
        }
    }
    return NULL;
}

static bool enc_sse_hl(Asm *a, OperandList *ol, const SseHlDef *d, SBuf *b,
                       int line, int col) {
    if (!expect_nops(a, d->mn, ol->n, 2, line, col)) {
        return false;
    }
    Operand *dst = &ol->ops[0];
    Operand *src = &ol->ops[1];
    if (!need_xmm_reg(a, dst, d->mn, line, col, "destination") ||
        !need_xmm_reg(a, src, d->mn, line, col, "source")) {
        return false;
    }
    unsigned char opc[2] = {0x0F, (unsigned char)d->opc};
    return emit_sse_modrm(a, b, 0x00, false, opc, 2, dst->reg->code, src, true,
                          d->mn, line, col);
}

/* movntdq m128, xmm：仅存储形式。 */
static bool enc_sse_store_only(Asm *a, OperandList *ol, const char *mn,
                               unsigned pfx, unsigned opcode, int mem_w,
                               SBuf *b, int line, int col) {
    if (!expect_nops(a, mn, ol->n, 2, line, col)) {
        return false;
    }
    Operand *dst = &ol->ops[0];
    Operand *src = &ol->ops[1];
    if (!need_xmm_reg(a, src, mn, line, col, "source")) {
        return false;
    }
    if (dst->kind != OP_MEM) {
        diag_error_at(a->file, dst->line, dst->col,
                      "'%s' destination must be a memory operand", mn);
        return false;
    }
    if (!check_mem_width(a, dst, mem_w, mn, line, col)) {
        return false;
    }
    unsigned char opc[2] = {0x0F, (unsigned char)opcode};
    return emit_sse_modrm(a, b, pfx, false, opc, 2, src->reg->code, dst, true,
                          mn, line, col);
}

/* movnti m32|m64, r32|r64 */
static bool enc_movnti(Asm *a, OperandList *ol, SBuf *b, int line, int col) {
    if (!expect_nops(a, "movnti", ol->n, 2, line, col)) {
        return false;
    }
    Operand *dst = &ol->ops[0];
    Operand *src = &ol->ops[1];
    if (src->kind != OP_REG || !reg_is_gpr(src->reg) ||
        (src->reg->width != 4 && src->reg->width != 8)) {
        diag_error_at(a->file, src->line, src->col,
                      "'movnti' source must be a 32- or 64-bit general "
                      "register");
        return false;
    }
    if (dst->kind != OP_MEM) {
        diag_error_at(a->file, dst->line, dst->col,
                      "'movnti' destination must be a memory operand");
        return false;
    }
    int width = src->reg->width;
    if (!check_mem_width(a, dst, width, "movnti", line, col)) {
        return false;
    }
    return emit_0f_binary(a, b, width, dst, src->reg->code, 0xC3, ol->ops, 2,
                          line, col);
}

/* maskmovdqu xmm, xmm */
static bool enc_maskmovdqu(Asm *a, OperandList *ol, SBuf *b, int line,
                           int col) {
    if (!expect_nops(a, "maskmovdqu", ol->n, 2, line, col)) {
        return false;
    }
    Operand *dst = &ol->ops[0];
    Operand *src = &ol->ops[1];
    if (!need_xmm_reg(a, dst, "maskmovdqu", line, col, "destination") ||
        !need_xmm_reg(a, src, "maskmovdqu", line, col, "source")) {
        return false;
    }
    unsigned char opc[2] = {0x0F, 0xF7};
    return emit_sse_modrm(a, b, 0x66, false, opc, 2, dst->reg->code, src, true,
                          "maskmovdqu", line, col);
}

/* 0F xx /ext 的内存单操作数形式：clflush 与 prefetch*。 */
static bool enc_mem_group(Asm *a, OperandList *ol, const char *mn,
                          unsigned opcode, int ext, SBuf *b, int line,
                          int col) {
    if (!expect_nops(a, mn, ol->n, 1, line, col)) {
        return false;
    }
    Operand *m = &ol->ops[0];
    if (m->kind != OP_MEM) {
        diag_error_at(a->file, m->line, m->col,
                      "'%s' requires a memory operand", mn);
        return false;
    }
    MemEnc me;
    bool   use_me = false;
    if (!m->rip_rel) {
        if (!mem_analyze(a, m, &me)) {
            return false;
        }
        use_me = true;
    }
    int  rex = 0;
    bool need = false;
    if (!build_rex(a, false, ext, m, use_me ? &me : NULL, ol->ops, 1, line,
                   col, &rex, &need)) {
        return false;
    }
    if (need) {
        put8(b, rex);
    }
    put8(b, 0x0F);
    put8(b, opcode);
    return emit_modrm(a, b, m, ext, use_me ? &me : NULL);
}

/* roundss/roundsd xmm, xmm/m, imm8 */
static bool enc_sse_round(Asm *a, OperandList *ol, const char *mn,
                          unsigned opc, int mem_w, SBuf *b, int line,
                          int col) {
    unsigned char opc3[3] = {0x0F, 0x3A, (unsigned char)opc};
    return enc_sse_imm(a, ol, mn, 0x66, opc3, 3, mem_w, b, line, col);
}

/* movmskps/movmskpd r32, xmm */
static bool enc_sse_movmsk(Asm *a, OperandList *ol, const char *mn,
                           unsigned pfx, SBuf *b, int line, int col) {
    if (!expect_nops(a, mn, ol->n, 2, line, col)) {
        return false;
    }
    Operand *dst = &ol->ops[0];
    Operand *src = &ol->ops[1];
    if (dst->kind != OP_REG || !reg_is_gpr(dst->reg) ||
        dst->reg->width != 4) {
        diag_error_at(a->file, dst->line, dst->col,
                      "destination of '%s' must be a 32-bit general register",
                      mn);
        return false;
    }
    if (src->kind != OP_REG || src->reg->width != 16) {
        diag_error_at(a->file, src->line, src->col,
                      "source of '%s' must be an xmm register", mn);
        return false;
    }
    unsigned char opc[2] = {0x0F, 0x50};
    return emit_sse_modrm(a, b, pfx, false, opc, 2, dst->reg->code, src, true,
                          mn, line, col);
}

/* cvtsi2ss/cvtsi2sd xmm, r/m32|64 */
static bool enc_cvt_to_fp(Asm *a, OperandList *ol, const char *mn,
                          unsigned pfx, SBuf *b, int line, int col) {
    if (!expect_nops(a, mn, ol->n, 2, line, col)) {
        return false;
    }
    Operand *dst = &ol->ops[0];
    Operand *src = &ol->ops[1];
    if (!need_xmm_reg(a, dst, mn, line, col, "destination")) {
        return false;
    }
    int w = 0;
    if (src->kind == OP_REG && reg_is_gpr(src->reg)) {
        w = src->reg->width;
    } else if (src->kind == OP_MEM) {
        w = src->width;
        if (!w) {
            diag_error_at(a->file, line, col,
                          "operand size required for '%s' "
                          "(add dword or qword)",
                          mn);
            return false;
        }
    }
    if (w != 4 && w != 8) {
        diag_error_at(a->file, src->line, src->col,
                      "'%s' requires a 32- or 64-bit integer operand", mn);
        return false;
    }
    unsigned char opc[2] = {0x0F, 0x2A};
    return emit_sse_modrm(a, b, pfx, w == 8, opc, 2, dst->reg->code, src, false,
                          mn, line, col);
}

/* cvttss2si/cvttsd2si/cvtss2si/cvtsd2si r32|64, xmm/m */
static bool enc_cvt_from_fp(Asm *a, OperandList *ol, const char *mn,
                            unsigned pfx, unsigned opc, int src_w, SBuf *b,
                            int line, int col) {
    if (!expect_nops(a, mn, ol->n, 2, line, col)) {
        return false;
    }
    Operand *dst = &ol->ops[0];
    Operand *src = &ol->ops[1];
    if (dst->kind != OP_REG || !reg_is_gpr(dst->reg) ||
        (dst->reg->width != 4 && dst->reg->width != 8)) {
        diag_error_at(a->file, dst->line, dst->col,
                      "destination of '%s' must be a 32- or 64-bit general "
                      "register",
                      mn);
        return false;
    }
    if (!check_mem_width(a, src, src_w, mn, line, col)) {
        return false;
    }
    unsigned char opc2[2] = {0x0F, (unsigned char)opc};
    return emit_sse_modrm(a, b, pfx, dst->reg->width == 8, opc2, 2,
                          dst->reg->code, src, true, mn, line, col);
}

/* ================================================================
 * 浮点指令编码：x87
 * ================================================================ */

/* 检查 x87 内存操作数宽度；allowed 为允许宽度（字节）的位掩码。 */
static bool x87_check_width(Asm *a, const Operand *m, unsigned allowed,
                            const char *mn, int line, int col) {
    if (m->kind != OP_MEM || m->width == 0) {
        diag_error_at(a->file, line, col,
                      "operand size required for '%s' (add a size prefix)",
                      mn);
        return false;
    }
    if (m->width > 16 || (allowed & (1u << m->width)) == 0) {
        diag_error_at(a->file, line, col, "invalid operand size for '%s'", mn);
        return false;
    }
    return true;
}

/* x87 内存形式：esc 转义字节 + ModRM（ext 为 /digit）。 */
static bool x87_mem(Asm *a, SBuf *b, const Operand *m, unsigned esc, int ext,
                    const char *mn, int line, int col) {
    if (m->kind != OP_MEM) {
        diag_error_at(a->file, line, col, "'%s' requires a memory operand", mn);
        return false;
    }
    MemEnc me;
    bool   use_me = false;
    if (!m->rip_rel) {
        if (!mem_analyze(a, m, &me)) {
            return false;
        }
        use_me = true;
    }
    int  rex = 0;
    bool need = false;
    if (!build_rex(a, false, ext, m, use_me ? &me : NULL, NULL, 0, line, col,
                   &rex, &need)) {
        return false;
    }
    if (need) {
        put8(b, rex);
    }
    put8(b, esc);
    return emit_modrm(a, b, m, ext, use_me ? &me : NULL);
}

static bool enc_x87_fld(Asm *a, OperandList *ol, SBuf *b, int line, int col) {
    if (!expect_nops(a, "fld", ol->n, 1, line, col)) {
        return false;
    }
    Operand *x = &ol->ops[0];
    if (x->kind == OP_ST) {
        put8(b, 0xD9);
        put8(b, (unsigned)(0xC0 + x->st));
        return true;
    }
    if (!x87_check_width(a, x, (1u << 4) | (1u << 8) | (1u << 10), "fld", line,
                         col)) {
        return false;
    }
    unsigned esc = x->width == 4 ? 0xD9 : (x->width == 8 ? 0xDD : 0xDB);
    int      ext = x->width == 10 ? 5 : 0;
    return x87_mem(a, b, x, esc, ext, "fld", line, col);
}

static bool enc_x87_fst(Asm *a, OperandList *ol, SBuf *b, int line, int col) {
    if (!expect_nops(a, "fst", ol->n, 1, line, col)) {
        return false;
    }
    Operand *x = &ol->ops[0];
    if (x->kind == OP_ST) {
        put8(b, 0xDD);
        put8(b, (unsigned)(0xD0 + x->st));
        return true;
    }
    if (!x87_check_width(a, x, (1u << 4) | (1u << 8), "fst", line, col)) {
        return false;
    }
    return x87_mem(a, b, x, x->width == 4 ? 0xD9 : 0xDD, 2, "fst", line, col);
}

static bool enc_x87_fstp(Asm *a, OperandList *ol, SBuf *b, int line, int col) {
    if (!expect_nops(a, "fstp", ol->n, 1, line, col)) {
        return false;
    }
    Operand *x = &ol->ops[0];
    if (x->kind == OP_ST) {
        put8(b, 0xDD);
        put8(b, (unsigned)(0xD8 + x->st));
        return true;
    }
    if (!x87_check_width(a, x, (1u << 4) | (1u << 8) | (1u << 10), "fstp",
                         line, col)) {
        return false;
    }
    unsigned esc = x->width == 4 ? 0xD9 : (x->width == 8 ? 0xDD : 0xDB);
    int      ext = x->width == 10 ? 7 : 3;
    return x87_mem(a, b, x, esc, ext, "fstp", line, col);
}

static bool enc_x87_fild(Asm *a, OperandList *ol, SBuf *b, int line, int col) {
    if (!expect_nops(a, "fild", ol->n, 1, line, col)) {
        return false;
    }
    Operand *x = &ol->ops[0];
    if (!x87_check_width(a, x, (1u << 2) | (1u << 4) | (1u << 8), "fild",
                         line, col)) {
        return false;
    }
    unsigned esc = x->width == 2 ? 0xDF : (x->width == 4 ? 0xDB : 0xDF);
    int      ext = x->width == 8 ? 5 : 0;
    return x87_mem(a, b, x, esc, ext, "fild", line, col);
}

static bool enc_x87_fist(Asm *a, OperandList *ol, SBuf *b, int line, int col) {
    if (!expect_nops(a, "fist", ol->n, 1, line, col)) {
        return false;
    }
    Operand *x = &ol->ops[0];
    if (!x87_check_width(a, x, (1u << 2) | (1u << 4), "fist", line, col)) {
        return false;
    }
    return x87_mem(a, b, x, x->width == 2 ? 0xDF : 0xDB, 2, "fist", line, col);
}

static bool enc_x87_fistp(Asm *a, OperandList *ol, SBuf *b, int line, int col) {
    if (!expect_nops(a, "fistp", ol->n, 1, line, col)) {
        return false;
    }
    Operand *x = &ol->ops[0];
    if (!x87_check_width(a, x, (1u << 2) | (1u << 4) | (1u << 8), "fistp",
                         line, col)) {
        return false;
    }
    unsigned esc = x->width == 2 ? 0xDF : (x->width == 4 ? 0xDB : 0xDF);
    int      ext = x->width == 8 ? 7 : 3;
    return x87_mem(a, b, x, esc, ext, "fistp", line, col);
}

/* fisttp：截断存储整数。m16int = DF /1，m32int = DB /1，m64int = DD /1。 */
static bool enc_x87_fisttp(Asm *a, OperandList *ol, SBuf *b, int line, int col) {
    if (!expect_nops(a, "fisttp", ol->n, 1, line, col)) {
        return false;
    }
    Operand *x = &ol->ops[0];
    if (!x87_check_width(a, x, (1u << 2) | (1u << 4) | (1u << 8), "fisttp",
                         line, col)) {
        return false;
    }
    unsigned esc = x->width == 2 ? 0xDF : (x->width == 4 ? 0xDB : 0xDD);
    return x87_mem(a, b, x, esc, 1, "fisttp", line, col);
}

typedef struct {
    const char *mn;
    int         mext; /* D8/DC（m32/m64）扩展号 */
    int         iext; /* DA/DE（m32/m16 整数）扩展号 */
    int         d8;   /* st(0) op st(i) */
    int         dc;   /* st(i) op st(0) */
    int         de;   /* st(i) op st(0)，并弹出 */
} X87ArithDef;

static const X87ArithDef X87_ARITH[] = {
    {"fadd", 0, 0, 0xC0, 0xC0, 0xC0},  {"fmul", 1, 1, 0xC8, 0xC8, 0xC8},
    {"fsub", 4, 4, 0xE0, 0xE8, 0xE8},  {"fsubr", 5, 5, 0xE8, 0xE0, 0xE0},
    {"fdiv", 6, 6, 0xF0, 0xF8, 0xF8},  {"fdivr", 7, 7, 0xF8, 0xF0, 0xF0},
};

static const X87ArithDef *x87_arith_lookup(const char *mn) {
    for (size_t i = 0; i < sizeof X87_ARITH / sizeof X87_ARITH[0]; i++) {
        if (strcasecmp(X87_ARITH[i].mn, mn) == 0) {
            return &X87_ARITH[i];
        }
    }
    return NULL;
}

/* fadd/fsub/... 的内存或寄存器形式（不含 p 变体）。 */
static bool enc_x87_arith(Asm *a, OperandList *ol, const X87ArithDef *d,
                          const char *mn, SBuf *b, int line, int col) {
    if (ol->n == 1) {
        Operand *x = &ol->ops[0];
        if (x->kind == OP_MEM) {
            if (!x87_check_width(a, x, (1u << 4) | (1u << 8), mn, line, col)) {
                return false;
            }
            return x87_mem(a, b, x, x->width == 4 ? 0xD8 : 0xDC, d->mext, mn,
                           line, col);
        }
        if (x->kind == OP_ST) {
            put8(b, 0xD8);
            put8(b, (unsigned)(d->d8 + x->st));
            return true;
        }
        diag_error_at(a->file, line, col, "invalid operand for '%s'", mn);
        return false;
    }
    if (!expect_nops(a, mn, ol->n, 2, line, col)) {
        return false;
    }
    Operand *x = &ol->ops[0];
    Operand *y = &ol->ops[1];
    if (x->kind != OP_ST || y->kind != OP_ST) {
        diag_error_at(a->file, line, col,
                      "'%s' requires x87 stack registers or a memory operand",
                      mn);
        return false;
    }
    if (x->st == 0) {
        put8(b, 0xD8);
        put8(b, (unsigned)(d->d8 + y->st));
        return true;
    }
    if (y->st == 0) {
        put8(b, 0xDC);
        put8(b, (unsigned)(d->dc + x->st));
        return true;
    }
    diag_error_at(a->file, line, col,
                  "'%s' requires one of the operands to be st(0)", mn);
    return false;
}

/* p 变体：faddp/fmulp/fsubp/fsubrp/fdivp/fdivrp [st(i)[, st(0)]] */
static bool enc_x87_arith_p(Asm *a, OperandList *ol, const X87ArithDef *d,
                            const char *mn, SBuf *b, int line, int col) {
    int idx = 1;
    if (ol->n == 1) {
        if (ol->ops[0].kind != OP_ST) {
            diag_error_at(a->file, line, col, "invalid operand for '%s'", mn);
            return false;
        }
        idx = ol->ops[0].st;
    } else if (ol->n == 2) {
        if (ol->ops[0].kind != OP_ST || ol->ops[1].kind != OP_ST ||
            ol->ops[1].st != 0) {
            diag_error_at(a->file, line, col,
                          "'%s' requires st(i), st(0)", mn);
            return false;
        }
        idx = ol->ops[0].st;
    } else if (ol->n != 0) {
        diag_error_at(a->file, line, col,
                      "instruction '%s' expects at most 2 operands, got %d", mn,
                      ol->n);
        return false;
    }
    put8(b, 0xDE);
    put8(b, (unsigned)(d->de + idx));
    return true;
}

typedef struct {
    const char *mn;
    int         ext;
} X87IArithDef;

static const X87IArithDef X87_IARITH[] = {
    {"fiadd", 0}, {"fimul", 1}, {"fisub", 4},
    {"fisubr", 5}, {"fidiv", 6}, {"fidivr", 7},
};

static const X87IArithDef *x87_iarith_lookup(const char *mn) {
    for (size_t i = 0; i < sizeof X87_IARITH / sizeof X87_IARITH[0]; i++) {
        if (strcasecmp(X87_IARITH[i].mn, mn) == 0) {
            return &X87_IARITH[i];
        }
    }
    return NULL;
}

static bool enc_x87_iarith(Asm *a, OperandList *ol, const X87IArithDef *d,
                           const char *mn, SBuf *b, int line, int col) {
    if (!expect_nops(a, mn, ol->n, 1, line, col)) {
        return false;
    }
    Operand *x = &ol->ops[0];
    if (!x87_check_width(a, x, (1u << 2) | (1u << 4), mn, line, col)) {
        return false;
    }
    return x87_mem(a, b, x, x->width == 2 ? 0xDE : 0xDA, d->ext, mn, line, col);
}

/* fcom/fcomp/fucom/fucomp [st(i)] 或浮点内存形式。 */
static bool enc_x87_compare(Asm *a, OperandList *ol, const char *mn, SBuf *b,
                            int line, int col) {
    bool fu = strcasecmp(mn, "fucom") == 0 || strcasecmp(mn, "fucomp") == 0;
    bool pop = strcasecmp(mn, "fcomp") == 0 || strcasecmp(mn, "fucomp") == 0;

    if (ol->n > 1) {
        return expect_nops(a, mn, ol->n, 1, line, col);
    }
    if (ol->n == 0) {
        if (fu) {
            put8(b, 0xDD);
            put8(b, pop ? 0xE9 : 0xE1);
        } else {
            put8(b, 0xD8);
            put8(b, pop ? 0xD9 : 0xD1);
        }
        return true;
    }
    Operand *x = &ol->ops[0];
    if (x->kind == OP_ST) {
        if (fu) {
            put8(b, 0xDD);
            put8(b, (unsigned)((pop ? 0xE8 : 0xE0) + x->st));
        } else {
            put8(b, 0xD8);
            put8(b, (unsigned)((pop ? 0xD8 : 0xD0) + x->st));
        }
        return true;
    }
    if (fu) {
        diag_error_at(a->file, line, col,
                      "'%s' does not support a memory operand", mn);
        return false;
    }
    if (!x87_check_width(a, x, (1u << 4) | (1u << 8), mn, line, col)) {
        return false;
    }
    return x87_mem(a, b, x, x->width == 4 ? 0xD8 : 0xDC, pop ? 3 : 2, mn, line,
                   col);
}

static bool enc_x87_compp(Asm *a, OperandList *ol, const char *mn, SBuf *b,
                          int line, int col) {
    if (!expect_nops(a, mn, ol->n, 0, line, col)) {
        return false;
    }
    bool fu = strcasecmp(mn, "fucompp") == 0;
    put8(b, fu ? 0xDA : 0xDE);
    put8(b, fu ? 0xE9 : 0xD9);
    return true;
}

/* fcomi/fcomip/fucomi/fucomip [st(0),] st(i) */
static bool enc_x87_comi(Asm *a, OperandList *ol, const char *mn, SBuf *b,
                         int line, int col) {
    bool fu = strcasecmp(mn, "fucomi") == 0 || strcasecmp(mn, "fucomip") == 0;
    bool pop = strcasecmp(mn, "fcomip") == 0 || strcasecmp(mn, "fucomip") == 0;
    int  idx;

    if (ol->n == 1) {
        if (ol->ops[0].kind != OP_ST) {
            diag_error_at(a->file, line, col, "invalid operand for '%s'", mn);
            return false;
        }
        idx = ol->ops[0].st;
    } else if (ol->n == 2) {
        if (ol->ops[0].kind != OP_ST || ol->ops[0].st != 0 ||
            ol->ops[1].kind != OP_ST) {
            diag_error_at(a->file, line, col,
                          "'%s' requires st(0), st(i)", mn);
            return false;
        }
        idx = ol->ops[1].st;
    } else {
        diag_error_at(a->file, line, col,
                      "instruction '%s' expects 1 or 2 operands, got %d", mn,
                      ol->n);
        return false;
    }
    put8(b, pop ? 0xDF : 0xDB);
    put8(b, (unsigned)((fu ? 0xE8 : 0xF0) + idx));
    return true;
}

typedef struct {
    const char *mn;
    unsigned    b0, b1;
} X87Fixed;

static const X87Fixed X87_FIXED[] = {
    {"fchs", 0xD9, 0xE0},    {"fabs", 0xD9, 0xE1},    {"fsqrt", 0xD9, 0xFA},
    {"frndint", 0xD9, 0xFC}, {"fprem", 0xD9, 0xF8},   {"fprem1", 0xD9, 0xF5},
    {"fscale", 0xD9, 0xFD},  {"fsin", 0xD9, 0xFE},    {"fcos", 0xD9, 0xFF},
    {"fsincos", 0xD9, 0xFB}, {"fpatan", 0xD9, 0xF3},  {"f2xm1", 0xD9, 0xF0},
    {"fyl2x", 0xD9, 0xF1},   {"fyl2xp1", 0xD9, 0xF9}, {"fld1", 0xD9, 0xE8},
    {"fldz", 0xD9, 0xEE},    {"fldpi", 0xD9, 0xEB},   {"fldl2e", 0xD9, 0xEA},
    {"fldl2t", 0xD9, 0xE9},  {"fldlg2", 0xD9, 0xEC},  {"fldln2", 0xD9, 0xED},
    {"fnop", 0xD9, 0xD0},    {"fdecstp", 0xD9, 0xF6}, {"fincstp", 0xD9, 0xF7},
};

static const X87Fixed *x87_fixed_lookup(const char *mn) {
    for (size_t i = 0; i < sizeof X87_FIXED / sizeof X87_FIXED[0]; i++) {
        if (strcasecmp(X87_FIXED[i].mn, mn) == 0) {
            return &X87_FIXED[i];
        }
    }
    return NULL;
}

static bool enc_x87_fixed(Asm *a, OperandList *ol, const X87Fixed *d, SBuf *b,
                          int line, int col) {
    if (!expect_nops(a, d->mn, ol->n, 0, line, col)) {
        return false;
    }
    put8(b, d->b0);
    put8(b, d->b1);
    return true;
}

static bool enc_x87_fxch(Asm *a, OperandList *ol, SBuf *b, int line, int col) {
    int idx = 1;
    if (ol->n == 1) {
        if (ol->ops[0].kind != OP_ST) {
            diag_error_at(a->file, line, col, "invalid operand for 'fxch'");
            return false;
        }
        idx = ol->ops[0].st;
    } else if (ol->n != 0) {
        return expect_nops(a, "fxch", ol->n, 1, line, col);
    }
    put8(b, 0xD9);
    put8(b, (unsigned)(0xC8 + idx));
    return true;
}

static bool enc_x87_ffree(Asm *a, OperandList *ol, SBuf *b, int line, int col) {
    if (!expect_nops(a, "ffree", ol->n, 1, line, col)) {
        return false;
    }
    if (ol->ops[0].kind != OP_ST) {
        diag_error_at(a->file, line, col, "invalid operand for 'ffree'");
        return false;
    }
    put8(b, 0xDD);
    put8(b, (unsigned)(0xC0 + ol->ops[0].st));
    return true;
}

/* fnstsw/fstsw 的操作数：ax 或 16 位内存。 */
static bool enc_x87_stsw(Asm *a, OperandList *ol, const char *mn,
                         bool wait, SBuf *b, int line, int col) {
    if (ol->n == 0) {
        if (wait) {
            put8(b, 0x9B);
        }
        put8(b, 0xDF);
        put8(b, 0xE0);
        return true;
    }
    if (!expect_nops(a, mn, ol->n, 1, line, col)) {
        return false;
    }
    Operand *x = &ol->ops[0];
    if (x->kind == OP_REG) {
        if (x->reg->width != 2 || x->reg->code != 0 ||
            strcasecmp(x->reg->name, "ax") != 0) {
            diag_error_at(a->file, line, col,
                          "'%s' requires 'ax' or a 16-bit memory operand", mn);
            return false;
        }
        if (wait) {
            put8(b, 0x9B);
        }
        put8(b, 0xDF);
        put8(b, 0xE0);
        return true;
    }
    if (!x87_check_width(a, x, 1u << 2, mn, line, col)) {
        return false;
    }
    if (wait) {
        put8(b, 0x9B);
    }
    return x87_mem(a, b, x, 0xDD, 7, mn, line, col);
}

/* fnstcw/fldcw 的 16 位内存操作数。 */
static bool enc_x87_cw(Asm *a, OperandList *ol, const char *mn, int ext,
                       SBuf *b, int line, int col) {
    if (!expect_nops(a, mn, ol->n, 1, line, col)) {
        return false;
    }
    Operand *x = &ol->ops[0];
    if (!x87_check_width(a, x, 1u << 2, mn, line, col)) {
        return false;
    }
    return x87_mem(a, b, x, 0xD9, ext, mn, line, col);
}

/* finit/fninit、fclex/fnclex、fwait。 */
static bool enc_x87_misc(Asm *a, OperandList *ol, const char *mn, SBuf *b,
                         int line, int col) {
    if (!expect_nops(a, mn, ol->n, 0, line, col)) {
        return false;
    }
    if (strcasecmp(mn, "fwait") == 0) {
        put8(b, 0x9B);
        return true;
    }
    bool wait = strcasecmp(mn, "finit") == 0 || strcasecmp(mn, "fclex") == 0;
    bool clex = strcasecmp(mn, "fclex") == 0 || strcasecmp(mn, "fnclex") == 0;
    if (wait) {
        put8(b, 0x9B);
    }
    put8(b, 0xDB);
    put8(b, clex ? 0xE2 : 0xE3);
    return true;
}

/* 返回 true 表示是 x87 指令；*known 表示助记符是否已识别。 */
static bool dispatch_x87(Asm *a, const char *mn, OperandList *ol, SBuf *b,
                         int line, int col, bool *known) {
    *known = true;

    if (strcasecmp(mn, "fld") == 0) {
        return enc_x87_fld(a, ol, b, line, col);
    }
    if (strcasecmp(mn, "fst") == 0) {
        return enc_x87_fst(a, ol, b, line, col);
    }
    if (strcasecmp(mn, "fstp") == 0) {
        return enc_x87_fstp(a, ol, b, line, col);
    }
    if (strcasecmp(mn, "fild") == 0) {
        return enc_x87_fild(a, ol, b, line, col);
    }
    if (strcasecmp(mn, "fist") == 0) {
        return enc_x87_fist(a, ol, b, line, col);
    }
    if (strcasecmp(mn, "fistp") == 0) {
        return enc_x87_fistp(a, ol, b, line, col);
    }

    const X87ArithDef *ar = x87_arith_lookup(mn);
    if (ar) {
        return enc_x87_arith(a, ol, ar, mn, b, line, col);
    }
    /* p 变体：去掉末尾的 'p' 后按基础助记符查找。 */
    size_t len = strlen(mn);
    if (len > 2 && (mn[len - 1] == 'p' || mn[len - 1] == 'P')) {
        char base[8];
        if (len - 1 < sizeof base) {
            memcpy(base, mn, len - 1);
            base[len - 1] = '\0';
            const X87ArithDef *pd = x87_arith_lookup(base);
            if (pd) {
                return enc_x87_arith_p(a, ol, pd, mn, b, line, col);
            }
        }
    }
    const X87IArithDef *iar = x87_iarith_lookup(mn);
    if (iar) {
        return enc_x87_iarith(a, ol, iar, mn, b, line, col);
    }
    if (strcasecmp(mn, "fcom") == 0 || strcasecmp(mn, "fcomp") == 0 ||
        strcasecmp(mn, "fucom") == 0 || strcasecmp(mn, "fucomp") == 0) {
        return enc_x87_compare(a, ol, mn, b, line, col);
    }
    if (strcasecmp(mn, "fcompp") == 0 || strcasecmp(mn, "fucompp") == 0) {
        return enc_x87_compp(a, ol, mn, b, line, col);
    }
    if (strcasecmp(mn, "fcomi") == 0 || strcasecmp(mn, "fcomip") == 0 ||
        strcasecmp(mn, "fucomi") == 0 || strcasecmp(mn, "fucomip") == 0) {
        return enc_x87_comi(a, ol, mn, b, line, col);
    }
    const X87Fixed *fx = x87_fixed_lookup(mn);
    if (fx) {
        return enc_x87_fixed(a, ol, fx, b, line, col);
    }
    if (strcasecmp(mn, "fxch") == 0) {
        return enc_x87_fxch(a, ol, b, line, col);
    }
    if (strcasecmp(mn, "ffree") == 0) {
        return enc_x87_ffree(a, ol, b, line, col);
    }
    if (strcasecmp(mn, "fnstsw") == 0 || strcasecmp(mn, "fstsw") == 0) {
        return enc_x87_stsw(a, ol, mn, strcasecmp(mn, "fstsw") == 0, b, line,
                            col);
    }
    if (strcasecmp(mn, "fnstcw") == 0) {
        return enc_x87_cw(a, ol, mn, 7, b, line, col);
    }
    if (strcasecmp(mn, "fldcw") == 0) {
        return enc_x87_cw(a, ol, mn, 5, b, line, col);
    }
    if (strcasecmp(mn, "finit") == 0 || strcasecmp(mn, "fninit") == 0 ||
        strcasecmp(mn, "fclex") == 0 || strcasecmp(mn, "fnclex") == 0 ||
        strcasecmp(mn, "fwait") == 0) {
        return enc_x87_misc(a, ol, mn, b, line, col);
    }

    *known = false;
    return false;
}

/* ================================================================
 * 整数扩展指令编码
 * ================================================================ */

/* 判断助记符是否以前缀开头（大小写不敏感），返回后缀起始位置。 */
static const char *insn_suffix(const char *mn, const char *prefix) {
    size_t i = 0;
    for (; prefix[i]; i++) {
        char c = mn[i];
        if (c >= 'A' && c <= 'Z') {
            c = (char)(c - 'A' + 'a');
        }
        if (c != prefix[i]) {
            return NULL;
        }
    }
    return mn + i;
}

/* cmovcc/setcc 的条件码：复用 jcc 的条件表。 */
static int cond_code_from_insn(const char *mn, const char *prefix) {
    const char *suffix = insn_suffix(mn, prefix);
    char        name[16];

    if (!suffix || !*suffix || strlen(suffix) + 2 > sizeof name) {
        return -1;
    }
    name[0] = 'j';
    strcpy(name + 1, suffix);
    return jcc_code(name);
}

/* movsx/movzx：目标为 16/32/64 位通用寄存器，源宽度由寄存器或内存
 * 宽度前缀决定。movsx 的 dword 源仅支持 64 位目标（0x63）。 */
static bool enc_movx(Asm *a, OperandList *ol, const char *mn, bool sign,
                     SBuf *b, int line, int col) {
    if (!expect_nops(a, mn, ol->n, 2, line, col)) {
        return false;
    }
    Operand *dst = &ol->ops[0];
    Operand *src = &ol->ops[1];

    if (dst->kind != OP_REG || !reg_is_gpr(dst->reg)) {
        diag_error_at(a->file, dst->line, dst->col,
                      "%s destination must be a general-purpose register", mn);
        return false;
    }
    int dw = dst->reg->width;
    if (dw == 1) {
        diag_error_at(a->file, line, col,
                      "%s destination must be 16, 32 or 64 bits", mn);
        return false;
    }

    int sw;
    if (src->kind == OP_REG) {
        if (!reg_is_gpr(src->reg)) {
            diag_error_at(a->file, src->line, src->col,
                          "%s source must be a general-purpose register or "
                          "memory operand",
                          mn);
            return false;
        }
        sw = src->reg->width;
    } else if (src->kind == OP_MEM) {
        sw = src->width;
        if (!sw) {
            diag_error_at(a->file, line, col,
                          "operand size required for '%s' source "
                          "(add byte/word prefix)",
                          mn);
            return false;
        }
    } else {
        diag_error_at(a->file, src->line, src->col,
                      "invalid source operand for '%s'", mn);
        return false;
    }

    unsigned char opc[2];
    int           nopc;
    if (sw == 4) {
        if (!sign || dw != 8) {
            diag_error_at(a->file, line, col,
                          "invalid operand sizes for '%s'", mn);
            return false;
        }
        opc[0] = 0x63;
        nopc = 1;
    } else if (sw == 1 || sw == 2) {
        if (dw <= sw) {
            diag_error_at(a->file, line, col, "operand size mismatch in '%s'",
                          mn);
            return false;
        }
        opc[0] = 0x0F;
        opc[1] = (unsigned char)(sw == 1 ? (sign ? 0xBE : 0xB6)
                                         : (sign ? 0xBF : 0xB7));
        nopc = 2;
    } else {
        diag_error_at(a->file, line, col, "invalid source operand for '%s'",
                      mn);
        return false;
    }

    unsigned pfx = dw == 2 ? 0x66 : 0;
    return emit_sse_modrm(a, b, pfx, dw == 8, opc, nopc, dst->reg->code, src,
                          false, mn, line, col);
}

/* imul：单操作数（F6/F7 /5）、双操作数寄存器形式（0F AF）与
 * 双/三操作数立即数形式（0x69，固定 imm16/imm32）。 */
static bool enc_imul(Asm *a, OperandList *ol, SBuf *b, int line, int col) {
    const char *mn = "imul";

    if (ol->n == 1) {
        if (ol->ops[0].kind == OP_IMM) {
            diag_error_at(a->file, line, col,
                          "'imul' requires a register or memory operand");
            return false;
        }
        return enc_unary(a, ol, mn, 0xF6, 0xF7, 5, b, line, col);
    }
    if (ol->n != 2 && ol->n != 3) {
        return expect_nops(a, mn, ol->n, 2, line, col);
    }

    Operand *dst = &ol->ops[0];
    Operand *src = &ol->ops[1];

    if (dst->kind != OP_REG || !reg_is_gpr(dst->reg) ||
        dst->reg->width == 1) {
        diag_error_at(a->file, dst->line, dst->col,
                      "'imul' destination must be a 16, 32 or 64-bit "
                      "general-purpose register");
        return false;
    }
    int width;
    if (!operand_width(a, ol->ops, 2, &width, mn, line, col)) {
        return false;
    }

    bool has_imm = ol->n == 3 || src->kind == OP_IMM;
    if (has_imm) {
        const Operand  *target = ol->n == 3 ? src : dst;
        const LangExpr *imm = ol->n == 3 ? ol->ops[2].imm : src->imm;
        if (ol->n == 3 && ol->ops[2].kind != OP_IMM) {
            diag_error_at(a->file, line, col,
                          "third operand of 'imul' must be an immediate");
            return false;
        }
        if (target->kind == OP_IMM) {
            diag_error_at(a->file, line, col,
                          "invalid source operand for 'imul'");
            return false;
        }
        return emit_imm_rm(a, b, width, target, dst->reg->code, imm, 0x6B,
                           0x69, mn, line, col);
    }

    if (src->kind != OP_REG && src->kind != OP_MEM) {
        diag_error_at(a->file, line, col, "invalid source operand for 'imul'");
        return false;
    }
    unsigned char opc[2] = {0x0F, 0xAF};
    return emit_sse_modrm(a, b, width == 2 ? 0x66 : 0, width == 8, opc, 2,
                          dst->reg->code, src, false, mn, line, col);
}

/* mul/div/idiv：单操作数，F6/F7 的 /4、/6、/7。 */
static bool enc_muldiv(Asm *a, OperandList *ol, const char *mn, int ext,
                       SBuf *b, int line, int col) {
    if (!expect_nops(a, mn, ol->n, 1, line, col)) {
        return false;
    }
    if (ol->ops[0].kind == OP_IMM) {
        diag_error_at(a->file, line, col,
                      "'%s' requires a register or memory operand", mn);
        return false;
    }
    return enc_unary(a, ol, mn, 0xF6, 0xF7, ext, b, line, col);
}

/* 移位/循环移位：第二操作数为 cl（D2/D3）或 imm8（C0/C1）。 */
static bool enc_shift(Asm *a, OperandList *ol, const char *mn, int ext,
                      SBuf *b, int line, int col) {
    if (!expect_nops(a, mn, ol->n, 2, line, col)) {
        return false;
    }
    Operand *dst = &ol->ops[0];
    Operand *cnt = &ol->ops[1];

    if (dst->kind == OP_IMM) {
        diag_error_at(a->file, dst->line, dst->col,
                      "destination of '%s' cannot be an immediate", mn);
        return false;
    }
    int width;
    if (!operand_width(a, ol->ops, 1, &width, mn, line, col)) {
        return false;
    }
    if (dst->kind != OP_REG && dst->kind != OP_MEM) {
        diag_error_at(a->file, dst->line, dst->col,
                      "invalid destination for '%s'", mn);
        return false;
    }

    const LangExpr *imm = NULL;
    unsigned        opc8, opcw;
    if (cnt->kind == OP_REG) {
        if (!reg_is_gpr(cnt->reg) || cnt->reg->code != 1 ||
            cnt->reg->width != 1 || cnt->reg->high8) {
            diag_error_at(a->file, cnt->line, cnt->col,
                          "shift count of '%s' must be cl or an immediate",
                          mn);
            return false;
        }
        opc8 = 0xD2;
        opcw = 0xD3;
    } else if (cnt->kind == OP_IMM) {
        imm = cnt->imm;
        opc8 = 0xC0;
        opcw = 0xC1;
    } else {
        diag_error_at(a->file, cnt->line, cnt->col,
                      "shift count of '%s' must be cl or an immediate", mn);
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
    if (!build_rex(a, width == 8, ext, dst, use_me ? &me : NULL, ol->ops, 2,
                   line, col, &rex, &need)) {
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
        if (!check_value(a, v, 8, false, line, col, mn)) {
            return false;
        }
        if (a->pass == 2 && v < 0) {
            diag_error_at(a->file, line, col,
                          "shift count %" PRId64 " out of range for '%s'", v,
                          mn);
            return false;
        }
        put_le(b, (uint64_t)v, 1);
    }
    return true;
}

/* xchg：0x86/0x87，两个操作数中至多一个是内存。 */
static bool enc_xchg(Asm *a, OperandList *ol, SBuf *b, int line, int col) {
    const char *mn = "xchg";

    if (!expect_nops(a, mn, ol->n, 2, line, col)) {
        return false;
    }
    Operand *x = &ol->ops[0];
    Operand *y = &ol->ops[1];

    if (x->kind == OP_IMM || y->kind == OP_IMM) {
        diag_error_at(a->file, line, col,
                      "'xchg' requires register or memory operands");
        return false;
    }
    if (x->kind == OP_MEM && y->kind == OP_MEM) {
        diag_error_at(a->file, line, col,
                      "'xchg' does not support memory-to-memory operands");
        return false;
    }
    int width;
    if (!operand_width(a, ol->ops, 2, &width, mn, line, col)) {
        return false;
    }
    if (x->kind == OP_MEM) {
        return emit_binary(a, b, width, x, y->reg->code, 0x86, 0x87, ol->ops,
                           2, line, col);
    }
    if (y->kind == OP_MEM) {
        return emit_binary(a, b, width, y, x->reg->code, 0x86, 0x87, ol->ops,
                           2, line, col);
    }
    return emit_binary(a, b, width, x, y->reg->code, 0x86, 0x87, ol->ops, 2,
                       line, col);
}

/* xadd/cmpxchg r/m, reg：0F C0/C1 与 0F B0/B1。 */
static bool enc_rm_reg_0f(Asm *a, OperandList *ol, const char *mn,
                          unsigned opc8, unsigned opcw, SBuf *b, int line,
                          int col) {
    if (!expect_nops(a, mn, ol->n, 2, line, col)) {
        return false;
    }
    Operand *dst = &ol->ops[0];
    Operand *src = &ol->ops[1];

    if (dst->kind != OP_REG && dst->kind != OP_MEM) {
        diag_error_at(a->file, dst->line, dst->col,
                      "'%s' destination must be a register or memory operand",
                      mn);
        return false;
    }
    if (src->kind != OP_REG || !reg_is_gpr(src->reg)) {
        diag_error_at(a->file, src->line, src->col,
                      "'%s' source must be a general-purpose register", mn);
        return false;
    }
    int width;
    if (!operand_width(a, ol->ops, 2, &width, mn, line, col)) {
        return false;
    }
    return emit_0f_binary(a, b, width, dst, src->reg->code,
                          width == 1 ? opc8 : opcw, ol->ops, 2, line, col);
}

/* cmpxchg8b m64 / cmpxchg16b m128：0F C7 /1，后者带 REX.W。 */
static bool enc_cmpxchgxb(Asm *a, OperandList *ol, const char *mn, bool wide,
                          SBuf *b, int line, int col) {
    if (!expect_nops(a, mn, ol->n, 1, line, col)) {
        return false;
    }
    Operand *m = &ol->ops[0];
    if (m->kind != OP_MEM) {
        diag_error_at(a->file, m->line, m->col,
                      "'%s' requires a memory operand", mn);
        return false;
    }
    /* 128 位没有可写出的宽度前缀，因此 cmpxchg16b 不接受显式宽度。 */
    if (m->width != 0 && m->width != (wide ? 16 : 8)) {
        diag_error_at(a->file, line, col, "operand size mismatch in '%s'", mn);
        return false;
    }

    MemEnc me;
    bool   use_me = false;
    if (!m->rip_rel) {
        if (!mem_analyze(a, m, &me)) {
            return false;
        }
        use_me = true;
    }
    int  rex = 0;
    bool need = false;
    if (!build_rex(a, wide, 1, m, use_me ? &me : NULL, m, 1, line, col, &rex,
                   &need)) {
        return false;
    }
    if (need) {
        put8(b, rex);
    }
    put8(b, 0x0F);
    put8(b, 0xC7);
    return emit_modrm(a, b, m, 1, use_me ? &me : NULL);
}

/* crc32：F2 0F 38 F0/F1，目的为 32/64 位通用寄存器。 */
static bool enc_crc32(Asm *a, OperandList *ol, SBuf *b, int line, int col) {
    const char *mn = "crc32";

    if (!expect_nops(a, mn, ol->n, 2, line, col)) {
        return false;
    }
    Operand *dst = &ol->ops[0];
    Operand *src = &ol->ops[1];

    if (dst->kind != OP_REG || !reg_is_gpr(dst->reg) ||
        (dst->reg->width != 4 && dst->reg->width != 8)) {
        diag_error_at(a->file, dst->line, dst->col,
                      "'crc32' destination must be a 32- or 64-bit "
                      "general-purpose register");
        return false;
    }

    int sw;
    if (src->kind == OP_REG) {
        if (!reg_is_gpr(src->reg)) {
            diag_error_at(a->file, src->line, src->col,
                          "'crc32' source must be a general-purpose register "
                          "or memory operand");
            return false;
        }
        sw = src->reg->width;
    } else if (src->kind == OP_MEM) {
        if (src->width && src->width != 1 && src->width != 2 &&
            src->width != 4 && src->width != 8) {
            diag_error_at(a->file, line, col,
                          "operand size mismatch in 'crc32'");
            return false;
        }
        sw = src->width ? src->width : dst->reg->width;
    } else {
        diag_error_at(a->file, src->line, src->col,
                      "'crc32' source must be a general-purpose register or "
                      "memory operand");
        return false;
    }

    /* 64 位目的只接受 8 或 1 位源；32 位目的不接受 64 位源。 */
    if (dst->reg->width == 8) {
        if (sw == 2 || sw == 4) {
            diag_error_at(a->file, line, col,
                          "operand size mismatch in 'crc32'");
            return false;
        }
    } else if (sw == 8) {
        diag_error_at(a->file, line, col, "operand size mismatch in 'crc32'");
        return false;
    }

    MemEnc me;
    bool   use_me = false;
    if (src->kind == OP_MEM && !src->rip_rel) {
        if (!mem_analyze(a, src, &me)) {
            return false;
        }
        use_me = true;
    }
    int  rex = 0;
    bool need = false;
    if (!build_rex(a, dst->reg->width == 8, dst->reg->code, src,
                   use_me ? &me : NULL, ol->ops, 2, line, col, &rex, &need)) {
        return false;
    }
    if (sw == 2) {
        put8(b, 0x66);
    }
    put8(b, 0xF2);
    if (need) {
        put8(b, rex);
    }
    put8(b, 0x0F);
    put8(b, 0x38);
    put8(b, sw == 1 ? 0xF0 : 0xF1);
    return emit_modrm(a, b, src, dst->reg->code, use_me ? &me : NULL);
}

/* movbe reg, mem 或 mem, reg：0F 38 F0/F1，宽度由寄存器决定。 */
static bool enc_movbe(Asm *a, OperandList *ol, SBuf *b, int line, int col) {
    const char *mn = "movbe";

    if (!expect_nops(a, mn, ol->n, 2, line, col)) {
        return false;
    }
    Operand *dst = &ol->ops[0];
    Operand *src = &ol->ops[1];
    Operand *reg;
    Operand *mem;
    bool     load;

    if (dst->kind == OP_REG && src->kind == OP_MEM) {
        load = true;
        reg = dst;
        mem = src;
    } else if (dst->kind == OP_MEM && src->kind == OP_REG) {
        load = false;
        reg = src;
        mem = dst;
    } else {
        diag_error_at(a->file, line, col,
                      "'movbe' requires one register operand and one memory "
                      "operand");
        return false;
    }
    if (!reg_is_gpr(reg->reg) ||
        (reg->reg->width != 2 && reg->reg->width != 4 &&
         reg->reg->width != 8)) {
        diag_error_at(a->file, reg->line, reg->col,
                      "'movbe' requires a 16-, 32- or 64-bit register");
        return false;
    }
    if (mem->width && mem->width != reg->reg->width) {
        diag_error_at(a->file, line, col, "operand size mismatch in 'movbe'");
        return false;
    }

    MemEnc me;
    bool   use_me = false;
    if (!mem->rip_rel) {
        if (!mem_analyze(a, mem, &me)) {
            return false;
        }
        use_me = true;
    }
    int  rex = 0;
    bool need = false;
    if (!build_rex(a, reg->reg->width == 8, reg->reg->code, mem,
                   use_me ? &me : NULL, ol->ops, 2, line, col, &rex, &need)) {
        return false;
    }
    if (reg->reg->width == 2) {
        put8(b, 0x66);
    }
    if (need) {
        put8(b, rex);
    }
    put8(b, 0x0F);
    put8(b, 0x38);
    put8(b, load ? 0xF0 : 0xF1);
    return emit_modrm(a, b, mem, reg->reg->code, use_me ? &me : NULL);
}

/* rdrand/rdseed：0F C7 /6 与 0F C7 /7，寄存器目的操作数。 */
static bool enc_random(Asm *a, OperandList *ol, const char *mn, int ext,
                       SBuf *b, int line, int col) {
    if (!expect_nops(a, mn, ol->n, 1, line, col)) {
        return false;
    }
    Operand *op = &ol->ops[0];
    if (op->kind != OP_REG || !reg_is_gpr(op->reg)) {
        diag_error_at(a->file, op->line, op->col,
                      "'%s' requires a general-purpose register", mn);
        return false;
    }
    if (op->reg->width != 2 && op->reg->width != 4 && op->reg->width != 8) {
        diag_error_at(a->file, op->line, op->col,
                      "'%s' requires a 16-, 32- or 64-bit register", mn);
        return false;
    }
    int  rex = 0;
    bool need = false;
    if (!build_rex(a, op->reg->width == 8, ext, op, NULL, ol->ops, 1, line,
                   col, &rex, &need)) {
        return false;
    }
    if (op->reg->width == 2) {
        put8(b, 0x66);
    }
    if (need) {
        put8(b, rex);
    }
    put8(b, 0x0F);
    put8(b, 0xC7);
    return emit_modrm(a, b, op, ext, NULL);
}

/* in/out：累加器固定为 al/ax/eax，端口为 dx 或 8 位立即数。 */
static bool enc_in_out(Asm *a, OperandList *ol, const char *mn, SBuf *b,
                       int line, int col) {
    bool is_in = strcasecmp(mn, "in") == 0;

    if (!expect_nops(a, mn, ol->n, 2, line, col)) {
        return false;
    }
    Operand *acc = is_in ? &ol->ops[0] : &ol->ops[1];
    Operand *port = is_in ? &ol->ops[1] : &ol->ops[0];

    if (acc->kind != OP_REG || !reg_is_gpr(acc->reg) ||
        acc->reg->code != 0 || acc->reg->high8 ||
        (acc->reg->width != 1 && acc->reg->width != 2 &&
         acc->reg->width != 4)) {
        diag_error_at(a->file, acc->line, acc->col,
                      "'%s' accumulator must be al, ax or eax", mn);
        return false;
    }
    int w = acc->reg->width;

    if (port->kind == OP_REG) {
        if (!reg_is_gpr(port->reg) || port->reg->code != 2 ||
            port->reg->width != 2) {
            diag_error_at(a->file, port->line, port->col,
                          "'%s' port register must be dx", mn);
            return false;
        }
        if (w == 2) {
            put8(b, 0x66);
        }
        put8(b, is_in ? (w == 1 ? 0xEC : 0xED)
                      : (w == 1 ? 0xEE : 0xEF));
        return true;
    }
    if (port->kind == OP_IMM) {
        int64_t v;
        if (!eval_maybe_symbol(a, port->imm, &v)) {
            return false;
        }
        if (!check_value(a, v, 8, false, line, col, "an 8-bit port number")) {
            return false;
        }
        if (w == 2) {
            put8(b, 0x66);
        }
        put8(b, is_in ? (w == 1 ? 0xE4 : 0xE5)
                      : (w == 1 ? 0xE6 : 0xE7));
        put_le(b, (uint64_t)v, 1);
        return true;
    }
    diag_error_at(a->file, port->line, port->col,
                  "'%s' port operand must be dx or an 8-bit immediate", mn);
    return false;
}

/* sgdt/sidt/lgdt/lidt/invlpg：0F 01 /ext，仅内存操作数。 */
static bool enc_desc_mem(Asm *a, OperandList *ol, const char *mn, int ext,
                         int want_width, SBuf *b, int line, int col) {
    if (!expect_nops(a, mn, ol->n, 1, line, col)) {
        return false;
    }
    Operand *m = &ol->ops[0];
    if (m->kind != OP_MEM) {
        diag_error_at(a->file, m->line, m->col,
                      "'%s' requires a memory operand", mn);
        return false;
    }
    if (m->width && want_width && m->width != want_width) {
        diag_error_at(a->file, line, col, "operand size mismatch in '%s'", mn);
        return false;
    }

    MemEnc me;
    bool   use_me = false;
    if (!m->rip_rel) {
        if (!mem_analyze(a, m, &me)) {
            return false;
        }
        use_me = true;
    }
    int  rex = 0;
    bool need = false;
    if (!build_rex(a, false, ext, m, use_me ? &me : NULL, ol->ops, 1, line,
                   col, &rex, &need)) {
        return false;
    }
    if (need) {
        put8(b, rex);
    }
    put8(b, 0x0F);
    put8(b, 0x01);
    return emit_modrm(a, b, m, ext, use_me ? &me : NULL);
}

/* sldt/str/lldt/ltr/verr/verw（0F 00 /ext）与 smsw/lmsw（0F 01 /ext）。 */
static bool enc_desc_rm(Asm *a, OperandList *ol, const char *mn, bool map01,
                        int ext, bool allow_wide, SBuf *b, int line, int col) {
    if (!expect_nops(a, mn, ol->n, 1, line, col)) {
        return false;
    }
    Operand *op = &ol->ops[0];
    int      w = 2;

    if (op->kind == OP_REG) {
        if (!reg_is_gpr(op->reg)) {
            diag_error_at(a->file, op->line, op->col,
                          "'%s' requires a 16-bit register or memory operand",
                          mn);
            return false;
        }
        w = op->reg->width;
        if (w != 2 && !(allow_wide && (w == 4 || w == 8))) {
            diag_error_at(a->file, op->line, op->col,
                          allow_wide
                              ? "'%s' requires a 16-, 32- or 64-bit register"
                              : "'%s' requires a 16-bit register",
                          mn);
            return false;
        }
    } else if (op->kind == OP_MEM) {
        if (op->width && op->width != 2) {
            diag_error_at(a->file, line, col,
                          "operand size mismatch in '%s'", mn);
            return false;
        }
    } else {
        diag_error_at(a->file, op->line, op->col,
                      "'%s' requires a 16-bit register or memory operand", mn);
        return false;
    }

    MemEnc me;
    bool   use_me = false;
    if (op->kind == OP_MEM && !op->rip_rel) {
        if (!mem_analyze(a, op, &me)) {
            return false;
        }
        use_me = true;
    }
    int  rex = 0;
    bool need = false;
    if (!build_rex(a, w == 8, ext, op, use_me ? &me : NULL, ol->ops, 1, line,
                   col, &rex, &need)) {
        return false;
    }
    if (need) {
        put8(b, rex);
    }
    put8(b, 0x0F);
    put8(b, map01 ? 0x01 : 0x00);
    return emit_modrm(a, b, op, ext, use_me ? &me : NULL);
}

/* bswap：0F C8+rd，仅 32/64 位通用寄存器。 */
static bool enc_bswap(Asm *a, OperandList *ol, SBuf *b, int line, int col) {
    const char *mn = "bswap";

    if (!expect_nops(a, mn, ol->n, 1, line, col)) {
        return false;
    }
    Operand *x = &ol->ops[0];
    if (x->kind != OP_REG || !reg_is_gpr(x->reg) ||
        (x->reg->width != 4 && x->reg->width != 8)) {
        diag_error_at(a->file, line, col,
                      "'bswap' requires a 32 or 64-bit general-purpose "
                      "register");
        return false;
    }
    int code = x->reg->code;
    if (x->reg->width == 8) {
        put8(b, 0x48 | (code >= 8 ? 1 : 0));
    } else if (code >= 8) {
        put8(b, 0x41);
    }
    put8(b, 0x0F);
    put8(b, 0xC8 | (unsigned)(code & 7));
    return true;
}

/* cmovcc：0F 40+cc /r，目标为 16/32/64 位通用寄存器。 */
static bool enc_cmovcc(Asm *a, OperandList *ol, int cc, const char *mn,
                       SBuf *b, int line, int col) {
    if (!expect_nops(a, mn, ol->n, 2, line, col)) {
        return false;
    }
    Operand *dst = &ol->ops[0];
    Operand *src = &ol->ops[1];

    if (dst->kind != OP_REG || !reg_is_gpr(dst->reg) ||
        dst->reg->width == 1) {
        diag_error_at(a->file, dst->line, dst->col,
                      "'%s' destination must be a 16, 32 or 64-bit "
                      "general-purpose register",
                      mn);
        return false;
    }
    int width;
    if (!operand_width(a, ol->ops, 2, &width, mn, line, col)) {
        return false;
    }
    unsigned char opc[2] = {0x0F, (unsigned char)(0x40 + cc)};
    return emit_sse_modrm(a, b, width == 2 ? 0x66 : 0, width == 8, opc, 2,
                          dst->reg->code, src, false, mn, line, col);
}

/* setcc：0F 90+cc /r，目标为 8 位寄存器或内存；内存需显式宽度。 */
static bool enc_setcc(Asm *a, OperandList *ol, int cc, const char *mn,
                      SBuf *b, int line, int col) {
    if (!expect_nops(a, mn, ol->n, 1, line, col)) {
        return false;
    }
    Operand *x = &ol->ops[0];

    if (x->kind == OP_REG) {
        if (!reg_is_gpr(x->reg) || x->reg->width != 1) {
            diag_error_at(a->file, line, col,
                          "'%s' requires an 8-bit register or memory operand",
                          mn);
            return false;
        }
    } else if (x->kind == OP_MEM) {
        if (!x->width) {
            diag_error_at(a->file, line, col,
                          "operand size required for '%s' (add byte prefix)",
                          mn);
            return false;
        }
        if (x->width != 1) {
            diag_error_at(a->file, line, col, "operand size mismatch in '%s'",
                          mn);
            return false;
        }
    } else {
        diag_error_at(a->file, line, col,
                      "'%s' requires an 8-bit register or memory operand", mn);
        return false;
    }

    unsigned char opc[2] = {0x0F, (unsigned char)(0x90 + cc)};
    return emit_sse_modrm(a, b, 0, false, opc, 2, 0, x, false, mn, line, col);
}

/* ================================================================
 * 浮点指令编码：AVX/AVX2（VEX）
 * ================================================================ */

/* 向量寄存器：xmm（16 字节）或 ymm（32 字节）。 */
static bool is_vec_reg(const Operand *op) {
    return op->kind == OP_REG &&
           (op->reg->width == 16 || op->reg->width == 32);
}

/* 发射 VEX 前缀（2 或 3 字节）。r/x/bl 分别为 ModRM.reg、SIB.index、
 * ModRM.rm/base 的高位。 */
static void emit_vex_prefix(SBuf *b, int map, int pp, bool w, int l,
                            int vvvv, bool r, bool x, bool bl) {
    if (map == 1 && !w && !x && !bl) {
        /* 2 字节 VEX：C5 R̄ vvvv L pp */
        put8(b, 0xC5);
        put8(b, (unsigned)(((r ? 0 : 1) << 7) | ((~vvvv & 0xF) << 3) |
                           (l << 2) | pp));
    } else {
        /* 3 字节 VEX：C4 R̄X̄B̄ mmmmm | W vvvv L pp */
        put8(b, 0xC4);
        put8(b, (unsigned)(((r ? 0 : 1) << 7) | ((x ? 0 : 1) << 6) |
                           ((bl ? 0 : 1) << 5) | (map & 0x1F)));
        put8(b, (unsigned)((w ? 0x80 : 0) | ((~vvvv & 0xF) << 3) |
                           (l << 2) | pp));
    }
}

/* VEX 前缀 + 可选操作码 + ModRM。
 *
 * map：1=0F、2=0F38、3=0F3A；pp：0、1=66、2=F3、3=F2。
 * l：0=128 位、1=256 位；vvvv：第二源寄存器（无第二源时传 0xF）。
 * reg_field：ModRM.reg；rm：ModRM.rm 操作数。
 * vec_rm：rm 必须是向量寄存器（否则为通用寄存器）；rm_vec_w：向量 rm
 * 的期望宽度（0 表示随 l）；mem_w：内存期望宽度（0 表示随向量宽度，
 * -1 表示不检查）。 */
static bool emit_vex_modrm(Asm *a, SBuf *b, int map, int pp, bool w, int l,
                           int vvvv, int reg_field, const unsigned char *opc,
                           int nopc, const Operand *rm, bool vec_rm,
                           int rm_vec_w, int mem_w, const char *mn, int line,
                           int col) {
    if (reg_field < 0 || reg_field > 15 || vvvv < 0 || vvvv > 15) {
        diag_error_at(a->file, line, col, "invalid VEX register encoding");
        return false;
    }
    if (rm->kind == OP_REG) {
        if (vec_rm) {
            if (!is_vec_reg(rm)) {
                diag_error_at(a->file, rm->line, rm->col,
                              "'%s' requires an xmm or ymm register or memory "
                              "operand",
                              mn);
                return false;
            }
            int want = rm_vec_w ? rm_vec_w : (l ? 32 : 16);
            if (rm->reg->width != want) {
                diag_error_at(a->file, rm->line, rm->col,
                              "operand size mismatch in '%s'", mn);
                return false;
            }
        } else if (!reg_is_gpr(rm->reg) || rm->reg->high8) {
            diag_error_at(a->file, rm->line, rm->col,
                          "'%s' requires a general-purpose register or memory "
                          "operand",
                          mn);
            return false;
        }
    } else if (rm->kind == OP_MEM) {
        if (mem_w > 0) {
            if (rm->width != 0 && rm->width != mem_w) {
                diag_error_at(a->file, line, col,
                              "operand size mismatch in '%s'", mn);
                return false;
            }
        } else if (mem_w == 0) {
            if (l == 0) {
                if (rm->width != 0 && rm->width != 16) {
                    diag_error_at(a->file, line, col,
                                  "operand size mismatch in '%s'", mn);
                    return false;
                }
            } else if (rm->width != 0) {
                /* 256 位内存操作数没有对应的显式宽度前缀 */
                diag_error_at(a->file, line, col,
                              "operand size mismatch in '%s'", mn);
                return false;
            }
        }
    } else {
        diag_error_at(a->file, rm->line, rm->col,
                      "'%s' requires a register or memory operand", mn);
        return false;
    }

    MemEnc me = {0};
    bool   use_me = false;
    if (rm->kind == OP_MEM && !rm->rip_rel) {
        if (!mem_analyze(a, rm, &me)) {
            return false;
        }
        use_me = true;
    }

    emit_vex_prefix(b, map, pp, w, l, vvvv, reg_field >= 8,
                    use_me && me.rex_x,
                    rm->kind == OP_REG ? rm->reg->code >= 8
                                       : (use_me && me.rex_b));
    for (int i = 0; i < nopc; i++) {
        put8(b, opc[i]);
    }
    return emit_modrm(a, b, rm, reg_field, use_me ? &me : NULL);
}


/* AVX/AVX2 的 VEX 指令（载入、零化、掩码提取、广播与 128 位
 * 通道插入/提取/排列）均迁移至 tools/insns.dat，由模式引擎统一编码。 */

/* ================================================================
 * 指令模式引擎（tools/insns.dat 驱动）
 *
 * 模式数据由生成的 lang_insn_tables.h 提供。引擎按声明顺序尝试助记
 * 符的各形式，第一条完全匹配者胜出；全部失败时报告匹配进展最深的
 * 形式的失败原因。
 * ================================================================ */

/* 单个操作数的匹配结果。 */
#define MATCH_OK 0
#define MATCH_KIND 1        /* 操作数种类/类型不符 */
#define MATCH_WIDTH 2       /* 向量宽度或内存显式宽度不符 */
#define MATCH_NEED_SIZE 3   /* 内存操作数缺少必需的显式宽度 */

/* 类型是否要求向量寄存器（含共享宽度的 vx 族）。 */
static bool op_type_is_vec(int type) {
    switch (type) {
    case INSN_OP_VX:
    case INSN_OP_VX_MEM:
    case INSN_OP_XMM:
    case INSN_OP_YMM:
    case INSN_OP_XMM_M16:
    case INSN_OP_XMM_M32:
    case INSN_OP_XMM_M64:
    case INSN_OP_XMM_M128:
    case INSN_OP_YMM_M256:
        return true;
    default:
        return false;
    }
}

/* 类型是否仅允许内存。 */
static bool op_type_is_mem_only(int type) {
    switch (type) {
    case INSN_OP_MEM_VX:
    case INSN_OP_M32:
    case INSN_OP_M64:
    case INSN_OP_M32_REQ:
    case INSN_OP_M64_REQ:
        return true;
    default:
        return false;
    }
}

/* 类型的寄存器宽度约束：0 表示共享 vx 宽度，-1 表示不允许寄存器。 */
static int op_type_reg_w(int type) {
    switch (type) {
    case INSN_OP_VX:
    case INSN_OP_VX_MEM:
        return 0;
    case INSN_OP_XMM:
    case INSN_OP_XMM_M16:
    case INSN_OP_XMM_M32:
    case INSN_OP_XMM_M64:
    case INSN_OP_XMM_M128:
        return 16;
    case INSN_OP_YMM:
    case INSN_OP_YMM_M256:
        return 32;
    case INSN_OP_R32:
    case INSN_OP_R32_M32:
        return 4;
    case INSN_OP_R64:
    case INSN_OP_R64_M64:
        return 8;
    default:
        return -1;
    }
}

/* 类型的内存宽度约束（字节）：0 表示不允许内存；-1 表示随 L 的
 * 向量宽度（vx/mvx、mvx）。 */
static int op_type_mem_w(int type) {
    switch (type) {
    case INSN_OP_VX_MEM:
    case INSN_OP_MEM_VX:
        return -1;
    case INSN_OP_XMM_M16:
        return 2;
    case INSN_OP_XMM_M32:
    case INSN_OP_M32:
    case INSN_OP_M32_REQ:
    case INSN_OP_R32_M32:
        return 4;
    case INSN_OP_XMM_M64:
    case INSN_OP_M64:
    case INSN_OP_M64_REQ:
    case INSN_OP_R64_M64:
        return 8;
    case INSN_OP_XMM_M128:
        return 16;
    case INSN_OP_YMM_M256:
        return 32;
    default:
        return 0;
    }
}

/* 匹配单个操作数与类型词；*vw 为形式内共享的向量宽度（0 表示未定，
 * 由首个向量寄存器确定）。 */
static int match_insn_op(const Operand *op, int type, int *vw) {
    if (type == INSN_OP_IMM8) {
        return op->kind == OP_IMM ? MATCH_OK : MATCH_KIND;
    }
    int reg_w = op_type_reg_w(type);
    int mem_w = op_type_mem_w(type);
    if (op->kind == OP_MEM) {
        if (mem_w == 0) {
            return MATCH_KIND;
        }
        if (mem_w < 0) { /* 随 L：无显式宽度，或共享宽度为 16 时的 16 */
            if (op->width && op->width != 16) {
                return MATCH_WIDTH;
            }
            if (op->width == 16) {
                if (*vw && *vw != 16) {
                    return MATCH_WIDTH;
                }
                *vw = 16;
            }
            return MATCH_OK;
        }
        if ((type == INSN_OP_M32_REQ || type == INSN_OP_M64_REQ) &&
            op->width == 0) {
            return MATCH_NEED_SIZE;
        }
        if (op->width && op->width != mem_w) {
            return MATCH_WIDTH;
        }
        return MATCH_OK;
    }
    if (reg_w < 0) {
        return MATCH_KIND;
    }
    if (op_type_is_vec(type)) {
        if (!is_vec_reg(op)) {
            return MATCH_KIND;
        }
        if (reg_w == 0) { /* vx 族：共享宽度 */
            if (*vw && op->reg->width != *vw) {
                return MATCH_WIDTH;
            }
            *vw = op->reg->width;
            return MATCH_OK;
        }
        return op->reg->width == reg_w ? MATCH_OK : MATCH_WIDTH;
    }
    if (!reg_is_gpr(op->reg)) {
        return MATCH_KIND;
    }
    return op->reg->width == reg_w ? MATCH_OK : MATCH_WIDTH;
}

/* 发射匹配成功的形式。VEX 角色约定：/r 时 ModRM.reg=第一操作数，
 * /N 时 ModRM.reg=N；/s 时 ModRM.reg=最后一个非 imm8 操作数、
 * ModRM.rm=第一操作数；/n 时无 ModRM（零操作数形式）。NDS/NDD 时
 * vvvv=第二/第一操作数，否则为保留值；其余形式 ModRM.rm=最后一个
 * 非 imm8 操作数；+ib 末尾追加 imm8。 */
static bool emit_insn_form(Asm *a, const InsnDef *d, const InsnForm *f,
                           OperandList *ol, int vw, SBuf *b, int line,
                           int col) {
    if (f->nops == 0) {
        /* /n：无 ModRM，直接发射前缀与操作码。 */
        emit_vex_prefix(b, f->map, f->pp, f->w != 0, f->l, 0, false, false,
                        false);
        put8(b, f->opc);
        return true;
    }

    int last = f->nops - 1 - (f->ib ? 1 : 0);
    int rm_idx = f->store ? 0 : last;
    int reg_idx = f->store ? last : 0;

    int l;
    if (f->l != 0xFF) {
        l = f->l;
    } else {
        const Operand *lref = &ol->ops[f->store ? reg_idx : 0];
        int w0 = vw ? vw
                    : (lref->kind == OP_REG && is_vec_reg(lref)
                           ? lref->reg->width
                           : 0);
        l = w0 == 32 ? 1 : 0;
    }
    int vvvv = f->role == 1 ? ol->ops[1].reg->code
               : f->role == 2 ? ol->ops[0].reg->code
                              : 0;
    int reg_field = f->store ? ol->ops[reg_idx].reg->code
                    : f->ext == 0xFF ? ol->ops[0].reg->code
                                     : f->ext;

    const Operand *rm = &ol->ops[rm_idx];
    int rm_type = f->ops[rm_idx];
    int rm_mem_w = op_type_mem_w(rm_type);
    int rm_vec_w = 0;
    if (op_type_is_vec(rm_type)) {
        int rw = op_type_reg_w(rm_type);
        rm_vec_w = rw == 0 ? (vw ? vw : (l ? 32 : 16)) : rw;
    }
    unsigned char opc[1] = {f->opc};

    if (!emit_vex_modrm(a, b, f->map, f->pp, f->w != 0, l, vvvv, reg_field,
                        opc, 1, rm, op_type_is_vec(rm_type), rm_vec_w,
                        rm_mem_w < 0 ? 0 : rm_mem_w, d->mn, line, col)) {
        return false;
    }
    if (f->ib) {
        int64_t imm;
        if (!sse_imm8_operand(a, &ol->ops[f->nops - 1], line, col, &imm)) {
            return false;
        }
        put8(b, (unsigned)imm);
    }
    return true;
}

static bool enc_insn_db(Asm *a, const InsnDef *d, OperandList *ol, SBuf *b,
                        int line, int col) {
    int best_pos = -1, best_tag = MATCH_OK, best_type = 0, best_vw = 0;

    for (unsigned k = 0; k < d->n_forms; k++) {
        const InsnForm *f = &INSN_FORMS[d->first_form + k];
        if (f->nops != ol->n) {
            continue;
        }
        int vw = 0, pos = 0, tag = MATCH_OK;
        for (; pos < f->nops; pos++) {
            tag = match_insn_op(&ol->ops[pos], f->ops[pos], &vw);
            if (tag != MATCH_OK) {
                break;
            }
        }
        if (tag == MATCH_OK) {
            return emit_insn_form(a, d, f, ol, vw, b, line, col);
        }
        if (pos > best_pos) {
            best_pos = pos;
            best_tag = tag;
            best_type = f->ops[pos];
            best_vw = vw;
        }
    }

    /* 全部形式失败。个数都不符时按首个形式的期望个数报告。 */
    if (best_pos < 0) {
        return expect_nops(a, d->mn, ol->n,
                           INSN_FORMS[d->first_form].nops, line, col);
    }
    const Operand *op = &ol->ops[best_pos];
    if (best_tag == MATCH_NEED_SIZE) {
        diag_error_at(a->file, op->line, op->col,
                      "operand size required for '%s' (add dword or qword)",
                      d->mn);
    } else if (best_tag == MATCH_WIDTH) {
        if (op->kind == OP_MEM) {
            diag_error_at(a->file, line, col, "operand size mismatch in '%s'",
                          d->mn);
        } else if (best_type == INSN_OP_R32 || best_type == INSN_OP_R32_M32) {
            diag_error_at(a->file, op->line, op->col,
                          "operand %d of '%s' must be a 32-bit general "
                          "register",
                          best_pos + 1, d->mn);
        } else if (best_type == INSN_OP_R64 || best_type == INSN_OP_R64_M64) {
            diag_error_at(a->file, op->line, op->col,
                          "operand %d of '%s' must be a 64-bit general "
                          "register",
                          best_pos + 1, d->mn);
        } else {
            int want = op_type_reg_w(best_type);
            if (want == 0) {
                want = best_vw;
            }
            diag_error_at(a->file, op->line, op->col,
                          "operand %d of '%s' must be a %s register",
                          best_pos + 1, d->mn, want == 32 ? "ymm" : "xmm");
        }
    } else if (best_type == INSN_OP_IMM8) {
        diag_error_at(a->file, op->line, op->col,
                      "instruction requires an 8-bit immediate operand");
    } else if (best_type == INSN_OP_VX_MEM) {
        diag_error_at(a->file, op->line, op->col,
                      "operand %d of '%s' must be an xmm or ymm register or "
                      "a memory operand",
                      best_pos + 1, d->mn);
    } else if (op_type_is_mem_only(best_type)) {
        diag_error_at(a->file, op->line, op->col,
                      "operand %d of '%s' must be a memory operand",
                      best_pos + 1, d->mn);
    } else if (best_type == INSN_OP_R32 || best_type == INSN_OP_R64) {
        diag_error_at(a->file, op->line, op->col,
                      "operand %d of '%s' must be a %s-bit general register",
                      best_pos + 1, d->mn,
                      best_type == INSN_OP_R32 ? "32" : "64");
    } else if (best_type == INSN_OP_R32_M32 ||
               best_type == INSN_OP_R64_M64) {
        diag_error_at(a->file, op->line, op->col,
                      "operand %d of '%s' must be a %s-bit general register "
                      "or a memory operand",
                      best_pos + 1, d->mn,
                      best_type == INSN_OP_R32_M32 ? "32" : "64");
    } else if (op_type_mem_w(best_type) > 0) {
        diag_error_at(a->file, op->line, op->col,
                      "operand %d of '%s' must be an xmm register or a "
                      "memory operand",
                      best_pos + 1, d->mn);
    } else if (best_type == INSN_OP_XMM || best_type == INSN_OP_YMM) {
        diag_error_at(a->file, op->line, op->col,
                      "operand %d of '%s' must be a %s register",
                      best_pos + 1, d->mn,
                      best_type == INSN_OP_YMM ? "ymm" : "xmm");
    } else {
        diag_error_at(a->file, op->line, op->col,
                      "operand %d of '%s' must be an xmm or ymm register",
                      best_pos + 1, d->mn);
    }
    return false;
}

static bool dispatch_insn(Asm *a, const char *mn, int mline, int mcol,
                          OperandList *ol, SBuf *b) {
    int line = mline, col = mcol;

    /* 字符串指令属于基线能力，不受 cpu 限制；只接受无操作数形式。
     * movsd/cmpsd 带操作数时继续按同名 SSE 指令处理。 */
    const StrInsnDef *str = string_lookup(mn);
    if (str && (ol->n == 0 || (strcasecmp(mn, "movsd") != 0 &&
                               strcasecmp(mn, "cmpsd") != 0))) {
        return enc_string(a, ol, str, b, line, col);
    }

    /* 已迁移至模式数据库（tools/insns.dat）的指令由通用引擎编码；
     * CPU 能力要求随模式数据一同登记。 */
    const InsnDef *idf = insn_db_lookup(mn);
    if (idf) {
        if (!cpu_allows(a, idf->feat, mn, line, col)) {
            return false;
        }
        return enc_insn_db(a, idf, ol, b, line, col);
    }

    /* CPU 能力检查统一在此完成；所需扩展由生成的指令表提供。 */
    if (!cpu_allows(a, cpu_insn_feat(mn), mn, line, col)) {
        return false;
    }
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
    const FixedDef *fx = fixed_lookup(mn);
    if (fx) {
        return enc_fixed(a, ol, fx, b, line, col);
    }
    if (strcasecmp(mn, "movsx") == 0) {
        return enc_movx(a, ol, mn, true, b, line, col);
    }
    if (strcasecmp(mn, "movzx") == 0) {
        return enc_movx(a, ol, mn, false, b, line, col);
    }
    if (strcasecmp(mn, "imul") == 0) {
        return enc_imul(a, ol, b, line, col);
    }
    if (strcasecmp(mn, "mul") == 0) {
        return enc_muldiv(a, ol, mn, 4, b, line, col);
    }
    if (strcasecmp(mn, "div") == 0) {
        return enc_muldiv(a, ol, mn, 6, b, line, col);
    }
    if (strcasecmp(mn, "idiv") == 0) {
        return enc_muldiv(a, ol, mn, 7, b, line, col);
    }
    if (strcasecmp(mn, "shl") == 0) {
        return enc_shift(a, ol, mn, 4, b, line, col);
    }
    if (strcasecmp(mn, "shr") == 0) {
        return enc_shift(a, ol, mn, 5, b, line, col);
    }
    if (strcasecmp(mn, "sar") == 0) {
        return enc_shift(a, ol, mn, 7, b, line, col);
    }
    if (strcasecmp(mn, "rol") == 0) {
        return enc_shift(a, ol, mn, 0, b, line, col);
    }
    if (strcasecmp(mn, "ror") == 0) {
        return enc_shift(a, ol, mn, 1, b, line, col);
    }
    if (strcasecmp(mn, "xchg") == 0) {
        return enc_xchg(a, ol, b, line, col);
    }
    if (strcasecmp(mn, "xadd") == 0) {
        return enc_rm_reg_0f(a, ol, mn, 0xC0, 0xC1, b, line, col);
    }
    if (strcasecmp(mn, "cmpxchg") == 0) {
        return enc_rm_reg_0f(a, ol, mn, 0xB0, 0xB1, b, line, col);
    }
    if (strcasecmp(mn, "cmpxchg8b") == 0) {
        return enc_cmpxchgxb(a, ol, mn, false, b, line, col);
    }
    if (strcasecmp(mn, "cmpxchg16b") == 0) {
        return enc_cmpxchgxb(a, ol, mn, true, b, line, col);
    }
    if (strcasecmp(mn, "bswap") == 0) {
        return enc_bswap(a, ol, b, line, col);
    }
    if (strcasecmp(mn, "bt") == 0) {
        return enc_bit_test(a, ol, mn, 0xA3, 4, b, line, col);
    }
    if (strcasecmp(mn, "bts") == 0) {
        return enc_bit_test(a, ol, mn, 0xAB, 5, b, line, col);
    }
    if (strcasecmp(mn, "btr") == 0) {
        return enc_bit_test(a, ol, mn, 0xB3, 6, b, line, col);
    }
    if (strcasecmp(mn, "btc") == 0) {
        return enc_bit_test(a, ol, mn, 0xBB, 7, b, line, col);
    }
    if (strcasecmp(mn, "bsf") == 0) {
        return enc_bit_scan(a, ol, mn, 0xBC, b, line, col);
    }
    if (strcasecmp(mn, "bsr") == 0) {
        return enc_bit_scan(a, ol, mn, 0xBD, b, line, col);
    }
    if (strcasecmp(mn, "popcnt") == 0) {
        return enc_bit_count(a, ol, mn, 0xB8, b, line, col);
    }
    if (strcasecmp(mn, "lzcnt") == 0) {
        return enc_bit_count(a, ol, mn, 0xBD, b, line, col);
    }
    if (strcasecmp(mn, "tzcnt") == 0) {
        return enc_bit_count(a, ol, mn, 0xBC, b, line, col);
    }
    if (strcasecmp(mn, "crc32") == 0) {
        return enc_crc32(a, ol, b, line, col);
    }
    if (strcasecmp(mn, "movbe") == 0) {
        return enc_movbe(a, ol, b, line, col);
    }
    if (strcasecmp(mn, "rdrand") == 0) {
        return enc_random(a, ol, mn, 6, b, line, col);
    }
    if (strcasecmp(mn, "rdseed") == 0) {
        return enc_random(a, ol, mn, 7, b, line, col);
    }
    if (strcasecmp(mn, "in") == 0 || strcasecmp(mn, "out") == 0) {
        return enc_in_out(a, ol, mn, b, line, col);
    }
    if (strcasecmp(mn, "sgdt") == 0) {
        return enc_desc_mem(a, ol, mn, 0, 10, b, line, col);
    }
    if (strcasecmp(mn, "sidt") == 0) {
        return enc_desc_mem(a, ol, mn, 1, 10, b, line, col);
    }
    if (strcasecmp(mn, "lgdt") == 0) {
        return enc_desc_mem(a, ol, mn, 2, 10, b, line, col);
    }
    if (strcasecmp(mn, "lidt") == 0) {
        return enc_desc_mem(a, ol, mn, 3, 10, b, line, col);
    }
    if (strcasecmp(mn, "invlpg") == 0) {
        return enc_desc_mem(a, ol, mn, 7, 1, b, line, col);
    }
    if (strcasecmp(mn, "sldt") == 0) {
        return enc_desc_rm(a, ol, mn, false, 0, true, b, line, col);
    }
    if (strcasecmp(mn, "str") == 0) {
        return enc_desc_rm(a, ol, mn, false, 1, true, b, line, col);
    }
    if (strcasecmp(mn, "lldt") == 0) {
        return enc_desc_rm(a, ol, mn, false, 2, false, b, line, col);
    }
    if (strcasecmp(mn, "ltr") == 0) {
        return enc_desc_rm(a, ol, mn, false, 3, false, b, line, col);
    }
    if (strcasecmp(mn, "verr") == 0) {
        return enc_desc_rm(a, ol, mn, false, 4, false, b, line, col);
    }
    if (strcasecmp(mn, "verw") == 0) {
        return enc_desc_rm(a, ol, mn, false, 5, false, b, line, col);
    }
    if (strcasecmp(mn, "smsw") == 0) {
        return enc_desc_rm(a, ol, mn, true, 4, true, b, line, col);
    }
    if (strcasecmp(mn, "lmsw") == 0) {
        return enc_desc_rm(a, ol, mn, true, 6, false, b, line, col);
    }
    int cmov_cc = cond_code_from_insn(mn, "cmov");
    if (cmov_cc >= 0) {
        return enc_cmovcc(a, ol, cmov_cc, mn, b, line, col);
    }
    int set_cc = cond_code_from_insn(mn, "set");
    if (set_cc >= 0) {
        return enc_setcc(a, ol, set_cc, mn, b, line, col);
    }
    const SseBinDef *sbe = sse_bin_lookup(mn);
    if (sbe) {
        return enc_sse_bin(a, ol, sbe, b, line, col);
    }
    const SseMovDef *smv = sse_mov_lookup(mn);
    if (smv) {
        return enc_sse_mov(a, ol, smv, b, line, col);
    }
    const SseImmDef *sie = sse_imm_lookup(mn);
    if (sie) {
        return enc_sse_imm_def(a, ol, sie, b, line, col);
    }
    const SseBin38Def *sb38 = sse_bin38_lookup(mn);
    if (sb38) {
        return enc_sse_bin38(a, ol, sb38, b, line, col);
    }
    const SseImm3ADef *si3 = sse_imm3a_lookup(mn);
    if (si3) {
        return enc_sse_imm3a(a, ol, si3, b, line, col);
    }
    if (strcasecmp(mn, "lddqu") == 0) {
        return enc_lddqu(a, ol, b, line, col);
    }
    if (strcasecmp(mn, "movntdqa") == 0) {
        return enc_movntdqa(a, ol, b, line, col);
    }
    if (strcasecmp(mn, "extractps") == 0) {
        return enc_pextr(a, ol, mn, 0x17, 4, b, line, col);
    }
    if (strcasecmp(mn, "pextrb") == 0) {
        return enc_pextr(a, ol, mn, 0x14, 1, b, line, col);
    }
    if (strcasecmp(mn, "pextrd") == 0) {
        return enc_pextr(a, ol, mn, 0x16, 4, b, line, col);
    }
    if (strcasecmp(mn, "pextrq") == 0) {
        return enc_pextr(a, ol, mn, 0x16, 8, b, line, col);
    }
    if (strcasecmp(mn, "pinsrb") == 0) {
        return enc_pinsr(a, ol, mn, 0x20, 1, b, line, col);
    }
    if (strcasecmp(mn, "pinsrd") == 0) {
        return enc_pinsr(a, ol, mn, 0x22, 4, b, line, col);
    }
    if (strcasecmp(mn, "pinsrq") == 0) {
        return enc_pinsr(a, ol, mn, 0x22, 8, b, line, col);
    }
    if (strcasecmp(mn, "fisttp") == 0) {
        return enc_x87_fisttp(a, ol, b, line, col);
    }
    const PShiftDef *ps = pshift_lookup(mn);
    if (ps) {
        return enc_pshift(a, ol, ps, b, line, col);
    }
    if (strcasecmp(mn, "pslldq") == 0) {
        return enc_pshift_dq(a, ol, mn, 7, b, line, col);
    }
    if (strcasecmp(mn, "psrldq") == 0) {
        return enc_pshift_dq(a, ol, mn, 3, b, line, col);
    }
    if (strcasecmp(mn, "movd") == 0) {
        return enc_movd_xmm(a, ol, mn, 4, b, line, col);
    }
    if (strcasecmp(mn, "movq") == 0) {
        return enc_movd_xmm(a, ol, mn, 8, b, line, col);
    }
    const SseHalfDef *sh = sse_half_lookup(mn);
    if (sh) {
        return enc_sse_half(a, ol, sh, b, line, col);
    }
    const SseHlDef *shl = sse_hl_lookup(mn);
    if (shl) {
        return enc_sse_hl(a, ol, shl, b, line, col);
    }
    if (strcasecmp(mn, "movntdq") == 0) {
        return enc_sse_store_only(a, ol, mn, 0x66, 0xE7, 16, b, line, col);
    }
    if (strcasecmp(mn, "movnti") == 0) {
        return enc_movnti(a, ol, b, line, col);
    }
    if (strcasecmp(mn, "maskmovdqu") == 0) {
        return enc_maskmovdqu(a, ol, b, line, col);
    }
    if (strcasecmp(mn, "clflush") == 0) {
        return enc_mem_group(a, ol, mn, 0xAE, 7, b, line, col);
    }
    if (strcasecmp(mn, "prefetchnta") == 0) {
        return enc_mem_group(a, ol, mn, 0x18, 0, b, line, col);
    }
    if (strcasecmp(mn, "prefetcht0") == 0) {
        return enc_mem_group(a, ol, mn, 0x18, 1, b, line, col);
    }
    if (strcasecmp(mn, "prefetcht1") == 0) {
        return enc_mem_group(a, ol, mn, 0x18, 2, b, line, col);
    }
    if (strcasecmp(mn, "prefetcht2") == 0) {
        return enc_mem_group(a, ol, mn, 0x18, 3, b, line, col);
    }
    if (strcasecmp(mn, "movmskps") == 0) {
        return enc_sse_movmsk(a, ol, mn, 0x00, b, line, col);
    }
    if (strcasecmp(mn, "movmskpd") == 0) {
        return enc_sse_movmsk(a, ol, mn, 0x66, b, line, col);
    }
    if (strcasecmp(mn, "roundss") == 0) {
        return enc_sse_round(a, ol, mn, 0x0A, 4, b, line, col);
    }
    if (strcasecmp(mn, "roundsd") == 0) {
        return enc_sse_round(a, ol, mn, 0x0B, 8, b, line, col);
    }
    if (strcasecmp(mn, "roundps") == 0) {
        return enc_sse_round(a, ol, mn, 0x08, 16, b, line, col);
    }
    if (strcasecmp(mn, "roundpd") == 0) {
        return enc_sse_round(a, ol, mn, 0x09, 16, b, line, col);
    }
    if (strcasecmp(mn, "cvtsi2ss") == 0) {
        return enc_cvt_to_fp(a, ol, mn, 0xF3, b, line, col);
    }
    if (strcasecmp(mn, "cvtsi2sd") == 0) {
        return enc_cvt_to_fp(a, ol, mn, 0xF2, b, line, col);
    }
    if (strcasecmp(mn, "cvttss2si") == 0) {
        return enc_cvt_from_fp(a, ol, mn, 0xF3, 0x2C, 4, b, line, col);
    }
    if (strcasecmp(mn, "cvttsd2si") == 0) {
        return enc_cvt_from_fp(a, ol, mn, 0xF2, 0x2C, 8, b, line, col);
    }
    if (strcasecmp(mn, "cvtss2si") == 0) {
        return enc_cvt_from_fp(a, ol, mn, 0xF3, 0x2D, 4, b, line, col);
    }
    if (strcasecmp(mn, "cvtsd2si") == 0) {
        return enc_cvt_from_fp(a, ol, mn, 0xF2, 0x2D, 8, b, line, col);
    }

    bool x87_known = false;
    bool x87_ok = dispatch_x87(a, mn, ol, b, line, col, &x87_known);
    if (x87_known) {
        return x87_ok;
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
    if (ok && count > 4) {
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
    PrefixKind     pfx = PFX_NONE;

    if (prefix_kind(head->text, &pfx)) {
        if (body + 1 >= s->n || s->v[body + 1].kind != LANG_TOK_IDENT) {
            diag_error_at(a->file, head->line, head->col,
                          "'%s' must be followed by an instruction",
                          head->text);
            return false;
        }
        head = &s->v[body + 1];
        body++;
        PrefixKind nested;
        if (prefix_kind(head->text, &nested)) {
            diag_error_at(a->file, head->line, head->col,
                          "'%s' cannot follow instruction prefix '%s'",
                          head->text, prefix_name(pfx));
            return false;
        }
    }

    OperandList ol;
    ol.n = 0;
    bool ok = parse_operands(a, s, body + 1, &ol);
    if (ok && pfx != PFX_NONE) {
        ok = validate_prefix(a, pfx, head, &ol, head->line, head->col);
    }

    SBuf tmp;
    sbuf_init(&tmp);
    if (ok) {
        ok = dispatch_insn(a, head->text, head->line, head->col, &ol, &tmp);
    }
    if (ok && pfx != PFX_NONE) {
        put8(b, prefix_byte(pfx));
    }
    if (ok && tmp.len > 0) {
        sbuf_putn(b, tmp.data, tmp.len);
    }
    sbuf_free(&tmp);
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

/* 向缓冲区追加 n 个相同字节（预留空间与对齐填充共用）。 */
static void sbuf_fill(SBuf *b, unsigned char v, uint64_t n) {
    char chunk[256];
    memset(chunk, v, sizeof chunk);
    while (n > 0) {
        size_t k = n > sizeof chunk ? sizeof chunk : (size_t)n;
        sbuf_putn(b, chunk, k);
        n -= k;
    }
}

/* 数据伪指令：db 额外接受双引号字符串（逐字节输出，不追加 NUL），
 * 单引号按字符常量参与表达式求值。字符串只允许用于 db。 */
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
    int  sec = sec_current(a);
    bool ok = true;
    for (size_t k = 0; ok && k < count; k++) {
        const LangTok *first = &s->v[slices[k].start];
        if (slices[k].len == 1 && first->kind == LANG_TOK_STRING &&
            first->text[0] == '"') {
            if (width != 1) {
                diag_error_at(a->file, first->line, first->col,
                              "string literal is only allowed in db");
                ok = false;
                break;
            }
            unsigned char *str = NULL;
            size_t         n = 0;
            char           quote = 0;
            if (!decode_quoted(a, first, &str, &n, &quote)) {
                ok = false;
                break;
            }
            if (a->pass == 1) {
                a->secs[sec].size += (uint64_t)n;
            } else if (n > 0) {
                sbuf_putn(&a->secs[sec].bytes, (const char *)str, n);
            }
            free(str);
            continue;
        }
        if (a->pass == 1) {
            a->secs[sec].size += (uint64_t)width;
            continue;
        }
        int64_t val;
        if (!eval_operand(a, s->v + slices[k].start, slices[k].len, &val) ||
            !emit_value(a, val, width, dir, s->line, s->col)) {
            ok = false;
        }
    }
    free(slices);
    return ok;
}

/* resb/resw/resd/resq：预留指定数量的零字节；数量必须是第一趟可确定
 * 的常量表达式（不含符号与 $）。 */
static int res_width(const char *head) {
    switch (head[3] | 0x20) {
    case 'b':
        return 1;
    case 'w':
        return 2;
    case 'd':
        return 4;
    default:
        return 8; /* q */
    }
}

static bool is_res_directive(const char *head) {
    return strcasecmp(head, "resb") == 0 || strcasecmp(head, "resw") == 0 ||
           strcasecmp(head, "resd") == 0 || strcasecmp(head, "resq") == 0;
}

static bool asm_res(Asm *a, const LangIrStmt *s, size_t body, const char *dir,
                    int width) {
    if (body >= s->n) {
        diag_error_at(a->file, s->line, s->col, "%s requires a count", dir);
        return false;
    }
    LangExpr *expr = NULL;
    if (!lang_parse_expr_tokens(a->file, s->v + body, s->n - body, &expr)) {
        return false;
    }
    if (expr_has_symbol(expr)) {
        diag_error_at(a->file, s->line, s->col,
                      "%s count must be a constant expression", dir);
        lang_expr_free(expr);
        return false;
    }
    int64_t count;
    bool    ok = asm_eval(a, expr, &count);
    lang_expr_free(expr);
    if (!ok) {
        return false;
    }
    if (count < 0) {
        diag_error_at(a->file, s->line, s->col, "negative %s count", dir);
        return false;
    }
    if ((uint64_t)count > UINT64_MAX / (uint64_t)width) {
        diag_error_at(a->file, s->line, s->col, "%s count is too large", dir);
        return false;
    }
    uint64_t total = (uint64_t)count * (uint64_t)width;
    int      sec = sec_current(a);
    if (a->pass == 1) {
        a->secs[sec].size += total;
    } else if (total > 0) {
        sbuf_fill(&a->secs[sec].bytes, 0, total);
    }
    return true;
}

/* align <n>[, <fill>]：按段内偏移对齐到 2 的幂；默认填充 0x00。 */
static bool asm_align(Asm *a, const LangIrStmt *s, size_t body) {
    if (body >= s->n) {
        diag_error_at(a->file, s->line, s->col,
                      "align requires an alignment");
        return false;
    }
    Slice *slices = NULL;
    size_t count = 0;
    if (!split_operands(a, s->v, s->n, body, s->line, s->col, &slices,
                        &count)) {
        return false;
    }
    if (count > 2) {
        diag_error_at(a->file, s->line, s->col,
                      "align takes at most two operands");
        free(slices);
        return false;
    }
    LangExpr *nexpr = NULL;
    LangExpr *fexpr = NULL;
    bool      ok = false;

    if (!lang_parse_expr_tokens(a->file, s->v + slices[0].start,
                                slices[0].len, &nexpr)) {
        goto done;
    }
    if (expr_has_symbol(nexpr)) {
        diag_error_at(a->file, s->line, s->col,
                      "align argument must be a constant power of two");
        goto done;
    }
    int64_t n;
    if (!asm_eval(a, nexpr, &n)) {
        goto done;
    }
    if (n <= 0 || (n & (n - 1)) != 0) {
        diag_error_at(a->file, s->line, s->col,
                      "align argument must be a positive power of two");
        goto done;
    }

    int64_t fill = 0;
    if (count == 2) {
        if (!lang_parse_expr_tokens(a->file, s->v + slices[1].start,
                                    slices[1].len, &fexpr)) {
            goto done;
        }
        if (!eval_maybe_symbol(a, fexpr, &fill)) {
            goto done;
        }
        if (a->pass == 2 && !value_fits(fill, 8, false)) {
            diag_error_at(a->file, s->line, s->col,
                          "align fill value %" PRId64
                          " out of range for byte",
                          fill);
            goto done;
        }
    }

    int      sec = sec_current(a);
    uint64_t off =
        (a->pass == 1) ? a->secs[sec].size : a->secs[sec].bytes.len;
    uint64_t align = (uint64_t)n;
    uint64_t pad = (align - off % align) % align;
    if (a->pass == 1) {
        a->secs[sec].size += pad;
    } else if (pad > 0) {
        sbuf_fill(&a->secs[sec].bytes, (unsigned char)fill, pad);
    }
    ok = true;

done:
    lang_expr_free(nexpr);
    lang_expr_free(fexpr);
    free(slices);
    return ok;
}

/* ---------------- float / double ---------------- */

/* 把浮点字面量原文转换为 IEEE 位模式；接受可带一元 + 或 - 的字面量。
 * 其他表达式按整数位模式求值（与 NASM 的整数位模式写法一致），此时
 * 浮点字面量出现在表达式中会由 asm_eval 报错。 */
static bool eval_float_bits(Asm *a, const LangExpr *e, int width,
                            uint64_t *out) {
    const LangExpr *lit = e;
    bool            neg = false;

    if (lit->kind == LANG_EXPR_UNARY &&
        (strcmp(lit->u.unary.op, "+") == 0 ||
         strcmp(lit->u.unary.op, "-") == 0)) {
        neg = strcmp(lit->u.unary.op, "-") == 0;
        lit = lit->u.unary.operand;
    }

    if (lit->kind == LANG_EXPR_FLOAT) {
        char *end = NULL;
        errno = 0;
        if (width == 4) {
            float f = strtof(lit->u.text, &end);
            if (end == lit->u.text || *end != '\0' || errno == ERANGE ||
                !(f <= FLT_MAX && f >= -FLT_MAX)) {
                diag_error_at(a->file, lit->line, lit->col,
                              "floating-point constant '%s' out of range for "
                              "float",
                              lit->u.text);
                return false;
            }
            if (neg) {
                f = -f;
            }
            uint32_t u;
            memcpy(&u, &f, sizeof u);
            *out = u;
        } else {
            double d = strtod(lit->u.text, &end);
            if (end == lit->u.text || *end != '\0' || errno == ERANGE ||
                !(d <= DBL_MAX && d >= -DBL_MAX)) {
                diag_error_at(a->file, lit->line, lit->col,
                              "floating-point constant '%s' out of range for "
                              "double",
                              lit->u.text);
                return false;
            }
            if (neg) {
                d = -d;
            }
            uint64_t u;
            memcpy(&u, &d, sizeof u);
            *out = u;
        }
        return true;
    }

    int64_t v;
    if (!asm_eval(a, e, &v)) {
        return false;
    }
    *out = width == 4 ? (uint32_t)v : (uint64_t)v;
    return true;
}

static bool eval_float_operand(Asm *a, const LangTok *v, size_t n, int width,
                               uint64_t *out) {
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
    ok = eval_float_bits(a, expr, width, out);
    lang_expr_free(expr);
    return ok;
}

static void emit_raw(Asm *a, uint64_t bits, int width) {
    SBuf *bytes = &a->secs[a->cur].bytes;
    for (int k = 0; k < width; k++) {
        sbuf_putc(bytes, (char)((bits >> (8 * k)) & 0xFF));
    }
}

static bool asm_float_data(Asm *a, const LangIrStmt *s, size_t body, int width,
                           const char *dir) {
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
            uint64_t bits;
            if (!eval_float_operand(a, s->v + slices[k].start,
                                    slices[k].len, width, &bits)) {
                free(slices);
                return false;
            }
            emit_raw(a, bits, width);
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
    if (expr_has_symbol(expr)) {
        diag_error_at(a->file, s->line, s->col,
                      "org requires a constant expression");
        lang_expr_free(expr);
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
    a->cpu_restricted = false;
    a->cpu_feat = 0;
    a->cpu_name = "all";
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
    if (strcasecmp(head->text, "float") == 0) {
        bool ok2 = asm_float_data(a, s, body + 1, 4, "float");
        a->seen_stmt = true;
        return ok2;
    }
    if (strcasecmp(head->text, "double") == 0) {
        bool ok2 = asm_float_data(a, s, body + 1, 8, "double");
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
    if (strcasecmp(head->text, "align") == 0) {
        bool ok2 = asm_align(a, s, body + 1);
        a->seen_stmt = true;
        return ok2;
    }
    if (is_res_directive(head->text)) {
        char canon[5];
        snprintf(canon, sizeof canon, "res%c", (char)(head->text[3] | 0x20));
        bool ok2 = asm_res(a, s, body + 1, canon, res_width(head->text));
        a->seen_stmt = true;
        return ok2;
    }
    if (strcasecmp(head->text, "cpu") == 0) {
        /* cpu 不产生输出；带标签前缀时仍按普通语句参与 org 位置检查。 */
        if (body > 0) {
            a->seen_stmt = true;
        }
        return asm_cpu(a, s, body + 1);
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
        /* cpu 设置只在单趟内按语句顺序生效，第二趟必须从头开始。 */
        a.cpu_restricted = false;
        a.cpu_feat = 0;
        a.cpu_name = "all";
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
