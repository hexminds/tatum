/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "lang_asm_internal.h"

/* lang_asm_data.c: 数据伪指令、incbin、align/res 与原始字节发射。 */

#include "lang_float_expr.h"

/* ADR-0278 D1：tatum 方言（无任何兼容方言标志）才接受浮点常量表达式。 */
bool asm_tatum_dialect(const Asm *a) { return !a->nasm && !a->masm && !a->asm86; }

/* ================================================================
 * 数据伪指令
 * ================================================================ */

int data_width(const char *head) {
    if (strcasecmp(head, "db") == 0) {
        return 1;
    }
    if (strcasecmp(head, "dw") == 0) {
        return 2;
    }
    if (strcasecmp(head, "dd") == 0) {
        return 4;
    }
    if (strcasecmp(head, "df") == 0) {
        return 6;
    }
    if (strcasecmp(head, "dt") == 0) {
        return 10;
    }
    if (strcasecmp(head, "do") == 0) {
        return 16;
    }
    if (strcasecmp(head, "dy") == 0) {
        return 32;
    }
    if (strcasecmp(head, "dz") == 0) {
        return 64;
    }
    return 8; /* dq */
}

bool is_data_directive(const char *head) {
    return strcasecmp(head, "db") == 0 || strcasecmp(head, "dw") == 0 ||
           strcasecmp(head, "dd") == 0 || strcasecmp(head, "dq") == 0;
}

/* 宽数据伪指令（ADR-0168 D1、ADR-0198）：空写法产 0 字节；字符串按
 * 元素宽度补零；整数与浮点初值按 NASM 的接受面拒绝（AS275/AS276）。 */
bool is_wide_data_directive(const char *head) {
    return strcasecmp(head, "dt") == 0 || strcasecmp(head, "do") == 0 ||
           strcasecmp(head, "dy") == 0 || strcasecmp(head, "dz") == 0;
}

/* 值域检查并小端写出 width 字节（仅第二趟调用）。
 *
 * `wrap` 为真时**跳过值域检查**，只写低 width 字节——那是 `trunc(...)`
 * 的语义（ADR-0061 D2）。截断在这里是显式的：调用方已经声明「我只要
 * 低位」，再报 AS023 就是自相矛盾。写入字节数与检查路径完全一致，
 * 两趟定长不受影响。
 *
 * `--number-overflow warn`（ADR-0068）下越界改报 AS241 警告后**继续
 * 写低 width 字节**：与 `wrap` 的差别只在于「有没有一条警告」，字节
 * 完全相同。`wrap` 优先——`trunc` 是逐点的显式声明，不再提示。 */
bool emit_value(Asm *a, int64_t v, int width, const char *dir, int line, int col, bool wrap) {
    int bits = width * 8;
    /* ASM86/MASM 的立即数按操作数宽度截断（`AND mem8, NOT 80H` 取低 8
     * 位）：本方言用的是 8086 汇编器的既定语义（ADR-0162 D2）。 */
    if (a->asm86 && !wrap && bits > 0 && bits < 64) {
        uint64_t mask = (1ULL << bits) - 1;
        uint64_t uv = (uint64_t)v & mask;
        v = (uv >> (bits - 1)) ? (int64_t)(uv | ~mask) : (int64_t)uv;
    }
    if (!wrap && bits < 64) {
        int64_t lo = -(int64_t)(1ULL << (bits - 1));
        uint64_t hi = (1ULL << bits) - 1;
        if (v < lo || (v >= 0 && (uint64_t)v > hi)) {
            int mode = a->warn_overflow >= 0 ? a->warn_overflow : (a->number_overflow ? 1 : 2);
            if (mode == 2) {
                diag_error_c_at("AS023", a->file, line, col,
                                "value %" PRId64 " out of range for %s", v, dir);
                return false;
            }
            if (mode == 1) {
                diag_warn_c_at("AS241", a->file, line, col,
                               "value %" PRId64 " out of range for %s, "
                               "truncated to %d bits",
                               v, dir, bits);
            }
            /* mode == 0：`[warning -…]` 要求静默截断。 */
        }
    }
    uint64_t u = (uint64_t)v;
    SBuf *bytes = &a->secs[a->cur].bytes;
    for (int k = 0; k < width; k++) {
        unsigned char b;
        if (k < 8) {
            b = (unsigned char)((u >> (8 * k)) & 0xFF);
        } else {
            /* width > 8（dt/do/dy/dz）：高位按符号位扩展（二补码语义，
             * ADR-0231 B4），负数补 0xFF、非负补 0x00。 */
            b = v < 0 ? 0xFF : 0x00;
        }
        sbuf_putc(bytes, (char)b);
    }
    return true;
}

/* 定义在 float/double 一节，这里先用。 */
static bool eval_float_bits(Asm *a, const LangExpr *e, int width, uint64_t *out);

/* ADR-0278 D1：把浮点常量表达式求值成 binary64，失败时报诊断。符号引用
 * 沿用 AS137（与 eval_float_bits 同口径），其余按共享求值器的分类报
 * AS296/AS297/AS298，位置取整条初值表达式（与既有 float 初值诊断一致）。 */
static bool eval_float_expr_value(Asm *a, const LangExpr *e, double *out) {
    switch (lang_float_expr_eval(e, out)) {
    case LANG_FEXPR_OK:
        return true;
    case LANG_FEXPR_DIV_ZERO:
        diag_error_c_at("AS296", a->file, e->line, e->col,
                        "float constant expression divides by zero");
        return false;
    case LANG_FEXPR_SYMBOL:
        diag_error_c_at("AS137", a->file, e->line, e->col,
                        "symbol reference is not allowed in float/double "
                        "initializers");
        return false;
    case LANG_FEXPR_NONFINITE:
        diag_error_c_at("AS298", a->file, e->line, e->col,
                        "float constant expression result is not finite or not "
                        "representable in the target format");
        return false;
    default:
        diag_error_c_at("AS297", a->file, e->line, e->col,
                        "unsupported operator or non-numeric operand in float "
                        "constant expression");
        return false;
    }
}

/* 表达式是否「只是一个浮点字面量」（可带一元 + / -）。
 * NASM 的 `dd 1.5` 是浮点常量而非整数表达式：它按目标宽度的浮点格式
 * 写位模式（`dd 1.5` → `00 00 C0 3F`），因此必须在走整数求值之前拦下。
 * 只认裸字面量与一元符号，`dd 1.5 + 1` 一类仍按整数表达式报 AS011。 */
