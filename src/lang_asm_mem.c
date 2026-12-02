#include "lang_asm_internal.h"

/* lang_asm_mem.c: 内存操作数与地址表达式解析（TC-269 从 lang_asm_parse.c 拆出）。 */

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
        const RegDef *r = v[i].kind == LANG_TOK_IDENT
                              ? reg_lookup(v[i].text)
                              : NULL;
        /* 段寄存器也要识别为寄存器：否则 `[es]` 会被当成符号表达式，
         * 报「undefined symbol」而不是「地址寄存器非法」。 */
        if (reg_is_gpr(r) || (r && r->sreg)) {
            return true;
        }
    }
    return false;
}


/* 去掉包住整段的最外层括号：`(eax)`、`((edx))` 与 `eax`、`edx` 同义。
 * NASM 里括号只是分组，地址项里的括号会被求值器直接消掉（ADR-0074 D3）。
 * 只剥「配对且吃掉整个区间」的层，`(a + b) * 2` 这种不动。 */
static void strip_outer_parens(const LangTok **pv, size_t *pn) {
    const LangTok *v = *pv;
    size_t         n = *pn;

    while (n >= 3 && is_punct(&v[0], "(")) {
        size_t close = n;
        int    d = 0;
        for (size_t k = 0; k < n; k++) {
            if (is_punct(&v[k], "(")) {
                d++;
            } else if (is_punct(&v[k], ")")) {
                d--;
                if (d == 0) {
                    close = k;
                    break;
                }
            }
        }
        if (close != n - 1) {
            break;
        }
        v++;
        n -= 2;
    }
    *pv = v;
    *pn = n;
}


/* 变址候选：GPR 或向量寄存器。VSIB（gather/scatter）的变址是向量
 * 寄存器；基址仍只允许 GPR。 */
static bool slice_index_reg(const LangTok *v, size_t n, const RegDef **out) {
    strip_outer_parens(&v, &n);
    if (n == 1 && v[0].kind == LANG_TOK_IDENT) {
        const RegDef *r = reg_lookup(v[0].text);
        if (r && (reg_is_gpr(r) || r->sreg || r->width == 16 ||
                  r->width == 32 || r->width == 64)) {
            if (out) {
                *out = r;
            }
            return true;
        }
    }
    return false;
}


/* NASM 允许把地址寄存器括起来写：`[(eax) + 8]` 与 `[eax + 8]` 同义
 * （NASM 的表达式解析里括号只是分组，寄存器项照样落到 RExpression）。
 * 只认「( 单个 GPR )」这一种，别的一律留给常量表达式路径。ADR-0074 D3 */
static bool nasm_paren_reg(const LangTok *v, size_t n, const RegDef **out) {
    if (n == 3 && is_punct(&v[0], "(") && is_punct(&v[2], ")") &&
        v[1].kind == LANG_TOK_IDENT) {
        const RegDef *r = reg_lookup(v[1].text);
        if (r && (reg_is_gpr(r) || r->width == 16 || r->width == 32 ||
                  r->width == 64)) {
            if (out) {
                *out = r;
            }
            return true;
        }
    }
    return false;
}

