#include "lang_asm_internal.h"

/* lang_asm_parse.c: 寄存器/操作数/内存/装饰符解析、表达式记号切分与字符字面量。 */

bool is_punct(const LangTok *t, const char *text) {
    return t->kind == LANG_TOK_PUNCT && strcmp(t->text, text) == 0;
}


/* 表达式入口（ADR-0090 D1）：nasm 方言在**汇编层**识别后缀 `wrt NAME`，
 * 默认方言继续走原解析器（因此仍是 PA006）。这里不碰 lang_parser.c：
 * `wrt` 不是语言级运算符，只是 NASM 给对象格式的重定位修饰。 */
bool asm_parse_expr(Asm *a, const LangTok *v, size_t n, LangExpr **out) {
    *out = NULL;
    if (a->asm86) {
        return lang_parse_expr_tokens_asm86(a->file, v, n, out);
    }
    if (!a->nasm) {
        return lang_parse_expr_tokens(a->file, v, n, out);
    }

    int par = 0, brk = 0, brace = 0;
    size_t w = n;
    for (size_t i = 0; i < n; i++) {
        if (is_punct(&v[i], "(")) {
            par++;
        } else if (is_punct(&v[i], ")")) {
            if (par > 0) {
                par--;
            }
        } else if (is_punct(&v[i], "[")) {
            brk++;
        } else if (is_punct(&v[i], "]")) {
            if (brk > 0) {
                brk--;
            }
        } else if (is_punct(&v[i], "{")) {
            brace++;
        } else if (is_punct(&v[i], "}")) {
            if (brace > 0) {
                brace--;
            }
        } else if (par == 0 && brk == 0 && brace == 0 &&
                   v[i].kind == LANG_TOK_IDENT &&
                   strcmp(v[i].text, "wrt") == 0) {
            w = i;
        }
    }
    if (w == n) {
        return lang_parse_expr_tokens(a->file, v, n, out);
    }
    if (w == 0 || w + 2 != n || v[w + 1].kind != LANG_TOK_IDENT) {
        diag_error_c_at("AS256", a->file, v[w].line, v[w].col,
                        "invalid 'wrt' modifier");
        return false;
    }

    LangExpr *lhs = NULL;
    if (!lang_parse_expr_tokens(a->file, v, w, &lhs)) {
        return false;
    }
    LangExpr *e = (LangExpr *)xmalloc(sizeof *e);
    memset(e, 0, sizeof *e);
    e->kind  = LANG_EXPR_WRT;
    e->line  = v[w].line;
    e->col   = v[w].col;
    e->u.wrt.special = v[w + 1].text; /* 借用记号池 */
    e->u.wrt.expr    = lhs;
    *out = e;
    return true;
}


/* 表达式里是否带 `wrt` 修饰（ADR-0090）。解析期用它决定无基址 `[sym]`
 * 的默认寻址：NASM 的隐式默认是绝对，tatum 对象格式默认相对，带 `wrt`
 * 时必须跟 NASM 一致（否则 `mov eax,[sym wrt ..gotpc]` 编码都不同）。 */