static bool is_float_literal(const LangExpr *e) {
    if (e->kind == LANG_EXPR_UNARY &&
        (strcmp(e->u.unary.op, "+") == 0 || strcmp(e->u.unary.op, "-") == 0)) {
        e = e->u.unary.operand;
    }
    return e->kind == LANG_EXPR_FLOAT;
}

/* 写出数据伪指令表达式操作数（db/dw/dd/dq）。
 * 对象模式（elf64/win64）：符号引用按宽度产生绝对重定位，字段写常量
 * 部分，加数 = 字段值，跳过值域检查；纯常量（含同节差消解）保持原值域
 * 检查。bin：原路径（全量解析，行为不变）。 */
static bool emit_data_value(Asm *a, const LangExpr *e, int width, const char *dir, int line,
                            int col, bool wrap) {
    /* NASM 方言：`dd <float>` / `dq <float>` 按浮点格式写位模式。
     * db/dw 在 NASM 里对应 8/16 位浮点格式，本实现暂不支持（见
     * ADR-0074 §4 偏离表），仍走下面的整数路径报 AS011。 */
    if (a->nasm && (width == 1 || width == 2 || width == 4 || width == 8) && !wrap &&
        is_float_literal(e)) {
        uint64_t bits = 0;
        if (!eval_float_bits(a, e, width, &bits)) {
            return false;
        }
        SBuf *bytes = &a->secs[a->cur].bytes;
        for (int k = 0; k < width; k++) {
            sbuf_putc(bytes, (char)((bits >> (8 * k)) & 0xFF));
        }
        return true;
    }
    /* ADR-0278 D1：tatum 方言的 dd/dq。裸字面量走与 NASM 相同的字面量
     * 路径（同字节）；含运算符的浮点常量表达式按 binary64 求值后再按
     * 整数位操作转成目标宽度。db/dw 仍不接受浮点（AS011）。 */
    if (asm_tatum_dialect(a) && (width == 4 || width == 8) && !wrap) {
        if (is_float_literal(e)) {
            uint64_t bits = 0;
            if (!eval_float_bits(a, e, width, &bits)) {
                return false;
            }
            SBuf *bytes = &a->secs[a->cur].bytes;
            for (int k = 0; k < width; k++) {
                sbuf_putc(bytes, (char)((bits >> (8 * k)) & 0xFF));
            }
            return true;
        }
        if (lang_float_expr_has_float(e)) {
            double d = 0;
            uint64_t bits = 0;
            if (!eval_float_expr_value(a, e, &d)) {
                return false;
            }
            if (width == 4) {
                uint32_t f32 = 0;
                if (!lang_float_to_f32(d, &f32)) {
                    diag_error_c_at("AS298", a->file, e->line, e->col,
                                    "float constant expression result is not "
                                    "finite or not representable in the target "
                                    "format");
                    return false;
                }
                bits = f32;
            } else {
                memcpy(&bits, &d, sizeof bits);
            }
            SBuf *bytes = &a->secs[a->cur].bytes;
            for (int k = 0; k < width; k++) {
                sbuf_putc(bytes, (char)((bits >> (8 * k)) & 0xFF));
            }
            return true;
        }
    }
    if (lang_fmt_is_obj(a->format) && a->pass == 2 && expr_has_symbol(a, e)) {
        int64_t field = 0;
        bool has_reloc = false;
        const char *name = NULL;
        const char *wrt = NULL;
        int sec_idx = -1;
        uint32_t hint = 0;
        if (!eval_write(a, e, &field, &has_reloc, &name, &sec_idx, REF_ACC_ADDR, false, &wrt,
                        &hint)) {
            return false;
        }
        Section *s = &a->secs[a->cur];
        if (has_reloc && wrt) {
            /* 数据字段上的 `wrt`（ADR-0090 D3、ADR-0092 D2–D6）。NASM 在
             * 这里不检查字段宽度，会写出「1/2 字节字段 + 宽重定位」的坏
             * 对象；本实现按 wrt_field 的宽度规则拒收（登记为偏离）。 */
            uint32_t type = 0;
            int64_t addend = 0;
            if (!wrt_field(a, wrt, false, width, false, field, (uint32_t)s->bytes.len, &type,
                           &field, &addend, e->line, e->col)) {
                return false;
            }
            if (!reloc_add(a, a->cur, (uint32_t)s->bytes.len, type, name, sec_idx, addend, e->line,
                           e->col)) {
                return false;
            }
        } else if (has_reloc) {
            /* 截断是**编译期**断言（「我知道这值有多宽」），而重定位项
             * 的最终值由链接器填、宽度不确定——两者语义冲突，直接拒绝
             * （ADR-0061 D3）。bin 模式的符号有确定值，不走这条分支。 */
            if (wrap) {
                diag_error_c_at("AS239", a->file, e->line, e->col,
                                "'trunc' requires a numeric operand "
                                "(a relocatable symbol has no fixed value)");
                return false;
            }
            /* 格式对宽度的支持由 reloc_add 统一裁决（win64 无 8/16 位、
             * macho64 连 32 位绝对都没有）。段基址修正：16 位字段用
             * LOC=2，32 位节的 4 字节字段用 LOC=13（ADR-0223 D7、
             * ADR-0230）；组目标的 4 字节形式仍拒绝。 */
            if (hint == LANG_R_SEG16 || hint == LANG_R_SEG32) {
                uint32_t seg_type;
                if (width == 2) {
                    seg_type = LANG_R_SEG16;
                } else if (width == 4 && hint == LANG_R_SEG32) {
                    seg_type = LANG_R_SEG32;
                } else {
                    diag_error_c_at("AS020", a->file, e->line, e->col,
                                    "'SEG' requires a 16-bit field (or a "
                                    "32-bit field in a 32-bit segment)");
                    return false;
                }
                if (!reloc_add(a, a->cur, (uint32_t)s->bytes.len, seg_type, name, sec_idx, 0,
                               e->line, e->col)) {
                    return false;
                }
            } else if (!reloc_add(a, a->cur, (uint32_t)s->bytes.len, reloc_type_for_width(width),
                                  name, sec_idx, field, e->line, e->col)) {
                return false;
            }
        } else if (!emit_value(a, field, width, dir, line, col, wrap)) {
            return false;
        } else {
            return true;
        }
        /* 写字段字节（带重定位的字段不做值域检查） */
        uint64_t u = (uint64_t)field;
        for (int k = 0; k < width; k++) {
            sbuf_putc(&s->bytes, (char)((u >> (8 * k)) & 0xFF));
        }
        return true;
    }
    int64_t val;
    return asm_eval(a, e, &val, REF_ACC_ADDR) && emit_value(a, val, width, dir, line, col, wrap);
}

