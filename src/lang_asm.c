/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "lang_asm_cfi.h"
#include "lang_asm_internal.h"

#include "alloc.h"

/* lang_asm.c: 入口、两趟循环、语句分派、times、分支松弛与 spans 导出。 */

void *xmalloc(size_t n) { return tatum_xmalloc(n); }

void *xrealloc(void *p, size_t n) { return tatum_xrealloc(p, n); }

/* 是否对象模式（elf64 / win64）。对象模式的共同点是：允许未定义符号，
 * 未解析的引用要转成重定位，`org` 与 `global`/`extern` 之外的 flat-binary
 * 语义不适用。判据挂「是不是对象格式」而不是具体格式，新增格式（ADR-0045）
 * 才不会漏掉某一处。 */
bool lang_fmt_is_obj(LangAsmFormat f) { return f != LANG_FMT_BIN; }

/* 32 位对象格式（ADR-0048）：位宽、`[sym]` 语义与重定位表都与 64 位一套
 * 不同，凡是要按位宽分派的判断都走这里。 */
bool lang_fmt_is_obj32(LangAsmFormat f) {
    return f == LANG_FMT_ELF32 || f == LANG_FMT_WIN32 || f == LANG_FMT_MACHO32;
}

/* 供清单与诊断使用的格式名。 */
const char *lang_fmt_name(LangAsmFormat f) {
    switch (f) {
    case LANG_FMT_ELF64:
        return "elf64";
    case LANG_FMT_WIN64:
        return "win64";
    case LANG_FMT_MACHO64:
        return "macho64";
    case LANG_FMT_ELF32:
        return "elf32";
    case LANG_FMT_WIN32:
        return "win32";
    case LANG_FMT_MACHO32:
        return "macho32";
    case LANG_FMT_OMF:
        return "omf";
    default:
        return "bin";
    }
}

/* 递归找表达式里第一个「布局期查不到」的符号名（ADR-0073 D3）。
 *
 * `times` 的计数必须在放置这条语句时就确定，所以只能依赖 `$`、`$$` 与
 * 本语句之前已定义并已定址的标签。前向引用与未定义在符号表里都查不到，
 * 这里先扫出来报 `AS242` 并点名——让它们落到 `asm_eval` 的 `AS012`
 * 「undefined symbol」会丢掉「布局期」这层约束，读者无从知道该把定义
 * 前移还是改成常量。 */
const char *first_unresolved(const Asm *a, const LangExpr *e) {
    switch (e->kind) {
    case LANG_EXPR_IDENT: {
        /* NASM 的 `equ` 常量存在独立表里，但同样是布局期可求值的纯数值
         * （ADR-0085 D3；`times` 也受益）。 */
        int64_t dummy = 0;
        return asm_sym_find(a, e->u.text) || asm_equ_find(a, e->u.text, &dummy) ? NULL : e->u.text;
    }
    case LANG_EXPR_UNARY:
        return first_unresolved(a, e->u.unary.operand);
    case LANG_EXPR_WRT:
        return first_unresolved(a, e->u.wrt.expr);
    case LANG_EXPR_BINARY: {
        const char *r = first_unresolved(a, e->u.binary.lhs);
        return r ? r : first_unresolved(a, e->u.binary.rhs);
    }
    case LANG_EXPR_CALL:
        for (size_t i = 0; i < e->u.call.n_args; i++) {
            const char *r = first_unresolved(a, e->u.call.args[i]);
            if (r) {
                return r;
            }
        }
        return NULL;
    default:
        return NULL;
    }
}

/* body 不许是位置类伪指令或嵌套 times（ADR-0073 D5）：重复它们要么让
 * 节被切 N 次、要么让 `org` 被执行 N 次，语义都不成立。 */
static bool times_body_forbidden(const char *t) {
    return strcasecmp(t, "org") == 0 || strcasecmp(t, "section") == 0 ||
           strcasecmp(t, "align") == 0 || strcasecmp(t, "bits") == 0 || strcasecmp(t, "cpu") == 0 ||
           strcasecmp(t, "global") == 0 || strcasecmp(t, "extern") == 0 ||
           strcasecmp(t, "type") == 0 || strcasecmp(t, "common") == 0 ||
           strcasecmp(t, "reflect") == 0 || strcasecmp(t, "times") == 0;
}

/* `times <count> <statement>`（ADR-0073 D1 / D3 / D4 / D5）。
 *
 * 计数在布局期求值（允许 `$`、`$$` 与已定址标签），然后对同一条 body
 * 反复分派——第一趟只累加长度、第二趟写出字节，由 asm_body 内部按
 * `a->pass` 自行区分，这里不需要重复判断。清单仍按**一条语句**记
 * （调用方 asm_stmt 只在外层记一次），故 times 归布局类、不自增
 * insns/data，`stmts − insns − data` 的口径保持自洽。 */
static bool asm_times(Asm *a, const LangIrStmt *s, size_t body) {
    LangExpr *ce = NULL;
    size_t used = 0;
    if (!lang_parse_expr_prefix(a->file, s->v + body + 1, s->n - body - 1, &ce, &used)) {
        return false;
    }
    size_t b = body + 1 + used;
    if (b >= s->n) {
        diag_error_c_at("AS242", a->file, s->line, s->col,
                        "times requires a statement after the repeat count");
        lang_expr_free(ce);
        return false;
    }
    const LangTok *bh = &s->v[b];
    if (bh->kind != LANG_TOK_IDENT) {
        diag_error_c_at("AS242", a->file, bh->line, bh->col,
                        "times body must be a data directive or an "
                        "instruction, got '%s'",
                        bh->text);
        lang_expr_free(ce);
        return false;
    }
    if (times_body_forbidden(bh->text)) {
        diag_error_c_at("AS242", a->file, bh->line, bh->col,
                        "times cannot repeat '%s' (positional directive or "
                        "nested times)",
                        bh->text);
        lang_expr_free(ce);
        return false;
    }
    /* body 不得带标签：`times 2 lbl: nop` 会重复定义 lbl。 */
    if (b + 1 < s->n && s->v[b + 1].kind == LANG_TOK_PUNCT && strcmp(s->v[b + 1].text, ":") == 0) {
        diag_error_c_at("AS242", a->file, bh->line, bh->col, "times body must not carry a label");
        lang_expr_free(ce);
        return false;
    }
    const char *bad = first_unresolved(a, ce);
    if (bad) {
        diag_error_c_at("AS242", a->file, ce->line, ce->col,
                        "repeat count of times must be computable at layout "
                        "time; '%s' is not defined yet",
                        bad);
        lang_expr_free(ce);
        return false;
    }
    int64_t n = 0;
    bool ok = asm_eval(a, ce, &n, REF_ACC_ADDR);
    lang_expr_free(ce);
    if (!ok) {
        return false;
    }
    if (n < 0) {
        diag_error_c_at("AS243", a->file, s->line, s->col,
                        "repeat count of times cannot be negative (%lld)", (long long)n);
        return false;
    }
    a->seen_stmt = true;
    if (n == 0) {
        return true;
    }
    if (n > (int64_t)a->max_rep) {
        diag_error_c_at("AS243", a->file, s->line, s->col, "repeat count %lld exceeds limit %d",
                        (long long)n, a->max_rep);
        return false;
    }
    for (int64_t k = 0; k < n; k++) {
        if (!asm_body(a, s, b)) {
            return false;
        }
    }
    return true;
}

