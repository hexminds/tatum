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
    if (a->masm) {
        return lang_parse_expr_tokens_masm(a->file, v, n, out);
    }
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
        } else if (par == 0 && brk == 0 && brace == 0 && v[i].kind == LANG_TOK_IDENT &&
                   strcmp(v[i].text, "wrt") == 0) {
            w = i;
        }
    }
    if (w == n) {
        return lang_parse_expr_tokens_nasm(a->file, v, n, out);
    }
    if (w == 0 || w + 2 != n || v[w + 1].kind != LANG_TOK_IDENT) {
        diag_error_c_at("AS256", a->file, v[w].line, v[w].col, "invalid 'wrt' modifier");
        return false;
    }

    LangExpr *lhs = NULL;
    if (!lang_parse_expr_tokens_nasm(a->file, v, w, &lhs)) {
        return false;
    }
    LangExpr *e = (LangExpr *)xmalloc(sizeof *e);
    memset(e, 0, sizeof *e);
    e->kind = LANG_EXPR_WRT;
    e->line = v[w].line;
    e->col = v[w].col;
    e->u.wrt.special = v[w + 1].text; /* 借用记号池 */
    e->u.wrt.expr = lhs;
    *out = e;
    return true;
}

/* 表达式里是否带 `wrt` 修饰（ADR-0090）。解析期用它决定无基址 `[sym]`
 * 的默认寻址：NASM 的隐式默认是绝对，tatum 对象格式默认相对，带 `wrt`
 * 时必须跟 NASM 一致（否则 `mov eax,[sym wrt ..gotpc]` 编码都不同）。 */