/* dt/do/dy/dz 的初值（ADR-0198 D4/D5、ADR-0199）：NASM 不接受整数；
 * dt/do 收 80/128 位浮点，dy/dz 没有浮点格式。字符串走 asm_data 的
 * 字符串分支，不会到这里。整数先求值一次，保留「符号未定义」的既有
 * 诊断，再报 AS275；dy/dz 的浮点报 AS276。 */
static bool emit_wide_data_value(Asm *a, const LangExpr *e, int width) {
    int bits = width * 8;
    if (is_float_literal(e)) {
        if (width == 32 || width == 64) {
            diag_error_c_at("AS276", a->file, e->line, e->col,
                            "no %d-bit floating-point format supported", bits);
            return false;
        }
        /* dt/do：任意精度转换（ADR-0199），不经过 strtod/long double。 */
        const LangExpr *lit = e;
        bool neg = false;
        if (lit->kind == LANG_EXPR_UNARY) {
            neg = strcmp(lit->u.unary.op, "-") == 0;
            lit = lit->u.unary.operand;
        }
        uint64_t lo = 0;
        uint64_t hi = 0;
        if (!lang_wide_float_bits(lit->u.text, width, neg, &lo, &hi)) {
            diag_error_c_at("AS254", a->file, lit->line, lit->col,
                            "floating-point constant '%s' cannot be parsed", lit->u.text);
            return false;
        }
        SBuf *bytes = &a->secs[a->cur].bytes;
        for (int k = 0; k < 8; k++) {
            sbuf_putc(bytes, (char)((lo >> (8 * k)) & 0xFF));
        }
        for (int k = 0; k < width - 8; k++) {
            sbuf_putc(bytes, (char)((hi >> (8 * k)) & 0xFF));
        }
        return true;
    }
    /* ADR-0278 D1：tatum 方言的 dt/do 浮点常量表达式。binary64 值可以精确
     * 加宽成 x87 80 位与 IEEE binary128（两者指数范围都远大于 binary64），
     * 所以加宽不需要再舍入；裸字面量仍走上面的精确十进制路径。 */
    if (asm_tatum_dialect(a) && (width == 10 || width == 16) && lang_float_expr_has_float(e)) {
        double d = 0;
        uint64_t lo = 0, hi = 0;
        if (!eval_float_expr_value(a, e, &d)) {
            return false;
        }
        if (width == 10) {
            lang_float_to_f80(d, &lo, &hi);
        } else {
            lang_float_to_f128(d, &lo, &hi);
        }
        SBuf *bytes = &a->secs[a->cur].bytes;
        for (int k = 0; k < 8; k++) {
            sbuf_putc(bytes, (char)((lo >> (8 * k)) & 0xFF));
        }
        for (int k = 0; k < width - 8; k++) {
            sbuf_putc(bytes, (char)((hi >> (8 * k)) & 0xFF));
        }
        return true;
    }
    int64_t v;
    if (!asm_eval(a, e, &v, REF_ACC_ADDR)) {
        return false;
    }
    diag_error_c_at("AS275", a->file, e->line, e->col, "integer supplied as %d-bit data", bits);
    return false;
}

/* MASM 浮点初值（ADR-0231 B4）：dd/dq 单/双精度、dt/do 80/128 位按
 * 浮点格式写位模式；db/dw/df/dy/dz 无对应浮点格式，返回 0 让调用方
 * 回退整数路径（由 asm_eval 对浮点报 AS011）。返回值 1 已写、0 非浮点
 * 或非浮点宽度、-1 已报诊断失败。 */
int lang_masm_float_value(Asm *a, const LangExpr *e, int width) {
    if (!is_float_literal(e)) {
        return 0;
    }
    if (width != 4 && width != 8 && width != 10 && width != 16) {
        return 0;
    }
    if (width == 4 || width == 8) {
        uint64_t bits = 0;
        if (!eval_float_bits(a, e, width, &bits)) {
            return -1;
        }
        SBuf *bytes = &a->secs[a->cur].bytes;
        for (int k = 0; k < width; k++) {
            sbuf_putc(bytes, (char)((bits >> (8 * k)) & 0xFF));
        }
        return 1;
    }
    /* dt/do：任意精度转换，不经过 strtod/long double。 */
    const LangExpr *lit = e;
    bool neg = false;
    if (lit->kind == LANG_EXPR_UNARY) {
        neg = strcmp(lit->u.unary.op, "-") == 0;
        lit = lit->u.unary.operand;
    }
    uint64_t lo = 0;
    uint64_t hi = 0;
    if (!lang_wide_float_bits(lit->u.text, width, neg, &lo, &hi)) {
        diag_error_c_at("AS254", a->file, lit->line, lit->col,
                        "floating-point constant '%s' cannot be parsed", lit->u.text);
        return -1;
    }
    SBuf *bytes = &a->secs[a->cur].bytes;
    for (int k = 0; k < 8; k++) {
        sbuf_putc(bytes, (char)((lo >> (8 * k)) & 0xFF));
    }
    for (int k = 0; k < width - 8; k++) {
        sbuf_putc(bytes, (char)((hi >> (8 * k)) & 0xFF));
    }
    return 1;
}

/* 向缓冲区追加 n 个相同字节（预留空间与对齐填充共用）。 */
void sbuf_fill(SBuf *b, unsigned char v, uint64_t n) {
    char chunk[256];
    memset(chunk, v, sizeof chunk);
    while (n > 0) {
        size_t k = n > sizeof chunk ? sizeof chunk : (size_t)n;
        sbuf_putn(b, chunk, k);
        n -= k;
    }
}

/* nobits 节不允许产生文件字节（D10；resb/align 填充除外，已特殊处理）。 */
bool check_nobits_write(Asm *a, int line, int col) {
    /* a->cur is -1 until a section is entered, and the standalone `o64` path
     * reaches this check before sec_current() creates the default section —
     * the guard keeps that case from reading a->secs[-1] (BUG-070). */
    if (a->pass == 2 && a->cur >= 0 && a->secs[a->cur].type == LANG_SEC_NOBITS) {
        diag_error_c_at("AS126", a->file, line, col, "cannot emit data in nobits section '%s'",
                        a->secs[a->cur].name);
        return false;
    }
    return true;
}