/* NASM 方括号伪指令（ADR-0208 / TC-294）：`[bits 64]` 一类写法只在
 * nasm 方言下识别。内层名字必须能映射到既有处理器；以首个 `]` 结束，
 * 其后不得再有记号（与 NASM 的 directive-garbage-eol 同判）。 */
static bool asm_bracket_directive(Asm *a, const LangIrStmt *s, size_t body) {
    size_t close = body + 1;
    while (close < s->n && strcmp(s->v[close].text, "]") != 0) {
        close++;
    }
    if (close >= s->n) {
        diag_error_c_at("AS277", a->file, s->v[body].line, s->v[body].col,
                        "unterminated bracket directive");
        return false;
    }
    if (close + 1 < s->n) {
        diag_error_c_at("AS277", a->file, s->v[close + 1].line, s->v[close + 1].col,
                        "garbage found after bracket directive");
        return false;
    }
    if (close == body + 1) {
        diag_error_c_at("AS277", a->file, s->v[body].line, s->v[body].col,
                        "empty bracket directive");
        return false;
    }
    const LangTok *name = &s->v[body + 1];
    static const char *const allowed[] = {
        "bits",    "org",      "section", "global",  "extern", "cpu",
        "default", "absolute", "list",    "warning", "map",
    };
    bool known = false;
    if (name->kind == LANG_TOK_IDENT) {
        for (size_t i = 0; i < sizeof allowed / sizeof allowed[0]; i++) {
            if (strcasecmp(name->text, allowed[i]) == 0) {
                known = true;
                break;
            }
        }
    }
    if (!known) {
        diag_error_c_at("AS277", a->file, name->line, name->col,
                        "unrecognized bracket directive '%s'", name->text);
        return false;
    }
    /* 只把「名字 + 参数」交给既有处理器；数组是原语句的切片，不拥有。 */
    LangIrStmt inner = {
        .v = (LangTok *)(s->v + body + 1),
        .n = close - body - 1,
        .line = name->line,
        .col = name->col,
        .owned = false,
    };
    return asm_body(a, &inner, 0);
}