bool expr_has_wrt(const LangExpr *e) {
    if (!e) {
        return false;
    }
    switch (e->kind) {
    case LANG_EXPR_WRT:
        return true;
    case LANG_EXPR_UNARY:
        return expr_has_wrt(e->u.unary.operand);
    case LANG_EXPR_BINARY:
        return expr_has_wrt(e->u.binary.lhs) || expr_has_wrt(e->u.binary.rhs);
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
bool decode_quoted(Asm *a, const LangTok *t, unsigned char **bytes, size_t *n, char *quote) {
    const char *s = t->text;
    size_t len = strlen(s);
    unsigned char tmp[1024];
    size_t got = 0;
    QuoteErr qe = {QUOTE_OK, 0, 0};

    *quote = s[0];
    if (len > sizeof tmp) {
        diag_error_c_at("AS004", a->file, t->line, t->col, "string literal too long");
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
        diag_error_c_at("AS005", a->file, t->line, t->col, "invalid \\x escape in string literal");
        return false;
    case QUOTE_ERR_BAD_UNICODE:
        diag_error_c_at("AS005", a->file, t->line, t->col,
                        "invalid \\u or \\U escape in string literal");
        return false;
    case QUOTE_ERR_UNKNOWN_ESCAPE: {
        char msg[96];
        snprintf(msg, sizeof msg, "unknown escape sequence '\\%c' in string literal", qe.esc);
        diag_error_c_at("AS006", a->file, t->line, t->col, msg);
        return false;
    }
    default:
        diag_error_c_at("AS004", a->file, t->line, t->col, "invalid string literal");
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
    size_t n = 0;
    char quote = 0;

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
        diag_error_c_at("AS008", a->file, t->line, t->col, "empty character constant");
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
bool split_operands(Asm *a, const LangTok *v, size_t n, size_t start, int line, int col,
                    Slice **out, size_t *out_n) {
    Slice *slices = NULL;
    size_t count = 0, cap = 0;
    size_t piece = start;
    int depth = 0;

    for (size_t j = start; j <= n; j++) {
        bool at_end = j == n;
        bool split = false;
        if (!at_end) {
            if (is_punct(&v[j], "(") || is_punct(&v[j], "[") || is_punct(&v[j], "{")) {
                depth++;
            } else if (is_punct(&v[j], ")") || is_punct(&v[j], "]") || is_punct(&v[j], "}")) {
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
bool merge_local_refs(Asm *a, const LangTok *v, size_t n, const LangTok **out, size_t *out_n,
                      bool *owned) {
    bool has_local = false;

    /* MASM 没有 `.name` 局部标号（局部标号是 `@@`/`@F`/`@B`）；MASM 里
     * 的 `.` 是结构成员访问 `base.field`（ADR-0231 B4），交给表达式解析
     * 的后缀 `.` 处理，不能在这里合并成局部标号名。 */
    if (a->masm) {
        *out = v;
        *out_n = n;
        *owned = false;
        return true;
    }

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
    size_t m = 0;

    for (size_t i = 0; i < n; i++) {
        if (is_punct(&v[i], ".") && i + 1 < n && v[i + 1].kind == LANG_TOK_IDENT) {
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
    {"st(0)", 0, 0, false, false}, {"st(1)", 1, 0, false, false}, {"st(2)", 2, 0, false, false},
    {"st(3)", 3, 0, false, false}, {"st(4)", 4, 0, false, false}, {"st(5)", 5, 0, false, false},
    {"st(6)", 6, 0, false, false}, {"st(7)", 7, 0, false, false},
};

/* 通用寄存器：宽度 1/2/4/8。xmm（16）、ymm（32）与 st（0）不是地址寄存器。
 * 段寄存器（es/cs/ss/ds）宽度同为 2，但编码域独立，必须按 sreg 标志排除。 */
bool reg_is_gpr(const RegDef *r) { return r && r->width >= 1 && r->width <= 8 && !r->sreg; }

/* 地址寄存器宽度上限：16 位模式用 16 位基址/变址，64 位模式用 64 位。 */
static int addr_reg_width(const Asm *a) { return a->bits == 16 ? 2 : 8; }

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

static bool parse_decorators(Asm *a, const LangTok *v, size_t *pi, size_t n, Operand *op);

/* 操作数前导：迭代修饰符（far/short/near/宽度/strict）、ASM86 的 `PTR` 与
 * 16 位远分支改写、段超越前缀，以及 `far`/`strict` 的早期拒绝。
 * 返回 1 表示操作数已完成，0 表示继续，-1 表示已报错；`*pi` 为剩余起点。 */
static int parse_operand_prefix(Asm *a, const LangTok *v, size_t n, Operand *op, size_t *pi) {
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
            (strcasecmp(v[i].text, "short") == 0 || strcasecmp(v[i].text, "near") == 0)) {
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
        if (!op->strict && i + 1 < n && strcasecmp(v[i].text, "strict") == 0) {
            /* strict <width>：强制指定立即数编码宽度。单独出现的
             * strict 标识符按普通符号处理（允许同名标签）。 */
            w = width_prefix(v[i + 1].text);
            if (!w) {
                diag_error_c_at("AS054", a->file, v[i].line, v[i].col,
                                "'strict' must be followed by byte/word/dword/"
                                "qword");
                return -1;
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
        return -1;
    }
    /* 段超越前缀：`es:[bx]`（段寄存器写在方括号外）。只允许段寄存器
     * + 紧跟的内存操作数，整条指令最多一个（发射前统一校验）。 */
    if (i + 1 < n && v[i].kind == LANG_TOK_IDENT && is_punct(&v[i + 1], ":")) {
        const RegDef *sr = reg_lookup(v[i].text);
        if (sr && sr->sreg) {
            if (!apply_seg_override(a, op, sr, v[i].line, v[i].col)) {
                return -1;
            }
            i += 2;
            if (i >= n || !is_punct(&v[i], "[")) {
                /* ASM86 允许段超越直接跟裸表达式（`MOV ES:NMI_PTR,AX`、
                 * `XLAT CS:K11`），按无基址内存操作数处理（ADR-0162 D2）。 */
                if (a->asm86 && i < n) {
                    /* `seg:[...]`、`seg:sym[reg]`、`seg:sym` 都是内存
                     * 操作数（ADR-0162 D2）。 */
                    if (is_punct(&v[i], "[")) {
                        return parse_mem(a, v + i, n - i, op) ? 1 : -1;
                    }
                    if (v[i].kind == LANG_TOK_IDENT && i + 1 < n && is_punct(&v[i + 1], "[")) {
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
                        free(tmp);
                        if (!op->width && !a->asm86_no_width) {
                            op->width = asm86_width_find(a, v[i].text);
                        }
                        return okm ? 1 : -1;
                    }
                    LangExpr *e = NULL;
                    if (!asm_parse_expr(a, v + i, n - i, &e)) {
                        return -1;
                    }
                    op->kind = OP_MEM;
                    op->scale = 1;
                    op->disp = e;
                    op->disp_has_symbol = expr_has_symbol(a, e);
                    if (!op->width && !a->asm86_no_width) {
                        op->width = asm86_width_of_expr(a, e);
                    }
                    return 1;
                }
                diag_error_c_at("AS057", a->file, v[i - 2].line, v[i - 2].col,
                                "segment override requires a memory operand");
                return -1;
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
            return -1;
        }
    }
    if (op->strict && is_punct(&v[i], "[")) {
        diag_error_c_at("AS059", a->file, v[i].line, v[i].col,
                        "'strict' requires an immediate operand");
        return -1;
    }
    *pi = i;
    return 0;
}

/* 内存形态的操作数：MASM 的 `(type PTR [mem]).field`、ASM86 的 `symbol[reg]`
 * 与方括号地址。返回 1 表示操作数已完成，0 表示不是内存形态，-1 表示报错。 */
static int parse_operand_mem(Asm *a, const LangTok *v, size_t n, Operand *op, size_t *pi) {
    size_t i = *pi;
    /* MASM 显式类型指针的成员访问 `(type PTR [mem]).field`（TC-379 /
     * ADR-0239）：等价于 `[mem+field_offset]`。记号形状固定为
     * `( IDENT PTR [ ... ] ) . IDENT`，把 `(type PTR` 与 `).field` 剥掉，
     * 在 `]` 后插入 `+ <offset>`，再交给通用地址解析。字段偏移按
     * struct/union 布局查表（typedef 链递归解析）；未知类型/字段沿用
     * AS012/AS282。别的形状原样落到下面的既有路径。 */
    if (a->masm && is_punct(&v[i], "(") && i + 4 < n && v[i + 1].kind == LANG_TOK_IDENT &&
        v[i + 2].kind == LANG_TOK_IDENT && strcasecmp(v[i + 2].text, "ptr") == 0 &&
        is_punct(&v[i + 3], "[")) {
        const char *tname = v[i + 1].text;
        MasmType *mt = masm_type_find(a, tname);
        for (int depth = 0; mt && mt->kind == MASM_TY_TYPEDEF && mt->target && depth < 32;
             depth++) {
            mt = masm_type_find(a, mt->target);
        }
        if (!mt) {
            diag_error_c_at("AS012", a->file, v[i + 1].line, v[i + 1].col, "undefined type '%s'",
                            tname);
            return -1;
        }
        /* 找匹配的 `]`，再要求紧跟 `)` `.` IDENT。 */
        size_t close = i + 3; /* 从 '[' 开始计深度 */
        int brdepth = 0;
        for (; close < n; close++) {
            if (is_punct(&v[close], "[")) {
                brdepth++;
            } else if (is_punct(&v[close], "]")) {
                brdepth--;
                if (brdepth == 0) {
                    break;
                }
            }
        }
        if (close >= n || close + 2 >= n || !is_punct(&v[close], "]") ||
            !is_punct(&v[close + 1], ")")) {
            diag_error_c_at("PA007", a->file, v[i].line, v[i].col,
                            "expected '(type PTR [mem]).field'");
            return -1;
        }
        /* 字段名：`IDENT \".y\"`（词合并后）或 `PUNCT \".\"` + `IDENT \"y\"`。 */
        const char *fname = NULL;
        int fline = v[close + 1].line;
        int fcol = v[close + 1].col;
        if (v[close + 2].kind == LANG_TOK_IDENT && v[close + 2].text[0] == '.') {
            fname = v[close + 2].text + 1;
            fline = v[close + 2].line;
            fcol = v[close + 2].col;
        } else if (close + 3 < n && is_punct(&v[close + 2], ".") &&
                   v[close + 3].kind == LANG_TOK_IDENT) {
            fname = v[close + 3].text;
            fline = v[close + 3].line;
            fcol = v[close + 3].col;
        }
        if (!fname || !*fname) {
            diag_error_c_at("PA007", a->file, v[i].line, v[i].col,
                            "expected '(type PTR [mem]).field'");
            return -1;
        }
        const MasmField *f = masm_field_find(a, mt, fname);
        if (!f) {
            diag_error_c_at("AS282", a->file, fline, fcol, "type '%s' has no field '%s'", tname,
                            fname);
            return -1;
        }
        /* 构造 `[ mem... + offset ]`（i+3 是 '['，close 是 ']'）。 */
        size_t inner = close - (i + 4); /* 方括号内记号数 */
        char nbuf[32];
        snprintf(nbuf, sizeof nbuf, "%lld", (long long)f->offset);
        LangTok *tmp = (LangTok *)xmalloc((inner + 4) * sizeof *tmp);
        size_t m = 0;
        tmp[m++] = v[i + 3]; /* '[' */
        for (size_t k = i + 4; k < close; k++) {
            tmp[m++] = v[k]; /* mem 记号 */
        }
        tmp[m].kind = LANG_TOK_PUNCT;
        tmp[m].text = "+";
        tmp[m].line = v[close].line;
        tmp[m].col = v[close].col;
        m++;
        tmp[m].kind = LANG_TOK_NUMBER;
        tmp[m].text = lang_pool_intern(a->pool, nbuf, strlen(nbuf));
        tmp[m].line = v[close + 3].line;
        tmp[m].col = v[close + 3].col;
        m++;
        tmp[m].kind = LANG_TOK_PUNCT;
        tmp[m].text = "]";
        tmp[m].line = v[close].line;
        tmp[m].col = v[close].col;
        m++;
        bool okm = parse_mem(a, tmp, m, op);
        free(tmp);
        return okm ? 1 : -1;
    }
    /* ASM86 的 `symbol[reg]`（MASM 把符号写在方括号外）：等价于
     * `[symbol+reg]`。插入一个顶层 `+` 再交给通用地址解析（ADR-0162）。 */
    if (a->asm86 && v[i].kind == LANG_TOK_IDENT && i + 1 < n && is_punct(&v[i + 1], "[")) {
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
        return okm ? 1 : -1;
    }
    if (is_punct(&v[i], "[")) {
        /* ASM86 允许方括号后继续加减（`CS:[DI]+1`）：整段交给地址解析。 */
        if (a->asm86) {
            return parse_mem(a, v + i, n - i, op) ? 1 : -1;
        }
        size_t close = n;
        int depth = 0;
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
            diag_error_c_at("AS060", a->file, v[i].line, v[i].col, "unterminated memory operand");
            return -1;
        }
        if (!parse_mem(a, v + i + 1, close - i - 1, op)) {
            return -1;
        }
        i = close + 1;
        if (!parse_decorators(a, v, &i, n, op)) {
            return -1;
        }
        if (i != n) {
            diag_error_c_at("AS061", a->file, v[i].line, v[i].col,
                            "unexpected token after memory operand");
            return -1;
        }
        return 1;
    }
    *pi = i;
    return 0;
}

/* 形如表达式的寄存器/分支/栈寄存器操作数：ASM86 直接分支目标、x87 栈
 * 寄存器与通用/向量寄存器（含尾随装饰符）。
 * 返回 1 表示操作数已完成，0 表示不是这些形态，-1 表示报错。 */
static int parse_operand_reg(Asm *a, const LangTok *v, size_t n, size_t i, Operand *op) {
    /* ASM86/MASM direct branch: treat bare identifiers as branch labels rather
     * than non-GPR registers (e.g. PCBIOS label K1 vs AVX-512 k1), except when
     * the single operand is a valid indirect-branch GPR for the current bits
     * mode (BUG-061 / TC-413). */
    if (a->asm86 && a->asm86_branch && v[i].kind == LANG_TOK_IDENT &&
        !(i + 1 == n && asm86_indirect_jump_reg(a->bits, v[i].text))) {
        LangExpr *e = NULL;
        if (!asm_parse_expr(a, v + i, n - i, &e)) {
            return -1;
        }
        op->kind = OP_IMM;
        op->imm = e;
        return 1;
    }
    /* x87 栈寄存器：`st` 与 `st(0)` 等价（索引由括号给出），
     * `st0`..`st7` 是反汇编文本的写法（ADR-0031 D4）。 */
    if (v[i].kind == LANG_TOK_IDENT && x87_name_index(v[i].text) >= 0) {
        int idx = x87_name_index(v[i].text);
        if (idx == 0 && strcasecmp(v[i].text, "st") == 0 && i + 1 < n) {
            int64_t iv;
            if (i + 4 != n || !is_punct(&v[i + 1], "(") || v[i + 2].kind != LANG_TOK_NUMBER ||
                !is_punct(&v[i + 3], ")")) {
                diag_error_c_at("AS062", a->file, v[i].line, v[i].col,
                                "invalid x87 register; expected st, st(0) to "
                                "st(7), or st0 to st7");
                return -1;
            }
            if (!lang_parse_int(v[i + 2].text, &iv) || iv < 0 || iv > 7) {
                diag_error_c_at("AS063", a->file, v[i + 2].line, v[i + 2].col,
                                "x87 stack register index must be 0..7");
                return -1;
            }
            idx = (int)iv;
        }
        op->kind = OP_ST;
        op->st = idx;
        return 1;
    }
    if (v[i].kind == LANG_TOK_IDENT) {
        const RegDef *r = reg_lookup(v[i].text);
        if (r) {
            op->kind = OP_REG;
            op->reg = r;
            i++;
            if (!parse_decorators(a, v, &i, n, op)) {
                return -1;
            }
            if (i != n) {
                diag_error_c_at("AS064", a->file, v[i].line, v[i].col,
                                "unexpected token after register operand");
                return -1;
            }
            return 1;
        }
    }
    return 0;
}

/* 远指针操作数：`<seg>:<offset>` 与 OMF 的 `far <sym>`，以及 far 的收尾
 * 拒绝。返回 1 表示操作数已完成，0 表示不是远指针，-1 表示报错。 */
static int parse_operand_farptr(Asm *a, const LangTok *v, size_t n, size_t i, Operand *op) {
    /* 远指针立即数：<seg>:<offset>。**段必须是常量，偏移可以是常量表达式**
     * （含符号，求值为绝对地址——与 moffs/[disp] 同口径，ADR-0027 D1/D2）。
     * 段侧拒绝符号：标签的值是地址、段基是选择子，两者差一个 /16 的折算，
     * NASM 会直接拿绝对地址当段基编出字节（ADR-0027 D2 的刻意偏离）。
     * 偏移宽度只随模式（2/4 字节）、与值无关 → 两趟定长，值域在发射期判。 */
    {
        size_t colon = n;
        int depth = 0;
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
                return -1;
            }
            if (colon == i || colon + 1 >= n) {
                diag_error_c_at("AS066", a->file, v[colon].line, v[colon].col,
                                "far pointer requires '<segment>:<offset>'");
                return -1;
            }
            LangExpr *se = NULL, *oe = NULL;
            if (!asm_parse_expr(a, v + i, colon - i, &se)) {
                return -1;
            }
            if (!asm_parse_expr(a, v + colon + 1, n - colon - 1, &oe)) {
                lang_expr_free(se);
                return -1;
            }
            if (expr_has_symbol(a, se)) {
                diag_error_c_at("AS067", a->file, v[colon].line, v[colon].col,
                                "far pointer segment must be a constant "
                                "(0..0xFFFF); a label's value is an address, "
                                "not a segment selector");
                lang_expr_free(se);
                lang_expr_free(oe);
                return -1;
            }
            op->kind = OP_FARPTR;
            op->fp_seg = se;
            op->fp_off = oe;
            return 1;
        }
    }
    /* `far <sym>`（ADR-0229）：只有 OMF 有远指针重定位，段取自符号。
     * 带宽度前缀的写法没有额外语义，按 far 的既有诊断拒绝。 */
    if (op->far && a->format == LANG_FMT_OMF && a->bits != 64 && i < n) {
        if (op->width) {
            diag_error_c_at("AS058", a->file, v[i].line, v[i].col,
                            "'far' with a relocatable symbol cannot take a "
                            "size prefix");
            return -1;
        }
        LangExpr *oe = NULL;
        if (!asm_parse_expr(a, v + i, n - i, &oe)) {
            return -1;
        }
        if (expr_has_symbol(a, oe)) {
            op->kind = OP_FARPTR;
            op->fp_seg = NULL; /* 段取自 fp_off 指向的符号 */
            op->fp_off = oe;
            return 1;
        }
        lang_expr_free(oe);
    }
    if (op->far) {
        diag_error_c_at("AS058", a->file, v[0].line, v[0].col,
                        "'far' requires a memory operand or a "
                        "<segment>:<offset> pointer");
        return -1;
    }
    return 0;
}

/* 立即数形态的收尾：MASM 的 `[frame var]`、ASM86 的裸数据符号（按内存）
 * 与普通立即数表达式。 */
static bool parse_operand_imm(Asm *a, const LangTok *v, size_t n, size_t i, Operand *op) {
    LangExpr *e = NULL;
    if (!asm_parse_expr(a, v + i, n - i, &e)) {
        return false;
    }
    /* ASM86：裸数据符号是**内存操作数**（`MOV BX,RESET_FLAG`、
     * `INC MFG_TST`、`MOV AL,NEC_STATUS+3`），不是立即数；直接分支/调用
     * 的目标仍按立即数（`asm86_branch`）。带宽度前缀且表达式含符号时同样
     * 按内存处理（`BYTE PTR EQUIP_FLAG+1`）。`EQU`/段名是常量，
     * `OFFSET`/`SEG` 取地址也按立即数。 */
    if (a->masm && !a->asm86_branch && e->kind == LANG_EXPR_IDENT) {
        const MasmFrameVar *fv = masm_frame_var_find(a, e->u.text);
        if (fv) {
            lang_expr_free(e);
            op->kind = OP_MEM;
            op->base = reg_lookup(a->bits == 64 ? "rbp" : (a->bits == 32 ? "ebp" : "bp"));
            op->scale = 1;
            char nbuf[32];
            int64_t mag = fv->disp < 0 ? -fv->disp : fv->disp;
            snprintf(nbuf, sizeof nbuf, "%lld", (long long)mag);
            LangExpr *num = (LangExpr *)xmalloc(sizeof *num);
            memset(num, 0, sizeof *num);
            num->kind = LANG_EXPR_NUMBER;
            num->line = v[i].line;
            num->col = v[i].col;
            num->u.text = lang_pool_intern(a->pool, nbuf, strlen(nbuf));
            if (fv->disp < 0) {
                LangExpr *un = (LangExpr *)xmalloc(sizeof *un);
                memset(un, 0, sizeof *un);
                un->kind = LANG_EXPR_UNARY;
                un->line = v[i].line;
                un->col = v[i].col;
                un->u.unary.op = "-";
                un->u.unary.operand = num;
                op->disp = un;
            } else {
                op->disp = num;
            }
            op->disp_has_symbol = false;
            if (!op->width && !a->asm86_no_width) {
                op->width = fv->elem_width;
            }
            return true;
        }
    }
    if (a->asm86 && !a->asm86_branch &&
        ((op->width > 0 && expr_has_symbol(a, e)) || asm86_expr_refs_data_label(a, e))) {
        op->kind = OP_MEM;
        op->scale = 1;
        op->disp = e;
        op->disp_has_symbol = expr_has_symbol(a, e);
        if (a->masm && a->bits == 64 && lang_fmt_is_obj(a->format) && op->disp_has_symbol &&
            !expr_has_wrt(e)) {
            op->rip_rel = true;
        }
        if (!op->width && !a->asm86_no_width) {
            op->width = asm86_width_of_expr(a, e);
        }
        return true;
    }
    op->kind = OP_IMM;
    op->imm = e;
    return true;
}

static bool parse_operand(Asm *a, const LangTok *v, size_t n, Operand *op) {
    memset(op, 0, sizeof *op);
    if (n == 0) {
        diag_error_c_at("AS053", a->file, 0, 0, "missing operand");
        return false;
    }
    op->line = v[0].line;
    op->col = v[0].col;

    size_t i = 0;
    int st = parse_operand_prefix(a, v, n, op, &i);
    if (st < 0) {
        return false;
    }
    if (st > 0) {
        return true;
    }
    st = parse_operand_mem(a, v, n, op, &i);
    if (st < 0) {
        return false;
    }
    if (st > 0) {
        return true;
    }
    /* 默认方言的宽度前缀本来只接内存操作数；ADR-0215 D4 对存在 STK
     * 形式的助记符（`push imm`）放开立即数，语义是操作数尺寸。寄存器
     * 操作数带前缀仍拒绝。 */
    if (op->width && !op->strict && !a->nasm && !a->asm86) {
        bool reglike = i < n && v[i].kind == LANG_TOK_IDENT &&
                       (x87_name_index(v[i].text) >= 0 || reg_lookup(v[i].text) != NULL);
        if (!a->imm_w_stk || reglike) {
            diag_error_c_at("AS055", a->file, v[0].line, v[0].col,
                            "size prefix requires a memory operand");
            return false;
        }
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
    st = parse_operand_reg(a, v, n, i, op);
    if (st < 0) {
        return false;
    }
    if (st > 0) {
        return true;
    }
    st = parse_operand_farptr(a, v, n, i, op);
    if (st < 0) {
        return false;
    }
    if (st > 0) {
        return true;
    }
    return parse_operand_imm(a, v, n, i, op);
}

/* 解析 {k1}..{k7}{z} 装饰符（EVEX 形式生效，匹配阶段限制）。
 * 语法：寄存器/内存操作数后可跟零或一个掩码 {kN}（N=1..7）与可选
 * {z}（零合并，必须与掩码同时出现）。 */
static bool parse_decorators(Asm *a, const LangTok *v, size_t *pi, size_t n, Operand *op) {
    size_t i = *pi;
    bool seen_mask = false, seen_z = false;

    while (i < n && is_punct(&v[i], "{")) {
        /* 收集到配对 '}' 的全部记号并拼接文本（如 rn-sae 词法上是
         * IDENT '-' IDENT 三个记号），再按整体文本识别。 */
        size_t j = i + 1;
        char buf[16];
        size_t blen = 0;
        while (j < n && !is_punct(&v[j], "}")) {
            for (const char *q = v[j].text; *q && blen + 1 < sizeof buf; q++) {
                buf[blen++] = *q;
            }
            j++;
        }
        if (j >= n) {
            diag_error_c_at("AS068", a->file, v[i].line, v[i].col, "unterminated decorator");
            return false;
        }
        buf[blen] = '\0';
        const LangTok *t = &v[i + 1];

        if (strcasecmp(buf, "z") == 0) {
            if (seen_z) {
                diag_error_c_at("AS069", a->file, t->line, t->col, "duplicate '{z}' decorator");
                return false;
            }
            seen_z = true;
        } else if (strncmp(buf, "1to", 3) == 0) {
            int bcst_n = 0;
            if (buf[3] >= '1' && buf[3] <= '9' && buf[4] == '\0') {
                bcst_n = buf[3] - '0';
            } else if (buf[3] >= '0' && buf[3] <= '9' && buf[4] >= '0' && buf[4] <= '9' &&
                       buf[5] == '\0') {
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
        } else if ((buf[0] == 'k' || buf[0] == 'K') && buf[1] >= '1' && buf[1] <= '7' &&
                   buf[2] == '\0') {
            if (seen_mask) {
                diag_error_c_at("AS071", a->file, t->line, t->col, "duplicate mask decorator");
                return false;
            }
            seen_mask = true;
            op->mask = buf[1] - '0';
        } else if (strcasecmp(buf, "k0") == 0) {
            diag_error_c_at("AS072", a->file, t->line, t->col,
                            "'{k0}' is not a valid mask operand");
            return false;
        } else if (strcasecmp(buf, "rn-sae") == 0 || strcasecmp(buf, "rd-sae") == 0 ||
                   strcasecmp(buf, "ru-sae") == 0 || strcasecmp(buf, "rz-sae") == 0) {
            if (op->rc) {
                diag_error_c_at("AS073", a->file, t->line, t->col, "duplicate rounding decorator");
                return false;
            }
            op->rc = (buf[1] == 'n' || buf[1] == 'N')   ? 1
                     : (buf[1] == 'd' || buf[1] == 'D') ? 2
                     : (buf[1] == 'u' || buf[1] == 'U') ? 3
                                                        : 4;
        } else if (strcasecmp(buf, "sae") == 0) {
            if (op->rc) {
                diag_error_c_at("AS073", a->file, t->line, t->col, "duplicate rounding decorator");
                return false;
            }
            op->rc = 5;
        } else {
            diag_error_c_at("AS074", a->file, t->line, t->col, "unknown decorator '{%s}'", buf);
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
static bool extract_tail_decorator(Asm *a, const LangTok *v, Slice *sl, size_t *pcount, int *rc,
                                   int *dline, int *dcol) {
    size_t count = *pcount;
    size_t at = count; /* == count 表示没有独立装饰符组 */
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
        diag_error_c_at("AS123", a->file, v[i].line, v[i].col, "unexpected token in decorator");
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
static bool take_dfv_prefix(Asm *a, const LangTok *v, size_t n, size_t *start) {
    *start = 0;
    if (n < 3 || !is_punct(&v[0], "{") || v[1].kind != LANG_TOK_IDENT ||
        strcasecmp(v[1].text, "dfv") != 0) {
        return true;
    }
    if (!is_punct(&v[2], "=")) {
        diag_error_c_at("AS271", a->file, v[2].line, v[2].col, "expected '=' in '{dfv=...}'");
        return false;
    }
    size_t j = 3;
    unsigned bits = 0;
    if (j < n && is_punct(&v[j], "}")) {
        j++;
    } else {
        for (;;) {
            if (j >= n || v[j].kind != LANG_TOK_IDENT) {
                diag_error_c_at("AS271", a->file, j < n ? v[j].line : v[0].line,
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
            diag_error_c_at("AS271", a->file, j < n ? v[j].line : v[0].line,
                            j < n ? v[j].col : v[0].col, "expected ',' or '}' in '{dfv=...}'");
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

bool parse_operands(Asm *a, const LangIrStmt *s, size_t body, OperandList *out) {
    out->n = 0;
    if (body >= s->n) {
        return true;
    }
    const LangTok *merged = NULL;
    size_t m = 0;
    bool merged_owned = false;
    if (!merge_local_refs(a, s->v + body, s->n - body, &merged, &m, &merged_owned)) {
        return false;
    }
    size_t begin = 0;
    bool ok = take_dfv_prefix(a, merged, m, &begin);
    Slice *slices = NULL;
    size_t count = 0;
    if (ok) {
        ok = split_operands(a, merged, m, begin, s->line, s->col, &slices, &count);
    }
    if (ok) {
        /* `{dfv=...}` 只允许在第一个操作数位置；take_dfv_prefix 只摘
         * 开头那个，剩下的花括号若仍是 dfv 就是放错了位置。 */
        for (size_t k = 0; k < count; k++) {
            size_t b = slices[k].start;
            size_t e = b + slices[k].len;
            if (e - b >= 3 && is_punct(&merged[b], "{") && merged[b + 1].kind == LANG_TOK_IDENT &&
                strcasecmp(merged[b + 1].text, "dfv") == 0 && is_punct(&merged[b + 2], "=")) {
                diag_error_c_at("AS272", a->file, merged[b].line, merged[b].col,
                                "'{dfv=...}' must be the first operand of "
                                "ccmp/ctest");
                ok = false;
                break;
            }
        }
    }
    int tail_rc = 0, tail_line = s->line, tail_col = s->col;
    if (ok && count > 0) {
        ok = extract_tail_decorator(a, merged, slices, &count, &tail_rc, &tail_line, &tail_col);
    }
    if (ok && count > 4) {
        diag_error_c_at("AS125", a->file, s->line, s->col, "too many operands");
        ok = false;
    }
    if (ok) {
        for (size_t k = 0; k < count; k++) {
            if (!parse_operand(a, merged + slices[k].start, slices[k].len, &out->ops[out->n])) {
                ok = false;
                break;
            }
            out->n++;
        }
    }
    if (ok && tail_rc) {
        if (out->ops[0].rc) {
            diag_error_c_at("AS073", a->file, tail_line, tail_col, "duplicate rounding decorator");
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