/* 数据伪指令：引号记号（单双引号等价）按字节串写出，宽度 > 1 时零填充
 * 到元素宽度的整数倍（`dw 'abc'` → 61 62 63 00，与 NASM 一致）；
 * 其余操作数是表达式，其中多字节字符常量按小端打包为整数（ADR-0031 D7）。 */
bool asm_data(Asm *a, const LangIrStmt *s, size_t body, const char *dir, int width) {
    Slice *slices = NULL;
    size_t count = 0;

    /* 空 Dx 声明（ADR-0168 D1）：NASM 3.02 接受、产 0 字节、只发 db-empty
     * warning。等价空语句——不写字节、不抬 max_align、不动 seen_stmt。 */
    if (body >= s->n) {
        return true;
    }
    if (!split_operands(a, s->v, s->n, body, s->line, s->col, &slices, &count)) {
        return false;
    }
    int sec = sec_current(a);
    if (!check_nobits_write(a, s->line, s->col)) {
        free(slices);
        return false;
    }
    /* 元素宽度就是本节的天然对齐（ADR-0031 D6）：`dq` 抬到 8、`dd` 抬到
     * 4……否则 elf64 的 sh_addralign 会停在 1，`dq`/`vmovdqa` 可能落不到
     * 自然边界上。字符串按字节写，不抬（宽度 1）。
     * 宽数据取能整除元素宽度的最大 2 的幂（ADR-0198 D6）：`dt` 的 10
     * 字节不是 2 的幂，ELF 的 sh_addralign 只能写 2。 */
    uint64_t align = (uint64_t)width & (~(uint64_t)width + 1);
    if (align > a->secs[sec].max_align) {
        a->secs[sec].max_align = align;
    }
    bool ok = true;
    for (size_t k = 0; ok && k < count; k++) {
        const LangTok *first = &s->v[slices[k].start];
        size_t start = slices[k].start;
        size_t len = slices[k].len;
        bool wrap = false;
        if (slices[k].len == 1 && first->kind == LANG_TOK_STRING) {
            unsigned char *str = NULL;
            size_t n = 0;
            char quote = 0;
            if (!decode_quoted(a, first, &str, &n, &quote)) {
                ok = false;
                break;
            }
            /* 宽度 > 1：整元素对齐，尾部零填充（NASM 的 `dw 'abc'`
             * 写 4 字节）。空串不产生字节、也不填充。 */
            size_t pad = 0;
            if (n > 0 && width > 1) {
                pad = ((n + (size_t)width - 1) / (size_t)width) * (size_t)width - n;
            }
            if (a->pass == 1) {
                a->secs[sec].size += (uint64_t)(n + pad);
            } else if (n > 0) {
                sbuf_putn(&a->secs[sec].bytes, (const char *)str, n);
                if (pad) {
                    sbuf_fill(&a->secs[sec].bytes, 0, (uint64_t)pad);
                }
            }
            free(str);
            continue;
        }
        /* `trunc(<expr>)`（ADR-0061）：剥一层壳，内部按**原有**表达式解析。
         * 只认「首记号是 trunc + 次记号是 `(`」这一种形状，别的一律原样交给
         * 解析器——`db foo(1)` 因此仍报 AS013，特例不会扩散成通用函数支持。
         * 配对的 `)` 必须是操作数末尾：允许 `trunc(ch) + 1` 就等于允许表达式
         * 级函数，那要动解析器并推翻 AS013 的立场（ADR-0061 D1）。 */
        while (len >= 2 && s->v[start].kind == LANG_TOK_IDENT &&
               strcasecmp(s->v[start].text, "trunc") == 0 && is_punct(&s->v[start + 1], "(")) {
            /* 循环剥离而不是 if：`trunc(trunc(x))` 合法（同宽度截两次，
             * 等价一次），内层若不再剥就会被表达式解析器当函数调用报
             * AS013——那是给 `db foo(1)` 准备的错，不该落到这里。 */
            const LangTok *mark = &s->v[start];
            size_t depth = 0;
            size_t close = 0;
            bool closed = false;
            for (size_t j = start + 1; j < start + len; j++) {
                if (is_punct(&s->v[j], "(")) {
                    depth++;
                } else if (is_punct(&s->v[j], ")") && depth > 0 && --depth == 0) {
                    close = j;
                    closed = true;
                    break;
                }
            }
            if (closed && close != start + len - 1) {
                diag_error_c_at("AS239", a->file, mark->line, mark->col,
                                "'trunc(...)' must span the whole data "
                                "operand; write trunc(expr + n)");
                ok = false;
                break;
            }
            if (closed) {
                size_t ilen = close - (start + 2);
                size_t d2 = 0;
                bool many = (ilen == 0);
                for (size_t j = start + 2; !many && j < close; j++) {
                    if (is_punct(&s->v[j], "(")) {
                        d2++;
                    } else if (is_punct(&s->v[j], ")") && d2 > 0) {
                        d2--;
                    } else if (d2 == 0 && is_punct(&s->v[j], ",")) {
                        many = true; /* 顶层逗号 → 多于一个参数 */
                    }
                }
                if (many) {
                    diag_error_c_at("AS239", a->file, mark->line, mark->col,
                                    "'trunc' requires exactly one operand");
                    ok = false;
                    break;
                }
                if (s->v[start + 2].kind == LANG_TOK_STRING) {
                    diag_error_c_at("AS239", a->file, mark->line, mark->col,
                                    "'trunc' requires a numeric operand");
                    ok = false;
                    break;
                }
                start += 2;
                len = ilen;
                wrap = true;
            }
        }
        if (a->pass == 1) {
            a->secs[sec].size += (uint64_t)width;
            continue;
        }
        const LangTok *merged = NULL;
        size_t m = 0;
        bool merged_owned = false;
        if (!merge_local_refs(a, s->v + start, len, &merged, &m, &merged_owned)) {
            ok = false;
            break;
        }
        LangExpr *expr = NULL;
        bool pe = asm_parse_expr(a, merged, m, &expr);
        if (merged_owned) {
            free((void *)merged);
        }
        if (!pe) {
            ok = false;
            break;
        }
        if (width > 8) {
            ok = emit_wide_data_value(a, expr, width);
        } else {
            ok = emit_data_value(a, expr, width, dir, s->line, s->col, wrap);
        }
        lang_expr_free(expr);
    }
    free(slices);
    return ok;
}