bool asm_body(Asm *a, const LangIrStmt *s, size_t body) {
    const LangTok *head;
    const LangTok *vex_tok = NULL;  /* 首个选择前缀记号（三类共用） */
    const char *sel_name = "{vex}"; /* 诊断里点名用 */
    bool sel_vex = false;           /* 真 = 出现过 `{vex}`（只它能置
                                     * force_vex；`{evex}`/`{nf}` 走
                                     * a->enc_evex，两者互斥） */

    /* 语句级编码选择前缀（ADR-0143 的 `{vex}`、ADR-0174 的 `{evex}`/`{nf}`）。
     * 重复写与大小写均按 NASM 接受，故循环剥除；只记首个位置用于诊断。 */
    a->enc_evex = 0;
    a->enc_nf = 0;
    a->enc_rex2 = 0;
    a->enc_o64 = 0;
    a->enc_scc = -1;
    a->enc_dfv = 0;
    a->enc_dfv_set = 0;
    a->enc_mn = NULL;
    /* `{vex}` 仍是 NASM 方言专有（ADR-0143）；`{evex}`/`{nf}` 两种方言都收
     * ——它们与 `{k}`/`{z}` 一样是 tatum 自己的装饰符语法，反汇编输出必须
     * 能被默认方言重编回去（ADR-0174 D6 的往返要求）。 */
    for (;;) {
        {
            unsigned sel = head_prefix_at(s->v, s->n, body);
            if (!sel || ((sel & 1u) && !a->nasm)) {
                break;
            }
            if (!vex_tok) {
                vex_tok = &s->v[body];
                sel_name = (sel & 8u)   ? "{rex2}"
                           : (sel & 4u) ? "{nf}"
                           : (sel & 2u) ? "{evex}"
                                        : "{vex}";
            }
            if (sel & 1u) {
                sel_vex = true;
            }
            if (sel & 2u) {
                a->enc_evex = 1;
            }
            if (sel & 4u) {
                a->enc_nf = 1;
                a->enc_evex = 1;
            }
            if (sel & 8u) {
                a->enc_rex2 = 1;
            }
            body += 3;
        }
    }
    if (body >= s->n) {
        if (vex_tok) {
            diag_error_c_at("AS259", a->file, vex_tok->line, vex_tok->col,
                            "'%s' must directly precede an instruction", sel_name);
            return false;
        }
        return true;
    }
    head = &s->v[body];
    /* NASM 方括号伪指令（ADR-0208 / TC-294）：只在 nasm 方言下识别，
     * 默认方言仍按未知语句报 AS165。 */
    if (a->nasm && head->kind == LANG_TOK_PUNCT && strcmp(head->text, "[") == 0) {
        return asm_bracket_directive(a, s, body);
    }
    /* ADR-0282 D2：NASM 的 .cfi_* 族在 NASM 词法里是「点号 + 标识符」两个
     * 记号（点号是 PUNCT），这里按伪指令处理而不是标签。 */
    if (a->nasm && head->kind == LANG_TOK_PUNCT && strcmp(head->text, ".") == 0 &&
        body + 1 < s->n && s->v[body + 1].kind == LANG_TOK_IDENT &&
        lang_asm_cfi_word(s->v[body + 1].text)) {
        return lang_asm_cfi_stmt(a, s, body);
    }
    if (head->kind != LANG_TOK_IDENT) {
        if (!a->nasm && !a->asm86 && !a->masm && head->kind == LANG_TOK_PUNCT &&
            strcmp(head->text, "%") == 0) {
            /* 仅 tatum 方言给迁移提示：nasm/masm/asm86 下 `%` 是普通字符，
             * 出现在已展开输入里（--no-preprocess）只是普通语法错。 */
            diag_error_c_at("AS165", a->file, head->line, head->col,
                            "'%%' directives are not valid under --syntax=tatum; use '#' "
                            "meta-directives or pass --syntax=nasm");
            return false;
        }
        diag_error_c_at("AS165", a->file, head->line, head->col,
                        "expected label, directive or instruction, got '%s'", head->text);
        return false;
    }
    /* 带 `{vex}` 的语句不走伪指令分派：NASM 只允许它修饰可编出
     * VEX 形式的指令，`{vex} db 1` / `{vex} rep movsb` 都必须报错。 */
    if (vex_tok) {
        goto do_insn;
    }
    /* `times` 是语句前缀（ADR-0073 D1），必须在其它伪指令分支之前拦下：
     * 它的 body 可以是任何一条可重复语句，由 asm_times 再分派一次。 */
    if (strcasecmp(head->text, "times") == 0) {
        return asm_times(a, s, body);
    }
    /* 独立 o16/o32 前缀行（ADR-0168 D3）：NASM 允许前缀单独成句，只发
     * 前缀字节。判据与指令体的 want_size_prefix 同源——请求宽度不等于模式
     * 默认宽度才发 0x66；这是逐行行为，不把宽度状态带到下一句。 */
    if (body + 1 >= s->n &&
        (strcasecmp(head->text, "o16") == 0 || strcasecmp(head->text, "o32") == 0)) {
        int want = (strcasecmp(head->text, "o16") == 0) ? 2 : 4;
        int sec = sec_current(a);
        if (!check_nobits_write(a, s->line, s->col)) {
            return false;
        }
        if (want_size_prefix(a, want)) {
            if (a->abs_depth > 0) {
                diag_error_c_at("AS279", a->file, s->line, s->col,
                                "'%s' cannot emit bytes in absolute space", head->text);
                return false;
            }
            if (a->pass == 1) {
                a->secs[sec].size += 1;
            } else {
                sbuf_putc(&a->secs[sec].bytes, 0x66);
            }
        }
        a->cur_kind = LST_KIND_INSN;
        a->seen_stmt = true;
        return true;
    }
    /* `o64` 前缀（ADR-0249 D1）：修饰指令（`o64 sysret`）或独立成句。
     * 与 o16/o32 不同，o64 只在长模式合法（16/32 位复用 AS185），且恒为
     * REX.W（0x48）——没有「等于模式默认宽度即省略」的豁免。 */
    if (strcasecmp(head->text, "o64") == 0) {
        if (a->bits != 64) {
            diag_error_c_at("AS185", a->file, head->line, head->col,
                            "64-bit operand is not available in %d-bit mode", a->bits);
            return false;
        }
        if (body + 1 >= s->n) {
            /* 独立成句：只发 0x48。 */
            if (!check_nobits_write(a, s->line, s->col)) {
                return false;
            }
            if (a->abs_depth > 0) {
                diag_error_c_at("AS279", a->file, s->line, s->col,
                                "'o64' cannot emit bytes in absolute space");
                return false;
            }
            int osec = sec_current(a);
            if (a->pass == 1) {
                a->secs[osec].size += 1;
            } else {
                sbuf_putc(&a->secs[osec].bytes, 0x48);
            }
            a->cur_kind = LST_KIND_INSN;
            a->seen_stmt = true;
            return true;
        }
        /* 修饰指令：置 enc_o64，剥掉前缀后落到下方指令分派。 */
        a->enc_o64 = 1;
        body += 1;
        head = &s->v[body];
        goto do_insn;
    }
    /* NASM 方言的 `name equ expr`（无冒号，ADR-0074 D3）。 */
    if (a->nasm && body + 1 < s->n && s->v[body + 1].kind == LANG_TOK_IDENT &&
        strcasecmp(s->v[body + 1].text, "equ") == 0) {
        return asm_equ(a, s, body);
    }
    /* struc 是绝对偏移上下文，没有位置可写（NASM 同样拒绝：绝对段不能
     * 发射数据）。`res*`、`equ`、标签与 struc 自己的伪指令不受影响。 */
    if (a->struc_depth > 0 &&
        (is_data_directive(head->text) || (is_wide_data_directive(head->text) && body + 1 < s->n) ||
         strcasecmp(head->text, "float") == 0 || strcasecmp(head->text, "double") == 0 ||
         strcasecmp(head->text, "incbin") == 0 || strcasecmp(head->text, "align") == 0)) {
        diag_error_c_at("AS247", a->file, s->line, s->col,
                        "'%s' cannot emit bytes inside a struc definition", head->text);
        return false;
    }
    /* NASM 绝对空间不能发射字节（ADR-0209 D3）。空数据声明不产字节，故
     * 只拦「带操作数」的写法；`align`/`alignb` 由 asm_align_ex 按是否
     * 需要填充分别报错与推进。 */
    if (a->abs_depth > 0) {
        bool emits = false;
        if (body + 1 < s->n) {
            emits = is_data_directive(head->text) || is_wide_data_directive(head->text) ||
                    strcasecmp(head->text, "float") == 0 || strcasecmp(head->text, "double") == 0;
        }
        if (!a->asm86 && !a->masm && strcasecmp(head->text, "incbin") == 0) {
            emits = true;
        }
        if (emits) {
            diag_error_c_at("AS279", a->file, s->line, s->col,
                            "'%s' cannot emit bytes in absolute space", head->text);
            return false;
        }
    }
    if (strcasecmp(head->text, "group") == 0) {
        bool ok2 = asm_group(a, s, body + 1);
        a->seen_stmt = true;
        return ok2;
    }
    if (strcasecmp(head->text, "global") == 0) {
        bool ok2 = asm_global_extern(a, s, body + 1, true);
        a->seen_stmt = true;
        return ok2;
    }
    if (strcasecmp(head->text, "extern") == 0) {
        bool ok2 = asm_global_extern(a, s, body + 1, false);
        a->seen_stmt = true;
        return ok2;
    }
    if (strcasecmp(head->text, "common") == 0) {
        bool ok2 = asm_common(a, s, body + 1);
        a->seen_stmt = true;
        return ok2;
    }
    if (strcasecmp(head->text, "type") == 0) {
        bool ok2 = asm_symbol_type(a, s, body + 1);
        a->seen_stmt = true;
        return ok2;
    }
    /* 宽数据伪指令（ADR-0168 D1、ADR-0198）：空写法产 0 字节且保持
     * 「无输出语句」口径；带操作数交给 asm_data——字符串按元素宽度补零，
     * 整数与浮点初值按 NASM 的接受面拒绝（AS275/AS276）。 */
    if (is_wide_data_directive(head->text)) {
        if (body + 1 >= s->n) {
            return true;
        }
        char canon[3];
        canon[0] = 'd';
        canon[1] = (char)(head->text[1] | 0x20);
        canon[2] = '\0';
        bool ok2 = asm_data(a, s, body + 1, canon, data_width(head->text));
        a->cur_kind = LST_KIND_DATA;
        a->seen_stmt = true;
        return ok2;
    }
    if (is_data_directive(head->text)) {
        /* 错误信息使用小写规范名 */
        char canon[3];
        canon[0] = 'd';
        canon[1] = (char)(head->text[1] | 0x20);
        canon[2] = '\0';
        bool ok2 = asm_data(a, s, body + 1, canon, data_width(head->text));
        a->cur_kind = LST_KIND_DATA;
        a->seen_stmt = true;
        return ok2;
    }
    if (strcasecmp(head->text, "float") == 0) {
        bool ok2 = asm_float_data(a, s, body + 1, 4, "float");
        a->cur_kind = LST_KIND_DATA;
        a->seen_stmt = true;
        return ok2;
    }
    if (strcasecmp(head->text, "double") == 0) {
        bool ok2 = asm_float_data(a, s, body + 1, 8, "double");
        a->cur_kind = LST_KIND_DATA;
        a->seen_stmt = true;
        return ok2;
    }
    /* ADR-0085 / ADR-0266: incbin is enabled in native tatum and nasm dialects. */
    if (!a->asm86 && !a->masm && strcasecmp(head->text, "incbin") == 0) {
        bool ok2 = asm_incbin(a, s, body + 1);
        a->cur_kind = LST_KIND_DATA;
        a->seen_stmt = true;
        return ok2;
    }
    if (strcasecmp(head->text, "org") == 0) {
        bool ok2 = asm_org(a, s, body + 1);
        a->seen_stmt = true;
        return ok2;
    }
    if (a->nasm && strcasecmp(head->text, "absolute") == 0) {
        bool ok2 = asm_absolute(a, s, body + 1);
        a->seen_stmt = true;
        return ok2;
    }
    /* 这三个伪指令不产生位置/字节，不算「已处理汇编语句」——否则后面的
     * `org` 会被 `AS142` 拒绝（NASM 允许 `[map]`/`[list]`/`[warning]` 在
     * `org` 之前）。 */
    if (a->nasm && strcasecmp(head->text, "list") == 0) {
        return asm_list(a, s, body + 1);
    }
    if (a->nasm && strcasecmp(head->text, "warning") == 0) {
        return asm_warning(a, s, body + 1);
    }
    if (a->nasm && strcasecmp(head->text, "map") == 0) {
        return asm_map(a, s, body + 1);
    }
    if (strcasecmp(head->text, "section") == 0) {
        bool ok2 = asm_section(a, s, body + 1);
        a->seen_stmt = true;
        return ok2;
    }
    /* reflect 元数据（ADR-0251）：默认 tatum 方言专有，其他方言仍按未知语句
     * 报 AS121。 */
    if (!a->nasm && !a->asm86 && !a->masm && strcasecmp(head->text, "reflect") == 0) {
        a->cur_kind = LST_KIND_DATA;
        return asm_reflect(a, s, body + 1);
    }
    if (strcasecmp(head->text, "align") == 0) {
        bool ok2 = asm_align(a, s, body + 1);
        a->seen_stmt = true;
        return ok2;
    }
    if (a->nasm && strcasecmp(head->text, "alignb") == 0) {
        bool ok2 = asm_alignb(a, s, body + 1);
        a->seen_stmt = true;
        return ok2;
    }
    if (a->nasm && strcasecmp(head->text, "sectalign") == 0) {
        bool ok2 = asm_sectalign(a, s, body + 1);
        a->seen_stmt = true;
        return ok2;
    }
    if (a->nasm && strcasecmp(head->text, "default") == 0) {
        /* 位置类指令：带标签前缀时才参与 org 位置检查（同 bits）。 */
        if (body > 0) {
            a->seen_stmt = true;
        }
        return asm_default(a, s, body + 1);
    }
    /* NASM 的 struc 一族（ADR-0074 D8 / TC-109）：只在 nasm 方言下认，
     * 默认方言里 `struc foo` 仍按未知语句报错，不悄悄改语义。 */
    if (a->nasm && strcasecmp(head->text, "struc") == 0) {
        return asm_struc(a, s, body);
    }
    if (a->nasm && strcasecmp(head->text, "endstruc") == 0) {
        return asm_endstruc(a, s);
    }
    if (a->nasm && strcasecmp(head->text, "istruc") == 0) {
        return asm_istruc(a, s, body);
    }
    if (a->nasm && strcasecmp(head->text, "at") == 0) {
        return asm_at(a, s, body);
    }
    if (a->nasm && strcasecmp(head->text, "iend") == 0) {
        return asm_iend(a, s);
    }
    if (is_res_directive(head->text)) {
        char canon[5];
        snprintf(canon, sizeof canon, "res%c", (char)(head->text[3] | 0x20));
        bool ok2 = asm_res(a, s, body + 1, canon, res_width(head->text));
        a->seen_stmt = true;
        return ok2;
    }
    if (strcasecmp(head->text, "bits") == 0) {
        /* bits 不产生输出；带标签前缀时仍按普通语句参与 org 位置检查。 */
        if (body > 0) {
            a->seen_stmt = true;
        }
        return asm_bits(a, s, body + 1);
    }
    if (strcasecmp(head->text, "cpu") == 0) {
        /* cpu 不产生输出；带标签前缀时仍按普通语句参与 org 位置检查。 */
        if (body > 0) {
            a->seen_stmt = true;
        }
        return asm_cpu(a, s, body + 1);
    }

do_insn:
    if (vex_tok) {
        if (nasm_directive_or_prefix_word(head->text)) {
            diag_error_c_at("AS259", a->file, vex_tok->line, vex_tok->col,
                            "'%s' must directly precede an instruction", sel_name);
            return false;
        }
    }
    if (a->struc_depth > 0) {
        diag_error_c_at("AS247", a->file, s->line, s->col,
                        "instructions cannot be used inside a struc "
                        "definition");
        return false;
    }
    if (a->abs_depth > 0) {
        diag_error_c_at("AS279", a->file, s->line, s->col,
                        "'%s' cannot emit bytes in absolute space", head->text);
        return false;
    }
    int sec = sec_current(a);
    if (!check_nobits_write(a, s->line, s->col)) {
        return false;
    }
    if (a->masm && a->masm_frame.active && !a->masm_frame.prologue_emitted) {
        masm_ensure_prologue(a);
    }
    a->cur_kind = LST_KIND_INSN;
    SBuf tmp;
    sbuf_init(&tmp);
    a->nop_after = 0;
    bool ok2 = encode_insn(a, s, body, &tmp, sel_vex, vex_tok ? vex_tok->line : 0,
                           vex_tok ? vex_tok->col : 0);
    if (ok2) {
        bool extra_nop = false;
        if (a->pass == 1) {
            if (a->nop_after) {
                asm86_extra_nop_add(a, a->cur_index);
                extra_nop = true;
            }
        } else if (asm86_extra_nop_has(a, a->cur_index)) {
            extra_nop = true; /* 第一趟已登记：补 0x90，保持地址与两趟一致 */
        }
        if (extra_nop) {
            put8(&tmp, 0x90);
        }
        if (a->pass == 1) {
            a->secs[sec].size += (uint64_t)tmp.len;
        } else if (tmp.len > 0) {
            if (a->asm86) {
                asm86_mark_init(&a->secs[sec], a->secs[sec].bytes.len);
            }
            sbuf_putn(&a->secs[sec].bytes, tmp.data, tmp.len);
        }
    }
    sbuf_free(&tmp);
    a->seen_stmt = true;
    return ok2;
}