static bool eval_scale(Asm *a, const LangTok *v, size_t n, int *scale) {
    LangExpr *e = NULL;
    if (!asm_parse_expr(a, v, n, &e)) {
        return false;
    }
    if (expr_has_symbol(a, e)) {
        diag_error_c_at("AS026", a->file, v[0].line, v[0].col,
                        "address scale must be a constant");
        lang_expr_free(e);
        return false;
    }
    int64_t val;
    bool    ok = asm_eval(a, e, &val, REF_ACC_ADDR);
    lang_expr_free(e);
    if (!ok) {
        return false;
    }
    /* 1/2/4/8 是 SIB 的直接比例；3/5/9 靠 `[reg + reg*(s-1)]` 改写表达
     * （ADR-0032 D2，只有在没有基址时才成立），6/7 无法表达。 */
    if (val != 1 && val != 2 && val != 3 && val != 4 && val != 5 &&
        val != 8 && val != 9) {
        diag_error_c_at("AS027", a->file, v[0].line, v[0].col,
                        "address scale must be 1, 2, 3, 4, 5, 8 or 9");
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

static void fb_push_punct(FlatBuf *b, const char *text, int line, int col) {
    if (b->n >= b->cap) {
        b->ovf = true;
        return;
    }
    LangTok t = {LANG_TOK_PUNCT, text, line, col};
    b->v[b->n++] = t;
}

static void fb_push_number(FlatBuf *b, int64_t val, int line, int col) {
    if (b->n >= b->cap) {
        b->ovf = true;
        return;
    }
    char buf[32];
    int  k = snprintf(buf, sizeof buf, "%" PRId64, val);
    LangTok t = {LANG_TOK_NUMBER,
                 lang_pool_intern(b->pool, buf, (size_t)k), line, col};
    b->v[b->n++] = t;
}


/* 一段记号在顶层（相对深度 0）是否含 + 或 -。 */
static bool flat_has_top_add(const LangTok *v, size_t n) {
    int d = 0;
    for (size_t k = 0; k < n; k++) {
        if (is_punct(&v[k], "(") || is_punct(&v[k], "[")) {
            d++;
        } else if (is_punct(&v[k], ")") || is_punct(&v[k], "]")) {
            if (d > 0) {
                d--;
            }
        } else if (d == 0 &&
                   (is_punct(&v[k], "+") || is_punct(&v[k], "-")) && k > 0) {
            return true;
        }
    }
    return false;
}


/* 按顶层 + / - 切项（与 parse_mem 的项切片同口径，只是不含 `*`）。 */
static size_t flat_split_add(const LangTok *v, size_t n, FlatTerm *out,
                             size_t cap) {
    size_t nt = 0, ts = 0;
    int    sign = 1, d = 0;

    for (size_t k = 0; k < n; k++) {
        if (is_punct(&v[k], "(") || is_punct(&v[k], "[")) {
            d++;
        } else if (is_punct(&v[k], ")") || is_punct(&v[k], "]")) {
            if (d > 0) {
                d--;
            }
        } else if (d == 0 && k > ts &&
                   (is_punct(&v[k], "+") || is_punct(&v[k], "-"))) {
            if (nt < cap) {
                out[nt].start = ts;
                out[nt].len = k - ts;
                out[nt].sign = sign;
                nt++;
            }
            sign = is_punct(&v[k], "-") ? -1 : 1;
            ts = k + 1;
        }
    }
    if (ts < n && nt < cap) {
        out[nt].start = ts;
        out[nt].len = n - ts;
        out[nt].sign = sign;
        nt++;
    }
    return nt;
}


/* 按顶层 * 切因子（符号不管，乘以常数的分配只关心因子集合）。 */
static size_t flat_split_mul(const LangTok *v, size_t n, FlatTerm *out,
                             size_t cap) {
    size_t nt = 0, ts = 0;
    int    d = 0;

    for (size_t k = 0; k < n; k++) {
        if (is_punct(&v[k], "(") || is_punct(&v[k], "[")) {
            d++;
        } else if (is_punct(&v[k], ")") || is_punct(&v[k], "]")) {
            if (d > 0) {
                d--;
            }
        } else if (d == 0 && is_punct(&v[k], "*")) {
            if (k > ts && nt < cap) {
                out[nt].start = ts;
                out[nt].len = k - ts;
                out[nt].sign = 1;
                nt++;
            }
            ts = k + 1;
        }
    }
    if (ts < n && nt < cap) {
        out[nt].start = ts;
        out[nt].len = n - ts;
        out[nt].sign = 1;
        nt++;
    }
    return nt;
}


/* 纯常量因子：单个整数字面量（括号已剥）。 */
static bool flat_const_value(Asm *a, const LangTok *v, size_t n, int64_t *out) {
    if (n != 1 || v[0].kind != LANG_TOK_NUMBER) {
        return false;
    }
    return asm_parse_int(a, v[0].text, out);
}

static bool nasm_dist_emit(Asm *a, FlatBuf *b, const LangTok *v, size_t n,
                           int64_t mul, int sign, bool scaled, bool *first);


/* 展开一个乘法项。mul 是外层已经分配下来的常数因子，sign 是整项的符号。 */
static bool nasm_dist_term(Asm *a, FlatBuf *b, const LangTok *v, size_t n,
                           int64_t mul, int sign, bool scaled, bool *first) {
    FlatTerm f[16];
    size_t   nf = flat_split_mul(v, n, f, 16);
    if (nf == 0 || nf > 16) {
        return false;
    }

    int64_t        prod = 1;    /* 常量因子之积 */
    const LangTok *reg = NULL;  /* 唯一的寄存器因子 */
    const LangTok *sym = NULL;  /* 唯一的符号因子（乘数为 1 时原样搬走） */
    const LangTok *grp = NULL;  /* 唯一的「括号加减组」因子 */
    size_t         grp_len = 0, ngrp = 0;
    bool           other = false;
    int            line = v[0].line, col = v[0].col;

    for (size_t i = 0; i < nf; i++) {
        const LangTok *fv = v + f[i].start;
        size_t         fn = f[i].len;
        int64_t        cv;
        strip_outer_parens(&fv, &fn);
        if (fn == 0) {
            return false;
        }
        if (flat_has_top_add(fv, fn)) {
            if (++ngrp > 1) {
                return false; /* `(a+1)*(b+1)` 展开成乘积，不是寻址方式 */
            }
            grp = fv;
            grp_len = fn;
            continue;
        }
        if (fn == 1 && fv[0].kind == LANG_TOK_IDENT && reg_lookup(fv[0].text)) {
            if (reg) {
                return false; /* `eax * ebx` 不是合法的比例变址 */
            }
            reg = fv;
            continue;
        }
        if (flat_const_value(a, fv, fn, &cv)) {
            prod *= cv;
            continue;
        }
        if (fn == 1 && fv[0].kind == LANG_TOK_IDENT && !sym) {
            /* 符号名：乘数为 1 时原样搬到展开后的序列里，这样
             * `[esi + sym + (ecx-16)*4]` 能分配开（乘数不为 1 时交回旧路径，
             * `sym*4` 的缩放规则由旧路径判）。 */
            sym = fv;
            continue;
        }
        other = true; /* 其余形状：原样交给旧路径 */
    }
    if (other) {
        return false;
    }
    if (grp) {
        if (reg) {
            return false;
        }
        if (nf < 2) {
            /* 括号组单独成项（`[eax - (128 + 4)]`）：括号只是分组，递归
             * 展开并把外层符号带进去——直接删括号会把 `a - (b + 4)` 变成
             * `a - b + 4`。 */
            return nasm_dist_emit(a, b, grp, grp_len, prod * mul, sign,
                                  scaled, first);
        }
        return nasm_dist_emit(a, b, grp, grp_len, prod * mul, sign, true,
                              first);
    }

    int64_t p = prod * mul;
    if (sym && p != 1) {
        return false; /* `sym*n` 的缩放不在这里分配 */
    }
    if (p < 0) {
        p = -p;
        sign = -sign;
    }
    if (!*first) {
        fb_push_punct(b, sign < 0 ? "-" : "+", line, col);
    } else if (sign < 0) {
        fb_push_punct(b, "-", line, col);
    }
    *first = false;
    if (sym) {
        if (b->n < b->cap) {
            b->v[b->n++] = *sym;
        } else {
            b->ovf = true;
            return false;
        }
        return true;
    }
    if (!reg) {
        fb_push_number(b, p, line, col);
        return true;
    }
    if (b->n < b->cap) {
        b->v[b->n++] = *reg;
    } else {
        b->ovf = true;
        return false;
    }
    /* 显式 `* 1` 也要留下：NASM 的 scalar_mult 对比例 1 同样打 NOTBASE
     * 标记（`[eax*1 + esi]` → base=esi、index=eax），省掉它就跟 NASM
     * 差两字节。scaled 记录「这个因子经过乘法分配」。 */
    if (p != 1 || scaled) {
        fb_push_punct(b, "*", line, col);
        fb_push_number(b, p, line, col);
    }
    return true;
}


/* 把整段地址展开成顶层加减项的平铺序列。 */
static bool nasm_dist_emit(Asm *a, FlatBuf *b, const LangTok *v, size_t n,
                           int64_t mul, int sign, bool scaled, bool *first) {
    FlatTerm t[16];
    strip_outer_parens(&v, &n);
    size_t nt = flat_split_add(v, n, t, 16);
    if (nt == 0 || nt > 16) {
        return false;
    }
    for (size_t i = 0; i < nt; i++) {
        if (!nasm_dist_term(a, b, v + t[i].start, t[i].len, mul,
                            sign * t[i].sign, scaled, first)) {
            return false;
        }
    }
    return true;
}


/* 地址里是否存在「括号内含加减、且括号紧邻 * 」的形状——只有这种形状
 * 需要分配，其余一律不碰，既有可编的写法不受影响。 */
static bool nasm_needs_distribute(const LangTok *v, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (!is_punct(&v[i], "(")) {
            continue;
        }
        int    d = 0;
        size_t close = n;
        bool   inner_add = false;
        for (size_t j = i; j < n; j++) {
            if (is_punct(&v[j], "(")) {
                d++;
            } else if (is_punct(&v[j], ")")) {
                if (--d == 0) {
                    close = j;
                    break;
                }
            } else if (d == 1 &&
                       (is_punct(&v[j], "+") || is_punct(&v[j], "-")) &&
                       j > i + 1) {
                inner_add = true;
            }
        }
        if (close >= n || !inner_add) {
            continue;
        }
        /* 需要分配的三类形状：`(...) * k`、`k * (...)`、以及
         * `- (...)`——减号后面直接删括号会把组内各项的符号弄反
         * （`a - (b + 4)` ≠ `a - b + 4`）。 */
        if ((close + 1 < n && is_punct(&v[close + 1], "*")) ||
            (i > 0 && is_punct(&v[i - 1], "*")) ||
            (i > 0 && is_punct(&v[i - 1], "-"))) {
            return true;
        }
    }
    return false;
}

static bool parse_mem_flat(Asm *a, const LangTok *v, size_t n, Operand *op);


/* 记下段超越（ADR-0084）：方括号外的 `es:[bx]` 与 nasm 方言方括号内的
 * `[es:bx]` 共用这一处校验，保证两种写法的门控完全一致——cpu 能力、
 * 长模式只认 fs/gs、整条指令最多一个。 */
bool apply_seg_override(Asm *a, Operand *op, const RegDef *sr,
                               int line, int col) {
    if (op->seg) {
        diag_error_c_at("AS228", a->file, line, col,
                        "at most one segment override is allowed per "
                        "instruction");
        return false;
    }
    if (!reg_cpu_allows(a, sr, line, col)) {
        return false;
    }
    /* 长模式只认 FS/GS 两个段超越（SDM：CS/DS/ES/SS 的前缀在 64 位模式
     * 被忽略）。放行 FS/GS 是 TLS 与 per-CPU 访问的唯一写法（ADR-0031
     * D5）；其余四个报错而不是照编——编出去的前缀看着有用、实际无效，
     * 比直接拒绝更危险。 */
    if (a->bits == 64 && sr->code != 4 && sr->code != 5) {
        diag_error_c_at("AS056", a->file, line, col,
                        "segment override '%s:' has no effect in 64-bit "
                        "mode (only fs: and gs: are recognized)",
                        sr->name);
        return false;
    }
    op->seg = sr;
    return true;
}


/* 地址项解析入口：nasm 方言下先试着把「括号加减组 × 常数」分配开。
 * 展开失败就按原记号走旧路径（该报什么错就还报什么错）。 */
bool parse_mem(Asm *a, const LangTok *v, size_t n, Operand *op) {
    /* ASM86：方括号就是内存操作数本身，判据已经由调用点给出；这里把
     * `[`/`]` 当分组剥掉，后续的项分割才能看见 `+` 与寄存器
     * （`SYMBOL[SI]`、`CS:[DI]+1`，ADR-0162 D2）。 */
    if (a->asm86) {
        LangTok *blk = (LangTok *)xmalloc((n ? n : 1) * sizeof *blk);
        size_t   m = 0;
        for (size_t i = 0; i < n; i++) {
            if (is_punct(&v[i], "[") || is_punct(&v[i], "]")) {
                continue;
            }
            blk[m++] = v[i];
        }
        bool ok = parse_mem_flat(a, blk, m, op);
        free(blk);
        return ok;
    }
    if (!a->nasm || n == 0) {
        return parse_mem_flat(a, v, n, op);
    }
    /* NASM 也接受把段超越写在方括号内（`[es:di]`，ADR-0084）。只认首位
     * 的段寄存器 + 冒号；`[bx+es:di]` 这类错位写法仍落到 parse_mem_flat
     * 的 AS029 拒收。剥掉前缀后递归，后续的 dword 强制与括号分配照旧。 */
    if (n >= 2 && v[0].kind == LANG_TOK_IDENT && is_punct(&v[1], ":")) {
        const RegDef *sr = reg_lookup(v[0].text);
        if (sr && sr->sreg) {
            if (!apply_seg_override(a, op, sr, v[0].line, v[0].col)) {
                return false;
            }
            return parse_mem(a, v + 2, n - 2, op);
        }
    }
    /* 括号内的地址尺寸强制：`lea rdi, [dword rdi - 2]` 在 NASM 里强制
     * disp32（哪怕 -2 装得进 disp8）。只认 `dword`——`qword` 是 64 位
     * 绝对地址（moffs），语料不用，仍按未知标识符报错（ADR-0074 D8）。 */
    if (v[0].kind == LANG_TOK_IDENT && strcasecmp(v[0].text, "dword") == 0 &&
        n > 1) {
        op->addr_force32 = true;
        v++;
        n--;
    }
    if (!nasm_needs_distribute(v, n)) {
        /* 括号只是分组（NASM 的 eval.c 直接消掉）：没有「括号组 × 常数」
         * 的形状时，去掉全部括号不改变语义。不去的话 `(ecx - 16)` 会被
         * 项解析器当成「不支持的寄存器表达式」（AS036）。 */
        bool paren = false;
        for (size_t i = 0; i < n; i++) {
            if (is_punct(&v[i], "(") || is_punct(&v[i], ")")) {
                paren = true;
                break;
            }
        }
        if (!paren) {
            return parse_mem_flat(a, v, n, op);
        }
        LangTok *blk = (LangTok *)xmalloc(n * sizeof *blk);
        size_t   m = 0;
        for (size_t i = 0; i < n; i++) {
            if (!is_punct(&v[i], "(") && !is_punct(&v[i], ")")) {
                blk[m++] = v[i];
            }
        }
        bool ok = parse_mem_flat(a, blk, m, op);
        free(blk);
        return ok;
    }
    size_t    cap = 2 * n + 8;
    LangTok  *blk = (LangTok *)xmalloc(cap * sizeof *blk);
    FlatBuf   b = {blk, 0, cap, a->pool, false};
    bool      first = true;
    if (!nasm_dist_emit(a, &b, v, n, 1, 1, false, &first) || b.n == 0 ||
        b.ovf) {
        /* 展开不了：原记号原样走旧路径（该报什么错还报什么错）。 */
        free(blk);
        return parse_mem_flat(a, v, n, op);
    }
    bool ok = parse_mem_flat(a, blk, b.n, op);
    free(blk);
    return ok;
}

static bool parse_mem_flat(Asm *a, const LangTok *v, size_t n, Operand *op) {
    if (n == 0) {
        diag_error_c_at("AS028", a->file, op->line, op->col,
                        "empty memory operand");
        return false;
    }
    /* 段超越只接受方括号外的写法（`es:[bx]`）。写成 Intel/MASM 风格的
     * `[es:bx]` 时给一条明确诊断，而不是落到「地址表达式里不能有寄存器」
     * ——后者会让使用者以为是寻址方式写错了。 */
    for (size_t k = 0; k + 1 < n; k++) {
        if (v[k].kind == LANG_TOK_IDENT && is_punct(&v[k + 1], ":")) {
            const RegDef *sr = reg_lookup(v[k].text);
            if (sr && sr->sreg) {
                diag_error_c_at("AS029", a->file, v[k].line, v[k].col,
                                "segment override must be written outside the "
                                "brackets ('%s:[...]')",
                                v[k].text);
                return false;
            }
        }
    }
    op->kind = OP_MEM;
    op->scale = 1;

    /* NASM 的 NOTBASE hint（`asm/eval.c:scalar_mult`）：被乘过比例的寄存器
     * 不能当基址，哪怕比例是 1——`[eax*1 + esi]` 编成 base=esi、index=eax。
     * 见项循环末尾的互换。 */
    const RegDef *scaled_base = NULL;

    if (v[0].kind == LANG_TOK_IDENT && strcasecmp(v[0].text, "rel") == 0) {
        if (a->bits != 64) {
            diag_error_c_at("AS030", a->file, v[0].line, v[0].col,
                            "'rel' is only available in 64-bit mode");
            return false;
        }
        if (n == 1) {
            diag_error_c_at("AS031", a->file, v[0].line, v[0].col,
                            "'rel' requires an address expression");
            return false;
        }
        for (size_t k = 1; k < n; k++) {
            if (v[k].kind == LANG_TOK_IDENT && reg_lookup(v[k].text)) {
                diag_error_c_at("AS032", a->file, v[k].line, v[k].col,
                                "registers are not allowed with 'rel'");
                return false;
            }
        }
        LangExpr *e = NULL;
        if (!asm_parse_expr(a, v + 1, n - 1, &e)) {
            return false;
        }
        op->rip_rel = true;
        op->disp = e;
        op->disp_has_symbol = expr_has_symbol(a, e);
        return true;
    }

    if (v[0].kind == LANG_TOK_IDENT && strcasecmp(v[0].text, "abs") == 0) {
        if (n == 1) {
            diag_error_c_at("AS033", a->file, v[0].line, v[0].col,
                            "'abs' requires an address expression");
            return false;
        }
        for (size_t k = 1; k < n; k++) {
            if (v[k].kind == LANG_TOK_IDENT && reg_lookup(v[k].text)) {
                diag_error_c_at("AS034", a->file, v[k].line, v[k].col,
                                "registers are not allowed with 'abs'");
                return false;
            }
        }
        LangExpr *e = NULL;
        if (!asm_parse_expr(a, v + 1, n - 1, &e)) {
            return false;
        }
        op->rip_rel = false; /* 显式绝对 */
        op->disp = e;
        op->disp_has_symbol = expr_has_symbol(a, e);
        return true;
    }

    /* NASM 里括号只是分组，`[(eax) + 8]`、`[((esi) + (1) * 8 * (2))]` 与
     * 去掉括号的写法完全等价（NASM 的表达式求值直接消掉括号）。这里把
     * 「包住整段」的最外层括号剥掉，让下面的项分割能看见 + / - 与寄存器；
     * 只剥配对的整层，`[(a+b)*2]` 这类不动。ADR-0074 D3 */
    if (a->nasm) {
        strip_outer_parens(&v, &n);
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
                diag_error_c_at("AS035", a->file, v[0].line, v[0].col,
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
    int      nconst = 0; /* 纯常量项个数（判 NASM 的 EAH_SUMMED，见收尾处） */

    for (size_t t = 0; t < nt; t++) {
        const LangTok *tv = v + terms[t].start;
        size_t         tn = terms[t].len;

        /* 项内的冗余括号先剥掉：`((edx))` → `edx`、`(rcx) * 4` 的左侧
         * 取到的是 `(rcx)`。只在本方言内剥，默认方言维持原判。 */
        if (a->nasm) {
            strip_outer_parens(&tv, &tn);
        }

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

        if (a->nasm && nasm_paren_reg(tv, tn, &r)) {
            /* [(eax)]：括号里的寄存器，等价 [eax]。 */
            is_reg = true;
        } else if (star != SIZE_MAX && !multi_star) {
            const RegDef *rl = NULL, *rr = NULL;
            if (slice_index_reg(tv, star, &rl) && tn - star - 1 > 0) {
                if (!eval_scale(a, tv + star + 1, tn - star - 1, &scale)) {
                    free(dt);
                    free(terms);
                    return false;
                }
                r = rl;
                is_reg = true;
                has_scale = true;
            } else if (slice_index_reg(tv + star + 1, tn - star - 1, &rr) &&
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
                diag_error_c_at("AS036", a->file, tv[0].line, tv[0].col,
                                "unsupported register expression in memory "
                                "operand");
                free(dt);
                free(terms);
                return false;
            }
        } else if (slice_index_reg(tv, tn, &r)) {
            is_reg = true;
        } else if (slice_has_reg(tv, tn)) {
            diag_error_c_at("AS036", a->file, tv[0].line, tv[0].col,
                            "unsupported register expression in memory operand");
            free(dt);
            free(terms);
            return false;
        }

        if (is_reg) {
            if (terms[t].sign < 0) {
                diag_error_c_at("AS037", a->file, tv[0].line, tv[0].col,
                                "address register cannot be negated");
                free(dt);
                free(terms);
                return false;
            }
            /* VSIB：向量寄存器只能作变址（含无基址形式 [xmm2]），不能作
             * 基址；也不受"地址寄存器必须 64 位"与"rsp/r12 不能作变址"
             * 两条约束限制——那两条是 GPR 的 SIB 约束（NASM 同此行为，
             * `[rax+xmm4]` 合法）。 */
            if (r->width == 16 || r->width == 32 || r->width == 64) {
                if (op->index) {
                    diag_error_c_at("AS038", a->file, tv[0].line, tv[0].col,
                                    "too many registers in memory operand");
                    free(dt);
                    free(terms);
                    return false;
                }
                op->index = r;
                op->vsib = true;
                if (has_scale) {
                    op->scale = scale;
                }
                continue;
            }
            /* 段寄存器不是地址寄存器：本仓没有 [es:...] 之外的形式。 */
            if (r->sreg) {
                diag_error_c_at("AS039", a->file, tv[0].line, tv[0].col,
                                "segment registers cannot be used as address "
                                "registers");
                free(dt);
                free(terms);
                return false;
            }
            /* 地址尺寸由操作数决定（ADR-0023 D1）。16 位与 32 位模式都能
             * 用 16 位或 32 位地址寄存器（跨尺寸由 0x67 表达），64 位模式
             * 只能用 32 或 64 位（长模式没有 16 位寻址）。16 位寻址只有
             * bx/bp/si/di 四者，组合受 ModRM 的 8 种 rm 编码约束
             * （SDM 表 2-2），没有比例变址；32 位寻址是任意 GPR 加 SIB。 */
            if (a->bits == 64) {
                if (r->width == 2) {
                    diag_error_c_at("AS040", a->file, tv[0].line, tv[0].col,
                                    "16-bit addressing is not available in "
                                    "64-bit mode");
                    free(dt);
                    free(terms);
                    return false;
                }
                if (r->width != 4 && r->width != 8) {
                    diag_error_c_at("AS041", a->file, tv[0].line, tv[0].col,
                                    "address register must be a 32- or 64-bit "
                                    "general register");
                    free(dt);
                    free(terms);
                    return false;
                }
            } else {
                if (r->width == 8) {
                    diag_error_c_at("AS042", a->file, tv[0].line, tv[0].col,
                                    "64-bit address register is not available "
                                    "in %d-bit mode",
                                    a->bits);
                    free(dt);
                    free(terms);
                    return false;
                }
                if (r->width == 2) {
                    int c3 = r->code & 7;
                    if (c3 != 3 && c3 != 5 && c3 != 6 && c3 != 7) {
                        diag_error_c_at("AS043", a->file, tv[0].line, tv[0].col,
                                        "address register must be bx, bp, si "
                                        "or di in 16-bit mode");
                        free(dt);
                        free(terms);
                        return false;
                    }
                    if (has_scale && scale != 1) {
                        diag_error_c_at("AS044", a->file, tv[0].line, tv[0].col,
                                        "scaled index is not available in 16-bit "
                                        "addressing");
                        free(dt);
                        free(terms);
                        return false;
                    }
                    has_scale = false;
                } else if (r->width == 4) {
                    if (a->bits == 16 && r->code >= 8) {
                        /* 16 位模式没有 REX，r8d..r15d 编不出来。 */
                        diag_error_c_at("AS045", a->file, tv[0].line, tv[0].col,
                                        "register '%s' is not available in "
                                        "16-bit mode",
                                        r->name);
                        free(dt);
                        free(terms);
                        return false;
                    }
                } else {
                    diag_error_c_at("AS046", a->file, tv[0].line, tv[0].col,
                                    "address register must be a 16- or 32-bit "
                                    "general register in %d-bit mode",
                                    a->bits);
                    free(dt);
                    free(terms);
                    return false;
                }
            }
            if (has_scale) {
                /* index 字段只有 3 位、值 4 表示「无变址」，故 esp/rsp
                 * 不能作变址；r12 是 12 号（REX.X 给第 4 位），合法——
                 * 判据只能是 code == 4，不能写成 (code & 7) == 4。 */
                if (r->code == 4) {
                    diag_error_c_at("AS047", a->file, tv[0].line, tv[0].col,
                                    "rsp/r12 cannot be an index register");
                    free(dt);
                    free(terms);
                    return false;
                }
                if (op->index) {
                    diag_error_c_at("AS038", a->file, tv[0].line, tv[0].col,
                                    "too many registers in memory operand");
                    free(dt);
                    free(terms);
                    return false;
                }
                if (scale == 1 && !op->base) {
                    /* [reg*1] 与 [reg] 同义：按基址编，省掉 SIB + disp32
                     * （NASM 同此）。否则 base=101 无基址形式还要拖一个
                     * disp32，白长 5 字节。显式乘过比例的记下来，若后面
                     * 还有第二个寄存器，NASM 会把基址位让给它。 */
                    op->base = r;
                    if (a->nasm) {
                        scaled_base = r;
                    }
                } else if (!op->base && (scale == 2 || scale == 3 ||
                                         scale == 5 || scale == 9)) {
                    /* [reg*s]（s∈{2,3,5,9}）≡ [reg + reg*(s-1)]：base 与
                     * index 取同一寄存器、比例降到 s-1（1/2/4/8，正是 SIB
                     * 能直接表达的四个值），于是省掉「无基址 + disp32」的
                     * 4 字节（ADR-0032 D2）。r12 仍合法：SIB 的 index 字段
                     * 4 在 REX.X=1 时才表示 r12，build_rex 会按 code>=8 发
                     * X；rsp/esp 已在上面按 code==4 拦掉。 */
                    op->base = r;
                    op->index = r;
                    op->scale = scale - 1;
                } else if (op->base &&
                           (scale == 3 || scale == 5 || scale == 9)) {
                    /* 有基址时 3/5/9 表达不了（一个 base + 一个带比例
                     * index 加起来最多是「base + 2/4/8×index」）。 */
                    diag_error_c_at("AS048", a->file, tv[0].line, tv[0].col,
                                    "address scale %d cannot be encoded with a "
                                    "base register (only 1, 2, 4, 8)",
                                    scale);
                    free(dt);
                    free(terms);
                    return false;
                } else {
                    op->index = r;
                    op->scale = scale;
                }
            } else if (!op->base) {
                op->base = r;
            } else if (!op->index) {
                op->index = r;
            } else {
                diag_error_c_at("AS038", a->file, tv[0].line, tv[0].col,
                                "too many registers in memory operand");
                free(dt);
                free(terms);
                return false;
            }
        } else {
            /* 纯常量项（项内没有标识符）：NASM 的 add_vectors 合并两个同类
             * 项时把 hint 置成 EAH_SUMMED（asm/eval.c 开头），此后 base 不再
             * 按源序取首个寄存器。数量在收尾处用。 */
            bool    has_sym = false;
            int64_t cv0 = 0;
            for (size_t k = 0; k < tn; k++) {
                /* equ 常量与 struc 成员在 NASM 里是**绝对符号**，求值时
                 * 落成 EXPR_SIMPLE，与普通数字同类型——它们也算「常量项」，
                 * 两个常量项同样会触发 EAH_SUMMED。 */
                if (tv[k].kind == LANG_TOK_IDENT &&
                    !asm_equ_find(a, tv[k].text, &cv0)) {
                    has_sym = true;
                    break;
                }
            }
            if (!has_sym) {
                nconst++;
            }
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

    /* NASM 的 base/index 互换（`asm/assemble.c` 的 "swap if hints say so"）：
     * 显式乘过 1 的寄存器不作基址，两个寄存器都在、比例是 1 时把它换到
     * 变址位。`[eax*1 + esi]` 因此编成 base=esi、index=eax（`8A 14 06`），
     * 与 NASM 逐字节相同。语义等价，但不换就与 NASM 差两字节。 */
    if (a->nasm && scaled_base && op->index && op->base == scaled_base &&
        !op->vsib && op->scale == 1 &&
        op->index->width == scaled_base->width) {
        const RegDef *sw = op->base;
        op->base = op->index;
        op->index = sw;
    }

    /* EAH_SUMMED 之后 NASM 不再按源序取基址：`asm/parser.c: parse_mref`
     * 遍历按类型排好序的表达式向量，第一个无比例的 GPR 当基址。位移里有
     * 两个以上常量项时 hint 被置成 SUMMED（`asm/eval.c` 的 add_vectors），
     * 于是 `[esi + (ecx - 16) + 0x400]` 编成 base=ecx、index=esi——不按这条
     * 走就跟 NASM 差一个 SIB 字节。
     *
     * 取哪个作基址由**寄存器名**定：实测 NASM 3.02 取名字字典序小的那个
     * （`[rbx+r9]` → base=r9，`[r10+r8]` → base=r10，`[esi+edi]` → base=edi），
     * 与编码号、与 regs.dat 的枚举顺序都不一致——regs.dat 本身是字母序，
     * 所以 64 位下「按枚举序」看起来也对，换到 32 位就错。esp/rsp 例外：
     * 它作不了变址，恒当基址（下面的专用分支）。 */
    if (a->nasm && nconst >= 2 && op->base && op->index && !op->vsib &&
        op->scale == 1 && !scaled_base &&
        op->base->width == op->index->width &&
        strcmp(op->base->name, op->index->name) > 0) {
        const RegDef *sw = op->base;
        op->base = op->index;
        op->index = sw;
    }

    /* 一条 ModRM 只有一种地址尺寸：16 位与 32 位地址寄存器不能混用
     * （[bx+eax] 在 NASM 是 impossible combination of address sizes）。 */
    if (op->base && op->index && !op->vsib &&
        op->base->width != op->index->width) {
        diag_error_c_at("AS049", a->file, op->line, op->col,
                        "address registers in a memory operand must have the "
                        "same size");
        lang_expr_free(op->disp);
        op->disp = NULL;
        free(dt);
        free(terms);
        return false;
    }

    /* SIB 的 index 字段表示「无变址」时值是 4，所以 esp/rsp 作不了变址；
     * 但 [eax+esp]、[rax+rsp] 是自然写法，把它们换到 base 位即可
     * （[eax+esp] → base=esp、index=eax，与 NASM 一致）。 */
    if (op->base && op->index && !op->vsib && op->index->code == 4) {
        if (op->base->code == 4) {
            diag_error_c_at("AS050", a->file, op->line, op->col,
                            "esp/rsp cannot appear twice in a memory operand");
            lang_expr_free(op->disp);
            op->disp = NULL;
            free(dt);
            free(terms);
            return false;
        }
        const RegDef *swap_r = op->base;
        op->base = op->index;
        op->index = swap_r;
    }

    /* 16 位寻址的寄存器组合校验（SDM 表 2-2 的 8 种 rm 形态之外一律拒绝）。 */
    if (op->base && op->index && op->base->width == 2) {
        int c0 = op->base->code & 7;
        int c1 = op->index->code & 7;
        if (c0 > c1) {
            int t = c0;
            c0 = c1;
            c1 = t;
        }
        bool ok_pair = (c0 == 3 && (c1 == 6 || c1 == 7)) ||
                       (c0 == 5 && (c1 == 6 || c1 == 7));
        if (!ok_pair) {
            diag_error_c_at("AS051", a->file, op->line, op->col,
                            "invalid 16-bit address combination; use one of bx, "
                            "bp, si, di, bx+si, bx+di, bp+si, bp+di");
            lang_expr_free(op->disp);
            op->disp = NULL;
            free(dt);
            free(terms);
            return false;
        }
    }

    if (dn > 0) {
        LangExpr *e = NULL;
        if (!asm_parse_expr(a, dt, dn, &e)) {
            free(dt);
            free(terms);
            return false;
        }
        op->disp = e;
        op->disp_has_symbol = expr_has_symbol(a, e);
    }
    /* 无基址/变址 + 位移含符号的默认寻址。**只有 bits 64 有 RIP-relative**
     * （ADR-0048 D3）：32 位下 `[sym]` 始终是绝对 disp32。对象格式原本
     * 默认 RIP-relative；NASM 方言显式 `default abs` 关掉它，`default rel`
     * 则让 flat binary 也走相对（ADR-0083 D3）。未声明时保持原口径。 */
    bool obj_rel = lang_fmt_is_obj(a->format) && a->bits == 64;
    bool nasm_rel = a->nasm && a->bits == 64 && a->default_mode == 1;
    bool nasm_abs = a->nasm && a->default_mode == 0;
    /* `wrt ..gotpc` 强制隐式绝对（ADR-0090 D3）：NASM 的隐式默认就是 abs
     * （`-w+implicit-abs-deprecated` 只是警告），而 tatum 对象格式默认
     * rip-relative。带修饰的裸 `[sym]` 必须与 NASM 同形，否则连操作码都
     * 不同；显式 `default rel` 仍尊重用户的相对意图（走 GOTPCREL）。 */
    bool wrt_abs = op->disp && expr_has_wrt(op->disp) && !nasm_rel;
    if (!op->base && !op->index && op->disp_has_symbol &&
        !wrt_abs && (nasm_rel || (obj_rel && !nasm_abs))) {
        op->rip_rel = true;
    } else if (!a->nasm && lang_fmt_is_obj(a->format) &&
               (op->base || op->index) && op->disp_has_symbol) {
        /* D8：带寄存器的符号位移不支持。nasm 方言下这条路放开——NASM 在
         * 这里发绝对 disp32 + R_X86_64_32S（32 位格式映射成 R_386_32），
         * 与 `[reg + sym + idx*scale]` 的编码一致（ADR-0074 D8）。 */
        diag_error_c_at("AS052", a->file, op->line, op->col,
                        "symbol displacement with a base or index register is "
                        "not supported");
        lang_expr_free(op->disp);
        op->disp = NULL;
        free(dt);
        free(terms);
        return false;
    }
    free(dt);
    free(terms);
    return true;
}