static bool incbin_is_abs(const char *p) {
    if (!p || !p[0]) {
        return false;
    }
    if (p[0] == '/' || p[0] == '\\') {
        return true;
    }
    if (((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z')) && p[1] == ':') {
        return true;
    }
    return false;
}

char *lang_incbin_resolve(const char *src_file, const char *name, const char *const *include_dirs,
                          int n_include_dirs) {
    if (!name || !name[0]) {
        return NULL;
    }
    /* 1. Relative to including source file's directory (ADR-0266). */
    if (!incbin_is_abs(name) && src_file && src_file[0] && strcmp(src_file, "<stdin>") != 0) {
        const char *slash = NULL;
        for (const char *p = src_file; *p; p++) {
            if (*p == '/' || *p == '\\') {
                slash = p;
            }
        }
        if (slash) {
            size_t dlen = (size_t)(slash - src_file);
            size_t nlen = strlen(name);
            char *cand = (char *)xmalloc(dlen + 1 + nlen + 1);
            memcpy(cand, src_file, dlen);
            cand[dlen] = '/';
            memcpy(cand + dlen + 1, name, nlen + 1);
            FILE *f = fopen_utf8(cand, "rb");
            if (f) {
                fclose(f);
                return cand;
            }
            free(cand);
        }
    }
    /* 2. Literal path (CWD or absolute). */
    {
        FILE *f = fopen_utf8(name, "rb");
        if (f) {
            fclose(f);
            return str_dup(name);
        }
    }
    /* 3. -I include search directories. */
    size_t nlen = strlen(name);
    for (int i = 0; i < n_include_dirs; i++) {
        size_t len = strlen(include_dirs[i]) + 1 + nlen + 1;
        char *cand = (char *)xmalloc(len);
        snprintf(cand, len, "%s/%s", include_dirs[i], name);
        FILE *f = fopen_utf8(cand, "rb");
        if (f) {
            fclose(f);
            return cand;
        }
        free(cand);
    }
    return NULL;
}

void lang_ir_collect_incbin_deps(LangIr *ir, const char *src_file, const char *const *include_dirs,
                                 int n_include_dirs, LangPool *pool) {
    if (!ir || !pool) {
        return;
    }
    for (size_t i = 0; i < ir->n; i++) {
        const LangIrStmt *s = &ir->v[i];
        if (s->is_assert || s->n < 2) {
            continue;
        }
        size_t pos = 0;
        /* Skip leading label: */
        if (pos + 1 < s->n && s->v[pos].kind == LANG_TOK_IDENT && s->v[pos + 1].text &&
            strcmp(s->v[pos + 1].text, ":") == 0) {
            pos += 2;
        }
        if (pos >= s->n) {
            continue;
        }
        /* Handle optional `times <expr> incbin "..."`. */
        if (s->v[pos].kind == LANG_TOK_IDENT && strcasecmp(s->v[pos].text, "times") == 0) {
            size_t k = pos + 1;
            while (k < s->n &&
                   !(s->v[k].kind == LANG_TOK_IDENT && strcasecmp(s->v[k].text, "incbin") == 0)) {
                k++;
            }
            pos = k;
        }
        if (pos + 1 >= s->n || s->v[pos].kind != LANG_TOK_IDENT ||
            strcasecmp(s->v[pos].text, "incbin") != 0) {
            continue;
        }
        const LangTok *fn = &s->v[pos + 1];
        if (fn->kind != LANG_TOK_STRING || !fn->text || fn->text[0] == '\0') {
            continue;
        }
        size_t slen = strlen(fn->text);
        if (slen < 2) {
            continue;
        }
        unsigned char *raw = (unsigned char *)xmalloc(slen + 1);
        size_t raw_n = 0;
        if (quote_decode(fn->text, slen, raw, slen + 1, &raw_n, NULL) == QUOTE_OK && raw_n > 0 &&
            !memchr(raw, 0, raw_n)) {
            char *name = (char *)xmalloc(raw_n + 1);
            memcpy(name, raw, raw_n);
            name[raw_n] = '\0';
            const char *base_file = (s->file && s->file[0]) ? s->file : src_file;
            char *resolved = lang_incbin_resolve(base_file, name, include_dirs, n_include_dirs);
            if (resolved) {
                lang_ir_add_dep(ir, lang_pool_intern(pool, resolved, strlen(resolved)));
                free(resolved);
            }
            free(name);
        }
        free(raw);
    }
}

/* `incbin "file"[, skip[, count]]` (ADR-0085 / ADR-0266, native tatum and NASM).
 * Resolves relative to the including source file's directory, then literal path,
 * then -I directories; records resolved paths into deps_ir when tracking deps. */
bool asm_incbin(Asm *a, const LangIrStmt *s, size_t body) {
    if (body >= s->n) {
        diag_error_c_at("AS250", a->file, s->line, s->col, "incbin requires a quoted file name");
        return false;
    }
    Slice *slices = NULL;
    size_t count = 0;
    if (!split_operands(a, s->v, s->n, body, s->line, s->col, &slices, &count)) {
        return false;
    }
    bool ok = true;
    if (count < 1 || count > 3) {
        diag_error_c_at("AS250", a->file, s->line, s->col,
                        "incbin takes a file name and at most two numbers");
        ok = false;
        goto done_slices;
    }
    const LangTok *fn = &s->v[slices[0].start];
    if (slices[0].len != 1 || fn->kind != LANG_TOK_STRING) {
        diag_error_c_at("AS250", a->file, fn->line, fn->col, "incbin expects a quoted file name");
        ok = false;
        goto done_slices;
    }
    unsigned char *raw = NULL;
    size_t raw_n = 0;
    char quote = 0;
    if (!decode_quoted(a, fn, &raw, &raw_n, &quote)) {
        ok = false;
        goto done_slices;
    }
    if (!raw_n || memchr(raw, 0, raw_n)) {
        free(raw);
        diag_error_c_at("AS250", a->file, fn->line, fn->col,
                        "incbin file name must be a non-empty string "
                        "without NUL bytes");
        ok = false;
        goto done_slices;
    }
    char *name = (char *)xmalloc(raw_n + 1);
    memcpy(name, raw, raw_n);
    name[raw_n] = '\0';
    free(raw);

    int64_t skip = 0;
    int64_t want = -1;
    for (size_t k = 1; ok && k < count; k++) {
        LangExpr *e = NULL;
        if (!asm_parse_expr(a, s->v + slices[k].start, slices[k].len, &e)) {
            ok = false;
            break;
        }
        const char *bad = first_unresolved(a, e);
        if (bad) {
            diag_error_c_at("AS251", a->file, e->line, e->col,
                            "incbin skip/count must be computable at layout "
                            "time; '%s' is not defined yet",
                            bad);
            ok = false;
        } else {
            int64_t v = 0;
            if (!asm_eval(a, e, &v, REF_ACC_ADDR)) {
                ok = false;
            } else if (v < 0) {
                diag_error_c_at("AS251", a->file, e->line, e->col,
                                "incbin skip/count cannot be negative (%lld)", (long long)v);
                ok = false;
            } else if (k == 1) {
                skip = v;
            } else {
                want = v;
            }
        }
        lang_expr_free(e);
    }

    FILE *f = NULL;
    if (ok) {
        const char *base_file = (s->file && s->file[0]) ? s->file : a->file;
        char *resolved = lang_incbin_resolve(base_file, name, a->include_dirs, a->n_include_dirs);
        if (resolved) {
            f = fopen_utf8(resolved, "rb");
            if (f && a->deps_ir) {
                lang_ir_add_dep(a->deps_ir, lang_pool_intern(a->pool, resolved, strlen(resolved)));
            }
            free(resolved);
        }
        if (!f) {
            diag_error_c_at("AS252", a->file, fn->line, fn->col, "cannot open incbin file '%s'",
                            name);
            ok = false;
        }
    }
    free(name);

    if (ok) {
        if (fseek(f, 0, SEEK_END) != 0) {
            diag_error_c_at("AS252", a->file, fn->line, fn->col,
                            "cannot determine size of incbin file");
            ok = false;
        } else {
            long whole = ftell(f);
            if (whole < 0) {
                diag_error_c_at("AS252", a->file, fn->line, fn->col,
                                "cannot determine size of incbin file");
                ok = false;
            } else {
                uint64_t len = 0;
                if (skip < (int64_t)whole) {
                    uint64_t avail = (uint64_t)whole - (uint64_t)skip;
                    len = (want >= 0 && (uint64_t)want < avail) ? (uint64_t)want : avail;
                }
                int sec = sec_current(a);
                if (!check_nobits_write(a, fn->line, fn->col)) {
                    ok = false;
                } else {
                    if (a->pass == 1) {
                        a->secs[sec].size += len;
                    } else if (len > 0) {
                        unsigned char *buf = (unsigned char *)xmalloc((size_t)len);
                        if (fseek(f, (long)skip, SEEK_SET) != 0 ||
                            fread(buf, 1, (size_t)len, f) != len) {
                            diag_error_c_at("AS252", a->file, fn->line, fn->col,
                                            "cannot read incbin file");
                            ok = false;
                        } else {
                            sbuf_putn(&a->secs[sec].bytes, (const char *)buf, (size_t)len);
                        }
                        free(buf);
                    }
                }
            }
        }
        fclose(f);
    }

done_slices:
    free(slices);
    return ok;
}

/* resb/resw/resd/resq/rest/reso/resy/resz：预留指定数量的零字节；数量必须
 * 是第一趟可确定的常量表达式（不含符号与 $）。 */
int res_width(const char *head) {
    switch (head[3] | 0x20) {
    case 'b':
        return 1;
    case 'w':
        return 2;
    case 'd':
        return 4;
    case 't':
        return 10;
    case 'o':
        return 16;
    case 'y':
        return 32;
    case 'z':
        return 64;
    default:
        return 8; /* q */
    }
}

bool is_res_directive(const char *head) {
    return strcasecmp(head, "resb") == 0 || strcasecmp(head, "resw") == 0 ||
           strcasecmp(head, "resd") == 0 || strcasecmp(head, "resq") == 0 ||
           strcasecmp(head, "rest") == 0 || strcasecmp(head, "reso") == 0 ||
           strcasecmp(head, "resy") == 0 || strcasecmp(head, "resz") == 0;
}

bool asm_res(Asm *a, const LangIrStmt *s, size_t body, const char *dir, int width) {
    if (body >= s->n) {
        diag_error_c_at("AS128", a->file, s->line, s->col, "%s requires a count", dir);
        return false;
    }
    LangExpr *expr = NULL;
    if (!asm_parse_expr(a, s->v + body, s->n - body, &expr)) {
        return false;
    }
    if (expr_has_symbol(a, expr)) {
        diag_error_c_at("AS129", a->file, s->line, s->col, "%s count must be a constant expression",
                        dir);
        lang_expr_free(expr);
        return false;
    }
    int64_t count;
    bool ok = asm_eval(a, expr, &count, REF_ACC_ADDR);
    lang_expr_free(expr);
    if (!ok) {
        return false;
    }
    if (count < 0) {
        diag_error_c_at("AS130", a->file, s->line, s->col, "negative %s count", dir);
        return false;
    }
    if ((uint64_t)count > UINT64_MAX / (uint64_t)width) {
        diag_error_c_at("AS131", a->file, s->line, s->col, "%s count is too large", dir);
        return false;
    }
    uint64_t total = (uint64_t)count * (uint64_t)width;
    if (a->struc_depth > 0) {
        /* 绝对偏移上下文：只推进计数器，不碰段（NASM 的绝对段语义）。 */
        a->struc[a->struc_depth - 1].off += (int64_t)total;
        return true;
    }
    if (a->abs_depth > 0) {
        /* `[absolute]` 空间：res* 只推进绝对偏移（ADR-0209 D2）。 */
        a->abs_off += (int64_t)total;
        return true;
    }
    int sec = sec_current(a);
    if (a->pass == 1) {
        a->secs[sec].size += total;
    } else if (total > 0 && a->secs[sec].type != LANG_SEC_NOBITS) {
        sbuf_fill(&a->secs[sec].bytes, 0, total);
    }
    return true;
}

/* align/alignb <n>[, <fill>]：按段内偏移对齐到 2 的幂。
 * NASM 的 `align` 默认填 0x90（standard.mac 默认参数是 nop），`alignb`
 * 默认填 0（走 resb）；第二参数都按同一套指令/数值形态解释。 */
static bool asm_align_ex(Asm *a, const LangIrStmt *s, size_t body, bool zero_fill) {
    if (body >= s->n) {
        diag_error_c_at("AS132", a->file, s->line, s->col, "align requires an alignment");
        return false;
    }
    Slice *slices = NULL;
    size_t count = 0;
    if (!split_operands(a, s->v, s->n, body, s->line, s->col, &slices, &count)) {
        return false;
    }
    if (count > 2) {
        diag_error_c_at("AS133", a->file, s->line, s->col, "align takes at most two operands");
        free(slices);
        return false;
    }
    LangExpr *nexpr = NULL;
    LangExpr *fexpr = NULL;
    bool ok = false;

    if (!asm_parse_expr(a, s->v + slices[0].start, slices[0].len, &nexpr)) {
        goto done;
    }
    if (expr_has_symbol(a, nexpr)) {
        diag_error_c_at("AS134", a->file, s->line, s->col,
                        "align argument must be a constant power of two");
        goto done;
    }
    int64_t n;
    if (!asm_eval(a, nexpr, &n, REF_ACC_ADDR)) {
        goto done;
    }
    if (n <= 0 || (n & (n - 1)) != 0) {
        diag_error_c_at("AS135", a->file, s->line, s->col,
                        "align argument must be a positive power of two");
        goto done;
    }

    /* NASM 的 `align` 默认第二参数是 nop（填 0x90），`alignb` 走 resb（填 0）。 */
    int64_t fill = zero_fill ? 0 : (a->nasm ? 0x90 : 0);
    if (count == 2) {
        size_t fstart = slices[1].start;
        size_t flen = slices[1].len;
        bool taken = false;
        /* NASM 写法 `align 16, db 0` / `align 16, nop`：第二参数是**指令**，
         * 不是数值。只认这两种（其余指令形式的填充不做）。 */
        if (a->nasm && flen > 0 && s->v[fstart].kind == LANG_TOK_IDENT) {
            const char *w = s->v[fstart].text;
            if (strcasecmp(w, "nop") == 0) {
                fill = 0x90;
                taken = true;
            } else if (strcasecmp(w, "db") == 0) {
                fstart++;
                flen--;
            }
        }
        if (!taken) {
            if (!asm_parse_expr(a, s->v + fstart, flen, &fexpr)) {
                goto done;
            }
            if (!eval_maybe_symbol(a, fexpr, &fill, REF_ACC_ADDR)) {
                goto done;
            }
            if (a->pass == 2 && !value_fits(fill, 8, false)) {
                diag_error_c_at("AS136", a->file, s->line, s->col,
                                "align fill value %" PRId64 " out of range for byte", fill);
                goto done;
            }
        }
    }

    /* alignb 在 struc 里展开成 resb（ADR-0080 D7）：只推进绝对偏移，
     * 不碰当前节、`max_align` 与填充字节。 */
    if (a->struc_depth > 0) {
        if (!zero_fill) {
            diag_error_c_at("AS247", a->file, s->line, s->col,
                            "align inside a struc would emit bytes");
            goto done;
        }
        int64_t cur = a->struc[a->struc_depth - 1].off;
        uint64_t mod = (uint64_t)(((cur % n) + n) % n);
        a->struc[a->struc_depth - 1].off += (int64_t)(((uint64_t)n - mod) % (uint64_t)n);
        ok = true;
        goto done;
    }

    /* 绝对空间（ADR-0209 D2）：alignb 按 resb 只推进偏移；align 需要
     * 填充时属于「发射字节」，与 NASM 同判为 AS279。 */
    if (a->abs_depth > 0) {
        int64_t cur = a->abs_off;
        uint64_t mod = (uint64_t)(((cur % n) + n) % n);
        uint64_t pad = ((uint64_t)n - mod) % (uint64_t)n;
        if (pad > 0 && !zero_fill) {
            diag_error_c_at("AS279", a->file, s->line, s->col,
                            "'align' cannot emit bytes in absolute space");
            goto done;
        }
        a->abs_off += (int64_t)pad;
        ok = true;
        goto done;
    }

    int sec = sec_current(a);
    if ((uint64_t)n > a->secs[sec].max_align) {
        a->secs[sec].max_align = (uint64_t)n;
    }
    uint64_t off = (a->pass == 1) ? a->secs[sec].size : a->secs[sec].bytes.len;
    uint64_t align = (uint64_t)n;
    uint64_t pad = (align - off % align) % align;
    if (a->pass == 1) {
        a->secs[sec].size += pad;
    } else if (pad > 0 && a->secs[sec].type != LANG_SEC_NOBITS) {
        sbuf_fill(&a->secs[sec].bytes, (unsigned char)fill, pad);
    }
    ok = true;

done:
    lang_expr_free(nexpr);
    lang_expr_free(fexpr);
    free(slices);
    return ok;
}

bool asm_align(Asm *a, const LangIrStmt *s, size_t body) { return asm_align_ex(a, s, body, false); }

bool asm_alignb(Asm *a, const LangIrStmt *s, size_t body) { return asm_align_ex(a, s, body, true); }

/* sectalign <n>：只抬当前节的声明对齐，不生成字节。
 * `on`/`off` 是 NASM 标准宏吃掉的开关（控制 align 是否顺带 sectalign）；
 * tatum 的 align 不顺带，所以这里接受但不改变行为（ADR-0080 D7）。 */
bool asm_sectalign(Asm *a, const LangIrStmt *s, size_t body) {
    if (body >= s->n) {
        diag_error_c_at("AS248", a->file, s->line, s->col, "sectalign requires an alignment");
        return false;
    }
    const LangTok *first = &s->v[body];
    if (first->kind == LANG_TOK_IDENT &&
        (strcasecmp(first->text, "on") == 0 || strcasecmp(first->text, "off") == 0)) {
        a->seen_stmt = true;
        return true;
    }

    LangExpr *e = NULL;
    bool ok = false;
    if (!asm_parse_expr(a, s->v + body, s->n - body, &e)) {
        goto done;
    }
    if (expr_has_symbol(a, e)) {
        diag_error_c_at("AS248", a->file, s->line, s->col,
                        "segment alignment must be a constant power of two");
        goto done;
    }
    int64_t n;
    if (!asm_eval(a, e, &n, REF_ACC_ADDR)) {
        goto done;
    }
    if (n <= 0 || (n & (n - 1)) != 0) {
        diag_error_c_at("AS248", a->file, s->line, s->col,
                        "segment alignment '%" PRId64 "' is not power of two", n);
        goto done;
    }
    int sec = sec_current(a);
    if ((uint64_t)n > a->secs[sec].attr_align) {
        a->secs[sec].attr_align = (uint64_t)n;
    }
    a->secs[sec].attrs_declared = true;
    ok = true;

done:
    lang_expr_free(e);
    return ok;
}

/* ---------------- float / double ---------------- */

/* 把浮点字面量原文转换为 IEEE 位模式；接受可带一元 + 或 - 的字面量。
 * 其他表达式按整数位模式求值（与 NASM 的整数位模式写法一致），此时
 * 浮点字面量出现在表达式中会由 asm_eval 报错。 */
/* NASM 3.02 的 fp_formats[FLOAT_8/FLOAT_16]（ADR-0087 D2）：
 * 8 位 = exp4/mant3/bias7，16 位 = exp5/mant10/bias15，均为隐含 1。
 * 按 4/11 位有效位做一次 round-half-even 舍入（ADR-0088 D1，取代
 * ADR-0087 D3 的 ties-down），再处理规格化/非规格化/溢出。上界中点
 * clamp 到 maxfinite（ADR-0088 D2）。 */
static bool nasm_small_float_bits(Asm *a, const LangExpr *lit, double d, int width, uint64_t *out) {
    const int mbits = width == 1 ? 3 : 10;
    const int ebits = width == 1 ? 4 : 5;
    const int bias = (1 << (ebits - 1)) - 1;
    const int maxfield = (1 << ebits) - 1;
    const int prec = width == 1 ? 4 : 11;
    const uint64_t sign = signbit(d) ? (1ull << (mbits + ebits)) : 0;
    const double absd = fabs(d);

    if (!isfinite(d)) {
        diag_error_c_at("AS254", a->file, lit->line, lit->col,
                        "floating-point literal '%s' cannot be parsed", lit->u.text);
        return false;
    }
    if (absd == 0) {
        *out = sign;
        return true;
    }
    int e = 0;
    double frac = frexp(absd, &e); /* absd = frac * 2^e, frac in [0.5,1) */
    e -= 1;                        /* absd = m2 * 2^e, m2 in [1,2) */
    double scaled = ldexp(frac * 2.0, prec - 1);
    uint64_t lo = (uint64_t)floor(scaled);
    double rem = scaled - (double)lo;
    /* ADR-0088 D1：round-half-even（ties-to-even），取代 ties 向下。 */
    bool up = rem > 0.5 || (rem == 0.5 && (lo & 1));
    /* ADR-0088 D2：上界中点（如 dw 65520.0，maxfinite 与 Inf 的正中）
     * NASM 不进位、clamp 到 maxfinite；只有值严格超过 Inf 阈值才写 Inf。 */
    if (up && rem == 0.5 && e + bias + 1 >= maxfield && absd < ldexp(1.0, bias + 1)) {
        up = false;
    }
    if (up) {
        lo++;
    }
    if (lo == (1ull << prec)) {
        lo >>= 1;
        e++;
    }
    int ef = e + bias;
    if (ef > maxfield) {
        *out = sign | ((uint64_t)maxfield << mbits); /* Inf 位模式 */
        return true;
    }
    if (ef <= 0) {
        double sub = ldexp(absd, bias + mbits - 1);
        uint64_t v = (uint64_t)floor(sub);
        double rem2 = sub - (double)v;
        if (rem2 > 0.5 || (rem2 == 0.5 && (v & 1))) { /* ties-to-even */
            v++;
        }
        *out = sign | (v > (1ull << mbits) ? (1ull << mbits) : v);
        return true;
    }
    uint64_t mant = lo >> (prec - 1 - mbits);
    *out = sign | ((uint64_t)ef << mbits) | (mant & ((1ull << mbits) - 1));
    return true;
}

static bool eval_float_bits(Asm *a, const LangExpr *e, int width, uint64_t *out) {
    if (lang_fmt_is_obj(a->format) && expr_has_symbol(a, e)) {
        diag_error_c_at("AS137", a->file, e->line, e->col,
                        "symbol reference is not allowed in float/double "
                        "initializers");
        return false;
    }
    const LangExpr *lit = e;
    bool neg = false;

    if (lit->kind == LANG_EXPR_UNARY &&
        (strcmp(lit->u.unary.op, "+") == 0 || strcmp(lit->u.unary.op, "-") == 0)) {
        neg = strcmp(lit->u.unary.op, "-") == 0;
        lit = lit->u.unary.operand;
    }

    if (lit->kind == LANG_EXPR_FLOAT) {
        char *end = NULL;
        errno = 0;
        if (width == 1 || width == 2) {
            double d = strtod(lit->u.text, &end);
            if (end == lit->u.text || *end != '\0' || errno == ERANGE) {
                diag_error_c_at("AS254", a->file, lit->line, lit->col,
                                "floating-point constant '%s' cannot be "
                                "parsed",
                                lit->u.text);
                return false;
            }
            if (neg) {
                d = -d;
            }
            return nasm_small_float_bits(a, lit, d, width, out);
        } else if (width == 4) {
            float f = strtof(lit->u.text, &end);
            if (end == lit->u.text || *end != '\0' || errno == ERANGE ||
                !(f <= FLT_MAX && f >= -FLT_MAX)) {
                diag_error_c_at("AS138", a->file, lit->line, lit->col,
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
                diag_error_c_at("AS139", a->file, lit->line, lit->col,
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
    if (!asm_eval(a, e, &v, REF_ACC_ADDR)) {
        return false;
    }
    *out = width == 4 ? (uint32_t)v : (uint64_t)v;
    return true;
}

static bool eval_float_operand(Asm *a, const LangTok *v, size_t n, int width, uint64_t *out) {
    const LangTok *merged = NULL;
    size_t m = 0;
    bool merged_owned = false;

    if (!merge_local_refs(a, v, n, &merged, &m, &merged_owned)) {
        return false;
    }
    LangExpr *expr = NULL;
    bool ok = asm_parse_expr(a, merged, m, &expr);
    if (merged_owned) {
        free((void *)merged);
    }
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

bool asm_float_data(Asm *a, const LangIrStmt *s, size_t body, int width, const char *dir) {
    Slice *slices = NULL;
    size_t count = 0;

    if (body >= s->n) {
        diag_error_c_at("AS127", a->file, s->line, s->col, "%s requires at least one operand", dir);
        return false;
    }
    if (!split_operands(a, s->v, s->n, body, s->line, s->col, &slices, &count)) {
        return false;
    }
    int sec = sec_current(a);
    if (!check_nobits_write(a, s->line, s->col)) {
        free(slices);
        return false;
    }
    /* 与 db/dw/dd/dq 同一条规则（ADR-0031 D6）：float/double 抬到 4/8。 */
    if ((uint64_t)width > a->secs[sec].max_align) {
        a->secs[sec].max_align = (uint64_t)width;
    }
    if (a->pass == 1) {
        a->secs[sec].size += (uint64_t)(count * (size_t)width);
    } else {
        for (size_t k = 0; k < count; k++) {
            uint64_t bits;
            if (!eval_float_operand(a, s->v + slices[k].start, slices[k].len, width, &bits)) {
                free(slices);
                return false;
            }
            emit_raw(a, bits, width);
        }
    }
    free(slices);
    return true;
}