/* 一条语句的入口：剥掉标签前缀后交给 asm_body。
 *
 * 默认「布局类」：只有真正编码指令的那条路改成 INSN。写漏一个布局分支的
 * 后果是少算一条指令（总量对不上时能发现），反过来多算一条就查不出来了
 * （ADR-0060 D3 / TC-091）。 */
static bool asm_stmt_inner(Asm *a, const LangIrStmt *s) {
    bool ok = true;
    a->cur_kind = LST_KIND_OTHER;
    /* #assert is zero-byte (ADR-0250 D3): pass 1 records its position for
     * `$`/`$$` (in asm_pass); the condition is evaluated after pass 2. */
    if (s->is_assert) {
        a->seen_stmt = true;
        return true;
    }
    /* 只有指令发射期才有「形式的访问串」；数据伪指令、分支目标、计数
     * 表达式里的引用一律按 `A`（取地址/取值）记（ADR-0065 D4）。 */
    a->cur_ol = NULL;
    a->cur_acc = 0;
    if (a->asm86) {
        bool handled = false;
        bool aok = asm86_stmt(a, s, &handled);
        if (handled) {
            return aok;
        }
    }
    size_t body = asm_labels(a, s, &ok);
    if (!ok) {
        return false;
    }
    if (body == s->n) {
        a->seen_stmt = true; /* 纯标签语句 */
        return true;
    }
    return asm_body(a, s, body);
}

/* 段内当前位置：第一趟看累计长度，第二趟看已写出的字节数。
 * 两者对同一语句应一致（布局已在前一趟定好），nobits 段第二趟不写出
 * 字节，位置信息只由第一趟提供。 */