static bool expr_has_wrt(const LangExpr *e) {
    if (!e) {
        return false;
    }
    switch (e->kind) {
    case LANG_EXPR_WRT:
        return true;
    case LANG_EXPR_UNARY:
        return expr_has_wrt(e->u.unary.operand);
    case LANG_EXPR_BINARY:
        return expr_has_wrt(e->u.binary.lhs) ||
               expr_has_wrt(e->u.binary.rhs);
    default:
        return false;
    }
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


/* 解码带引号的字面量（text 含首尾引号）。成功时 *bytes 为 malloc 分配的
 * 字节串（长度 0 时为 NULL），*n 为字节数，*quote 为引号字符。
 *
 * 语义见 ADR-0069：单/双引号不处理转义、反引号处理 NASM 全集；唯一实现
 * 在 src/quote.c，本函数只把 QuoteStatus 翻译成本前端的诊断码。 */
bool decode_quoted(Asm *a, const LangTok *t, unsigned char **bytes,
                          size_t *n, char *quote) {
    const char   *s = t->text;
    size_t        len = strlen(s);
    unsigned char tmp[1024];
    size_t        got = 0;
    QuoteErr      qe = {QUOTE_OK, 0, 0};

    *quote = s[0];
    if (len > sizeof tmp) {
        diag_error_c_at("AS004", a->file, t->line, t->col,
                        "string literal too long");
        return false;
    }
    QuoteStatus st = quote_decode(s, len, tmp, sizeof tmp, &got, &qe);
    switch (st) {
    case QUOTE_OK:
        break;
    case QUOTE_ERR_ESCAPE_EOL:
        diag_error_c_at("AS004", a->file, t->line, t->col,
                        "unterminated escape sequence in string literal");
        return false;
    case QUOTE_ERR_BAD_HEX:
        diag_error_c_at("AS005", a->file, t->line, t->col,
                        "invalid \\x escape in string literal");
        return false;
    case QUOTE_ERR_BAD_UNICODE:
        diag_error_c_at("AS005", a->file, t->line, t->col,
                        "invalid \\u or \\U escape in string literal");
        return false;
    case QUOTE_ERR_UNKNOWN_ESCAPE: {
        char msg[96];
        snprintf(msg, sizeof msg,
                 "unknown escape sequence '\\%c' in string literal", qe.esc);
        diag_error_c_at("AS006", a->file, t->line, t->col, msg);
        return false;
    }
    default:
        diag_error_c_at("AS004", a->file, t->line, t->col,
                        "invalid string literal");
        return false;
    }

    *n = got;
    if (got == 0) {
        *bytes = NULL;
        return true;
    }
    *bytes = (unsigned char *)malloc(got);
    if (!*bytes) {
        diag_oom();
        return false;
    }
    memcpy(*bytes, tmp, got);
    return true;
}


/* 单引号字符常量：1..8 字节，按小端打包为整数（`'ab'` = 0x6261）。
 * 上限与语义与 `%` 前端 expr.c 的 parse_charconst 一致（ADR-0031 D7），
 * 两个前端的字符常量不再各说各话。 */
bool decode_char_const(Asm *a, const LangTok *t, int64_t *out) {
    unsigned char *bytes = NULL;
    size_t         n = 0;
    char           quote = 0;

    if (!decode_quoted(a, t, &bytes, &n, &quote)) {
        return false;
    }
    /* 字符常量只认单引号与反引号（ADR-0069 D3）；双引号在这里是数据串，
     * 出现在表达式位置就是用法错误。 */
    if (quote != '\'' && quote != '`') {
        free(bytes);
        diag_error_c_at("AS007", a->file, t->line, t->col,
                        "double-quoted strings are only allowed in db; "
                        "use single quotes or backquotes for a character "
                        "constant");
        return false;
    }
    if (n == 0) {
        free(bytes);
        diag_error_c_at("AS008", a->file, t->line, t->col,
                        "empty character constant");
        return false;
    }
    if (n > 8) {
        free(bytes);
        diag_error_c_at("AS009", a->file, t->line, t->col,
                        "character constant too long (max 8 bytes)");
        return false;
    }
    uint64_t v = 0;
    for (size_t i = 0; i < n; i++) {
        v |= (uint64_t)bytes[i] << (8 * i);
    }
    *out = (int64_t)v;
    free(bytes);
    return true;
}


/* 把 [start, n) 按顶层逗号切分；空切片报错。成功时 *out 为 malloc
 * 分配的切片数组（调用方负责 free），*out_n 为切片数。 */
bool split_operands(Asm *a, const LangTok *v, size_t n, size_t start,
                           int line, int col, Slice **out, size_t *out_n) {
    Slice *slices = NULL;
    size_t count = 0, cap = 0;
    size_t piece = start;
    int    depth = 0;

    for (size_t j = start; j <= n; j++) {
        bool at_end = j == n;
        bool split = false;
        if (!at_end) {
            if (is_punct(&v[j], "(") || is_punct(&v[j], "[") ||
                is_punct(&v[j], "{")) {
                depth++;
            } else if (is_punct(&v[j], ")") || is_punct(&v[j], "]") ||
                       is_punct(&v[j], "}")) {
                if (depth > 0) {
                    depth--;
                }
            } else if (depth == 0 && is_punct(&v[j], ",")) {
                split = true;
            }
        }
        if (at_end || split) {
            if (j == piece) {
                diag_error_c_at("AS024", a->file, line, col, "empty operand");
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
/* 把操作数记号里的 `.name` 局部引用合并成 `主标.name`。
 *
 * 文本借用驻留池（ADR-0037）后这里只剩**指针复制**：没有局部引用时
 * 直接返回原切片（*owned = false，零分配），有时才为合并名驻留一次。 */
bool merge_local_refs(Asm *a, const LangTok *v, size_t n,
                             const LangTok **out, size_t *out_n, bool *owned) {
    bool has_local = false;

    for (size_t i = 0; i + 1 < n; i++) {
        if (is_punct(&v[i], ".") && v[i + 1].kind == LANG_TOK_IDENT) {
            has_local = true;
            break;
        }
    }
    if (!has_local) {
        *out = v;
        *out_n = n;
        *owned = false;
        return true;
    }

    LangTok *nv = (LangTok *)xmalloc((n ? n : 1) * sizeof *nv);
    size_t   m = 0;

    for (size_t i = 0; i < n; i++) {
        if (is_punct(&v[i], ".") && i + 1 < n &&
            v[i + 1].kind == LANG_TOK_IDENT) {
            if (!a->last_label) {
                diag_error_c_at("AS025", a->file, v[i].line, v[i].col,
                                "local label reference '.%s' without preceding "
                                "non-local label",
                                v[i + 1].text);
                free(nv);
                return false;
            }
            nv[m].kind = LANG_TOK_IDENT;
            nv[m].text = local_full_name(a, v[i + 1].text);
            nv[m].line = v[i].line;
            nv[m].col = v[i].col;
            m++;
            i++;
        } else {
            nv[m] = v[i]; /* 文本与位置全部照抄（借用同一驻留串） */
            m++;
        }
    }
    *out = nv;
    *out_n = m;
    *owned = true;
    return true;
}


/* ================================================================
 * 寄存器表
 * ================================================================ */

/* 通用与向量寄存器表（RegDef/REGS[]）由 tools/regs.dat 经
 * tools/gen_cpu_tables.py 生成于 lang_cpu_tables.h；新增寄存器只需
 * 修改数据文件，C 源码无需改动。 */

/* x87 栈寄存器 st / st(i)。width 0 表示非通用宽度，仅由 x87 编码
 * 逻辑解释。不经 reg_lookup 查找，避免被当作地址寄存器或普通操作数。 */
static const RegDef ST_REGS[8] = {
    {"st(0)", 0, 0, false, false}, {"st(1)", 1, 0, false, false},
    {"st(2)", 2, 0, false, false}, {"st(3)", 3, 0, false, false},
    {"st(4)", 4, 0, false, false}, {"st(5)", 5, 0, false, false},
    {"st(6)", 6, 0, false, false}, {"st(7)", 7, 0, false, false},
};


/* 寄存器名比较：ASCII 大小写折叠（ADR-0029 D2）。二分要求严格弱序，
 * 而 strcasecmp 的折叠跟随 locale，不能作为排序依据；regs.dat 的名字
 * 由生成器校验为小写字母数字，生成的 REG_NAME_ORDER 按同一序排列。 */
static int reg_name_cmp(const char *a, const char *b) {
    for (;;) {
        unsigned char ca = (unsigned char)*a++;
        unsigned char cb = (unsigned char)*b++;
        ca = (unsigned char)(ca >= 'A' && ca <= 'Z' ? ca - 'A' + 'a' : ca);
        cb = (unsigned char)(cb >= 'A' && cb <= 'Z' ? cb - 'A' + 'a' : cb);
        if (ca != cb) {
            return ca < cb ? -1 : 1;
        }
        if (!ca) {
            return 0;
        }
    }
}


/* 在 REG_NAME_ORDER 上二分查找（ADR-0029 D1）：REGS[] 保持声明序供
 * 读者按 regs.dat 对照，名字查找不扫描它。 */
const RegDef *reg_lookup(const char *name) {
    size_t lo = 0;
    size_t hi = sizeof REG_NAME_ORDER / sizeof REG_NAME_ORDER[0];
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        const RegDef *r = &REGS[REG_NAME_ORDER[mid]];
        int c = reg_name_cmp(r->name, name);
        if (c == 0) {
            return r;
        }
        if (c < 0) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return NULL;
}


/* 通用寄存器：宽度 1/2/4/8。xmm（16）、ymm（32）与 st（0）不是地址寄存器。
 * 段寄存器（es/cs/ss/ds）宽度同为 2，但编码域独立，必须按 sreg 标志排除。 */
bool reg_is_gpr(const RegDef *r) {
    return r && r->width >= 1 && r->width <= 8 && !r->sreg;
}


/* 地址寄存器宽度上限：16 位模式用 16 位基址/变址，64 位模式用 64 位。 */
static int addr_reg_width(const Asm *a) {
    return a->bits == 16 ? 2 : 8;
}


/* 某个操作数的访问类（ADR-0065 D4）：按指针差取序号，再解 3 位一档
 * 的 `acc`。不在当前指令的操作数表里（分支目标、数据初值等）返回 `A`；
 * `acc` 为 0（该位置不是内存）也返回 `A`——立即数引用本来就是取地址。 */
RefAccess op_access(const Asm *a, const Operand *op) {
    if (!a->cur_ol) {
        return REF_ACC_ADDR;
    }
    size_t idx = (size_t)(op - a->cur_ol->ops);
    if (idx >= (size_t)a->cur_ol->n) {
        return REF_ACC_ADDR;
    }
    unsigned v = (unsigned)((a->cur_acc >> (3 * idx)) & 7u);
    return v ? (RefAccess)v : REF_ACC_ADDR;
}

void operand_free(Operand *op) {
    if (op->disp) {
        lang_expr_free(op->disp);
        op->disp = NULL;
    }
    if (op->imm) {
        lang_expr_free(op->imm);
        op->imm = NULL;
    }
    if (op->fp_seg) {
        lang_expr_free(op->fp_seg);
        op->fp_seg = NULL;
    }
    if (op->fp_off) {
        lang_expr_free(op->fp_off);
        op->fp_off = NULL;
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


/* x87 栈寄存器名 → 栈下标 0..7；不是 x87 名字时返回 -1。
 * `st` 与 `st(0)` 等价（索引由调用方从括号里读），`st0`..`st7` 是
 * NASM/反汇编文本的写法（ADR-0031 D4）。比较按 ASCII 大小写折叠，
 * 与寄存器表一致。 */
static int x87_name_index(const char *name) {
    if ((name[0] | 0x20) != 's' || (name[1] | 0x20) != 't') {
        return -1;
    }
    if (name[2] == '\0') {
        return 0;
    }
    if (name[3] == '\0' && name[2] >= '0' && name[2] <= '7') {
        return name[2] - '0';
    }
    return -1;
}


/* ADR-0015：这个名字能不能当标签，取决于它在**操作数位置**会不会被
 * 优先解释成别的东西。只认三个来源，不维护第二张保留字清单：
 *   - 寄存器表命中（GPR、向量寄存器、mm/k、段寄存器 es/cs/ss/ds）；
 *   - 宽度词表命中（byte/word/dword/qword/tword）；
 *   - x87 栈寄存器名 st / st(N) / st0..st7（`st(0)` 语法会先吃掉它，
 *     但未登记在 regs.dat）。
 * 助记符、伪指令、far/near/short、rep 族与 lock 只占语句位置，实测
 * 定义成标签后都能被 jmp 正常引用，因此不在拒绝之列。
 * 返回 1 = 寄存器名、2 = 尺寸前缀词、0 = 都不是。 */
int label_name_operand_word(const char *name) {
    if (x87_name_index(name) >= 0) {
        return 1;
    }
    if (reg_lookup(name) != NULL) {
        return 1;
    }
    if (width_prefix(name) != 0) {
        return 2;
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
static bool apply_seg_override(Asm *a, Operand *op, const RegDef *sr,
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
static bool parse_mem(Asm *a, const LangTok *v, size_t n, Operand *op) {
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

static bool parse_decorators(Asm *a, const LangTok *v, size_t *pi,
                                 size_t n, Operand *op);

static bool parse_operand(Asm *a, const LangTok *v, size_t n, Operand *op) {
    memset(op, 0, sizeof *op);
    if (n == 0) {
        diag_error_c_at("AS053", a->file, 0, 0, "missing operand");
        return false;
    }
    op->line = v[0].line;
    op->col = v[0].col;

    size_t i = 0;
    /* 操作数修饰符：`far` 与宽度/strict 前缀可任意顺序出现在操作数前
     * （`far dword [bx]` 与 `dword far [bx]` 等价）。`far` 的合法性由
     * 后面的形式匹配决定（只有 m16:16 与远指针接受它）。 */
    while (i < n && v[i].kind == LANG_TOK_IDENT) {
        if (!op->far && i + 1 < n && strcasecmp(v[i].text, "far") == 0) {
            op->far = true;
            i++;
            continue;
        }
        /* NASM 的分支距离修饰：`jz short .l` / `jmp near .l`。它决定分支
         * 用 rel8 还是 rel16/32 编码，属于**编码强制**而不是提示——NASM
         * 对 `jz near .x` 即使目标近在眼前也发 0F 84。只在 NASM 方言下
         * 认（默认方言保留「short/near 是普通标识符」的既有语义）。 */
        if ((a->nasm || a->asm86) && !op->br_dist && i + 1 < n &&
            (strcasecmp(v[i].text, "short") == 0 ||
             strcasecmp(v[i].text, "near") == 0)) {
            op->br_dist = strcasecmp(v[i].text, "short") == 0 ? 1 : 2;
            i++;
            continue;
        }
        int w = width_prefix(v[i].text);
        if (w && !op->width) {
            op->width = w;
            if (a->nasm) {
                /* NASM 允许立即数也带宽度声明（`sub esp, byte 4`）。它与
                 * tatum 的 `strict byte` 不同：只约束形式选择，不禁止
                 * 优化——由 insn_imm_selectable 按 decl_w 判。ADR-0074 D3 */
                op->decl_w = w;
            }
            i++;
            continue;
        }
        if (!op->strict && i + 1 < n &&
            strcasecmp(v[i].text, "strict") == 0) {
            /* strict <width>：强制指定立即数编码宽度。单独出现的
             * strict 标识符按普通符号处理（允许同名标签）。 */
            w = width_prefix(v[i + 1].text);
            if (!w) {
                diag_error_c_at("AS054", a->file, v[i].line, v[i].col,
                                "'strict' must be followed by byte/word/dword/"
                                "qword");
                return false;
            }
            op->strict = true;
            op->width = w;
            i += 2;
            continue;
        }
        break;
    }
    /* ASM86 的 `BYTE PTR ...` / `WORD PTR ...`：宽度词之后可跟 `PTR`，
     * 它只是 Intel 写法的修饰，不参与编码（ADR-0162 D2）。 */
    if (a->asm86 && op->width && i < n && v[i].kind == LANG_TOK_IDENT &&
        strcasecmp(v[i].text, "ptr") == 0) {
        i++;
    }
    /* ASM86：`CALL/JMP DWORD PTR mem` 表示 16:16 远指针（不是 32 位近
     * 调用），按 far m16:16 编码（ADR-0163）。 */
    if (a->asm86 && a->bits == 16 && a->asm86_branch && op->width == 4) {
        op->far = true;
        op->width = 2;
    }
    if (i >= n) {
        diag_error_c_at("AS055", a->file, v[0].line, v[0].col,
                        "size prefix requires a memory operand");
        return false;
    }
    /* 段超越前缀：`es:[bx]`（段寄存器写在方括号外）。只允许段寄存器
     * + 紧跟的内存操作数，整条指令最多一个（发射前统一校验）。 */
    if (i + 1 < n && v[i].kind == LANG_TOK_IDENT && is_punct(&v[i + 1], ":")) {
        const RegDef *sr = reg_lookup(v[i].text);
        if (sr && sr->sreg) {
            if (!apply_seg_override(a, op, sr, v[i].line, v[i].col)) {
                return false;
            }
            i += 2;
            if (i >= n || !is_punct(&v[i], "[")) {
                /* ASM86 允许段超越直接跟裸表达式（`MOV ES:NMI_PTR,AX`、
                 * `XLAT CS:K11`），按无基址内存操作数处理（ADR-0162 D2）。 */
                if (a->asm86 && i < n) {
                    /* `seg:[...]`、`seg:sym[reg]`、`seg:sym` 都是内存
                     * 操作数（ADR-0162 D2）。 */
                    if (is_punct(&v[i], "[")) {
                        return parse_mem(a, v + i, n - i, op);
                    }
                    if (v[i].kind == LANG_TOK_IDENT && i + 1 < n &&
                        is_punct(&v[i + 1], "[")) {
                        LangTok *tmp =
                            (LangTok *)xmalloc((n - i + 1) * sizeof *tmp);
                        tmp[0] = v[i];
                        tmp[1].kind = LANG_TOK_PUNCT;
                        tmp[1].text = "+";
                        tmp[1].line = v[i].line;
                        tmp[1].col = v[i].col;
                        for (size_t k = i + 1; k < n; k++) {
                            tmp[k - i + 1] = v[k];
                        }
                        bool okm = parse_mem(a, tmp, n - i + 1, op);
                        free(tmp);
                        if (!op->width && !a->asm86_no_width) {
                            op->width = asm86_width_find(a, v[i].text);
                        }
                        return okm;
                    }
                    LangExpr *e = NULL;
                    if (!asm_parse_expr(a, v + i, n - i, &e)) {
                        return false;
                    }
                    op->kind = OP_MEM;
                    op->scale = 1;
                    op->disp = e;
                    op->disp_has_symbol = expr_has_symbol(a, e);
                    if (!op->width && !a->asm86_no_width) {
                        op->width = asm86_width_of_expr(a, e);
                    }
                    return true;
                }
                diag_error_c_at("AS057", a->file, v[i - 2].line, v[i - 2].col,
                                "segment override requires a memory operand");
                return false;
            }
        }
    }
    /* `far` 只允许修饰内存操作数与远指针（<seg>:<off>）。寄存器/栈寄存器
     * 在这里提前拦掉，否则会落到「操作数类型不符」这类误导性诊断。 */
    if (op->far && i < n && v[i].kind == LANG_TOK_IDENT) {
        const RegDef *rr = reg_lookup(v[i].text);
        if (rr || x87_name_index(v[i].text) >= 0) {
            diag_error_c_at("AS058", a->file, v[i].line, v[i].col,
                            "'far' requires a memory operand or a "
                            "<segment>:<offset> pointer");
            return false;
        }
    }
    if (op->strict && is_punct(&v[i], "[")) {
        diag_error_c_at("AS059", a->file, v[i].line, v[i].col,
                        "'strict' requires an immediate operand");
        return false;
    }
    /* ASM86 的 `symbol[reg]`（MASM 把符号写在方括号外）：等价于
     * `[symbol+reg]`。插入一个顶层 `+` 再交给通用地址解析（ADR-0162）。 */
    if (a->asm86 && v[i].kind == LANG_TOK_IDENT && i + 1 < n &&
        is_punct(&v[i + 1], "[")) {
        LangTok *tmp = (LangTok *)xmalloc((n - i + 1) * sizeof *tmp);
        tmp[0] = v[i];
        tmp[1].kind = LANG_TOK_PUNCT;
        tmp[1].text = "+";
        tmp[1].line = v[i].line;
        tmp[1].col = v[i].col;
        for (size_t k = i + 1; k < n; k++) {
            tmp[k - i + 1] = v[k];
        }
        bool okm = parse_mem(a, tmp, n - i + 1, op);
        if (okm && !op->width && !a->asm86_no_width) {
            op->width = asm86_width_find(a, v[i].text);
        }
        free(tmp);
        return okm;
    }
    if (is_punct(&v[i], "[")) {
        /* ASM86 允许方括号后继续加减（`CS:[DI]+1`）：整段交给地址解析。 */
        if (a->asm86) {
            return parse_mem(a, v + i, n - i, op);
        }
        size_t close = n;
        int    depth = 0;
        for (size_t k = i; k < n; k++) {
            if (is_punct(&v[k], "(") || is_punct(&v[k], "[")) {
                depth++;
            } else if (is_punct(&v[k], ")") || is_punct(&v[k], "]")) {
                depth--;
                if (depth == 0) {
                    close = k;
                    break;
                }
            }
        }
        if (close == n) {
            diag_error_c_at("AS060", a->file, v[i].line, v[i].col,
                            "unterminated memory operand");
            return false;
        }
        if (!parse_mem(a, v + i + 1, close - i - 1, op)) {
            return false;
        }
        i = close + 1;
        if (!parse_decorators(a, v, &i, n, op)) {
            return false;
        }
        if (i != n) {
            diag_error_c_at("AS061", a->file, v[i].line, v[i].col,
                            "unexpected token after memory operand");
            return false;
        }
        return true;
    }
    /* NASM 方言下宽度前缀也用于立即数（`sub esp, byte 4`），成立与否由
     * insn_imm_selectable 按 decl_w 判；寄存器操作数仍不接受前缀。 */
    if (op->width && !op->strict && !a->nasm && !a->asm86) {
        diag_error_c_at("AS055", a->file, v[0].line, v[0].col,
                        "size prefix requires a memory operand");
        return false;
    }
    if (op->decl_w && v[i].kind == LANG_TOK_IDENT &&
        (x87_name_index(v[i].text) >= 0 || reg_lookup(v[i].text))) {
        diag_error_c_at("AS055", a->file, v[0].line, v[0].col,
                        "size prefix requires a memory or immediate operand");
        return false;
    }
    if (op->strict && v[i].kind == LANG_TOK_IDENT &&
        (x87_name_index(v[i].text) >= 0 || reg_lookup(v[i].text))) {
        diag_error_c_at("AS059", a->file, v[i].line, v[i].col,
                        "'strict' requires an immediate operand");
        return false;
    }
    /* ASM86 直接分支：除 16 位通用寄存器（间接跳转）外，裸名字一律
     * 当标签符号，哪怕它与 tatum 的扩展寄存器同名（K1 等）。 */
    if (a->asm86 && a->asm86_branch && v[i].kind == LANG_TOK_IDENT &&
        !asm86_indirect_jump_reg(v[i].text)) {
        LangExpr *e = NULL;
        if (!asm_parse_expr(a, v + i, n - i, &e)) {
            return false;
        }
        op->kind = OP_IMM;
        op->imm = e;
        return true;
    }
    /* x87 栈寄存器：`st` 与 `st(0)` 等价（索引由括号给出），
     * `st0`..`st7` 是反汇编文本的写法（ADR-0031 D4）。 */
    if (v[i].kind == LANG_TOK_IDENT && x87_name_index(v[i].text) >= 0) {
        int idx = x87_name_index(v[i].text);
        if (idx == 0 && strcasecmp(v[i].text, "st") == 0 && i + 1 < n) {
            int64_t iv;
            if (i + 4 != n || !is_punct(&v[i + 1], "(") ||
                v[i + 2].kind != LANG_TOK_NUMBER || !is_punct(&v[i + 3], ")")) {
                diag_error_c_at("AS062", a->file, v[i].line, v[i].col,
                                "invalid x87 register; expected st, st(0) to "
                                "st(7), or st0 to st7");
                return false;
            }
            if (!lang_parse_int(v[i + 2].text, &iv) || iv < 0 || iv > 7) {
                diag_error_c_at("AS063", a->file, v[i + 2].line, v[i + 2].col,
                                "x87 stack register index must be 0..7");
                return false;
            }
            idx = (int)iv;
        }
        op->kind = OP_ST;
        op->st = idx;
        return true;
    }
    if (v[i].kind == LANG_TOK_IDENT) {
        const RegDef *r = reg_lookup(v[i].text);
        if (r) {
            op->kind = OP_REG;
            op->reg = r;
            i++;
            if (!parse_decorators(a, v, &i, n, op)) {
                return false;
            }
            if (i != n) {
                diag_error_c_at("AS064", a->file, v[i].line, v[i].col,
                                "unexpected token after register operand");
                return false;
            }
            return true;
        }
    }
    /* 远指针立即数：<seg>:<offset>。**段必须是常量，偏移可以是常量表达式**
     * （含符号，求值为绝对地址——与 moffs/[disp] 同口径，ADR-0027 D1/D2）。
     * 段侧拒绝符号：标签的值是地址、段基是选择子，两者差一个 /16 的折算，
     * NASM 会直接拿绝对地址当段基编出字节（ADR-0027 D2 的刻意偏离）。
     * 偏移宽度只随模式（2/4 字节）、与值无关 → 两趟定长，值域在发射期判。 */
    {
        size_t colon = n;
        int    depth = 0;
        for (size_t k = i; k < n; k++) {
            if (is_punct(&v[k], "(") || is_punct(&v[k], "[")) {
                depth++;
            } else if (is_punct(&v[k], ")") || is_punct(&v[k], "]")) {
                depth--;
            } else if (depth == 0 && is_punct(&v[k], ":")) {
                colon = k;
                break;
            }
        }
        if (colon < n) {
            /* 远指针的偏移宽度随模式（bits 16 两字节、bits 32 四字节，
             * ADR-0024 §8.2）。长模式的 EA/9A 是 ptr16:64，属另一件事，
             * 这里一律拒绝。 */
            if (a->bits == 64) {
                diag_error_c_at("AS065", a->file, v[colon].line, v[colon].col,
                                "far pointer is not available in 64-bit mode");
                return false;
            }
            if (colon == i || colon + 1 >= n) {
                diag_error_c_at("AS066", a->file, v[colon].line, v[colon].col,
                                "far pointer requires '<segment>:<offset>'");
                return false;
            }
            LangExpr *se = NULL, *oe = NULL;
            if (!asm_parse_expr(a, v + i, colon - i, &se)) {
                return false;
            }
            if (!asm_parse_expr(a, v + colon + 1,
                                        n - colon - 1, &oe)) {
                lang_expr_free(se);
                return false;
            }
            if (expr_has_symbol(a, se)) {
                diag_error_c_at("AS067", a->file, v[colon].line, v[colon].col,
                                "far pointer segment must be a constant "
                                "(0..0xFFFF); a label's value is an address, "
                                "not a segment selector");
                lang_expr_free(se);
                lang_expr_free(oe);
                return false;
            }
            op->kind = OP_FARPTR;
            op->fp_seg = se;
            op->fp_off = oe;
            return true;
        }
    }
    if (op->far) {
        diag_error_c_at("AS058", a->file, v[0].line, v[0].col,
                        "'far' requires a memory operand or a "
                        "<segment>:<offset> pointer");
        return false;
    }
    LangExpr *e = NULL;
    if (!asm_parse_expr(a, v + i, n - i, &e)) {
        return false;
    }
    /* ASM86：裸数据符号是**内存操作数**（`MOV BX,RESET_FLAG`、
     * `INC MFG_TST`、`MOV AL,NEC_STATUS+3`），不是立即数；直接分支/调用
     * 的目标仍按立即数（`asm86_branch`）。带宽度前缀且表达式含符号时同样
     * 按内存处理（`BYTE PTR EQUIP_FLAG+1`）。`EQU`/段名是常量，
     * `OFFSET`/`SEG` 取地址也按立即数。 */
    if (a->asm86 && !a->asm86_branch &&
        ((op->width > 0 && expr_has_symbol(a, e)) ||
         asm86_expr_refs_data_label(a, e))) {
        op->kind = OP_MEM;
        op->scale = 1;
        op->disp = e;
        op->disp_has_symbol = expr_has_symbol(a, e);
        if (!op->width && !a->asm86_no_width) {
            op->width = asm86_width_of_expr(a, e);
        }
        return true;
    }
    op->kind = OP_IMM;
    op->imm = e;
    return true;
}


/* 解析 {k1}..{k7}{z} 装饰符（EVEX 形式生效，匹配阶段限制）。
 * 语法：寄存器/内存操作数后可跟零或一个掩码 {kN}（N=1..7）与可选
 * {z}（零合并，必须与掩码同时出现）。 */
static bool parse_decorators(Asm *a, const LangTok *v, size_t *pi, size_t n,
                             Operand *op) {
    size_t i = *pi;
    bool   seen_mask = false, seen_z = false;

    while (i < n && is_punct(&v[i], "{")) {
        /* 收集到配对 '}' 的全部记号并拼接文本（如 rn-sae 词法上是
         * IDENT '-' IDENT 三个记号），再按整体文本识别。 */
        size_t j = i + 1;
        char   buf[16];
        size_t blen = 0;
        while (j < n && !is_punct(&v[j], "}")) {
            for (const char *q = v[j].text; *q && blen + 1 < sizeof buf;
                 q++) {
                buf[blen++] = *q;
            }
            j++;
        }
        if (j >= n) {
            diag_error_c_at("AS068", a->file, v[i].line, v[i].col,
                            "unterminated decorator");
            return false;
        }
        buf[blen] = '\0';
        const LangTok *t = &v[i + 1];

        if (strcasecmp(buf, "z") == 0) {
            if (seen_z) {
                diag_error_c_at("AS069", a->file, t->line, t->col,
                                "duplicate '{z}' decorator");
                return false;
            }
            seen_z = true;
        } else if (strncmp(buf, "1to", 3) == 0) {
            int bcst_n = 0;
            if (buf[3] >= '1' && buf[3] <= '9' && buf[4] == '\0') {
                bcst_n = buf[3] - '0';
            } else if (buf[3] >= '0' && buf[3] <= '9' && buf[4] >= '0' &&
                       buf[4] <= '9' && buf[5] == '\0') {
                bcst_n = (buf[3] - '0') * 10 + (buf[4] - '0');
            }
            if (bcst_n == 0 || op->bcst) {
                diag_error_c_at("AS070", a->file, t->line, t->col,
                                "invalid or duplicate broadcast decorator "
                                "'{%s}'",
                                buf);
                return false;
            }
            op->bcst = bcst_n;
        } else if ((buf[0] == 'k' || buf[0] == 'K') && buf[1] >= '1' &&
                   buf[1] <= '7' && buf[2] == '\0') {
            if (seen_mask) {
                diag_error_c_at("AS071", a->file, t->line, t->col,
                                "duplicate mask decorator");
                return false;
            }
            seen_mask = true;
            op->mask = buf[1] - '0';
        } else if (strcasecmp(buf, "k0") == 0) {
            diag_error_c_at("AS072", a->file, t->line, t->col,
                            "'{k0}' is not a valid mask operand");
            return false;
        } else if (strcasecmp(buf, "rn-sae") == 0 ||
                   strcasecmp(buf, "rd-sae") == 0 ||
                   strcasecmp(buf, "ru-sae") == 0 ||
                   strcasecmp(buf, "rz-sae") == 0) {
            if (op->rc) {
                diag_error_c_at("AS073", a->file, t->line, t->col,
                                "duplicate rounding decorator");
                return false;
            }
            op->rc = (buf[1] == 'n' || buf[1] == 'N')   ? 1
                     : (buf[1] == 'd' || buf[1] == 'D') ? 2
                     : (buf[1] == 'u' || buf[1] == 'U') ? 3
                                                        : 4;
        } else if (strcasecmp(buf, "sae") == 0) {
            if (op->rc) {
                diag_error_c_at("AS073", a->file, t->line, t->col,
                                "duplicate rounding decorator");
                return false;
            }
            op->rc = 5;
        } else {
            diag_error_c_at("AS074", a->file, t->line, t->col,
                            "unknown decorator '{%s}'",
                            buf);
            return false;
        }
        i = j + 1;
    }
    if (seen_z && !seen_mask) {
        diag_error_c_at("AS075", a->file, v[*pi].line, v[*pi].col,
                        "'{z}' requires a mask '{k1}'..'{k7}'");
        return false;
    }
    op->zeroing = seen_z;
    *pi = i;
    return true;
}


/* 独立装饰符组：NASM 把舍入/SAE 写成单独的操作数
 * （`vaddss xmm1, xmm2, xmm3, {rn-sae}`），不挂在任何寄存器后面。
 * 这里把它从操作数里摘出来，通过 *rc 带出，由调用方挂到目的操作数上
 * ——后续校验与编码路径因此与"挂在目的操作数后面"完全一致。掩码、
 * 广播、零合并仍必须紧贴操作数，不能单独成组。
 *
 * 位置不限最后一段：带立即数的指令 NASM 把 {sae} 写在 imm8 **之前**
 * （`vcmpps k1, zmm2, zmm3, {sae}, 0`），若只认最后一段就会把这种唯一
 * 的 NASM 写法判成"操作数过多"。因此按顺序找第一个以 '{' 开头的段，
 * 摘掉它、后续操作数前移。 */
static bool extract_tail_decorator(Asm *a, const LangTok *v, Slice *sl,
                                  size_t *pcount, int *rc, int *dline,
                                  int *dcol) {
    size_t  count = *pcount;
    size_t  at = count; /* == count 表示没有独立装饰符组 */
    Operand dec;

    for (size_t k = 0; k < count;) {
        size_t s = sl[k].start;
        if (!is_punct(&v[s], "{")) {
            k++;
            continue;
        }
        /* 助记符之后的选择装饰符（`add {nf} rax, rbx`）：与语句头写法
         * 等价（ADR-0174 实测两侧同字节），摘掉后接着扫。`{vex}` 不走
         * 这里——它由 asm_body 的语句头通道处理，留在此处仍报 AS122。 */
        if (k == 0) {
            unsigned sel = head_prefix_at(v, s + 3, s);
            if (sel & 4u) {
                a->enc_nf = 1;
                a->enc_evex = 1;
            } else if (sel & 2u) {
                a->enc_evex = 1;
            } else if (sel & 8u) {
                a->enc_rex2 = 1;
            } else {
                sel = 0;
            }
            if (sel && sl[k].len > 3) {
                /* 装饰符与后面的操作数同属一个切片（没有逗号分隔），
                 * 把切片前移到装饰符之后，再从头扫一遍。 */
                sl[k].start += 3;
                sl[k].len -= 3;
                continue;
            }
            if (sel) {
                /* 整片就是一个装饰符：整片摘掉。 */
                if (count > 1) {
                    memmove(&sl[0], &sl[1], (count - 1) * sizeof *sl);
                }
                count--;
                *pcount = count;
                continue;
            }
        }
        if (k == 0) {
            diag_error_c_at("AS122", a->file, v[s].line, v[s].col,
                            "decorator must follow an operand");
            return false;
        }
        at = k;
        break;
    }
    if (at == count) {
        return true;
    }
    size_t start = sl[at].start;
    size_t end = start + sl[at].len;
    memset(&dec, 0, sizeof dec);
    size_t i = start;
    if (!parse_decorators(a, v, &i, end, &dec)) {
        return false;
    }
    if (i != end) {
        diag_error_c_at("AS123", a->file, v[i].line, v[i].col,
                        "unexpected token in decorator");
        return false;
    }
    if (!dec.rc) {
        diag_error_c_at("AS124", a->file, v[start].line, v[start].col,
                        "only a rounding or SAE decorator may stand alone; "
                        "masks and broadcasts must follow an operand");
        return false;
    }
    for (size_t k = at + 1; k < count; k++) {
        if (is_punct(&v[sl[k].start], "{")) {
            diag_error_c_at("AS073", a->file, v[start].line, v[start].col,
                            "duplicate rounding decorator");
            return false;
        }
    }
    *rc = dec.rc;
    *dline = v[start].line;
    *dcol = v[start].col;
    if (at + 1 < count) {
        memmove(&sl[at], &sl[at + 1], (count - at - 1) * sizeof *sl);
    }
    *pcount = count - 1;
    return true;
}


/* `{dfv=...}` 的 4 个标志位（ADR-0196）：位序 OF,SF,ZF,CF。 */
static int dfv_flag_bit(const char *name) {
    if (strcasecmp(name, "cf") == 0) {
        return 1;
    }
    if (strcasecmp(name, "zf") == 0) {
        return 2;
    }
    if (strcasecmp(name, "sf") == 0) {
        return 4;
    }
    if (strcasecmp(name, "of") == 0) {
        return 8;
    }
    return 0;
}


/* 摘取操作数区开头的 `{dfv=...}`，把 DFV 存进 Asm。花括号可紧接
 * 第一个操作数而不写逗号（NASM 实测允许），所以返回 start 而不是直接
 * 改数组。非 dfv 的花括号原样交给后续操作数/装饰器解析。 */
static bool take_dfv_prefix(Asm *a, const LangTok *v, size_t n,
                            size_t *start) {
    *start = 0;
    if (n < 3 || !is_punct(&v[0], "{") || v[1].kind != LANG_TOK_IDENT ||
        strcasecmp(v[1].text, "dfv") != 0) {
        return true;
    }
    if (!is_punct(&v[2], "=")) {
        diag_error_c_at("AS271", a->file, v[2].line, v[2].col,
                        "expected '=' in '{dfv=...}'");
        return false;
    }
    size_t j = 3;
    unsigned bits = 0;
    if (j < n && is_punct(&v[j], "}")) {
        j++;
    } else {
        for (;;) {
            if (j >= n || v[j].kind != LANG_TOK_IDENT) {
                diag_error_c_at("AS271", a->file,
                                j < n ? v[j].line : v[0].line,
                                j < n ? v[j].col : v[0].col,
                                "expected a condition flag in '{dfv=...}'");
                return false;
            }
            int bit = dfv_flag_bit(v[j].text);
            if (bit == 0) {
                diag_error_c_at("AS271", a->file, v[j].line, v[j].col,
                                "invalid '{dfv=...}' flag '%s'", v[j].text);
                return false;
            }
            bits |= (unsigned)bit;
            j++;
            if (j < n && is_punct(&v[j], ",")) {
                j++;
                continue;
            }
            if (j < n && is_punct(&v[j], "}")) {
                j++;
                break;
            }
            diag_error_c_at("AS271", a->file,
                            j < n ? v[j].line : v[0].line,
                            j < n ? v[j].col : v[0].col,
                            "expected ',' or '}' in '{dfv=...}'");
            return false;
        }
    }
    a->enc_dfv = (unsigned char)bits;
    a->enc_dfv_set = 1;
    if (j < n && is_punct(&v[j], ",")) {
        j++;
    }
    *start = j;
    return true;
}

bool parse_operands(Asm *a, const LangIrStmt *s, size_t body,
                           OperandList *out) {
    out->n = 0;
    if (body >= s->n) {
        return true;
    }
    const LangTok *merged = NULL;
    size_t         m = 0;
    bool           merged_owned = false;
    if (!merge_local_refs(a, s->v + body, s->n - body, &merged, &m,
                          &merged_owned)) {
        return false;
    }
    size_t begin = 0;
    bool   ok = take_dfv_prefix(a, merged, m, &begin);
    Slice *slices = NULL;
    size_t count = 0;
    if (ok) {
        ok = split_operands(a, merged, m, begin, s->line, s->col, &slices,
                            &count);
    }
    if (ok) {
        /* `{dfv=...}` 只允许在第一个操作数位置；take_dfv_prefix 只摘
         * 开头那个，剩下的花括号若仍是 dfv 就是放错了位置。 */
        for (size_t k = 0; k < count; k++) {
            size_t b = slices[k].start;
            size_t e = b + slices[k].len;
            if (e - b >= 3 && is_punct(&merged[b], "{") &&
                merged[b + 1].kind == LANG_TOK_IDENT &&
                strcasecmp(merged[b + 1].text, "dfv") == 0 &&
                is_punct(&merged[b + 2], "=")) {
                diag_error_c_at("AS272", a->file, merged[b].line,
                                merged[b].col,
                                "'{dfv=...}' must be the first operand of "
                                "ccmp/ctest");
                ok = false;
                break;
            }
        }
    }
    int tail_rc = 0, tail_line = s->line, tail_col = s->col;
    if (ok && count > 0) {
        ok = extract_tail_decorator(a, merged, slices, &count, &tail_rc,
                                    &tail_line, &tail_col);
    }
    if (ok && count > 4) {
        diag_error_c_at("AS125", a->file, s->line, s->col, "too many operands");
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
    if (ok && tail_rc) {
        if (out->ops[0].rc) {
            diag_error_c_at("AS073", a->file, tail_line, tail_col,
                            "duplicate rounding decorator");
            ok = false;
        } else {
            out->ops[0].rc = tail_rc;
        }
    }
    if (!ok) {
        for (int k = 0; k < out->n; k++) {
            operand_free(&out->ops[k]);
        }
        out->n = 0;
    }
    free(slices);
    if (merged_owned) {
        free((void *)merged); /* 文本借用池，只释放数组 */
    }
    return ok;
}