uint64_t stmt_pos(const Asm *a, int sec) {
    if (sec < 0) {
        return 0;
    }
    return (a->pass == 1) ? a->secs[sec].size : a->secs[sec].bytes.len;
}

/* 记录一条语句的清单信息（want_list 为假时不做任何事）。 */
static bool asm_stmt(Asm *a, const LangIrStmt *s) {
    if (!a->want_list) {
        return asm_stmt_inner(a, s);
    }

    int sec0 = a->cur;
    uint64_t pos0 = stmt_pos(a, sec0);
    /* 可见性按语句开始时的 `[list]` 状态采样（ADR-0210 D3）：`[list -]`
     * 自己仍列出，`[list +]` 自己仍隐藏。 */
    bool listed0 = a->list_on;
    bool ok = asm_stmt_inner(a, s);
    if (!ok) {
        return false;
    }

    LstRec *r = &a->list[a->cur_index];
    int sec1 = a->cur;
    uint64_t pos1 = stmt_pos(a, sec1);
    /* 语句开始时还没有段（第一条产生输出的语句会建默认段）：从新段起点算，
     * 否则会把本语句自己写出的字节算成本语句的起始偏移。 */
    uint64_t off = (sec0 < 0) ? 0 : (sec1 == sec0 ? pos0 : pos1);
    if (a->pass == 1) {
        r->sec = sec1;
        r->off = off;
        r->size = pos1 - off;
        r->base = a->org_base;
    } else {
        r->b_off = off;
        r->b_len = (uint32_t)(pos1 - off);
    }
    r->kind = a->cur_kind;
    r->listed = listed0;
    return true;
}

static bool asm_pass(Asm *a, LangIr *ir) {
    const char *primary_file = a->file;
    for (size_t i = 0; i < ir->n; i++) {
        /* 第二趟跳过第一趟已报过错的语句：否则同一条错误会输出两次。 */
        if (a->pass == 2 && a->failed_stmt && a->failed_stmt[i]) {
            continue;
        }
        if (a->pass == 1 && ir->v[i].is_assert) {
            /* Record the assertion position without creating a section: an
             * assertion before any section directive belongs to default ".text"
             * at offset 0. */
            ir->v[i].assert_sec = a->cur;
            ir->v[i].assert_off = a->cur >= 0 ? a->secs[a->cur].size : 0;
        }
        a->cur_index = i;
        a->file = ir->v[i].file ? ir->v[i].file : primary_file;
        lang_exp_set_active(ir, ir->v[i].exp_id);
        bool stmt_ok = asm_stmt(a, &ir->v[i]);
        lang_exp_set_active(NULL, 0);
        if (!stmt_ok) {
            if (a->failed_stmt) {
                a->failed_stmt[i] = true;
            }
            /* 恢复（ADR-0039 D5）：两趟都继续收错（第一趟收编码/操作数类、
             * 第二趟收值与未定义符号类）。失败语句不推进 sec.size——指令走
             * 临时 SBuf，失败即 0 字节。 */
            if (diag_over_limit()) {
                a->file = primary_file;
                return false;
            }
            continue;
        }
    }
    a->file = primary_file;
    /* 绝对空间状态只在一趟内有效：松弛的分支求值发生在整趟之后，残留的
     * abs_depth 会把 `$`/`$$` 误算成绝对位置（ADR-0209 D7）。 */
    a->abs_depth = 0;
    a->abs_base = 0;
    a->abs_off = 0;
    a->masm_frame.active = false;
    a->masm_frame.has_frame = false;
    a->masm_frame.prologue_emitted = false;
    a->masm_frame.n_vars = 0;
    a->masm_frame.n_uses = 0;
    a->n_masm_hll = 0;
    a->masm_hll_id = 0;
    lang_exp_set_active(NULL, 0);
    return true;
}

bool asm_encode_synthetic(Asm *a, const LangTok *v, size_t n, int line, int col) {
    LangIrStmt syn = {0};
    syn.v = (LangTok *)v;
    syn.n = n;
    syn.line = line;
    syn.col = col;
    return asm_body(a, &syn, 0);
}

/* 分配段输出偏移：bin 按首次出现顺序拼接；elf64 节偏移从 0 开始
 * （地址由链接器决定，符号值 = 节内偏移）。 */
static void assign_file_off(Asm *a) {
    uint64_t off = 0;
    for (size_t k = 0; k < a->n_secs; k++) {
        /* ASM86 绝对段各自独立编址：符号值与 `$` 都是段内偏移，
         * 因此文件拼接偏移保持 0（ADR-0162 D2）。 */
        a->secs[k].file_off = a->asm86 ? 0 : (lang_fmt_is_obj(a->format) ? 0 : off);
        if (!a->asm86) {
            off += a->secs[k].size;
        }
    }
}

/* 表达式是否引用 extern（符号不在定义表；非法符号由正式趟报错）。 */
bool expr_refs_extern(const Asm *a, const LangExpr *e) {
    switch (e->kind) {
    case LANG_EXPR_IDENT:
        return asm_sym_find(a, e->u.text) == NULL;
    case LANG_EXPR_WRT:
        /* `call/jmp sym wrt ..gotpc` 的左侧仍是外部符号判定的对象；
         * 漏掉这一支会把带修饰的外部目标误判成本地标签（ADR-0090）。 */
        return expr_refs_extern(a, e->u.wrt.expr);
    case LANG_EXPR_UNARY:
        return expr_refs_extern(a, e->u.unary.operand);
    case LANG_EXPR_BINARY:
        return expr_refs_extern(a, e->u.binary.lhs) || expr_refs_extern(a, e->u.binary.rhs);
    default:
        return false;
    }
}

/* 判定分支位移：逐个检查 short 分支的目标是否落在 rel8 内，放不下就升级
 * 布局（单调增长，保证收敛）：cpu 有 386 时升级为近分支（1），没有时升级
 * 为展开（2，短跳 + jmp rel16）。*changed 表示本轮是否新增了非短分支。 */
static bool relax_check_branches(Asm *a, const LangIr *ir, int *branch_near, bool *changed) {
    bool ok = true;

    *changed = false;
    /* 目标表达式中的 `$` 必须按分支自身位置求值（与第二趟一致），
     * 而不是 asm_pass 结束后 a->cur 指向的节末尾。 */
    a->has_cur_override = true;
    for (size_t k = 0; k < a->n_branches; k++) {
        const BranchRec *rec = &a->branches[k];
        if (branch_near[rec->stmt] != 0) {
            continue;
        }
        /* elf64：extern 目标固定 near（链接期才知距离） */
        if (lang_fmt_is_obj(a->format) && expr_refs_extern(a, rec->target)) {
            branch_near[rec->stmt] = 1;
            *changed = true;
            continue;
        }
        a->cur_override = (int64_t)(a->org_base + a->secs[rec->sec].file_off + rec->off);
        int64_t target;
        bool bound = ir && rec->stmt < ir->n;
        lang_exp_set_active(ir, bound ? ir->v[rec->stmt].exp_id : 0);
        bool eval_ok = asm_eval(a, rec->target, &target, REF_ACC_ADDR);
        lang_exp_set_active(NULL, 0);
        if (!eval_ok) {
            /* 恢复（ADR-0039 D5）：累计而不是首错返回，让同一轮里的
             * 多个未定义分支目标一次报全。 */
            ok = false;
            continue;
        }
        uint64_t insn_addr = a->org_base + a->secs[rec->sec].file_off + rec->off;
        int64_t next = (int64_t)insn_addr + (int64_t)rec->size;
        int64_t disp = target - next;
        if (!value_fits(disp, 8, true)) {
            /* 有 386 就升级成 0F 8x 的近分支；没有就展开成短跳 + rel16。 */
            branch_near[rec->stmt] = rec->expand ? 2 : 1;
            *changed = true;
        }
    }
    return ok;
}

/* ASM86 相位决策（ADR-0162 D3）：第一趟把所有前向 `JMP` 记成 3 字节相位槽，
 * 这里按「目标标签与分支语句是否同一 PROC/ENDP 段」决定第二趟的定形：
 * 同段用 `EB rel8 90`（branch_near = 3），跨段用 `E9 rel16`（= 1）。目标在
 * 整趟结束时仍不是已定义标签（例如 EQU 常量）时同样按近分支，与第一趟的
 * 3 字节占位保持一致。显式 `SHORT`/`NEAR` 不进入相位表。 */
static void asm86_phase_check(Asm *a, int *branch_near, bool *changed) {
    if (!a->compat_asm86 || !branch_near) {
        return;
    }
    for (size_t k = 0; k < a->n_phase; k++) {
        size_t stmt = a->phase[k].stmt;
        int want = (asm86_epoch_find(a, a->phase[k].name) == a->phase[k].epoch) ? 3 : 1;
        if (branch_near[stmt] != want) {
            branch_near[stmt] = want;
            *changed = true;
        }
    }
}

/* 分配并初始化清单记录表。`sec` 一律置 -1（尚未进入任何段）而不是 memset
 * 的 0：0 是个合法段号，而第一趟失败的语句（ADR-0039 D5 继续收错之后可能
 * 出现）记录就停在初值上——渲染时拿 `a->secs[0]` 取段名，若连第一段都还没
 * 建出来就会解引用 NULL。 */
static LstRec *list_new(size_t nstmt) {
    LstRec *list = (LstRec *)xmalloc(nstmt * sizeof *list);

    memset(list, 0, nstmt * sizeof *list);
    for (size_t i = 0; i < nstmt; i++) {
        list[i].sec = -1;
    }
    return list;
}

/* 松弛一轮：建 Asm、跑一次完整的第一趟、定节偏移，再判定分支位移。
 *
 * 这一轮产出的布局**可能是最终布局**（`*changed` 为假时），所以 Asm 交给
 * 调用方而不是就地销毁：末轮直接当第一趟用（ADR-0036）。清单与 xref 也
 * 必须在这一轮内就绪，否则复用时清单没有语句地址。 */
static bool relax_step(const char *file, LangPool *pool, LangIr *ir, int *branch_near,
                       bool *failed_stmt, LangAsmFormat format, int number_overflow, int max_rep,
                       int nasm, int asm86, int masm, int compat_asm86, int opt_level,
                       int bin_gap_fill, const char *const *include_dirs, int n_include_dirs,
                       bool want_list, bool *changed, Asm *out) {
    asm_init(out, file, pool, branch_near, failed_stmt, format, number_overflow, max_rep, nasm,
             asm86 || masm, masm, compat_asm86, opt_level, bin_gap_fill, include_dirs,
             n_include_dirs);
    out->collect_branches = true;
    out->pass = 1;
    if (want_list) {
        out->want_list = true;
        out->list = list_new(ir->n ? ir->n : 1);
    }

    *changed = false;
    if (!asm_pass(out, ir)) {
        return false;
    }
    assign_file_off(out);
    /* ASM86 相位槽先定形（前向 JMP 恒为 3 字节），再让默认松弛处理其余
     * 分支；两者都写 branch_near，相位槽用 3 与默认的 0/1/2 区分。 */
    asm86_phase_check(out, branch_near, changed);
    bool rel_changed = false;
    if (!relax_check_branches(out, ir, branch_near, &rel_changed)) {
        return false;
    }
    *changed = *changed || rel_changed;
    return true;
}

void lang_asm_spans_free(LangAsmSpans *spans) {
    if (!spans) {
        return;
    }
    for (size_t i = 0; i < spans->n; i++) {
        free((void *)spans->v[i].bytes);
    }
    free(spans->v);
    spans->v = NULL;
    spans->n = 0;
    spans->cap = 0;
}

static void spans_push(LangAsmSpans *spans, const LangAsmSpan *sp) {
    if (spans->n == spans->cap) {
        size_t ncap = spans->cap ? spans->cap * 2 : 64;
        LangAsmSpan *nv = (LangAsmSpan *)realloc(spans->v, ncap * sizeof *nv);
        if (!nv) {
            diag_oom();
        }
        spans->v = nv;
        spans->cap = ncap;
    }
    spans->v[spans->n++] = *sp;
}

/* 逐语句导出地址与字节（ADR-0052 D5）。
 *
 * 数据源是与 `-l` 清单同一份 LstRec，所以 addr 与清单地址列同算法，
 * 不需要再解析清单文本。字节来自 obj 的节缓冲（asm_finalize_obj 已把节
 * 缓冲所有权移交 obj，节下标在两侧一致——reloc 转换同样依赖这一点），
 * 但**复制一份**给调用方：上层往往马上 lang_obj_free，指针不能借用。
 * 语句不产出字节时只填 line/sec，addr 留 0、len 取 0。 */
static void collect_spans(const Asm *a, const LangObj *obj, const LangIr *ir, LangAsmSpans *spans) {
    for (size_t i = 0; i < ir->n; i++) {
        const LstRec *r = &a->list[i];
        LangAsmSpan sp;

        sp.line = ir->v[i].line;
        sp.sec = r->sec;
        sp.sec_off = r->b_off;
        sp.addr = 0;
        sp.len = 0;
        sp.bytes = NULL;
        if (r->sec >= 0 && (size_t)r->sec < a->n_secs) {
            sp.addr = a->org_base + a->secs[r->sec].file_off + r->off;
            if (r->b_len > 0 && (size_t)r->sec < obj->n_secs) {
                unsigned char *copy = (unsigned char *)malloc(r->b_len);
                if (!copy) {
                    diag_oom();
                }
                memcpy(copy, obj->secs[r->sec].bytes.data + r->b_off, r->b_len);
                sp.len = r->b_len;
                sp.bytes = copy;
            }
        }
        spans_push(spans, &sp);
    }
}

/* MASM 匿名标号（ADR-0231 D5、TC-327）：`@@:` 定义与 `@F`/`@B` 引用按
 * 源序改写为唯一名 `@@00001`…。`@@` 依次编号 n，`@F` 指向 n+1、`@B`
 * 指向 n；源序一趟即可确定，因此前向 `@F` 不需要相位机制。改写后源里
 * 不再有 `@@`/`@F`/`@B` 记号，重复调用是空操作。
 *
 * 名字带 5 位十进制：用户自己写 `@@00001` 才会撞名，MASM 语义里 `@@`
 * 是保留标号，这种写法本就没有定义。 */
static bool anon_tok(const LangTok *t, const char *name) {
    return t->kind == LANG_TOK_IDENT && strcasecmp(t->text, name) == 0;
}

static void anon_intern(LangPool *pool, unsigned n, const char **out) {
    char buf[16];
    int len = snprintf(buf, sizeof buf, "@@%05u", n);
    *out = lang_pool_intern(pool, buf, (size_t)len);
}

static bool masm_rewrite_anon(const char *file, LangIr *ir, LangPool *pool) {
    unsigned total = 0;
    for (size_t i = 0; i < ir->n; i++) {
        for (size_t j = 0; j < ir->v[i].n; j++) {
            if (anon_tok(&ir->v[i].v[j], "@@")) {
                total++;
            }
        }
    }
    unsigned n = 0;
    bool ok = true;
    for (size_t i = 0; i < ir->n; i++) {
        LangTok *v = ir->v[i].v;
        for (size_t j = 0; j < ir->v[i].n; j++) {
            if (v[j].kind != LANG_TOK_IDENT) {
                continue;
            }
            if (strcmp(v[j].text, "@@") == 0) {
                n++;
                anon_intern(pool, n, &v[j].text);
            } else if (strcasecmp(v[j].text, "@f") == 0) {
                if (n >= total) {
                    diag_error_c_at("AS012", file, v[j].line, v[j].col, "undefined symbol '@F'");
                    ok = false;
                } else {
                    anon_intern(pool, n + 1, &v[j].text);
                }
            } else if (strcasecmp(v[j].text, "@b") == 0) {
                if (n == 0) {
                    diag_error_c_at("AS012", file, v[j].line, v[j].col, "undefined symbol '@B'");
                    ok = false;
                } else {
                    anon_intern(pool, n, &v[j].text);
                }
            }
        }
    }
    return ok;
}

bool lang_asm_assemble(const char *file, LangIr *ir, const LangAsmOptions *opt, LangPool *pool,
                       LangObj *obj) {
    size_t nstmt = ir->n ? ir->n : 1;
    /* `%pragma macho subsections_via_symbols`（ADR-0094 D2）：NASM 在这个
     * pragma 里同时关掉 jmp-match，`jmp`/`jcc` 一律按近形发射、不再缩短。
     * 实现上把松弛表的初值写成 1（近形）——`relax_check_branches()` 见到
     * 非 0 就整条跳过，于是既不升级也不降级。显式 `short`/`near`
     * （`br_dist`）在 `emit_branch_form()` 里先于本表判定，`call` 与
     * `loop`/`jcxz` 一族不走本表，两者都不受影响（实测见 ADR-0094 §2.4）。 */
    bool ssvs = opt && opt->macho_subsections_via_symbols != 0;
    /* MASM 匿名标号在进入两趟之前改写一次（ADR-0231 D5、TC-327）。 */
    lang_exp_set_active(NULL, 0);
    if (opt && opt->masm && !masm_rewrite_anon(file, ir, pool)) {
        return false;
    }
    int *branch_near = (int *)xmalloc(nstmt * sizeof *branch_near);
    for (size_t i = 0; i < nstmt; i++) {
        branch_near[i] = ssvs ? 1 : 0;
    }
    /* 第一趟报过错的语句：第二趟跳过，避免重复诊断（ADR-0039 D5）。 */
    bool *failed_stmt = (bool *)xmalloc(nstmt * sizeof *failed_stmt);
    memset(failed_stmt, 0, nstmt * sizeof *failed_stmt);

    /* -O1（档 2）与 `--branch-relax none` 一样固定近形：不建松弛表，
     * `jmp`/`jcc` 都发近分支；显式 `short` 仍短（ADR-0213 D2/D4）。 */
    bool relax = !(opt && opt->branch_relax == 1) && !(opt && opt->opt_level == TATUM_OPT_IMM);
    LangAsmFormat format = opt ? opt->format : LANG_FMT_BIN;
    int overflow = opt ? opt->number_overflow : 0;
    /* `times` 的重复上限（ADR-0073 D4）：与 `%rep` 共用 `--max-rep`，
     * 0 表示调用方没给，用公共默认（TATUM_DEFAULT_MAX_REP）。 */
    int max_rep_opt = opt ? opt->max_rep : 0;
    /* NASM 方言（ADR-0074 D3）：只改 equ/section/裸内存/align/d16 的语义。 */
    int nasm_opt = opt ? opt->nasm : 0;
    int asm86_opt = opt ? opt->asm86 : 0;
    int masm_opt = opt ? opt->masm : 0;
    int compat_opt = opt ? opt->compat_asm86 : 0;
    /* 编码择优档位（ADR-0213）：0 = 全择优、1 = -O0、2 = -O1。 */
    int opt_level_opt = opt ? opt->opt_level : 0;
    /* `--compat asm86` 下段内 `org` 空洞的填充字节：原 ASM86 用 0xFF
     * 补 `ORG` 前跳留下的空隙（1982 BIOS 的 0xE05A 处）。取 `--rom-fill`，
     * 只给 `--rom-size` 时为 0xFF；都没有则为 0（维持默认行为）。 */
    int gap_fill = 0;
    if (opt && opt->rom_fill_set) {
        gap_fill = opt->rom_fill & 0xFF;
    } else if (opt && opt->rom_size) {
        gap_fill = 0xFF;
    }
    /* `incbin` 的搜索目录（ADR-0085 D4），借用调用方数组。 */
    const char *const *incdirs = opt ? opt->include_dirs : NULL;
    int n_incdirs = opt ? opt->n_include_dirs : 0;
    SBuf *listing = opt ? opt->listing : NULL;
    LangAsmSpans *spans = opt ? opt->spans : NULL;
    /* 清单与逐语句字节共用同一份布局记录：任一方需要就打开收集。 */
    bool want_list = listing != NULL || spans != NULL;
    bool ok = true;
    bool have_layout = false; /* 松弛末轮的 Asm 已在 a 里 */
    /* 错误基线：第一趟恢复后据此判断「本轮是否新增错误」（ADR-0039 D5）。 */
    int errs0 = diag_error_count();
    /* 全零的 Asm 可以安全 dispose（指针全 NULL、计数全 0）：失败路径上
     * 可能一轮都没跑完，最后仍要统一收尾。 */
    Asm a = {0};

    /* 松弛轮：收敛时末轮布局就是最终布局，直接留下当第一趟用（ADR-0036）。
     * 未收敛则销毁本轮重建；失败则整体失败。 */
    if (relax) {
        int rounds = 0;
        for (;;) {
            if (rounds++ >= 1000) {
                diag_error_c("AS238", file, 0, "branch relaxation did not converge");
                ok = false;
                break;
            }
            Asm cur;
            bool changed = false;
            if (!relax_step(file, pool, ir, branch_near, failed_stmt, format, overflow, max_rep_opt,
                            nasm_opt, asm86_opt, masm_opt, compat_opt, opt_level_opt, gap_fill,
                            incdirs, n_incdirs, want_list, &changed, &cur)) {
                asm_dispose(&cur);
                free(cur.list);
                ok = false;
                break;
            }
            /* 恢复（ADR-0039 D5）：这一轮已经报过错就不再松弛——松弛轮会
             * 反复重跑第一趟，继续下去只会把同一批错误重复 N 次。直接采用
             * 本轮布局去跑第二趟，把「值/符号」类错误也收进来。 */
            if (diag_error_count() > errs0) {
                a = cur;
                have_layout = true;
                break;
            }
            if (!changed) {
                a = cur;
                have_layout = true;
                break;
            }
            asm_dispose(&cur);
            free(cur.list);
        }
    }

    /* 没有可用布局（关掉松弛，或松弛没跑起来）：单独跑一次第一趟。 */
    if (ok && !have_layout) {
        asm_init(&a, file, pool, (relax || compat_opt) ? branch_near : NULL, failed_stmt, format,
                 overflow, max_rep_opt, nasm_opt, asm86_opt || masm_opt, masm_opt, compat_opt,
                 opt_level_opt, gap_fill, incdirs, n_incdirs);
        if (want_list) {
            a.want_list = true;
            a.list = list_new(nstmt);
        }
        a.pass = 1;
        ok = asm_pass(&a, ir);
        /* 关掉松驰时仍要让 ASM86 相位槽定形（结构判定，不需要迭代）。 */
        if (ok && compat_opt) {
            bool dummy = false;
            asm86_phase_check(&a, branch_near, &dummy);
        }
    }

    /* 第一趟之后是否已有错：有错就跳过校验与 global 应用（它们会依据不可靠
     * 的布局报出伪错误），但仍跑第二趟收「值/符号」类错误；收完即失败。 */
    bool collect_more = ok && diag_error_count() > errs0;

    if (ok && !collect_more) {
        ok = asm_validate_decls(&a);
    }
    if (ok && !collect_more) {
        /* global 声明应用到出现序符号：符号序排一次、每个声明二分
         * （ADR-0033 D2）。排序只发生在临时下标表上，sym_order 的
         * 出现序不动——它决定对象文件里的符号顺序（ADR-0028）。 */
        if (a.n_globals > 0 && a.n_sym_order > 0) {
            size_t gmap_n = 0;
            NameIdx *gmap = name_idx_build(a.sym_order, a.n_sym_order, false, &gmap_n);
            for (size_t i = 0; i < a.n_globals; i++) {
                const NameIdx *hit = name_idx_find(gmap, gmap_n, a.global_decls[i].name);
                if (hit) {
                    a.sym_order[hit->idx].global = true;
                }
            }
            free(gmap);
        }
        /* `type` 声明同样应用到出现序符号（ADR-0046 §4）：与 global 走
         * 同一套「排一次序 + 每项二分」，但不共用 gmap——两者的声明表
         * 相互独立，共用只会让「零 global 但有 type」的白跑一趟排序。 */
        if (a.n_types > 0 && a.n_sym_order > 0) {
            size_t tmap_n = 0;
            NameIdx *tmap = name_idx_build(a.sym_order, a.n_sym_order, false, &tmap_n);
            for (size_t i = 0; i < a.n_types; i++) {
                const NameIdx *hit = name_idx_find(tmap, tmap_n, a.type_decls[i].name);
                if (!hit) {
                    continue;
                }
                const TypeDecl *td = &a.type_decls[i];
                LangObjSym *rec = &a.sym_order[hit->idx];
                switch (td->kind) {
                case SYM_ATTR_TYPE:
                    rec->sym_type = td->type;
                    break;
                case SYM_ATTR_BIND:
                    rec->bind = td->bind;
                    break;
                case SYM_ATTR_VIS:
                    rec->vis = td->vis;
                    break;
                default:
                    rec->private_extern = true;
                    break;
                }
            }
            free(tmap);
        }
    }
    if (ok) {
        /* MASM 简化段：第一趟尺寸稳定后再分配段落基址（ADR-0218 D3）。 */
        if (a.masm && !masm_assign_bases(&a)) {
            ok = false;
        }
    }
    if (ok) {
        /* COMDAT 声明要等 global 应用完才能判 leader 的可见性
         * （ADR-0278 D2）。 */
        ok = asm_validate_comdat(&a);
    }
    if (ok) {
        a.deps_ir = opt ? opt->deps_ir : NULL;
        if (!have_layout) {
            assign_file_off(&a);
        }
        /* 第二趟前的状态重置（design-assembler-passes.md §3）。漏一项不是
         * 崩溃而是静默错值：`has_cur_override` 会把 `$` 钉在最后一个分支的
         * 位置，`cpu_*` 会让第二趟后半段沿用末条 cpu 设置。 */
        a.has_cur_override = false;
        a.cur_override = 0;
        a.cur = -1;
        a.last_label = NULL; /* 借用池，无需释放 */
        a.abs_depth = 0;     /* 绝对空间随位置类状态重置（ADR-0209 D7） */
        a.abs_base = 0;
        a.abs_off = 0;
        a.list_on = true;     /* `[list]` 状态每趟从头开始（ADR-0210 D5） */
        a.warn_overflow = -1; /* `[warning]` 覆盖每趟重置（ADR-0211 D4） */
        a.collect_branches = false;
        a.cpu_restricted = false;
        a.cpu_feat = cpu_feat_zero();
        a.cpu_name = "all";
        a.pass = 2;
        /* `--report-isa` 收集器只挂第二趟（TC-531 / ADR-0311）：第二趟对
         * 每条产生字节的语句精确重编码一次，松弛轮的第一趟不会产生重复
         * 记录。 */
        a.audit = opt ? opt->audit : NULL;
        ok = asm_pass(&a, ir);
        /* ADR-0282 D3：帧未闭合是语法错误，收口时必须报出（两趟共享状态，
         * 第一趟遗留的开口帧由 cfi 模块在换趟时记下）。 */
        if (ok) {
            ok = lang_asm_cfi_finish(&a);
        }
    }
    /* #assert conditions run once, after the final layout (ADR-0250 D3).
     * Earlier errors would only produce noisy follow-up failures. */
    if (ok && diag_error_count() == errs0) {
        ok = asm_eval_asserts(&a, ir);
    }
    if (ok && listing) {
        render_listing(&a, ir, listing);
    }
    /* 映射文本与清单共用布局数据；汇编器只收集，写文件由调用方完成。 */
    if (ok && opt && opt->map && a.map_seen) {
        render_map(&a, opt->output_name, opt->map);
        if (opt->map_path_out) {
            *opt->map_path_out = a.map_path;
        }
    }
    /* ASM86 绝对段：把初始化区间合成 ROM 映像（ADR-0162 D4）。必须在
     * 清单渲染之后，因为它会清空各节缓冲。 */
    if (ok && (asm86_opt || masm_opt) && format == LANG_FMT_BIN && !spans) {
        ok = asm86_build_rom(&a, opt);
    }
    if (ok) {
        asm_finalize_obj(&a, obj);
        obj->macho_subsections_via_symbols = ssvs;
        if (spans) {
            /* 必须在 finalize 之后：节缓冲此时已归 obj 所有 */
            collect_spans(&a, obj, ir, spans);
        }
    }

    asm_dispose(&a);
    free(a.list);
    free(branch_near);
    free(failed_stmt);
    /* 单一终局判据（ADR-0039 D5）：两趟里任何一处新增错误都算失败。
     * 恢复让 asm_pass 不再因单条语句失败而返回 false，所以这里必须自己判，
     * 否则「报了错却 exit 0、还写出产物」——比不恢复更糟。 */
    if (diag_error_count() > errs0) {
        ok = false;
    }
    lang_exp_set_active(NULL, 0);
    return ok;
}
