/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "lang_asm_internal.h"

/* lang_asm_directive.c: bits/default/cpu、org/section 与 ASM86 语句子集。 */

/* ================================================================
 * cpu 能力设置
 * ================================================================ */

/* 把该语句剩余记号拼接并转小写；点为语句位置后的全部记号，允许
 * sse4.1、skylake-avx512 这类带标点的写法。 */
static bool cpu_name_from_stmt(const LangIrStmt *s, size_t body, char *buf, size_t cap) {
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
/* 能力是否满足；不产生诊断。供形式匹配试错用（见 enc_insn_db）。 */
bool cpu_has(const Asm *a, CpuFeat feat) {
    return cpu_feat_is_zero(feat) || !a->cpu_restricted || cpu_feat_contains(a->cpu_feat, feat);
}

/* 该宽度的操作数是否需要 80386（ADR-0020 D2）。`0x66` 在 8086/286 上
 * 根本不是前缀，静默发出去就是错码，所以「宽度 4 + 16 位模式」必须
 * 单独门控。判据挂宽度而不是挂数据行：gprW 一行覆盖 16/32/64 三种宽度，
 * 逐行标 feature 表达不出来（与 ADR-0017 的寄存器级门控同一思路）。
 * 数据表路径（emit_gpr_form）与两条手写路径（in/out、描述符类）共用。 */
bool width_needs_i386(const Asm *a, int width) {
    return a->bits == 16 && width == 4 && !cpu_has(a, CPU_FEAT_I386);
}

bool cpu_allows(const Asm *a, CpuFeat feat, const char *mn, int line, int col) {
    char feat_name[192];

    if (cpu_has(a, feat)) {
        return true;
    }
    /* 0F 双字节操作码空间自 80286 引入。8086/80186 上不是「缺某个扩展」，
     * 而是整个操作码空间都不存在（SDM Vol.2 的 one-byte/two-byte 分界），
     * 所以用专门文案说清原因，而不是报一个用户没听过的扩展名。 */
    if (cpu_feat_eq(feat, CPU_FEAT_I286)) {
        diag_error_c_at("AS082", a->file, line, col,
                        "instruction '%s' requires 80286 or later "
                        "(0F-prefixed opcodes do not exist on the 8086)",
                        mn);
        return false;
    }
    diag_error_c_at("AS083", a->file, line, col,
                    "instruction '%s' requires %s, which is not enabled by cpu "
                    "'%s'",
                    mn, cpu_feat_name(feat, feat_name, sizeof feat_name), a->cpu_name);
    return false;
}

/* 寄存器的最低 CPU 层级（regs.dat 第 5 列，目前只有 fs/gs = i386）。
 * 与 cpu_allows 分开：这条不是「指令要什么扩展」，而是「寄存器本身
 * 这一代 CPU 上不存在」，所以文案说的是寄存器名而不是助记符。 */
bool reg_cpu_allows(const Asm *a, const RegDef *r, int line, int col) {
    if (!r || cpu_feat_is_zero(r->cpu) || cpu_has(a, r->cpu)) {
        return true;
    }
    /* i386 沿用 TC-017 冻结的文案（fs/gs 的断言依赖它）；其余层级
     * （如 cr8 的 x86-64）按能力显示名报，不能都说成 80386。 */
    if (cpu_feat_eq(r->cpu, CPU_FEAT_I386)) {
        diag_error_c_at("AS084", a->file, line, col, "register '%s' requires 80386 or later",
                        r->name);
    } else {
        char feat_name[192];
        diag_error_c_at("AS085", a->file, line, col,
                        "register '%s' requires %s, which is not enabled by "
                        "cpu '%s'",
                        r->name, cpu_feat_name(r->cpu, feat_name, sizeof feat_name), a->cpu_name);
    }
    return false;
}

/* bits 16|64：设置代码位宽，不产生字节。默认 64。
 * 16 位模式把默认操作数大小改为 16、内存操作数按 16 位组合寄存器编码、
 * 近分支使用 rel16；32 位输出尚未实现，报错而不是静默按 64 位处理。 */
bool asm_bits(Asm *a, const LangIrStmt *s, size_t body) {
    if (body == s->n) {
        diag_error_c_at("AS086", a->file, s->line, s->col, "bits requires a value (16 or 64)");
        return false;
    }
    const LangTok *t = &s->v[body];
    int64_t v = 0;

    if (body + 1 != s->n) {
        diag_error_c_at("AS087", a->file, s->v[body + 1].line, s->v[body + 1].col,
                        "bits takes exactly one value");
        return false;
    }
    if (t->kind != LANG_TOK_NUMBER || !lang_parse_int(t->text, &v)) {
        diag_error_c_at("AS088", a->file, t->line, t->col,
                        "bits requires a numeric value (16, 32 or 64)");
        return false;
    }
    if (v != 16 && v != 32 && v != 64) {
        diag_error_c_at("AS089", a->file, t->line, t->col,
                        "unsupported bit width %" PRId64 " (use 16, 32 or 64)", v);
        return false;
    }
    /* 32 位与 16 位一样只有 flat binary：没有 ELF32 输出格式
     * （ADR-0024 D1，ELF32 是独立的输出格式工作）。win64 是 COFF AMD64，
     * 只有一种位宽（ADR-0045 D2）。 */
    if (v != 64 && a->format == LANG_FMT_ELF64) {
        diag_error_c_at("AS090", a->file, t->line, t->col,
                        "bits %" PRId64 " requires flat binary output", v);
        return false;
    }
    if (v != 64 && (a->format == LANG_FMT_WIN64 || a->format == LANG_FMT_MACHO64)) {
        diag_error_c_at("AS091", a->file, t->line, t->col, "format '%s' requires bits 64",
                        lang_fmt_name(a->format));
        return false;
    }
    if (v != 32 && lang_fmt_is_obj32(a->format)) {
        diag_error_c_at("AS092", a->file, t->line, t->col, "format '%s' requires bits 32",
                        lang_fmt_name(a->format));
        return false;
    }
    if (a->format == LANG_FMT_OMF && v == 64) {
        diag_error_c_at("AS283", a->file, t->line, t->col,
                        "format '%s' requires bits 16 or bits 32", lang_fmt_name(a->format));
        return false;
    }
    a->bits = (int)v;
    /* ADR-0224 D2：OMF 的段属性只有一位，节内多次 bits 以最后一次为准。 */
    if (a->cur >= 0) {
        a->secs[a->cur].bits = (int)v;
    }
    return true;
}

/* NASM `default rel|abs`（ADR-0083）：只改裸 `[符号_expr]` 的默认寻址，
 * 不产生字节。多个参数按 NASM 的记号流口径依次应用，最后一个生效；
 * 逗号只是分隔符。fs/gs/bnd/nobnd 等本卡不支持，明确报错。 */
bool asm_default(Asm *a, const LangIrStmt *s, size_t body) {
    int mode = a->default_mode;
    bool seen = false;
    for (size_t i = body; i < s->n; i++) {
        const LangTok *t = &s->v[i];
        if (is_punct(t, ",")) {
            continue;
        }
        if (t->kind == LANG_TOK_IDENT && strcasecmp(t->text, "rel") == 0) {
            mode = 1;
            seen = true;
            continue;
        }
        if (t->kind == LANG_TOK_IDENT && strcasecmp(t->text, "abs") == 0) {
            mode = 0;
            seen = true;
            continue;
        }
        diag_error_c_at("AS249", a->file, t->line, t->col,
                        "invalid parameter to 'default' directive "
                        "(expected rel or abs)");
        return false;
    }
    if (!seen) {
        diag_error_c_at("AS249", a->file, s->line, s->col,
                        "invalid parameter to 'default' directive "
                        "(expected rel or abs)");
        return false;
    }
    a->default_mode = mode;
    return true;
}

bool asm_cpu(Asm *a, const LangIrStmt *s, size_t body) {
    char name[64];

    if (!cpu_name_from_stmt(s, body, name, sizeof name)) {
        diag_error_c_at("AS093", a->file, s->line, s->col, "cpu requires a name");
        return false;
    }
    if (cpu_name_eq(name, "all")) {
        a->cpu_restricted = false;
        a->cpu_feat = cpu_feat_zero();
        a->cpu_name = "all";
        return true;
    }
    const CpuDef *d = cpu_lookup(name);
    if (!d) {
        d = cpu_isa_lookup(name);
    }
    if (!d) {
        diag_error_c_at("AS094", a->file, s->line, s->col, "unknown cpu name '%s'", name);
        return false;
    }
    if (d->max_bits < (unsigned)a->bits) {
        diag_error_c_at("AS095", a->file, s->line, s->col, "cpu '%s' cannot execute %d-bit code",
                        d->name, a->bits);
        return false;
    }
    a->cpu_restricted = true;
    a->cpu_feat = d->feat;
    a->cpu_name = d->name;
    return true;
}

/* ASM86：裸标识符作直接分支目标（而不是内存操作数）的助记符。 */
bool asm86_branch_mnemonic(const char *mn) {
    static const char *const BR[] = {"jmp",    "call", "jz",    "jnz",   "je",    "jne",   "jc",
                                     "jnc",    "ja",   "jae",   "jb",    "jbe",   "jg",    "jge",
                                     "jl",     "jle",  "jo",    "jno",   "js",    "jns",   "jp",
                                     "jnp",    "jpe",  "jpo",   "loop",  "loope", "loopz", "loopne",
                                     "loopnz", "jcxz", "jecxz", "jrcxz", NULL};
    for (size_t i = 0; BR[i]; i++) {
        if (strcasecmp(mn, BR[i]) == 0) {
            return true;
        }
    }
    return false;
}

/* ================================================================
 * org 与 section
 * ================================================================ */

/* NASM 的 `absolute expr` / `[absolute expr]`（ADR-0209 / TC-297）：进入
 * 绝对空间。空间内的标签由 define_label 写成 equ 常量，res* 只推进
 * abs_off；数据与指令发射由 asm_body 拦下。基址按 critical expression
 * 口径求值——只认已定义的常量/标签，前向引用报 AS278 并点名（对应
 * NASM 的 "symbol not defined before use"）。 */
bool asm_absolute(Asm *a, const LangIrStmt *s, size_t body) {
    if (a->struc_depth > 0) {
        diag_error_c_at("AS278", a->file, s->line, s->col,
                        "absolute cannot be used inside a struc definition");
        return false;
    }
    if (body >= s->n) {
        diag_error_c_at("AS278", a->file, s->line, s->col, "absolute requires a base expression");
        return false;
    }
    LangExpr *e = NULL;
    if (!asm_parse_expr(a, s->v + body, s->n - body, &e)) {
        return false;
    }
    const char *bad = first_unresolved(a, e);
    if (bad) {
        diag_error_c_at("AS278", a->file, e->line, e->col,
                        "absolute base must be computable at layout time; "
                        "'%s' is not defined yet",
                        bad);
        lang_expr_free(e);
        return false;
    }
    int64_t v = 0;
    bool ok = asm_eval(a, e, &v, REF_ACC_ADDR);
    lang_expr_free(e);
    if (!ok) {
        return false;
    }
    a->abs_depth = 1;
    a->abs_base = v;
    a->abs_off = 0;
    return true;
}

/* NASM `[list ±]`（ADR-0210 / TC-298）：只控制后续语句是否进入 `-l`
 * 清单，不影响布局与目标字节。NASM 只看首个参数记号的首字符，后缀与
 * 多余记号忽略（实测 `[list +/-]`/`[list -x]`/`[list + -]` 均按首字符）。 */
bool asm_list(Asm *a, const LangIrStmt *s, size_t body) {
    if (body >= s->n) {
        diag_error_c_at("AS280", a->file, s->line, s->col, "list requires '+' or '-'");
        return false;
    }
    const LangTok *p = &s->v[body];
    if (p->text[0] == '+') {
        a->list_on = true;
        return true;
    }
    if (p->text[0] == '-') {
        a->list_on = false;
        return true;
    }
    diag_error_c_at("AS280", a->file, p->line, p->col,
                    "invalid parameter to [list] directive: '%s'", p->text);
    return false;
}

/* `[warning …]` 的类别名可能被词法拆成 `number` `-` `overflow` 三段：
 * 把剩余记号直接拼起来再比，忽略中间空白。 */
static bool warn_class_is(const LangIrStmt *s, size_t from, const char *want) {
    char buf[64];
    size_t n = 0;
    for (size_t i = from; i < s->n; i++) {
        size_t l = strlen(s->v[i].text);
        if (n + l >= sizeof buf) {
            return false;
        }
        memcpy(buf + n, s->v[i].text, l);
        n += l;
    }
    buf[n] = '\0';
    return strcasecmp(buf, want) == 0;
}

/* NASM `[warning ±class]` / `[warning error=class]`（ADR-0211 / TC-299）：
 * 只覆盖收窄点越界策略。未知类别、缺参数按 NASM 的行为静默忽略。 */
bool asm_warning(Asm *a, const LangIrStmt *s, size_t body) {
    if (body >= s->n) {
        return true;
    }
    bool is_error = false;
    size_t i = body;
    if (strcasecmp(s->v[i].text, "error") == 0 && i + 1 < s->n &&
        strcmp(s->v[i + 1].text, "=") == 0) {
        is_error = true;
        i += 2;
        if (i >= s->n) {
            return true;
        }
    }
    int mode = -1;
    if (is_error) {
        mode = 2; /* `error=class` 不带 +/− 前缀 */
    } else if (strcmp(s->v[i].text, "+") == 0) {
        mode = 1;
        i++;
    } else if (strcmp(s->v[i].text, "-") == 0) {
        mode = 0;
        i++;
    } else {
        return true; /* 无符号的类别名：NASM 静默忽略 */
    }
    if (i >= s->n) {
        return true;
    }
    if (!warn_class_is(s, i, "all") && !warn_class_is(s, i, "number-overflow")) {
        return true;
    }
    a->warn_overflow = mode;
    return true;
}

/* NASM `[map [all] [file]]`（ADR-0212 / TC-300）：只记录形式与路径，
 * 文本在第二趟后由 render_map 生成。第一条生效，其余忽略；缺文件名
 * 表示写 stdout。参数按原始记号文本使用，多余记号忽略。 */
bool asm_map(Asm *a, const LangIrStmt *s, size_t body) {
    if (a->map_seen) {
        return true;
    }
    a->map_seen = true;
    size_t i = body;
    if (i < s->n && strcasecmp(s->v[i].text, "all") == 0) {
        a->map_all = true;
        i++;
    }
    if (i < s->n) {
        a->map_path = s->v[i].text;
    }
    return true;
}

bool asm_org(Asm *a, const LangIrStmt *s, size_t body) {
    /* 空 org（ADR-0168 D2）：NASM 3.02 把它当「多行宏没取 0 参数」的
     * warning，等价空语句——不设 origin、不置 seen_org、不检查首条语句。 */
    if (body >= s->n) {
        return true;
    }
    /* NASM 实测：绝对空间内的 org 无效果（ADR-0209 D4）。 */
    if (a->abs_depth > 0) {
        return true;
    }
    if (lang_fmt_is_obj(a->format)) {
        diag_error_c_at("AS140", a->file, s->line, s->col, "org requires flat binary output");
        return false;
    }
    if (a->pass == 2) {
        return true; /* org 已在第一趟处理 */
    }
    if (a->seen_org) {
        diag_error_c_at("AS141", a->file, s->line, s->col, "duplicate org directive");
        return false;
    }
    if (a->seen_stmt) {
        diag_error_c_at("AS142", a->file, s->line, s->col,
                        "org must be the first assembly statement");
        return false;
    }
    LangExpr *expr = NULL;
    if (!asm_parse_expr(a, s->v + body, s->n - body, &expr)) {
        return false;
    }
    if (expr_has_symbol(a, expr)) {
        diag_error_c_at("AS144", a->file, s->line, s->col, "org requires a constant expression");
        lang_expr_free(expr);
        return false;
    }
    int64_t val;
    bool ok = asm_eval(a, expr, &val, REF_ACC_ADDR);
    lang_expr_free(expr);
    if (!ok) {
        return false;
    }
    a->org_base = (uint64_t)val;
    a->seen_org = true;
    return true;
}

/* ADR-0278 D2：COMDAT 属性的解析产物与去重标志（共用一次属性列表）。 */
typedef struct {
    int sel;            /* 0 = 未声明；1-6 = COFF 选择号 */
    const char *leader; /* `leader=<symbol>`（借用驻留池） */
    const char *assoc;  /* `assoc=<section>`（借用驻留池） */
    bool seen_comdat;
    bool seen_leader;
    bool seen_assoc;
} SecComdatAttr;

/* ADR-0274：节名拼装与语法校验（定义在下方，这里先用）。 */
static bool section_name_append(const LangTok *t, char *buf, size_t cap, size_t *pos);
static bool section_name_valid(const char *s);

/* ADR-0278 D2：选择名 -> COFF 选择号（大小写不敏感）；未知返回 0。 */
static int comdat_selection(const char *name) {
    if (strcasecmp(name, "nodup") == 0) {
        return 1;
    }
    if (strcasecmp(name, "any") == 0) {
        return 2;
    }
    if (strcasecmp(name, "same_size") == 0) {
        return 3;
    }
    if (strcasecmp(name, "exact") == 0) {
        return 4;
    }
    if (strcasecmp(name, "assoc") == 0) {
        return 5;
    }
    if (strcasecmp(name, "largest") == 0) {
        return 6;
    }
    return 0;
}

/* 解析单个属性切片：exec/write/alloc/progbits/nobits/align=N，以及
 * ADR-0278 D2 的 comdat=/leader=/assoc=。 */
static bool parse_sec_attr(Asm *a, const LangTok *v, size_t n, LangSecType *type, uint32_t *flags,
                           uint64_t *align, bool *seen_type, bool *seen_align, bool *seen_exec,
                           bool *seen_write, bool *seen_alloc, SecComdatAttr *cd, int line,
                           int col) {
    if (n == 1 && v[0].kind == LANG_TOK_IDENT) {
        const char *t = v[0].text;
        if (strcasecmp(t, "exec") == 0) {
            if (*seen_exec) {
                goto dup;
            }
            *seen_exec = true;
            *flags |= ELF64_SHF_EXECINSTR;
            return true;
        }
        if (strcasecmp(t, "write") == 0) {
            if (*seen_write) {
                goto dup;
            }
            *seen_write = true;
            *flags |= ELF64_SHF_WRITE;
            return true;
        }
        if (strcasecmp(t, "alloc") == 0) {
            if (*seen_alloc) {
                goto dup;
            }
            *seen_alloc = true;
            *flags |= ELF64_SHF_ALLOC;
            return true;
        }
        if (strcasecmp(t, "progbits") == 0 || strcasecmp(t, "nobits") == 0) {
            if (*seen_type) {
                diag_error_c_at("AS145", a->file, line, col,
                                "section type attributes 'progbits' and "
                                "'nobits' are mutually exclusive");
                return false;
            }
            *seen_type = true;
            *type = strcasecmp(t, "progbits") == 0 ? LANG_SEC_PROGBITS : LANG_SEC_NOBITS;
            return true;
        }
        diag_error_c_at("AS146", a->file, line, col, "unknown section attribute '%s'", v[0].text);
        return false;
    }
    if (n == 3 && v[0].kind == LANG_TOK_IDENT && strcasecmp(v[0].text, "align") == 0 &&
        is_punct(&v[1], "=") && v[2].kind == LANG_TOK_NUMBER) {
        if (*seen_align) {
            goto dup;
        }
        int64_t av;
        if (!lang_parse_int(v[2].text, &av) || av <= 0 || (av & (av - 1)) != 0) {
            diag_error_c_at("AS147", a->file, line, col,
                            "section align must be a positive power of two");
            return false;
        }
        *seen_align = true;
        *align = (uint64_t)av;
        return true;
    }
    /* ADR-0278 D2：comdat=<selection> / leader=<symbol> / assoc=<section>。
     * 只允许 tatum 方言 + COFF 对象格式；其余组合报 AS299。 */
    if (n >= 2 && v[0].kind == LANG_TOK_IDENT && is_punct(&v[1], "=") &&
        (strcasecmp(v[0].text, "comdat") == 0 || strcasecmp(v[0].text, "leader") == 0 ||
         strcasecmp(v[0].text, "assoc") == 0)) {
        const char *key = v[0].text;

        if (!asm_tatum_dialect(a) || (a->format != LANG_FMT_WIN64 && a->format != LANG_FMT_WIN32)) {
            diag_error_c_at("AS299", a->file, line, col,
                            "COMDAT section attributes require --syntax=tatum with "
                            "win64 or win32 output");
            return false;
        }
        if (strcasecmp(key, "comdat") == 0) {
            int sel;
            if (cd->seen_comdat) {
                goto dup;
            }
            if (n != 3 || v[2].kind != LANG_TOK_IDENT || (sel = comdat_selection(v[2].text)) == 0) {
                diag_error_c_at("AS300", a->file, line, col,
                                "invalid COMDAT declaration: expected "
                                "comdat=nodup|any|same_size|exact|assoc|largest");
                return false;
            }
            cd->seen_comdat = true;
            cd->sel = sel;
            return true;
        }
        if (strcasecmp(key, "leader") == 0) {
            if (cd->seen_leader) {
                goto dup;
            }
            if (n != 3 || v[2].kind != LANG_TOK_IDENT) {
                diag_error_c_at("AS300", a->file, line, col,
                                "invalid COMDAT declaration: leader= requires a "
                                "symbol name");
                return false;
            }
            cd->seen_leader = true;
            cd->leader = lang_pool_intern(a->pool, v[2].text, strlen(v[2].text));
            return true;
        }
        {
            /* assoc=<section>：节名按 ADR-0274 的语法在记号层拼回来。 */
            char namebuf[256];
            size_t pos = 0;
            bool bad = false;

            if (cd->seen_assoc) {
                goto dup;
            }
            namebuf[0] = '\0';
            for (size_t k = 2; k < n; k++) {
                if (!is_punct(&v[k], ".")) {
                    if (!section_name_append(&v[k], namebuf, sizeof namebuf, &pos)) {
                        bad = true;
                        break;
                    }
                } else {
                    if (pos + 1 >= sizeof namebuf) {
                        bad = true;
                        break;
                    }
                    namebuf[pos++] = '.';
                    namebuf[pos] = '\0';
                }
            }
            if (bad || pos == 0 || !section_name_valid(namebuf)) {
                diag_error_c_at("AS300", a->file, line, col,
                                "invalid COMDAT declaration: assoc= requires a "
                                "section name");
                return false;
            }
            cd->seen_assoc = true;
            cd->assoc = lang_pool_intern(a->pool, namebuf, pos);
            return true;
        }
    }
    diag_error_c_at("AS146", a->file, line, col, "unknown section attribute");
    return false;
dup:
    diag_error_c_at("AS148", a->file, line, col, "duplicate section attribute '%s'", v[0].text);
    return false;
}

/* ADR-0274 / TC-454：节名语法 ^\.?[A-Za-z_][A-Za-z0-9_]*(\.[A-Za-z0-9_]+)*$
 * （总长 <= 255）。tatum/masm 把内部点号切成独立标点，nasm 则把点号
 * 保留在标识符里；这里统一在记号层拼名后再按语法校验，不动词法 DFA。 */
static bool is_sec_name_char(int c, bool first) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' ||
           (!first && c >= '0' && c <= '9');
}

static bool section_name_valid(const char *s) {
    size_t len = strlen(s);
    if (len == 0 || len > 255) {
        return false;
    }
    size_t i = 0;
    if (s[i] == '.') {
        i++;
    }
    if (i >= len || !is_sec_name_char((unsigned char)s[i], true)) {
        return false;
    }
    while (i < len && is_sec_name_char((unsigned char)s[i], false)) {
        i++;
    }
    while (i < len) {
        if (s[i++] != '.') {
            return false;
        }
        if (i >= len || !is_sec_name_char((unsigned char)s[i], false)) {
            return false;
        }
        while (i < len && is_sec_name_char((unsigned char)s[i], false)) {
            i++;
        }
    }
    return true;
}

/* 追加一个名字段（标识符，或点号后允许的全十进制数字段，如 .rodata.str1.1）。 */
static bool section_name_append(const LangTok *t, char *buf, size_t cap, size_t *pos) {
    const char *p = NULL;
    if (t->kind == LANG_TOK_IDENT) {
        p = t->text;
    } else if (t->kind == LANG_TOK_NUMBER) {
        bool digits = *t->text != '\0';
        for (const char *q = t->text; *q; q++) {
            if (*q < '0' || *q > '9') {
                digits = false;
                break;
            }
        }
        if (digits) {
            p = t->text;
        }
    }
    if (!p) {
        return false;
    }
    size_t n = strlen(p);
    if (*pos + n >= cap) {
        return false;
    }
    memcpy(buf + *pos, p, n);
    *pos += n;
    buf[*pos] = '\0';
    return true;
}

static bool parse_section_name(Asm *a, const LangIrStmt *s, size_t *body, char *buf, size_t cap) {
    const LangTok *v = s->v;
    size_t n = s->n;
    size_t i = *body;
    size_t pos = 0;
    const LangTok *bad = NULL;
    buf[0] = '\0';

    if (i < n && is_punct(&v[i], ".")) {
        buf[pos++] = '.';
        buf[pos] = '\0';
        i++;
        if (i >= n) {
            diag_error_c_at("AS149", a->file, s->line, s->col, "section requires a name");
            return false;
        }
        if (!section_name_append(&v[i], buf, cap, &pos)) {
            bad = &v[i];
            goto invalid;
        }
        i++;
    } else if (i < n && v[i].kind == LANG_TOK_IDENT) {
        if (!section_name_append(&v[i], buf, cap, &pos)) {
            bad = &v[i];
            goto invalid;
        }
        i++;
    } else {
        diag_error_c_at("AS149", a->file, s->line, s->col, "section requires a name");
        return false;
    }

    while (i < n && (is_punct(&v[i], ".") || is_punct(&v[i], "..") ||
                     (v[i].kind == LANG_TOK_IDENT && strncmp(v[i].text, "..", 2) == 0))) {
        if (!is_punct(&v[i], ".") || pos + 1 >= cap) {
            bad = &v[i];
            goto invalid;
        }
        buf[pos++] = '.';
        buf[pos] = '\0';
        i++;
        if (i >= n || !section_name_append(&v[i], buf, cap, &pos)) {
            bad = i < n ? &v[i] : &v[i - 1];
            goto invalid;
        }
        i++;
    }
    if (!section_name_valid(buf)) {
        bad = &v[i - 1];
        goto invalid;
    }
    *body = i;
    return true;

invalid:
    diag_error_c_at("AS295", a->file, bad->line, bad->col,
                    "invalid section name near '%s' (expected "
                    "^\\.?[A-Za-z_][A-Za-z0-9_]*(\\.[A-Za-z0-9_]+)*$)",
                    bad->text);
    return false;
}

bool asm_section(Asm *a, const LangIrStmt *s, size_t body) {
    char namebuf[256];
    const char *name = NULL;

    if (!parse_section_name(a, s, &body, namebuf, sizeof namebuf)) {
        return false;
    }
    name = namebuf;

    const LangTok *v = s->v;
    size_t n = s->n;
    LangSecType atype;
    uint32_t aflags;
    uint64_t aalign;
    sec_default_attrs(name, &atype, &aflags, &aalign);
    if (a->nasm && a->format == LANG_FMT_BIN) {
        /* ADR-0082 D3：NASM bin 的节默认对齐恒为 4，不再用对象格式的
         * `.text`=16 / `.data`=8；`.bss` 仍为 nobits。 */
        atype = strcmp(name, ".bss") == 0 ? LANG_SEC_NOBITS : LANG_SEC_PROGBITS;
        aflags = ELF64_SHF_ALLOC;
        if (strcmp(name, ".data") == 0 || strcmp(name, ".bss") == 0) {
            aflags |= ELF64_SHF_WRITE;
        } else if (strcmp(name, ".text") == 0) {
            aflags |= ELF64_SHF_EXECINSTR;
        }
        aalign = 4;
    }
    bool has_attrs = body < n && is_punct(&v[body], "(");
    bool attrs_nasm = false;
    bool align_declared = false;
    SecComdatAttr cd;
    memset(&cd, 0, sizeof cd);
    /* NASM 的属性写法是空格分隔、无括号：`section .text align=16 progbits`
     * （ADR-0074 D3）。bin 格式下 `align=` 按 ADR-0082 D3 生效。 */
    if (a->nasm && !has_attrs && body < n) {
        bool seen_type = false, seen_align = false;
        bool seen_exec = false, seen_write = false, seen_alloc = false;
        bool ook = true;
        while (ook && body < n) {
            if (v[body].kind == LANG_TOK_IDENT && strcasecmp(v[body].text, "align") == 0 &&
                body + 1 < n && is_punct(&v[body + 1], "=")) {
                LangExpr *e = NULL;
                size_t used = 0;
                if (!lang_parse_expr_prefix(a->file, v + body + 2, n - body - 2, &e, &used)) {
                    return false;
                }
                int64_t av = 0;
                ook = asm_eval(a, e, &av, REF_ACC_ADDR);
                lang_expr_free(e);
                if (ook && (av <= 0 || (av & (av - 1)) != 0)) {
                    diag_error_c_at("AS147", a->file, v[body].line, v[body].col,
                                    "section align must be a positive power "
                                    "of two");
                    ook = false;
                }
                if (ook) {
                    if (seen_align) {
                        diag_error_c_at("AS148", a->file, v[body].line, v[body].col,
                                        "duplicate section attribute 'align'");
                        ook = false;
                    } else {
                        seen_align = true;
                        aalign = (uint64_t)av;
                    }
                }
                body += 2 + used;
                continue;
            }
            if (v[body].kind == LANG_TOK_IDENT) {
                ook = parse_sec_attr(a, &v[body], 1, &atype, &aflags, &aalign, &seen_type,
                                     &seen_align, &seen_exec, &seen_write, &seen_alloc, &cd,
                                     v[body].line, v[body].col);
                body++;
                continue;
            }
            diag_error_c_at("AS153", a->file, v[body].line, v[body].col,
                            "unexpected token after section name");
            ook = false;
        }
        if (!ook) {
            return false;
        }
        attrs_nasm = true;
        align_declared = seen_align;
    }
    if (has_attrs) {
        if (!lang_fmt_is_obj(a->format)) {
            diag_error_c_at("AS150", a->file, s->line, s->col,
                            "section attributes require an object format "
                            "(elf64, win64, macho64, elf32, win32 or macho32)");
            return false;
        }
        size_t close = body + 1;
        int depth = 1;
        for (; close < n; close++) {
            if (is_punct(&v[close], "(")) {
                depth++;
            } else if (is_punct(&v[close], ")")) {
                if (--depth == 0) {
                    break;
                }
            }
        }
        if (close == n) {
            diag_error_c_at("AS151", a->file, s->line, s->col,
                            "unterminated section attribute list");
            return false;
        }
        Slice *slices = NULL;
        size_t count = 0;
        if (!split_operands(a, v, close, body + 1, s->line, s->col, &slices, &count)) {
            return false;
        }
        bool seen_type = false, seen_align = false;
        bool seen_exec = false, seen_write = false, seen_alloc = false;
        bool ok = true;
        for (size_t k = 0; ok && k < count; k++) {
            ok = parse_sec_attr(a, v + slices[k].start, slices[k].len, &atype, &aflags, &aalign,
                                &seen_type, &seen_align, &seen_exec, &seen_write, &seen_alloc, &cd,
                                s->line, s->col);
        }
        free(slices);
        if (!ok) {
            return false;
        }
        align_declared = seen_align;
        if (close + 1 != n) {
            diag_error_c_at("AS152", a->file, v[close + 1].line, v[close + 1].col,
                            "unexpected token after section attributes");
            return false;
        }
    } else if (!attrs_nasm && body != n) {
        diag_error_c_at("AS153", a->file, v[body].line, v[body].col,
                        "unexpected token after section name");
        return false;
    }

    bool nasm_bin = a->nasm && a->format == LANG_FMT_BIN;
    int idx = sec_find(a, name);
    if (idx < 0) {
        idx = sec_ensure(a, name);
        /* 对象格式走 D5 默认；NASM bin 也有自己的默认与显式 align=
         * （ADR-0082）。tatum 方言 bin 仍是纯切换。 */
        if (lang_fmt_is_obj(a->format) || nasm_bin) {
            a->secs[idx].type = atype;
            a->secs[idx].flags = aflags;
            a->secs[idx].attr_align = aalign;
            a->secs[idx].attrs_declared = has_attrs || attrs_nasm;
            a->secs[idx].align_declared = align_declared;
            /* ADR-0278 D2：COMDAT 声明（解析阶段已限定 tatum + COFF）。 */
            a->secs[idx].comdat_sel = (uint8_t)cd.sel;
            a->secs[idx].comdat_leader = cd.leader;
            a->secs[idx].comdat_assoc_name = cd.assoc;
            a->secs[idx].comdat_line = s->line;
            a->secs[idx].comdat_col = s->col;
        }
    } else if (has_attrs || attrs_nasm) {
        /* nasm bin 的 .text 在 asm_init 里预建，第一次写 section .text
         * align=... 是声明属性而不是重复声明；真正的重复仍报 AS154。 */
        if (a->pass == 1 && (!nasm_bin || a->secs[idx].attrs_declared)) {
            diag_error_c_at("AS154", a->file, s->line, s->col,
                            "section '%s' attributes already declared", name);
            return false;
        }
        if (nasm_bin) {
            a->secs[idx].type = atype;
            a->secs[idx].flags = aflags;
            a->secs[idx].attr_align = aalign;
            a->secs[idx].attrs_declared = true;
            a->secs[idx].align_declared = align_declared;
        }
    }
    a->cur = idx;
    /* 进入具名节即离开绝对空间（ADR-0209 D4）：之后的数据/指令照常发射。 */
    a->abs_depth = 0;
    a->abs_off = 0;
    return true;
}

/* ADR-0278 D2：第一趟末统一校验 COMDAT 声明。此刻节序、符号表与 `global`
 * 都已就绪，才能判定 leader 的归属与可见性；assoc 只解析出关联节号，
 * 不复制节属性（与 COFF 语义一致：关联节自己声明 comdat=assoc）。 */
bool asm_validate_comdat(Asm *a) {
    bool ok = true;

    for (size_t i = 0; i < a->n_secs; i++) {
        Section *s = &a->secs[i];
        if (s->comdat_sel == 0) {
            continue;
        }
        if (s->comdat_sel == 5) { /* associative：只收 assoc= */
            int target = -1;
            if (!s->comdat_assoc_name) {
                diag_error_c_at("AS300", a->file, s->comdat_line, s->comdat_col,
                                "comdat=assoc requires an assoc=<section> attribute");
                ok = false;
                continue;
            }
            if (s->comdat_leader) {
                diag_error_c_at("AS300", a->file, s->comdat_line, s->comdat_col,
                                "comdat=assoc does not accept a leader=<symbol>");
                ok = false;
                continue;
            }
            for (size_t k = 0; k < a->n_secs; k++) {
                if (strcmp(a->secs[k].name, s->comdat_assoc_name) == 0) {
                    target = (int)k;
                    break;
                }
            }
            if (target < 0) {
                diag_error_c_at("AS300", a->file, s->comdat_line, s->comdat_col,
                                "assoc section '%s' is not defined", s->comdat_assoc_name);
                ok = false;
                continue;
            }
            if (target == (int)i) {
                diag_error_c_at("AS300", a->file, s->comdat_line, s->comdat_col,
                                "assoc section '%s' cannot reference itself", s->comdat_assoc_name);
                ok = false;
                continue;
            }
            if (a->secs[target].comdat_sel == 0) {
                diag_error_c_at("AS300", a->file, s->comdat_line, s->comdat_col,
                                "assoc section '%s' is not a COMDAT section", s->comdat_assoc_name);
                ok = false;
                continue;
            }
            if (a->secs[target].comdat_sel == 5) {
                diag_error_c_at("AS300", a->file, s->comdat_line, s->comdat_col,
                                "assoc section '%s' is itself associative", s->comdat_assoc_name);
                ok = false;
                continue;
            }
            s->comdat_assoc = (uint16_t)(target + 1);
            continue;
        }
        /* 其余选择：必须带 leader，且 leader 是同节里已定义的 global 符号
         * （COFF 里只有 EXTERNAL 才能被链接器认成 COMDAT key）。 */
        if (s->comdat_assoc_name) {
            diag_error_c_at("AS300", a->file, s->comdat_line, s->comdat_col,
                            "assoc=<section> is only allowed with comdat=assoc");
            ok = false;
            continue;
        }
        if (!s->comdat_leader) {
            diag_error_c_at("AS300", a->file, s->comdat_line, s->comdat_col,
                            "COMDAT section requires a leader=<symbol>");
            ok = false;
            continue;
        }
        {
            const LangObjSym *hit = NULL;
            for (size_t k = 0; k < a->n_sym_order; k++) {
                if (strcmp(a->sym_order[k].name, s->comdat_leader) == 0) {
                    hit = &a->sym_order[k];
                    break;
                }
            }
            if (!hit || hit->section_sym || hit->section != (int)i) {
                diag_error_c_at("AS300", a->file, s->comdat_line, s->comdat_col,
                                "COMDAT leader '%s' is not defined in section '%s'",
                                s->comdat_leader, s->name);
                ok = false;
                continue;
            }
            if (!hit->global) {
                diag_error_c_at("AS300", a->file, s->comdat_line, s->comdat_col,
                                "COMDAT leader '%s' must be declared global", s->comdat_leader);
                ok = false;
                continue;
            }
        }
    }
    return ok;
}

/* ================================================================
 * reflect 元数据（ADR-0251）
 * ================================================================ */
/* 惰性创建 .tatum.symtab（对齐 8）与 .tatum.strtab（对齐 1）：两者都是
 * 只读、可分配的 PROGBITS 节。创建顺序固定为 symtab → strtab，保证平二进制
 * 输出里的节序稳定。 */
static void tatum_ensure_sections(Asm *a) {
    if (a->tatum_symtab >= 0) {
        return;
    }
    int sym = sec_ensure(a, ".tatum.symtab");
    Section *ss = &a->secs[sym];
    ss->type = LANG_SEC_PROGBITS;
    ss->flags = ELF64_SHF_ALLOC;
    ss->attr_align = 8;
    ss->max_align = 8;
    int str = sec_ensure(a, ".tatum.strtab");
    Section *st = &a->secs[str];
    st->type = LANG_SEC_PROGBITS;
    st->flags = ELF64_SHF_ALLOC;
    st->attr_align = 1;
    st->max_align = 1;
    a->tatum_symtab = sym;
    a->tatum_strtab = str;
}

/* 在名字驻留表里查找；add 为真且未命中时追加到 .tatum.strtab 末尾（第一趟
 * 只累计节大小，第二趟按同一顺序写出字符串字节）。 */
static bool tatum_str_lookup(Asm *a, const char *name, bool add, uint32_t *out_off) {
    for (size_t i = 0; i < a->n_tatum_strs; i++) {
        if (strcmp(a->tatum_strs[i].name, name) == 0) {
            *out_off = a->tatum_strs[i].off;
            return true;
        }
    }
    if (!add) {
        return false;
    }
    uint32_t off = (uint32_t)a->secs[a->tatum_strtab].size;
    if (a->n_tatum_strs == a->cap_tatum_strs) {
        size_t ncap = a->cap_tatum_strs ? a->cap_tatum_strs * 2 : 8;
        a->tatum_strs = xrealloc(a->tatum_strs, ncap * sizeof *a->tatum_strs);
        a->cap_tatum_strs = ncap;
    }
    a->tatum_strs[a->n_tatum_strs].name = name;
    a->tatum_strs[a->n_tatum_strs].off = off;
    a->n_tatum_strs++;
    a->secs[a->tatum_strtab].size = (uint64_t)off + strlen(name) + 1;
    *out_off = off;
    return true;
}

/* 把一个 reflect 操作数切片解析为标签名：先合并 `.name` 局部引用，再要求
 * 恰好是一个标识符记号。名字驻留进池；失败时报 AS289（位置语义由调用方
 * 统一用语句起点）。 */
static const char *reflect_label_name(Asm *a, const LangIrStmt *s, Slice sl, int *line, int *col) {
    const LangTok *merged = NULL;
    size_t m = 0;
    bool owned = false;
    if (!merge_local_refs(a, s->v + sl.start, sl.len, &merged, &m, &owned)) {
        return NULL;
    }
    const char *name = NULL;
    if (m == 1 && merged[0].kind == LANG_TOK_IDENT) {
        *line = merged[0].line;
        *col = merged[0].col;
        name = lang_pool_intern(a->pool, merged[0].text, strlen(merged[0].text));
    }
    if (owned) {
        free((void *)merged);
    }
    if (!name) {
        diag_error_c_at("AS289", a->file, s->line, s->col, "reflect requires two label operands");
    }
    return name;
}

/* 在最终符号表里解析一个 reflect 标签；未定义或非标签报 AS290，extern 声明报
 * AS291。 */
static const LangSymbol *reflect_resolve(Asm *a, const char *name, int line, int col) {
    const LangSymbol *sym = asm_sym_find(a, name);
    if (sym && sym->section >= 0) {
        return sym;
    }
    if (decl_find(a->extern_decls, a->n_externs, name)) {
        diag_error_c_at("AS291", a->file, line, col,
                        "reflect operand '%s' is extern, not defined in this object", name);
        return NULL;
    }
    diag_error_c_at("AS290", a->file, line, col,
                    "reflect operand '%s' is not a label defined in this object", name);
    return NULL;
}

/* `reflect start, end`（ADR-0251）：第一趟在 .tatum.symtab 预留 24 字节并把
 * 名字驻留进 .tatum.strtab；第二趟校验标签并写出记录（对象格式写两条 64 位
 * 绝对重定位，平二进制直接写最终地址）。不切换当前节。 */
bool asm_reflect(Asm *a, const LangIrStmt *s, size_t body) {
    if (a->format != LANG_FMT_BIN && a->format != LANG_FMT_ELF64 && a->format != LANG_FMT_WIN64) {
        diag_error_c_at("AS294", a->file, s->line, s->col,
                        "'reflect' is not supported for %s output", lang_fmt_name(a->format));
        return false;
    }
    Slice *slices = NULL;
    size_t count = 0;
    if (!split_operands(a, s->v, s->n, body, s->line, s->col, &slices, &count)) {
        return false;
    }
    if (count != 2) {
        diag_error_c_at("AS289", a->file, s->line, s->col, "reflect requires two label operands");
        free(slices);
        return false;
    }
    int l0 = 0, c0 = 0, l1 = 0, c1 = 0;
    const char *sname = reflect_label_name(a, s, slices[0], &l0, &c0);
    const char *ename = sname ? reflect_label_name(a, s, slices[1], &l1, &c1) : NULL;
    free(slices);
    if (!sname || !ename) {
        return false;
    }
    tatum_ensure_sections(a);
    int ts = a->tatum_symtab;
    int st = a->tatum_strtab;
    if (a->pass == 1) {
        uint32_t noff = 0;
        tatum_str_lookup(a, sname, true, &noff);
        a->secs[ts].size += 24;
        a->seen_stmt = true;
        return true;
    }
    const LangSymbol *ls = reflect_resolve(a, sname, l0, c0);
    const LangSymbol *le = ls ? reflect_resolve(a, ename, l1, c1) : NULL;
    if (!ls || !le) {
        return false;
    }
    if (ls->section != le->section) {
        diag_error_c_at("AS292", a->file, l1, c1,
                        "reflect labels are in different sections ('%s' in '%s', '%s' in '%s')",
                        sname, a->secs[ls->section].name, ename, a->secs[le->section].name);
        return false;
    }
    if (le->offset < ls->offset) {
        diag_error_c_at("AS293", a->file, l1, c1,
                        "reflect end label '%s' precedes start label '%s'", ename, sname);
        return false;
    }
    uint32_t noff = 0;
    if (!tatum_str_lookup(a, sname, false, &noff)) {
        tatum_str_lookup(a, sname, true, &noff); /* 只有第一趟失败时才会走到 */
    }
    uint32_t rec = (uint32_t)a->secs[ts].bytes.len;
    if (a->format == LANG_FMT_BIN) {
        uint64_t v0 = ls->base + a->secs[ls->section].file_off + ls->offset;
        uint64_t v1 = le->base + a->secs[le->section].file_off + le->offset;
        for (int k = 0; k < 8; k++) {
            sbuf_putc(&a->secs[ts].bytes, (char)((v0 >> (8 * k)) & 0xFF));
        }
        for (int k = 0; k < 8; k++) {
            sbuf_putc(&a->secs[ts].bytes, (char)((v1 >> (8 * k)) & 0xFF));
        }
    } else {
        if (!reloc_add(a, ts, rec, LANG_R_X86_64_64, sname, -1, 0, l0, c0)) {
            return false;
        }
        if (!reloc_add(a, ts, rec + 8, LANG_R_X86_64_64, ename, -1, 0, l1, c1)) {
            return false;
        }
        for (int k = 0; k < 16; k++) {
            sbuf_putc(&a->secs[ts].bytes, 0);
        }
    }
    for (int k = 0; k < 4; k++) {
        sbuf_putc(&a->secs[ts].bytes, (char)((noff >> (8 * k)) & 0xFF));
    }
    for (int k = 0; k < 4; k++) {
        sbuf_putc(&a->secs[ts].bytes, 0);
    }
    /* 第二趟按第一趟相同顺序补写字符串字节：只有本次出现正是该名字的首次
     * 出现（偏移等于当前长度）时才追加。 */
    if (a->secs[st].bytes.len == noff) {
        sbuf_putn(&a->secs[st].bytes, sname, strlen(sname) + 1);
    }
    return true;
}

/* ================================================================
 * ASM86/MASM 子集（ADR-0162）
 *
 * PCBIOS.ASM 的构造只有：`name SEGMENT AT n` / `ENDS`、`PROC/ENDP`、
 * `LABEL type`、`EQU`、`ORG`、`ASSUME`、`DB/DW/DD`（含 `?` 与
 * `n DUP(?)`）、冒号标签与普通指令。这里只实现这些，其余语句落回
 * 既有指令路径；白名单外的构造在 `asm86_stmt` 里显式报 AS260，不做
 * 静默兼容。
 * ================================================================ */

/* 定义 ASM86 标签并记录宽度（只在第一趟写符号表）。 */
bool asm86_def_label(Asm *a, const char *name, int line, int col, int width) {
    if (a->pass != 1) {
        return true;
    }
    if (!define_label(a, name, line, col)) {
        return false;
    }
    if (width > 0) {
        asm86_width_set(a, name, width);
    }
    return true;
}

/* 切片里是否有 `DUP (`（任意嵌套层）。 */
static bool masm_slice_has_dup(const LangIrStmt *s, Slice sl) {
    for (size_t i = sl.start; i + 1 < sl.start + sl.len; i++) {
        if (s->v[i].kind == LANG_TOK_IDENT && strcasecmp(s->v[i].text, "dup") == 0 &&
            is_punct(&s->v[i + 1], "(")) {
            return true;
        }
    }
    return false;
}

/* MASM `n DUP(初值列表)`（ADR-0217 D3、ADR-0231 B4）：计数是布局期常量，
 * 初值可为 `?`、字符串、整数表达式，或另一个 `m DUP(...)`（MASM 6.11
 * 允许任意层嵌套）。第一趟只累加长度，第二趟才写字节。 */

/* 嵌套层数上限：MASM 没有规定，这里只为拦住病态源（每层至少 4 个记号，
 * 32 层已远超手写代码的深度）。 */
#define MASM_DUP_MAX_DEPTH 32

/* 判断切片是否形如 `n DUP(...)`。
 * 返回 1 = 是（count/begin/end 三个出参填好内层列表范围与重复次数），
 *      0 = 不是，-1 = 形如 DUP 但结构非法（已报诊断）。 */
static int masm_dup_inner(Asm *a, const LangIrStmt *s, Slice it, int64_t *count, size_t *begin,
                          size_t *end, int depth) {
    size_t start = it.start;
    size_t stop = it.start + it.len;
    size_t dup = 0;
    bool found = false;
    int par = 0, brk = 0;
    for (size_t i = start; i < stop; i++) {
        const LangTok *t = &s->v[i];
        if (is_punct(t, "(")) {
            par++;
        } else if (is_punct(t, ")")) {
            par--;
        } else if (is_punct(t, "[")) {
            brk++;
        } else if (is_punct(t, "]")) {
            brk--;
        } else if (par == 0 && brk == 0 && t->kind == LANG_TOK_IDENT &&
                   strcasecmp(t->text, "dup") == 0) {
            dup = i;
            found = true;
            break;
        }
    }
    if (!found) {
        return 0;
    }
    if (depth >= MASM_DUP_MAX_DEPTH) {
        diag_error_c_at("AS282", a->file, s->v[start].line, s->v[start].col,
                        "DUP nesting too deep");
        return -1;
    }
    if (dup == start || dup + 1 >= stop || !is_punct(&s->v[dup + 1], "(") ||
        !is_punct(&s->v[stop - 1], ")")) {
        diag_error_c_at("AS282", a->file, s->v[start].line, s->v[start].col,
                        "unsupported MASM data initializer");
        return -1;
    }
    LangExpr *ce = NULL;
    if (!asm_parse_expr(a, s->v + start, dup - start, &ce)) {
        return -1;
    }
    int64_t n = 0;
    bool eok = asm_eval(a, ce, &n, REF_ACC_ADDR);
    lang_expr_free(ce);
    if (!eok) {
        return -1;
    }
    if (n < 0) {
        diag_error_c_at("AS263", a->file, s->v[start].line, s->v[start].col,
                        "DUP count cannot be negative");
        return -1;
    }
    *count = n;
    *begin = dup + 2;
    *end = stop - 1;
    if (*begin >= *end) {
        diag_error_c_at("AS282", a->file, s->v[start].line, s->v[start].col,
                        "DUP requires at least one initializer");
        return -1;
    }
    return 1;
}

static bool masm_list_size(Asm *a, const LangIrStmt *s, size_t begin, size_t end, int width,
                           const char *dir, int depth, uint64_t *bytes);
static bool masm_list_emit(Asm *a, const LangIrStmt *s, size_t begin, size_t end, int width,
                           const char *dir, int64_t repeat, int depth);

/* 一个初始化项的字节数（嵌套 DUP 按展开后计）。 */
static bool masm_item_size(Asm *a, const LangIrStmt *s, Slice it, int width, const char *dir,
                           int depth, uint64_t *bytes) {
    int64_t cnt = 0;
    size_t begin = 0, end = 0;
    int is_dup = masm_dup_inner(a, s, it, &cnt, &begin, &end, depth);
    if (is_dup < 0) {
        return false;
    }
    if (is_dup > 0) {
        uint64_t inner = 0;
        if (!masm_list_size(a, s, begin, end, width, dir, depth + 1, &inner)) {
            return false;
        }
        *bytes = (uint64_t)cnt * inner;
        return true;
    }
    const LangTok *first = &s->v[it.start];
    if (it.len == 1 && is_punct(first, "?")) {
        *bytes = (uint64_t)width;
        return true;
    }
    if (it.len == 1 && first->kind == LANG_TOK_STRING) {
        unsigned char *str = NULL;
        size_t nb = 0;
        char quote = 0;
        if (!decode_quoted(a, first, &str, &nb, &quote)) {
            return false;
        }
        free(str);
        uint64_t pad = 0;
        if (nb > 0 && width > 1) {
            pad = ((nb + (size_t)width - 1) / (size_t)width) * (size_t)width - nb;
        }
        *bytes = (uint64_t)nb + pad;
        return true;
    }
    *bytes = (uint64_t)width;
    return true;
}

/* 初始化列表 [begin, end) 的总字节数。 */
static bool masm_list_size(Asm *a, const LangIrStmt *s, size_t begin, size_t end, int width,
                           const char *dir, int depth, uint64_t *bytes) {
    Slice *items = NULL;
    size_t n_items = 0;
    if (!split_operands(a, s->v, end, begin, s->line, s->col, &items, &n_items)) {
        return false;
    }
    bool ok = true;
    uint64_t total = 0;
    for (size_t k = 0; ok && k < n_items; k++) {
        uint64_t one = 0;
        ok = masm_item_size(a, s, items[k], width, dir, depth, &one);
        total += one;
    }
    free(items);
    *bytes = total;
    return ok;
}

/* 发射一个初始化项。 */
static bool masm_item_emit(Asm *a, const LangIrStmt *s, Slice it, int width, const char *dir,
                           int depth) {
    int64_t cnt = 0;
    size_t begin = 0, end = 0;
    int is_dup = masm_dup_inner(a, s, it, &cnt, &begin, &end, depth);
    if (is_dup < 0) {
        return false;
    }
    if (is_dup > 0) {
        return masm_list_emit(a, s, begin, end, width, dir, cnt, depth + 1);
    }
    int sec = sec_current(a);
    Section *sc = &a->secs[sec];
    const LangTok *first = &s->v[it.start];
    if (it.len == 1 && is_punct(first, "?")) {
        sbuf_fill(&sc->bytes, 0x00, (uint64_t)width);
        return true;
    }
    if (it.len == 1 && first->kind == LANG_TOK_STRING) {
        unsigned char *str = NULL;
        size_t nb = 0;
        char quote = 0;
        if (!decode_quoted(a, first, &str, &nb, &quote)) {
            return false;
        }
        if (a->masm_bss && nb > 0) {
            diag_error_c_at("AS282", a->file, first->line, first->col,
                            "initialized data is not allowed in .DATA?");
            free(str);
            return false;
        }
        if (nb > 0) {
            asm86_mark_init(sc, sc->bytes.len);
            sbuf_putn(&sc->bytes, (const char *)str, nb);
            if (width > 1) {
                size_t pad = ((nb + (size_t)width - 1) / (size_t)width) * (size_t)width - nb;
                if (pad) {
                    sbuf_fill(&sc->bytes, 0, (uint64_t)pad);
                }
            }
        }
        free(str);
        return true;
    }
    if (a->masm_bss) {
        diag_error_c_at("AS282", a->file, first->line, first->col,
                        "initialized data is not allowed in .DATA?");
        return false;
    }
    LangExpr *e = NULL;
    if (!asm_parse_expr(a, s->v + it.start, it.len, &e)) {
        return false;
    }
    int64_t v = 0;
    bool ok = asm_eval(a, e, &v, REF_ACC_ADDR);
    lang_expr_free(e);
    if (!ok) {
        return false;
    }
    asm86_mark_init(sc, sc->bytes.len);
    return emit_value(a, v, width, dir, first->line, first->col, false);
}

/* 发射整个初始化列表，重复 repeat 次（DUP 的外层计数）。 */
static bool masm_list_emit(Asm *a, const LangIrStmt *s, size_t begin, size_t end, int width,
                           const char *dir, int64_t repeat, int depth) {
    Slice *items = NULL;
    size_t n_items = 0;
    if (!split_operands(a, s->v, end, begin, s->line, s->col, &items, &n_items)) {
        return false;
    }
    bool ok = true;
    for (int64_t r = 0; ok && r < repeat; r++) {
        for (size_t k = 0; ok && k < n_items; k++) {
            ok = masm_item_emit(a, s, items[k], width, dir, depth);
        }
    }
    free(items);
    return ok;
}

/* 顶层入口：sl 形如 `3 DUP(...)`。*count_out 返回外层计数。 */
static bool masm_dup(Asm *a, const LangIrStmt *s, Slice sl, int width, const char *dir,
                     int64_t *count_out) {
    int64_t cnt = 0;
    size_t begin = 0, end = 0;
    int is_dup = masm_dup_inner(a, s, sl, &cnt, &begin, &end, 0);
    if (is_dup <= 0) {
        return false;
    }
    if (count_out) {
        *count_out = cnt;
    }
    if (cnt == 0) {
        return true;
    }
    if (a->pass == 1) {
        int sec = sec_current(a);
        Section *sc = &a->secs[sec];
        uint64_t inner = 0;
        if (!masm_list_size(a, s, begin, end, width, dir, 1, &inner)) {
            return false;
        }
        sc->size += (uint64_t)cnt * inner;
        return true;
    }
    return masm_list_emit(a, s, begin, end, width, dir, cnt, 1);
}

/* 一段 ASM86 数据：`?`、`n DUP(?)`、字符串与整数表达式。
 * `?` 只占长度、不写真实字节，也不算初始化（ROM 映像不复制它）。
 * MASM 方言额外接受 `n DUP(初值列表)`（ADR-0217 D3），并通过
 * length_out 返回外层计数供 LENGTH/SIZE 使用。 */
static bool asm86_data(Asm *a, const LangIrStmt *s, size_t body, int width, const char *dir,
                       int64_t *length_out) {
    if (body >= s->n) {
        diag_error_c_at("AS127", a->file, s->line, s->col, "%s requires at least one operand", dir);
        return false;
    }
    Slice *slices = NULL;
    size_t count = 0;
    if (!split_operands(a, s->v, s->n, body, s->line, s->col, &slices, &count)) {
        return false;
    }
    int sec = sec_current(a);
    Section *sc = &a->secs[sec];
    bool ok = true;
    if (length_out) {
        *length_out = 1;
    }

    for (size_t k = 0; ok && k < count; k++) {
        size_t start = slices[k].start;
        size_t len = slices[k].len;
        const LangTok *first = &s->v[start];

        /* MASM：`n DUP(初值列表)`（ADR-0217 D3）。 */
        if (a->masm && masm_slice_has_dup(s, slices[k])) {
            int64_t cnt = 1;
            if (!masm_dup(a, s, slices[k], width, dir, &cnt)) {
                ok = false;
                break;
            }
            if (k == 0 && length_out) {
                *length_out = cnt;
            }
            continue;
        }

        /* `?`：保留 width 字节，不初始化。 */
        if (len == 1 && is_punct(first, "?")) {
            if (a->pass == 1) {
                sc->size += (uint64_t)width;
            } else {
                sbuf_fill(&sc->bytes, 0x00, (uint64_t)width);
            }
            continue;
        }
        if (a->masm_bss) {
            diag_error_c_at("AS282", a->file, first->line, first->col,
                            "initialized data is not allowed in .DATA?");
            ok = false;
            break;
        }
        /* `n DUP(?)`：计数是布局期常量。 */
        if (len == 5 && s->v[start + 1].kind == LANG_TOK_IDENT &&
            strcasecmp(s->v[start + 1].text, "dup") == 0 && is_punct(&s->v[start + 2], "(") &&
            is_punct(&s->v[start + 3], "?") && is_punct(&s->v[start + 4], ")")) {
            LangExpr *ce = NULL;
            if (!asm_parse_expr(a, s->v + start, 1, &ce)) {
                ok = false;
                break;
            }
            int64_t n = 0;
            bool eok = asm_eval(a, ce, &n, REF_ACC_ADDR);
            lang_expr_free(ce);
            if (!eok) {
                ok = false;
                break;
            }
            if (n < 0) {
                diag_error_c_at("AS263", a->file, first->line, first->col,
                                "DUP count cannot be negative");
                ok = false;
                break;
            }
            uint64_t total = (uint64_t)n * (uint64_t)width;
            if (a->pass == 1) {
                sc->size += total;
            } else {
                sbuf_fill(&sc->bytes, 0x00, total);
            }
            continue;
        }
        /* 字符串：按原字节写出（宽度 > 1 时整元素补零，与 db/dw 一致）。 */
        if (len == 1 && first->kind == LANG_TOK_STRING) {
            unsigned char *str = NULL;
            size_t nb = 0;
            char quote = 0;
            if (!decode_quoted(a, first, &str, &nb, &quote)) {
                ok = false;
                break;
            }
            size_t pad = 0;
            if (nb > 0 && width > 1) {
                pad = ((nb + (size_t)width - 1) / (size_t)width) * (size_t)width - nb;
            }
            if (a->pass == 1) {
                sc->size += (uint64_t)(nb + pad);
            } else if (nb > 0) {
                asm86_mark_init(sc, sc->bytes.len);
                sbuf_putn(&sc->bytes, (const char *)str, nb);
                if (pad) {
                    sbuf_fill(&sc->bytes, 0, (uint64_t)pad);
                }
            }
            free(str);
            continue;
        }
        if (a->pass == 1) {
            sc->size += (uint64_t)width;
            continue;
        }
        LangExpr *e = NULL;
        if (!asm_parse_expr(a, s->v + start, len, &e)) {
            ok = false;
            break;
        }
        asm86_mark_init(sc, sc->bytes.len);
        /* MASM 浮点初值（ADR-0231 B4）：dd/dq 单双精度、dt/do 80/128 位
         * 按浮点格式写位模式；db/dw/df/dy/dz 返回 0 回退整数路径，由
         * asm_eval 对浮点字面量报 AS011。 */
        int fkind = lang_masm_float_value(a, e, width);
        if (fkind != 0) {
            lang_expr_free(e);
            ok = fkind > 0;
            break;
        }
        int64_t v = 0;
        bool eok = asm_eval(a, e, &v, REF_ACC_ADDR);
        lang_expr_free(e);
        if (!eok) {
            ok = false;
            break;
        }
        ok = emit_value(a, v, width, dir, first->line, first->col, false);
    }
    free(slices);
    return ok;
}

/* ================================================================
 * MASM 类型与结构（ADR-0231 B4 / TC-331）
 *
 * STRUCT/STRUC/UNION 用可嵌套的绝对偏移上下文栈（a->masm_ty）：
 * STRUCT 字段顺序追加偏移、UNION 字段固定基址取最大尺寸；`ENDS` 出栈
 * 并把类型尺寸写进 asm86_width_set（复用既有 TYPE/SIZE 求值）。字段按
 * `type.field` 注册为 equ 常量。RECORD 从最高位起打包位字段，MASK/WIDTH
 * 两个一元运算符查字段掩码/位宽。TYPEDEF 是标量别名（PTR/NEAR/FAR/已有
 * 类型）。实例化 `name <类型> <初值>` 复用 asm86_def_label + emit_value/
 * masm_item_emit 写出字节。类型定义与字段注册只发生在第一趟。
 * ================================================================ */

/* 顶层类型上下文栈里「下一个字段」的绝对基址：STRUCT 用当前追加偏移
 * off；UNION 所有字段都落在进入时的 base。 */
static int64_t masm_ctx_field_base(const Asm *a) {
    if (a->n_masm_ty == 0) {
        return 0;
    }
    const int k = (int)a->n_masm_ty - 1;
    return a->masm_ty[k].kind == MASM_TY_STRUCT ? a->masm_ty[k].off : a->masm_ty[k].base;
}

/* 把字段（含重复名检查）追加进类型 t；返回借用指针（重复时 NULL）。 */
static MasmField *masm_field_add(Asm *a, MasmType *t, const char *name, int64_t offset,
                                 int64_t size, int64_t elem, int line, int col) {
    if (masm_field_find(a, t, name)) {
        diag_error_c_at("AS282", a->file, line, col, "duplicate field '%s' in type '%s'", name,
                        t->name);
        return NULL;
    }
    if (t->n_fields == t->cap_fields) {
        size_t ncap = t->cap_fields ? t->cap_fields * 2 : 4;
        MasmField *nf = (MasmField *)xrealloc(t->fields, ncap * sizeof *nf);
        t->fields = nf;
        t->cap_fields = ncap;
    }
    MasmField *f = &t->fields[t->n_fields++];
    memset(f, 0, sizeof *f);
    f->name = lang_pool_intern(a->pool, name, strlen(name));
    f->offset = offset;
    f->size = size;
    f->elem = elem;
    return f;
}

/* 按元素宽度取回规范数据伪指令名（供 emit_value/masm_item_emit 报错用）。 */
static const char *masm_width_dir(int w) {
    switch (w) {
    case 1:
        return "db";
    case 2:
        return "dw";
    case 4:
        return "dd";
    case 6:
        return "df";
    case 10:
        return "dt";
    case 16:
        return "do";
    case 32:
        return "dy";
    case 64:
        return "dz";
    default:
        return "dq";
    }
}

/* `name STRUCT [align]` / `name STRUC [align]` / `name UNION`。 */
bool masm_struct_begin(Asm *a, const LangIrStmt *s, size_t body, int kind) {
    const char *name = s->v[body].text;
    int64_t align = kind == MASM_TY_STRUCT ? 2 : 1;

    /* STRUCT 可选对齐值（`name STRUCT <align>`），必须是 2 的幂。 */
    if (kind == MASM_TY_STRUCT && body + 2 < s->n) {
        LangExpr *e = NULL;
        if (!asm_parse_expr(a, s->v + body + 2, s->n - body - 2, &e)) {
            return false;
        }
        if (expr_has_symbol(a, e)) {
            diag_error_c_at("AS282", a->file, s->v[body + 2].line, s->v[body + 2].col,
                            "structure alignment must be a constant");
            lang_expr_free(e);
            return false;
        }
        int64_t v = 0;
        bool ok = asm_eval(a, e, &v, REF_ACC_ADDR);
        lang_expr_free(e);
        if (!ok) {
            return false;
        }
        if (v <= 0 || (v & (v - 1)) != 0) {
            diag_error_c_at("AS282", a->file, s->v[body + 2].line, s->v[body + 2].col,
                            "structure alignment must be a power of two");
            return false;
        }
        align = v;
    }

    int64_t parent_base = masm_ctx_field_base(a);

    if (a->pass == 1) {
        MasmType *t = masm_type_add(a, name, kind);
        t->align = align;
        t->size = 0;
        t->n_fields = 0;
        t->target = NULL;
    }

    if (a->n_masm_ty == a->cap_masm_ty) {
        size_t ncap = a->cap_masm_ty ? a->cap_masm_ty * 2 : 4;
        a->masm_ty = xrealloc(a->masm_ty, ncap * sizeof *a->masm_ty);
        a->cap_masm_ty = ncap;
    }
    int k = (int)a->n_masm_ty++;
    a->masm_ty[k].name = lang_pool_intern(a->pool, name, strlen(name));
    a->masm_ty[k].kind = kind;
    a->masm_ty[k].base = parent_base;
    a->masm_ty[k].off = kind == MASM_TY_STRUCT ? parent_base : 0;
    a->masm_ty[k].align = align;
    a->seen_stmt = true;
    return true;
}

/* 结构体内的字段声明 `name DB/DW/DD/… <初值>`：只算尺寸，不写字节。 */
bool masm_struct_field(Asm *a, const LangIrStmt *s, size_t body, const char *dir) {
    const char *fname = s->v[body].text;
    int width = data_width(dir);

    if (a->pass == 1) {
        const int k = (int)a->n_masm_ty - 1;
        const char *tname = a->masm_ty[k].name;
        MasmType *t = masm_type_find(a, tname);
        int64_t offset = masm_ctx_field_base(a);
        uint64_t fsize = 0;
        if (!masm_list_size(a, s, body + 2, s->n, width, dir, 0, &fsize)) {
            return false;
        }
        MasmField *f = masm_field_add(a, t, fname, offset, (int64_t)fsize, width, s->v[body].line,
                                      s->v[body].col);
        if (!f) {
            return false;
        }
        asm_equ_set(a, masm_member_name(a, tname, fname), offset);
        if (a->masm_ty[k].kind == MASM_TY_STRUCT) {
            a->masm_ty[k].off = offset + (int64_t)fsize;
        } else if ((int64_t)fsize > a->masm_ty[k].off) {
            a->masm_ty[k].off = (int64_t)fsize;
        }
    }
    a->seen_stmt = true;
    return true;
}

/* `name ENDS`：结束当前 STRUCT/UNION 定义，落类型尺寸并回并父帧。 */
bool masm_struct_end(Asm *a, const LangIrStmt *s, size_t body) {
    if (a->n_masm_ty == 0) {
        diag_error_c_at("AS282", a->file, s->v[body].line, s->v[body].col,
                        "ENDS without a matching STRUCT/UNION");
        return false;
    }
    const int k = (int)a->n_masm_ty - 1;
    if (!asm_name_eq(a, s->v[body].text, a->masm_ty[k].name)) {
        diag_error_c_at("AS282", a->file, s->v[body].line, s->v[body].col,
                        "ENDS '%s' does not match '%s'", s->v[body].text, a->masm_ty[k].name);
        return false;
    }
    if (a->pass == 1) {
        MasmType *t = masm_type_find(a, a->masm_ty[k].name);
        int64_t size = a->masm_ty[k].kind == MASM_TY_STRUCT ? a->masm_ty[k].off - a->masm_ty[k].base
                                                            : a->masm_ty[k].off;
        int64_t align = a->masm_ty[k].align;
        if (align > 1 && (size % align) != 0) {
            size += align - (size % align);
        }
        t->size = size;
        t->align = align;
        asm86_width_set(a, a->masm_ty[k].name, (int)size);
        /* 把本层尺寸并进父帧：父层 struct 推进 off、union 更新最大尺寸。 */
        if (k > 0) {
            int pk = k - 1;
            if (a->masm_ty[pk].kind == MASM_TY_STRUCT) {
                a->masm_ty[pk].off += size;
            } else if (size > a->masm_ty[pk].off) {
                a->masm_ty[pk].off = size;
            }
        }
    }
    a->n_masm_ty--;
    a->seen_stmt = true;
    return true;
}

/* `name RECORD f:w[=init], …`：位字段从最高位起打包，总位宽 <= 32。 */
bool masm_record(Asm *a, const LangIrStmt *s, size_t body) {
    const char *name = s->v[body].text;

    if (a->pass != 1) {
        a->seen_stmt = true;
        return true;
    }
    if (body + 2 >= s->n) {
        diag_error_c_at("AS282", a->file, s->v[body + 1].line, s->v[body + 1].col,
                        "RECORD requires at least one field");
        return false;
    }
    Slice *slices = NULL;
    size_t nf = 0;
    if (!split_operands(a, s->v, s->n, body + 2, s->line, s->col, &slices, &nf)) {
        return false;
    }

    const char **fnames = xmalloc(nf * sizeof *fnames);
    int64_t *widths = xmalloc(nf * sizeof *widths);
    int64_t *defs = xmalloc(nf * sizeof *defs);
    int64_t total = 0;
    bool ok = true;

    for (size_t i = 0; ok && i < nf; i++) {
        Slice sl = slices[i];
        if (sl.len < 3 || s->v[sl.start].kind != LANG_TOK_IDENT ||
            !is_punct(&s->v[sl.start + 1], ":")) {
            diag_error_c_at("AS282", a->file, s->v[sl.start].line, s->v[sl.start].col,
                            "invalid RECORD field");
            ok = false;
            break;
        }
        fnames[i] = s->v[sl.start].text;
        /* 位宽：':' 之后到 '=' 或切片末尾。 */
        size_t ws = sl.start + 2;
        size_t eq = ws;
        while (eq < sl.start + sl.len && !is_punct(&s->v[eq], "=")) {
            eq++;
        }
        if (ws >= eq) {
            diag_error_c_at("AS282", a->file, s->v[sl.start].line, s->v[sl.start].col,
                            "RECORD field '%s' requires a width", fnames[i]);
            ok = false;
            break;
        }
        LangExpr *we = NULL;
        if (!asm_parse_expr(a, s->v + ws, eq - ws, &we)) {
            ok = false;
            break;
        }
        if (expr_has_symbol(a, we)) {
            diag_error_c_at("AS282", a->file, s->v[ws].line, s->v[ws].col,
                            "RECORD field width must be a constant");
            lang_expr_free(we);
            ok = false;
            break;
        }
        int64_t w = 0;
        bool weok = asm_eval(a, we, &w, REF_ACC_ADDR);
        lang_expr_free(we);
        if (!weok) {
            ok = false;
            break;
        }
        if (w <= 0 || w > 32) {
            diag_error_c_at("AS282", a->file, s->v[ws].line, s->v[ws].col,
                            "RECORD field width out of range");
            ok = false;
            break;
        }
        int64_t def = 0;
        if (eq < sl.start + sl.len) {
            size_t ds = eq + 1;
            size_t dend = sl.start + sl.len;
            if (ds >= dend) {
                diag_error_c_at("AS282", a->file, s->v[eq].line, s->v[eq].col,
                                "RECORD field '%s' has an empty default", fnames[i]);
                ok = false;
                break;
            }
            LangExpr *de = NULL;
            if (!asm_parse_expr(a, s->v + ds, dend - ds, &de)) {
                ok = false;
                break;
            }
            if (expr_has_symbol(a, de)) {
                diag_error_c_at("AS282", a->file, s->v[ds].line, s->v[ds].col,
                                "RECORD field default must be a constant");
                lang_expr_free(de);
                ok = false;
                break;
            }
            bool deok = asm_eval(a, de, &def, REF_ACC_ADDR);
            lang_expr_free(de);
            if (!deok) {
                ok = false;
                break;
            }
        }
        widths[i] = w;
        defs[i] = def;
        total += w;
    }
    if (ok && total > 32) {
        diag_error_c_at("AS282", a->file, s->v[body].line, s->v[body].col,
                        "RECORD '%s' exceeds 32 bits", name);
        ok = false;
    }
    if (ok) {
        int64_t size = total <= 8 ? 1 : (total <= 16 ? 2 : 4);
        MasmType *t = masm_type_add(a, name, MASM_TY_RECORD);
        t->size = size;
        t->align = 1;
        t->n_fields = 0;
        t->target = NULL;

        int64_t remaining = total;
        for (size_t i = 0; ok && i < nf; i++) {
            remaining -= widths[i];
            int64_t pos = remaining;
            uint64_t mask = ((1ULL << widths[i]) - 1) << pos;
            MasmField *f = masm_field_add(a, t, fnames[i], pos, 0, 0, s->v[slices[i].start].line,
                                          s->v[slices[i].start].col);
            if (!f) {
                ok = false;
                break;
            }
            f->width = widths[i];
            f->mask = (int64_t)mask;
            f->def = defs[i];
            asm_equ_set(a, masm_member_name(a, name, fnames[i]), pos);
        }
    }
    free(fnames);
    free(widths);
    free(defs);
    free(slices);
    if (ok) {
        a->seen_stmt = true;
    }
    return ok;
}

/* `name TYPEDEF <类型表达式>`：PTR BYTE/WORD/DWORD/FWORD/QWORD/TBYTE、
 * NEAR/FAR，或别名指向既有类型名。TYPE name 按目标尺寸返回。 */
bool masm_typedef(Asm *a, const LangIrStmt *s, size_t body) {
    const char *name = s->v[body].text;

    if (a->pass != 1) {
        a->seen_stmt = true;
        return true;
    }
    if (body + 2 >= s->n) {
        diag_error_c_at("AS282", a->file, s->v[body + 1].line, s->v[body + 1].col,
                        "TYPEDEF requires a type");
        return false;
    }
    const LangTok *t0 = &s->v[body + 2];
    size_t n = s->n - body - 2;
    int64_t size = 0;
    const char *target = NULL;

    if (n >= 1 && t0->kind == LANG_TOK_IDENT && strcasecmp(t0->text, "near") == 0) {
        size = 2;
    } else if (n >= 1 && t0->kind == LANG_TOK_IDENT && strcasecmp(t0->text, "far") == 0) {
        size = 4;
    } else if (n >= 2 && t0->kind == LANG_TOK_IDENT && strcasecmp(t0->text, "ptr") == 0 &&
               s->v[body + 3].kind == LANG_TOK_IDENT) {
        const char *pointee = s->v[body + 3].text;
        if (strcasecmp(pointee, "byte") == 0 || strcasecmp(pointee, "word") == 0 ||
            strcasecmp(pointee, "dword") == 0) {
            size = 2;
        } else if (strcasecmp(pointee, "fword") == 0) {
            size = 6;
        } else if (strcasecmp(pointee, "qword") == 0) {
            size = 8;
        } else if (strcasecmp(pointee, "tbyte") == 0) {
            size = 10;
        } else {
            diag_error_c_at("AS282", a->file, s->v[body + 3].line, s->v[body + 3].col,
                            "unsupported TYPEDEF pointee '%s'", pointee);
            return false;
        }
    } else if (n == 1 && t0->kind == LANG_TOK_IDENT) {
        target = lang_pool_intern(a->pool, t0->text, strlen(t0->text));
        size = masm_type_size(a, t0->text);
        if (size == 0) {
            diag_error_c_at("AS012", a->file, t0->line, t0->col, "undefined type '%s'", t0->text);
            return false;
        }
    } else {
        diag_error_c_at("AS282", a->file, t0->line, t0->col, "unsupported TYPEDEF type");
        return false;
    }

    MasmType *t = masm_type_add(a, name, MASM_TY_TYPEDEF);
    t->size = size;
    t->target = target;
    t->align = 1;
    t->n_fields = 0;
    asm86_width_set(a, name, (int)size);
    a->seen_stmt = true;
    return true;
}

/* `name <类型> <初值>` 实例化：定义数据标签、关联类型，并按类型写出字节。 */
bool masm_instance(Asm *a, const LangIrStmt *s, size_t body, const char *type) {
    const char *name = s->v[body].text;

    if (body + 2 >= s->n || !is_punct(&s->v[body + 2], "<")) {
        diag_error_c_at("AS282", a->file, s->v[body + 1].line, s->v[body + 1].col,
                        "structure instance requires a '<...>' initializer");
        return false;
    }
    int depth = 0;
    size_t close = s->n;
    for (size_t j = body + 2; j < s->n; j++) {
        if (is_punct(&s->v[j], "<")) {
            depth++;
        } else if (is_punct(&s->v[j], ">")) {
            depth--;
            if (depth == 0) {
                close = j;
                break;
            }
        }
    }
    if (close == s->n) {
        diag_error_c_at("AS282", a->file, s->v[body + 2].line, s->v[body + 2].col,
                        "unterminated '<...>' initializer");
        return false;
    }
    if (close + 1 < s->n) {
        diag_error_c_at("AS282", a->file, s->v[close + 1].line, s->v[close + 1].col,
                        "unexpected token after initializer");
        return false;
    }
    size_t init_begin = body + 3;
    size_t init_end = close;

    /* typedef 别名递归解析到最终目标类型。 */
    const MasmType *t = masm_type_find(a, type);
    for (int d = 0; t && t->kind == MASM_TY_TYPEDEF && t->target && d < 32; d++) {
        t = masm_type_find(a, t->target);
    }
    if (!t) {
        diag_error_c_at("AS012", a->file, s->v[body + 1].line, s->v[body + 1].col,
                        "undefined type '%s'", type);
        return false;
    }
    int64_t size = masm_type_size(a, type);

    if (!asm86_def_label(a, name, s->v[body].line, s->v[body].col, (int)size)) {
        return false;
    }
    if (a->pass == 1) {
        masm_sym_ty_set(a, name, type);
    }

    int sec = sec_current(a);
    Section *sc = &a->secs[sec];

    Slice *items = NULL;
    size_t n_items = 0;
    if (init_begin < init_end) {
        if (!split_operands(a, s->v, init_end, init_begin, s->line, s->col, &items, &n_items)) {
            return false;
        }
    }
    if (n_items > t->n_fields) {
        diag_error_c_at("AS282", a->file, s->v[init_begin].line, s->v[init_begin].col,
                        "too many initializers for type '%s'", type);
        free(items);
        return false;
    }

    if (t->kind == MASM_TY_RECORD) {
        int64_t result = 0;
        for (size_t i = 0; i < t->n_fields; i++) {
            const MasmField *f = &t->fields[i];
            int64_t v = f->def;
            if (i < n_items) {
                Slice it = items[i];
                if (it.len == 1 && is_punct(&s->v[it.start], "?")) {
                    v = f->def;
                } else {
                    LangExpr *e = NULL;
                    if (!asm_parse_expr(a, s->v + it.start, it.len, &e)) {
                        free(items);
                        return false;
                    }
                    bool eok = asm_eval(a, e, &v, REF_ACC_ADDR);
                    lang_expr_free(e);
                    if (!eok) {
                        free(items);
                        return false;
                    }
                }
            }
            uint64_t mask = ((1ULL << f->width) - 1) << f->offset;
            result |= (int64_t)(((uint64_t)v << f->offset) & mask);
        }
        free(items);
        if (a->pass == 1) {
            sc->size += (uint64_t)size;
        } else {
            asm86_mark_init(sc, sc->bytes.len);
            if (!emit_value(a, result, (int)size, masm_width_dir((int)size), s->v[body].line,
                            s->v[body].col, false)) {
                return false;
            }
        }
        a->seen_stmt = true;
        return true;
    }

    if (t->kind == MASM_TY_UNION) {
        /* 联合是单块存储：`<?>`/`<>` 清零；显式初值按联合尺寸写首项。 */
        if (a->pass == 1) {
            sc->size += (uint64_t)size;
        } else if (n_items == 0 || (n_items == 1 && is_punct(&s->v[items[0].start], "?"))) {
            sbuf_fill(&sc->bytes, 0x00, (uint64_t)size);
        } else {
            Slice it = items[0];
            LangExpr *e = NULL;
            if (!asm_parse_expr(a, s->v + it.start, it.len, &e)) {
                free(items);
                return false;
            }
            int64_t v = 0;
            bool eok = asm_eval(a, e, &v, REF_ACC_ADDR);
            lang_expr_free(e);
            if (!eok) {
                free(items);
                return false;
            }
            asm86_mark_init(sc, sc->bytes.len);
            if (!emit_value(a, v, (int)size, masm_width_dir((int)size), s->v[it.start].line,
                            s->v[it.start].col, false)) {
                free(items);
                return false;
            }
        }
        free(items);
        a->seen_stmt = true;
        return true;
    }

    /* STRUCT：按字段序写各字段初值，缺省/`?` 补零。 */
    if (a->pass == 1) {
        sc->size += (uint64_t)size;
        free(items);
        a->seen_stmt = true;
        return true;
    }
    bool ok = true;
    for (size_t i = 0; ok && i < t->n_fields; i++) {
        const MasmField *f = &t->fields[i];
        if (i < n_items) {
            Slice it = items[i];
            if (it.len == 1 && is_punct(&s->v[it.start], "?")) {
                sbuf_fill(&sc->bytes, 0x00, (uint64_t)f->size);
            } else if (!masm_item_emit(a, s, it, (int)f->elem, masm_width_dir((int)f->elem), 0)) {
                ok = false;
            }
        } else {
            sbuf_fill(&sc->bytes, 0x00, (uint64_t)f->size);
        }
    }
    free(items);
    if (!ok) {
        return false;
    }
    a->seen_stmt = true;
    return true;
}

/* MASM 数据伪指令（ADR-0231 B4）：db/dw/dd/dq + df/dt/do/dy/dz。
 * `df` 只开 MASM，不进共享 is_data_directive（那是 NASM 也走的判断），
 * 避免 6 字节 `df` 泄漏进 NASM 方言；dt/do/dy/dz 复用共享宽数据判断。 */
static const char *masm_data_canon(const char *w) {
    if (strcasecmp(w, "db") == 0 || strcasecmp(w, "byte") == 0 || strcasecmp(w, "sbyte") == 0) {
        return "db";
    }
    if (strcasecmp(w, "dw") == 0 || strcasecmp(w, "word") == 0 || strcasecmp(w, "sword") == 0) {
        return "dw";
    }
    if (strcasecmp(w, "dd") == 0 || strcasecmp(w, "dword") == 0 || strcasecmp(w, "sdword") == 0 ||
        strcasecmp(w, "real4") == 0) {
        return "dd";
    }
    if (strcasecmp(w, "df") == 0 || strcasecmp(w, "fword") == 0) {
        return "df";
    }
    if (strcasecmp(w, "dq") == 0 || strcasecmp(w, "qword") == 0 || strcasecmp(w, "real8") == 0) {
        return "dq";
    }
    if (strcasecmp(w, "dt") == 0 || strcasecmp(w, "tbyte") == 0 || strcasecmp(w, "real10") == 0) {
        return "dt";
    }
    if (strcasecmp(w, "do") == 0 || strcasecmp(w, "oword") == 0) {
        return "do";
    }
    if (strcasecmp(w, "dy") == 0) {
        return "dy";
    }
    if (strcasecmp(w, "dz") == 0) {
        return "dz";
    }
    return NULL;
}

static bool masm_data_directive(const char *head) { return masm_data_canon(head) != NULL; }

/* MASM 首批白名单之外的语句/修饰词：统一报 AS282（ADR-0217 D4）。 */
static bool masm_reject_word(const char *w) {
    static const char *const words[] = {"macro",   "endm",  "rept",   "repeat", "irp",    "irpc",
                                        "while",   "if",    "ife",    "ifdef",  "ifndef", "ifb",
                                        "ifnb",    "ifidn", "ifidni", "else",   "elseif", "endif",
                                        "include", "ddq",   NULL};
    for (size_t i = 0; words[i]; i++) {
        if (strcasecmp(w, words[i]) == 0) {
            return true;
        }
    }
    return false;
}

/* 孤立的块结束/分支伪指令：没有操作数，走不到上面的 `name <伪指令>`
 * 分支，单独拦下以免落到通用指令路径报「未知指令」（ADR-0231 D2）。 */
static bool masm_reject_orphan(const char *w) {
    static const char *const words[] = {"endm", "ends", "endif", "else", "elseif", NULL};
    for (size_t i = 0; words[i]; i++) {
        if (strcasecmp(w, words[i]) == 0) {
            return true;
        }
    }
    return false;
}

/* 处理器伪指令：只切位宽，不产生字节；冲突仍由 asm_bits 报既有诊断。 */
static bool masm_processor(Asm *a, const LangTok *h) {
    int bits;
    if (strcasecmp(h->text, ".8086") == 0 || strcasecmp(h->text, ".186") == 0 ||
        strcasecmp(h->text, ".286") == 0) {
        bits = 16;
    } else if (strcasecmp(h->text, ".386") == 0 || strcasecmp(h->text, ".486") == 0 ||
               strcasecmp(h->text, ".586") == 0 || strcasecmp(h->text, ".686") == 0) {
        bits = 32;
    } else {
        return false;
    }
    LangTok t = {LANG_TOK_NUMBER, bits == 16 ? "16" : "32", h->line, h->col};
    LangIrStmt ts = {0};
    ts.v = &t;
    ts.n = 1;
    if (!asm_bits(a, &ts, 0)) {
        return true; /* 已报错；告诉调用方已识别 */
    }
    a->seen_stmt = true;
    return true;
}

/* MASM `EVEN`：补到 2 字节边界，bin 下补 0x00。 */
static bool masm_even(Asm *a) {
    int sec = sec_current(a);
    Section *sc = &a->secs[sec];
    if (a->pass == 1) {
        uint64_t pad = sc->size & 1u;
        sc->size += pad;
    } else {
        uint64_t cur = sc->bytes.len;
        uint64_t pad = cur & 1u;
        if (pad) {
            sbuf_fill(&sc->bytes, 0x00, pad);
        }
    }
    if (sc->max_align < 2) {
        sc->max_align = 2;
    }
    a->seen_stmt = true;
    return true;
}

/* 打开/复用 MASM 简化段并把它设为当前段（ADR-0218 D2）。 */
static int masm_open_seg(Asm *a, const char *name, int role) {
    int idx = sec_ensure(a, name);
    if (a->secs[idx].masm_role != 0 && a->secs[idx].masm_role != role) {
        return -1;
    }
    if (a->secs[idx].absolute && a->secs[idx].masm_role == 0) {
        return -1; /* 显式 SEGMENT AT 与简化段混用 */
    }
    a->secs[idx].masm_role = role;
    a->cur = idx;
    a->seen_stmt = true;
    return idx;
}

static bool masm_model_stmt(Asm *a, const LangIrStmt *s, size_t body) {
    if (body + 1 >= s->n || s->v[body + 1].kind != LANG_TOK_IDENT) {
        diag_error_c_at("AS282", a->file, s->line, s->col, ".MODEL requires a memory model");
        return false;
    }
    const char *m = s->v[body + 1].text;
    int model = 0;
    if (strcasecmp(m, "tiny") == 0) {
        model = 1;
    } else if (strcasecmp(m, "small") == 0) {
        model = 2;
    } else if (strcasecmp(m, "compact") == 0) {
        model = 3;
    } else if (strcasecmp(m, "medium") == 0) {
        model = 4;
    } else if (strcasecmp(m, "large") == 0) {
        model = 5;
    } else if (strcasecmp(m, "huge") == 0) {
        model = 6;
    } else if (strcasecmp(m, "flat") == 0) {
        model = 7;
    }
    if (!model) {
        diag_error_c_at("AS282", a->file, s->v[body + 1].line, s->v[body + 1].col,
                        "unsupported MASM memory model '%s'", m);
        return false;
    }
    if (a->pass == 1) {
        if (a->masm_model != 0) {
            diag_error_c_at("AS282", a->file, s->line, s->col, ".MODEL may appear only once");
            return false;
        }
        bool had = false;
        for (size_t i = 0; i < a->n_secs; i++) {
            if (a->secs[i].masm_role != 0 || a->secs[i].absolute || a->secs[i].size > 0) {
                had = true;
                break;
            }
        }
        if (had) {
            diag_error_c_at("AS282", a->file, s->line, s->col,
                            ".MODEL must precede all code and data");
            return false;
        }
    }
    a->masm_model = model;
    if (model == 7 && a->bits == 16) {
        a->bits = 32;
    }
    if (a->pass == 1) {
        int64_t code_sz = (model == 4 || model == 5 || model == 6) ? 1 : 0;
        int64_t data_sz = (model == 3 || model == 5) ? 1 : (model == 6 ? 2 : 0);
        asm_equ_set(a, "@code", 0);
        asm_equ_set(a, "@data", 0);
        asm_equ_set(a, "@stack", 0);
        asm_equ_set(a, "DGROUP", 0);
        asm_equ_set(a, "@CodeSize", code_sz);
        asm_equ_set(a, "@DataSize", data_sz);
    }
    a->seen_stmt = true;
    return true;
}

static bool masm_stack_stmt(Asm *a, const LangIrStmt *s, size_t body) {
    int64_t n = 1024;
    if (body + 1 < s->n) {
        LangExpr *e = NULL;
        if (!asm_parse_expr(a, s->v + body + 1, s->n - body - 1, &e)) {
            return false;
        }
        bool ok = asm_eval(a, e, &n, REF_ACC_ADDR);
        lang_expr_free(e);
        if (!ok) {
            return false;
        }
        if (n < 0) {
            diag_error_c_at("AS263", a->file, s->line, s->col, "STACK size cannot be negative");
            return false;
        }
    }
    a->masm_stack_size = (uint64_t)n;
    a->masm_bss = false;
    if (a->masm_model == 2) {
        int idx = sec_ensure(a, "STACK");
        a->secs[idx].masm_role = 5;
        a->secs[idx].size = (uint64_t)n;
        a->cur = idx;
    }
    a->seen_stmt = true;
    return true;
}

/* MASM 语言类型关键字（COMM/PROC 等声明的前缀）：对 bin 字节无影响，
 * 接受并忽略（ADR-0231 B4）。 */
static bool masm_langtype(const char *w) {
    return strcasecmp(w, "c") == 0 || strcasecmp(w, "basic") == 0 ||
           strcasecmp(w, "fortran") == 0 || strcasecmp(w, "pascal") == 0 ||
           strcasecmp(w, "syscall") == 0 || strcasecmp(w, "stdcall") == 0;
}

/* 内建标量类型名 → 元素尺寸（MASM 6.11）；非内建返回 0。 */
static int64_t masm_builtin_size(const char *w) {
    if (strcasecmp(w, "byte") == 0 || strcasecmp(w, "sbyte") == 0) {
        return 1;
    }
    if (strcasecmp(w, "word") == 0 || strcasecmp(w, "sword") == 0) {
        return 2;
    }
    if (strcasecmp(w, "dword") == 0 || strcasecmp(w, "sdword") == 0) {
        return 4;
    }
    if (strcasecmp(w, "fword") == 0) {
        return 6;
    }
    if (strcasecmp(w, "qword") == 0) {
        return 8;
    }
    if (strcasecmp(w, "tbyte") == 0) {
        return 10;
    }
    return 0;
}

/* `COMM [[NEAR|FAR]] [langtype] label:type[:count] [, …]`：公共未初始化
 * 变量（ADR-0231 B4 最后一项）。距离/语言类型前缀「粘性」——对同一语句
 * 后续逗号分隔的声明生效直到显式改回；FAR 属 B6 报 AS282。存储复用 `?`
 * 的保留路径：第一趟推进段尺寸并登记符号，第二趟填 0x00 但不 mark_init
 * （未初始化数据不进 ROM 映像的初值前缀）。 */
static bool masm_comm(Asm *a, const LangIrStmt *s, size_t body) {
    if (a->masm_model == 0) {
        diag_error_c_at("AS282", a->file, s->line, s->col, "COMM requires .MODEL");
        return false;
    }
    const char *segname = a->masm_model == 1 ? "_TEXT" : "_BSS";
    int role = a->masm_model == 1 ? 1 : 4;
    int saved_cur = a->cur;
    int idx = masm_open_seg(a, segname, role);
    if (idx < 0) {
        diag_error_c_at("AS282", a->file, s->line, s->col,
                        "cannot mix explicit SEGMENT with simplified segments");
        return false;
    }
    Section *sc = &a->secs[idx];

    Slice *slices = NULL;
    size_t nslice = 0;
    if (!split_operands(a, s->v, s->n, body + 1, s->line, s->col, &slices, &nslice)) {
        a->cur = saved_cur;
        return false;
    }

    bool far = false;
    bool ok = true;
    for (size_t i = 0; ok && i < nslice; i++) {
        size_t k = slices[i].start;
        size_t end = slices[i].start + slices[i].len;

        while (k < end && s->v[k].kind == LANG_TOK_IDENT) {
            const char *w = s->v[k].text;
            if (strcasecmp(w, "far") == 0) {
                far = true;
                k++;
            } else if (strcasecmp(w, "near") == 0) {
                far = false;
                k++;
            } else if (masm_langtype(w)) {
                k++;
            } else {
                break;
            }
        }
        if (far) {
            const LangTok *at = (k < end) ? &s->v[k] : &s->v[end - 1];
            diag_error_c_at("AS282", a->file, at->line, at->col, "COMM FAR is not supported");
            ok = false;
            break;
        }
        if (k >= end || s->v[k].kind != LANG_TOK_IDENT) {
            diag_error_c_at("AS282", a->file, s->v[slices[i].start].line, s->v[slices[i].start].col,
                            "COMM requires label:type[:count]");
            ok = false;
            break;
        }
        const char *label = s->v[k].text;
        int lab_line = s->v[k].line;
        int lab_col = s->v[k].col;
        k++;
        if (k >= end || !is_punct(&s->v[k], ":")) {
            diag_error_c_at("AS282", a->file, lab_line, lab_col,
                            "COMM requires label:type[:count]");
            ok = false;
            break;
        }
        k++;
        if (k >= end || s->v[k].kind != LANG_TOK_IDENT) {
            diag_error_c_at("AS282", a->file, lab_line, lab_col, "COMM requires a type for '%s'",
                            label);
            ok = false;
            break;
        }
        const char *type = s->v[k].text;
        int ty_line = s->v[k].line;
        int ty_col = s->v[k].col;
        k++;

        int64_t esize = masm_builtin_size(type);
        bool is_ty = false;
        if (esize == 0) {
            esize = masm_type_size(a, type);
            is_ty = esize != 0;
        }
        if (esize == 0) {
            diag_error_c_at("AS012", a->file, ty_line, ty_col, "undefined type '%s'", type);
            ok = false;
            break;
        }

        int64_t count = 1;
        if (k < end) {
            if (!is_punct(&s->v[k], ":")) {
                diag_error_c_at("AS282", a->file, s->v[k].line, s->v[k].col,
                                "unexpected token in COMM declaration");
                ok = false;
                break;
            }
            k++;
            if (k >= end) {
                diag_error_c_at("AS282", a->file, s->v[end - 1].line, s->v[end - 1].col,
                                "COMM count requires an expression");
                ok = false;
                break;
            }
            LangExpr *ce = NULL;
            if (!asm_parse_expr(a, s->v + k, end - k, &ce)) {
                ok = false;
                break;
            }
            if (expr_has_symbol(a, ce)) {
                diag_error_c_at("AS282", a->file, s->v[k].line, s->v[k].col,
                                "COMM count requires a constant");
                lang_expr_free(ce);
                ok = false;
                break;
            }
            bool cok = asm_eval(a, ce, &count, REF_ACC_ADDR);
            lang_expr_free(ce);
            if (!cok) {
                ok = false;
                break;
            }
            if (count < 0) {
                diag_error_c_at("AS282", a->file, s->v[k].line, s->v[k].col,
                                "COMM count cannot be negative");
                ok = false;
                break;
            }
        }

        uint64_t total = (uint64_t)esize * (uint64_t)count;
        if (a->pass == 1) {
            if (!asm86_def_label(a, label, lab_line, lab_col, (int)esize)) {
                ok = false;
                break;
            }
            asm86_length_set(a, label, count);
            if (is_ty) {
                masm_sym_ty_set(a, label, type);
            }
            sc->size += total;
        } else {
            sbuf_fill(&sc->bytes, 0x00, total);
        }
    }

    a->cur = saved_cur;
    a->seen_stmt = true;
    free(slices);
    return ok;
}

/* STRUCT/STRUC/UNION 体内部：字段声明、嵌套结构/联合定义与 ENDS；
 * 此上下文中不产生字节，其余语句统一报 AS282。 */
static bool asm86_stmt_struct_body(Asm *a, const LangIrStmt *s, size_t body, const LangTok *h) {
    if (h->kind != LANG_TOK_IDENT) {
        diag_error_c_at("AS282", a->file, h->line, h->col, "unexpected token in STRUCT/UNION body");
        return false;
    }
    if (body + 1 < s->n && s->v[body + 1].kind == LANG_TOK_IDENT) {
        const char *dir = s->v[body + 1].text;
        if (strcasecmp(dir, "struct") == 0 || strcasecmp(dir, "struc") == 0) {
            return masm_struct_begin(a, s, body, MASM_TY_STRUCT);
        }
        if (strcasecmp(dir, "union") == 0) {
            return masm_struct_begin(a, s, body, MASM_TY_UNION);
        }
        if (strcasecmp(dir, "ends") == 0) {
            return masm_struct_end(a, s, body);
        }
        if (masm_data_directive(dir) &&
            !(body + 2 < s->n && s->v[body + 2].kind == LANG_TOK_IDENT &&
              strcasecmp(s->v[body + 2].text, "ptr") == 0)) {
            return masm_struct_field(a, s, body, masm_data_canon(dir));
        }
    }
    diag_error_c_at("AS282", a->file, h->line, h->col,
                    "unsupported statement in STRUCT/UNION body");
    return false;
}

/* `name <伪指令>` 的类型类分支：STRUCT/STRUC/UNION/RECORD/TYPEDEF 与类型实例。
 * 返回 1 = 已处理且成功，-1 = 已报错，0 = 不属于本组。 */
static int asm86_name_type_dir(Asm *a, const LangIrStmt *s, size_t body, const LangTok *h,
                               const char *dir) {
    if (a->masm && strcasecmp(dir, "struct") == 0) {
        return masm_struct_begin(a, s, body, MASM_TY_STRUCT) ? 1 : -1;
    }
    if (a->masm && strcasecmp(dir, "struc") == 0) {
        return masm_struct_begin(a, s, body, MASM_TY_STRUCT) ? 1 : -1;
    }
    if (a->masm && strcasecmp(dir, "union") == 0) {
        return masm_struct_begin(a, s, body, MASM_TY_UNION) ? 1 : -1;
    }
    if (a->masm && strcasecmp(dir, "record") == 0) {
        return masm_record(a, s, body) ? 1 : -1;
    }
    if (a->masm && strcasecmp(dir, "typedef") == 0) {
        return masm_typedef(a, s, body) ? 1 : -1;
    }
    /* 实例 `name TYPE <...>` 与「数据伪指令 + 成员访问操作数」同名头
     * 冲突（`DW Point.y`）：`h` 本身是数据伪指令时，`dir` 是类型名也
     * 不能当实例标签处理，留给下面的 asm86_data 解析成员访问。 */
    if (a->masm && masm_type_find(a, dir) && !masm_data_directive(h->text)) {
        return masm_instance(a, s, body, dir) ? 1 : -1;
    }
    return 0;
}

/* `name <伪指令>` 的过程/标签类分支：LABEL/PROC/ENDP/PROTO/GROUP。
 * 返回 1 = 已处理且成功，-1 = 已报错，0 = 不属于本组。 */
static int asm86_name_proc_dir(Asm *a, const LangIrStmt *s, size_t body, const LangTok *h,
                               const char *dir) {
    if (strcasecmp(dir, "label") == 0) {
        int width = 0;
        int far = -1; /* -1 未声明、0 NEAR、1 FAR */
        if (body + 2 < s->n && s->v[body + 2].kind == LANG_TOK_IDENT) {
            const char *ty = s->v[body + 2].text;
            if (strcasecmp(ty, "byte") == 0) {
                width = 1;
            } else if (strcasecmp(ty, "word") == 0) {
                width = 2;
            } else if (strcasecmp(ty, "dword") == 0) {
                width = 4;
            } else if (strcasecmp(ty, "far") == 0) {
                far = 1;
            } else if (strcasecmp(ty, "near") == 0) {
                far = 0;
            } else {
                diag_error_c_at("AS260", a->file, s->v[body + 2].line, s->v[body + 2].col,
                                "unsupported LABEL type '%s'", ty);
                return -1;
            }
        }
        a->seen_stmt = true;
        if (a->pass == 1 && far >= 0) {
            asm86_far_set(a, h->text, far);
        }
        return asm86_def_label(a, h->text, h->line, h->col, width) ? 1 : -1;
    }
    if (strcasecmp(dir, "proc") == 0) {
        return masm_proc_begin(a, s, body) ? 1 : -1;
    }
    if (strcasecmp(dir, "endp") == 0) {
        return masm_proc_endp(a, s) ? 1 : -1;
    }
    if (a->masm && strcasecmp(dir, "proto") == 0) {
        return masm_proto_stmt(a, s, body) ? 1 : -1;
    }
    if (a->masm && strcasecmp(dir, "group") == 0) {
        return asm_group(a, s, body) ? 1 : -1;
    }
    return 0;
}

/* `name <伪指令>` 的段与数据分支：SEGMENT/ENDS/DB·DW·DD 等数据伪指令。
 * 返回 1 = 已处理且成功，-1 = 已报错，0 = 不属于本组。 */
static int asm86_name_segment_dir(Asm *a, const LangIrStmt *s, size_t body, const LangTok *h,
                                  const char *dir) {
    if (strcasecmp(dir, "segment") == 0) {
        if (a->masm && a->masm_model != 0) {
            diag_error_c_at("AS282", a->file, s->line, s->col,
                            "cannot mix explicit SEGMENT with simplified"
                            " segments");
            return -1;
        }
        if (body + 3 >= s->n || s->v[body + 2].kind != LANG_TOK_IDENT ||
            strcasecmp(s->v[body + 2].text, "at") != 0) {
            diag_error_c_at(a->masm ? "AS282" : "AS261", a->file, s->line, s->col,
                            a->masm ? "unsupported SEGMENT without 'AT'"
                                    : "ASM86 SEGMENT requires 'AT <paragraph>'");
            return -1;
        }
        LangExpr *e = NULL;
        if (!asm_parse_expr(a, s->v + body + 3, s->n - body - 3, &e)) {
            return -1;
        }
        if (expr_has_symbol(a, e)) {
            diag_error_c_at("AS261", a->file, s->line, s->col,
                            "SEGMENT AT requires a constant paragraph");
            lang_expr_free(e);
            return -1;
        }
        int64_t seg = 0;
        bool eok = asm_eval(a, e, &seg, REF_ACC_ADDR);
        lang_expr_free(e);
        if (!eok) {
            return -1;
        }
        int idx = sec_ensure(a, h->text);
        a->secs[idx].absolute = true;
        a->secs[idx].abs_base = (uint64_t)seg * 16u;
        a->cur = idx;
        asm_equ_set(a, h->text, seg);
        a->seen_stmt = true;
        return 1;
    }
    if (strcasecmp(dir, "ends") == 0) {
        a->cur = -1;
        a->seen_stmt = true;
        return 1;
    }
    if (masm_data_directive(dir) && !(body + 2 < s->n && s->v[body + 2].kind == LANG_TOK_IDENT &&
                                      strcasecmp(s->v[body + 2].text, "ptr") == 0)) {
        const char *canon = masm_data_canon(dir);
        int width = data_width(canon);
        if (!asm86_def_label(a, h->text, h->line, h->col, width)) {
            return -1;
        }
        a->cur_kind = LST_KIND_DATA;
        a->seen_stmt = true;
        int64_t len = 1;
        bool dok = asm86_data(a, s, body + 2, width, canon, &len);
        if (dok && a->masm && a->pass == 1) {
            asm86_length_set(a, h->text, len);
        }
        return dok ? 1 : -1;
    }
    return 0;
}

/* `name <伪指令>`：EQU/LABEL/PROC/ENDP/SEGMENT/ENDS/DB/DW/DD 与 MASM 类型
 * 伪指令。返回 1 = 已处理且成功，-1 = 已报错，0 = 不属于本组。 */
static int asm86_stmt_name_dir(Asm *a, const LangIrStmt *s, size_t body, const LangTok *h) {
    const LangTok *dt = &s->v[body + 1];
    const char *dir = dt->text;

    if (a->masm && masm_reject_word(dir)) {
        diag_error_c_at("AS282", a->file, dt->line, dt->col, "unsupported MASM construct '%s'",
                        dir);
        return -1;
    }
    if (strcasecmp(dir, "equ") == 0) {
        a->seen_stmt = true;
        return asm_equ(a, s, body) ? 1 : -1;
    }
    int st = asm86_name_type_dir(a, s, body, h, dir);
    if (st == 0) {
        st = asm86_name_proc_dir(a, s, body, h, dir);
    }
    if (st == 0) {
        st = asm86_name_segment_dir(a, s, body, h, dir);
    }
    return st;
}

/* MASM 简化段伪指令：.MODEL/.STACK/.CODE/.DATA/.CONST/.FARDATA。
 * 返回 1 = 已处理且成功，-1 = 已报错，0 = 不属于本组。 */
static int asm86_masm_segment_word(Asm *a, const LangIrStmt *s, size_t body, const LangTok *h) {
    const char *w = h->text;
    if (strcasecmp(w, ".model") == 0) {
        return masm_model_stmt(a, s, body) ? 1 : -1;
    }
    if (strcasecmp(w, ".stack") == 0) {
        if (a->masm_model == 0) {
            diag_error_c_at("AS282", a->file, h->line, h->col, ".STACK requires .MODEL");
            return -1;
        }
        return masm_stack_stmt(a, s, body) ? 1 : -1;
    }
    if (strcasecmp(w, ".code") == 0) {
        if (a->masm_model == 0 && a->bits != 64) {
            diag_error_c_at("AS282", a->file, h->line, h->col, ".CODE requires .MODEL");
            return -1;
        }
        if (body + 1 < s->n) {
            diag_error_c_at("AS282", a->file, s->v[body + 1].line, s->v[body + 1].col,
                            "named .CODE is not supported in this batch");
            return -1;
        }
        const char *name = (lang_fmt_is_obj(a->format) && (a->bits == 64 || a->masm_model == 7))
                               ? ".text"
                               : "_TEXT";
        if (masm_open_seg(a, name, 1) < 0) {
            diag_error_c_at("AS282", a->file, h->line, h->col,
                            "cannot mix explicit SEGMENT with simplified"
                            " segments");
            return -1;
        }
        a->masm_bss = false;
        return 1;
    }
    if (strcasecmp(w, ".data") == 0) {
        if (a->masm_model == 0 && a->bits != 64) {
            diag_error_c_at("AS282", a->file, h->line, h->col, ".DATA requires .MODEL");
            return -1;
        }
        bool bss = body + 1 < s->n && is_punct(&s->v[body + 1], "?");
        bool flat_obj = lang_fmt_is_obj(a->format) && (a->bits == 64 || a->masm_model == 7);
        const char *name = flat_obj ? (bss ? ".bss" : ".data")
                                    : (a->masm_model == 1 ? "_TEXT" : (bss ? "_BSS" : "_DATA"));
        int role = a->masm_model == 1 ? 1 : (bss ? 4 : 2);
        if (masm_open_seg(a, name, role) < 0) {
            diag_error_c_at("AS282", a->file, h->line, h->col,
                            "cannot mix explicit SEGMENT with simplified"
                            " segments");
            return -1;
        }
        a->masm_bss = bss;
        return 1;
    }
    if (strcasecmp(w, ".const") == 0) {
        if (a->masm_model == 0 && a->bits != 64) {
            diag_error_c_at("AS282", a->file, h->line, h->col, ".CONST requires .MODEL");
            return -1;
        }
        bool flat_obj = lang_fmt_is_obj(a->format) && (a->bits == 64 || a->masm_model == 7);
        const char *name = flat_obj ? ".rdata" : (a->masm_model == 1 ? "_TEXT" : "CONST");
        int role = a->masm_model == 1 ? 1 : 3;
        if (masm_open_seg(a, name, role) < 0) {
            diag_error_c_at("AS282", a->file, h->line, h->col,
                            "cannot mix explicit SEGMENT with simplified"
                            " segments");
            return -1;
        }
        a->masm_bss = false;
        return 1;
    }
    if (strcasecmp(w, ".fardata") == 0) {
        if (a->masm_model == 0) {
            diag_error_c_at("AS282", a->file, h->line, h->col, ".FARDATA requires .MODEL");
            return -1;
        }
        if (a->masm_model == 1) {
            diag_error_c_at("AS282", a->file, h->line, h->col,
                            ".FARDATA is not available in tiny model");
            return -1;
        }
        /* `.FARDATA?`（未初始化 far 段）不在首批范围内（ADR-0218 D6）。
         * 此前 `?` 被当成无名段名静默落成 `.FARDATA`，会把未初始化
         * 数据写成初始化字节（ADR-0231 D2）。 */
        if (body + 1 < s->n && is_punct(&s->v[body + 1], "?")) {
            diag_error_c_at("AS282", a->file, s->v[body + 1].line, s->v[body + 1].col,
                            "'.FARDATA?' is not supported");
            return -1;
        }
        char namebuf[256];
        if (body + 1 < s->n && s->v[body + 1].kind == LANG_TOK_IDENT) {
            snprintf(namebuf, sizeof namebuf, "FAR_DATA_%s", s->v[body + 1].text);
        } else {
            snprintf(namebuf, sizeof namebuf, "FAR_DATA");
        }
        if (masm_open_seg(a, namebuf, 6) < 0) {
            diag_error_c_at("AS282", a->file, h->line, h->col,
                            "cannot mix explicit SEGMENT with simplified"
                            " segments");
            return -1;
        }
        a->masm_bss = false;
        return 1;
    }
    return 0;
}

/* MASM 其余单词伪指令：COMM/LOCAL/INVOKE、.DOSSEG/.RADIX/.STARTUP/.EXIT、
 * PUBLIC/EXTRN、标题与页伪指令、ALIGN/EVEN、OPTION、点开头的 HLL/SEH 伪
 * 指令，以及未支持关键字的拒绝。返回 1 = 已处理且成功，-1 = 已报错，
 * 0 = 不属于本组。 */
static int asm86_masm_directive_word(Asm *a, const LangIrStmt *s, size_t body, const LangTok *h) {
    const char *w = h->text;
    if (strcasecmp(w, "comm") == 0) {
        return masm_comm(a, s, body) ? 1 : -1;
    }
    if (strcasecmp(w, "local") == 0) {
        return masm_proc_local(a, s, body) ? 1 : -1;
    }
    if (strcasecmp(w, "invoke") == 0) {
        return masm_invoke_stmt(a, s, body) ? 1 : -1;
    }
    if (strcasecmp(w, ".dosseg") == 0 || strcasecmp(w, "dosseg") == 0) {
        a->masm_dosseg = true;
        a->seen_stmt = true;
        return 1;
    }
    if (strcasecmp(w, ".radix") == 0) {
        if (body + 1 >= s->n) {
            diag_error_c_at("AS282", a->file, h->line, h->col, ".RADIX requires an integer");
            return -1;
        }
        LangExpr *e = NULL;
        if (!asm_parse_expr(a, s->v + body + 1, s->n - body - 1, &e)) {
            return -1;
        }
        int64_t r = 0;
        int saved = a->masm_radix;
        a->masm_radix = 10;
        bool okr = asm_eval(a, e, &r, REF_ACC_ADDR);
        a->masm_radix = saved;
        lang_expr_free(e);
        if (!okr) {
            return -1;
        }
        if (r < 2 || r > 16) {
            diag_error_c_at("AS282", a->file, s->v[body + 1].line, s->v[body + 1].col,
                            "RADIX must be between 2 and 16");
            return -1;
        }
        a->masm_radix = (int)r;
        a->seen_stmt = true;
        return 1;
    }
    if (strcasecmp(w, ".startup") == 0) {
        if (a->pass == 1 && !define_label(a, "@Startup", h->line, h->col)) {
            return -1;
        }
        if (a->masm_model >= 2 && a->masm_model <= 6 && a->bits == 16) {
            int64_t dval = 0;
            asm_equ_find(a, "@data", &dval);
            uint8_t ds_init[5] = {0xB8, (uint8_t)(dval & 0xFF), (uint8_t)((dval >> 8) & 0xFF), 0x8E,
                                  0xD8};
            masm_emit_raw(a, ds_init, sizeof ds_init);
        }
        a->seen_stmt = true;
        return 1;
    }
    if (strcasecmp(w, ".exit") == 0) {
        if (a->masm_model == 7 || a->bits >= 32) {
            uint8_t ret1 = 0xC3;
            masm_emit_raw(a, &ret1, 1);
        } else {
            if (body + 1 < s->n) {
                LangExpr *e = NULL;
                if (!asm_parse_expr(a, s->v + body + 1, s->n - body - 1, &e)) {
                    return -1;
                }
                int64_t code = 0;
                bool okc = asm_eval(a, e, &code, REF_ACC_ADDR);
                lang_expr_free(e);
                if (!okc) {
                    return -1;
                }
                uint8_t mov_al[2] = {0xB0, (uint8_t)(code & 0xFF)};
                masm_emit_raw(a, mov_al, sizeof mov_al);
            }
            uint8_t dos_exit[4] = {0xB4, 0x4C, 0xCD, 0x21};
            masm_emit_raw(a, dos_exit, sizeof dos_exit);
        }
        a->seen_stmt = true;
        return 1;
    }
    if (strcasecmp(w, "public") == 0 || strcasecmp(w, "extrn") == 0 ||
        strcasecmp(w, "extern") == 0 || strcasecmp(w, "externdef") == 0) {
        if (lang_fmt_is_obj(a->format) && a->pass == 1) {
            bool is_pub = strcasecmp(w, "public") == 0;
            Slice *slices = NULL;
            size_t cnt = 0;
            if (!split_operands(a, s->v, s->n, body + 1, s->line, s->col, &slices, &cnt)) {
                return -1;
            }
            for (size_t k = 0; k < cnt; k++) {
                const LangTok *sym_tok = &s->v[slices[k].start];
                if (sym_tok->kind != LANG_TOK_IDENT) {
                    diag_error_c_at("AS156", a->file, sym_tok->line, sym_tok->col,
                                    "expected symbol name");
                    free(slices);
                    return -1;
                }
                bool glob = is_pub;
                if (strcasecmp(w, "externdef") == 0) {
                    glob = asm_sym_find(a, sym_tok->text) != NULL;
                }
                if (!decl_add(a, sym_tok, glob)) {
                    free(slices);
                    return -1;
                }
            }
            free(slices);
        }
        a->seen_stmt = true;
        return 1;
    }
    if (strcasecmp(w, "title") == 0 || strcasecmp(w, "subtitle") == 0 ||
        strcasecmp(w, "page") == 0 || strcasecmp(w, "echo") == 0 || strcasecmp(w, "name") == 0 ||
        strcasecmp(w, "includelib") == 0) {
        a->seen_stmt = true;
        return 1;
    }
    if (strcasecmp(w, "align") == 0) {
        a->seen_stmt = true;
        return asm_align(a, s, body + 1) ? 1 : -1;
    }
    if (strcasecmp(w, "even") == 0) {
        return masm_even(a) ? 1 : -1;
    }
    if (strcasecmp(w, "option") == 0) {
        return masm_option_stmt(a, s, body) ? 1 : -1;
    }
    if (w[0] == '.') {
        bool hll_handled = false;
        bool hll_ok = masm_hll_stmt(a, s, body, &hll_handled);
        if (hll_handled) {
            return hll_ok ? 1 : -1;
        }
        bool seh_handled = false;
        bool seh_ok = masm_seh_stmt(a, s, body, &seh_handled);
        if (seh_handled) {
            return seh_ok ? 1 : -1;
        }
        diag_error_c_at("AS282", a->file, h->line, h->col, "unsupported MASM construct '%s'", w);
        return -1;
    }
    if (masm_reject_word(w)) {
        diag_error_c_at("AS282", a->file, h->line, h->col, "unsupported MASM construct '%s'", w);
        return -1;
    }
    return 0;
}

/* 两种方言共有的语句伪指令：ASSUME/END、ORG、数据伪指令，以及最后的
 * 普通指令交给 asm_body。 */
static bool asm86_stmt_common(Asm *a, const LangIrStmt *s, size_t body, const LangTok *h) {
    if (strcasecmp(h->text, "assume") == 0 || strcasecmp(h->text, "end") == 0) {
        a->seen_stmt = true;
        return true;
    }
    if (strcasecmp(h->text, "org") == 0) {
        if (body + 1 >= s->n) {
            diag_error_c_at("AS143", a->file, s->line, s->col, "org requires an expression");
            return false;
        }
        LangExpr *e = NULL;
        if (!asm_parse_expr(a, s->v + body + 1, s->n - body - 1, &e)) {
            return false;
        }
        if (expr_has_symbol(a, e)) {
            diag_error_c_at("AS144", a->file, s->line, s->col,
                            "org requires a constant expression");
            lang_expr_free(e);
            return false;
        }
        int64_t v = 0;
        bool eok = asm_eval(a, e, &v, REF_ACC_ADDR);
        lang_expr_free(e);
        if (!eok) {
            return false;
        }
        int sec = sec_current(a);
        if (a->pass == 1) {
            a->secs[sec].size = (uint64_t)v;
        } else if ((uint64_t)v > a->secs[sec].bytes.len) {
            /* 原 ASM86 用 0xFF（ROM 填充字节）补 `ORG` 前跳留下的空隙；
             * 默认方言仍补 0x00（ADR-0162 D3，TC-222 后续）。 */
            unsigned char pad = a->compat_asm86 ? (unsigned char)(a->bin_gap_fill & 0xFF) : 0x00;
            sbuf_fill(&a->secs[sec].bytes, pad, (uint64_t)v - a->secs[sec].bytes.len);
        }
        a->seen_stmt = true;
        return true;
    }
    if (masm_data_directive(h->text)) {
        const char *canon = masm_data_canon(h->text);
        a->cur_kind = LST_KIND_DATA;
        a->seen_stmt = true;
        return asm86_data(a, s, body + 1, data_width(canon), canon, NULL);
    }

    /* 不是伪指令：普通指令。asm_labels 已经在本函数开头消费过标签，
     * 这里直接进 asm_body，避免第二次定义同名标签。 */
    return asm_body(a, s, body);
}

bool asm86_stmt(Asm *a, const LangIrStmt *s, bool *handled) {
    bool ok = true;

    *handled = true;
    size_t body = asm_labels(a, s, &ok);
    if (!ok) {
        return false;
    }
    if (body == s->n) {
        a->seen_stmt = true;
        return true;
    }
    const LangTok *h = &s->v[body];

    if (a->masm && h->kind == LANG_TOK_IDENT && h->text[0] == '.' && masm_processor(a, h)) {
        return true;
    }

    /* MASM 的 `name = expr`（ADR-0231 D2、TC-327）：可重定义数值等价，
     * 与 `name EQU expr` 共用 equ 常量表，但允许多次赋值。 */
    if (a->masm && h->kind == LANG_TOK_IDENT && body + 1 < s->n && is_punct(&s->v[body + 1], "=")) {
        return masm_assign(a, s, body);
    }

    if (a->masm && a->n_masm_ty > 0) {
        return asm86_stmt_struct_body(a, s, body, h);
    }

    if (h->kind != LANG_TOK_IDENT) {
        *handled = true;
        return asm_body(a, s, body);
    }

    if (body + 1 < s->n && s->v[body + 1].kind == LANG_TOK_IDENT) {
        int st = asm86_stmt_name_dir(a, s, body, h);
        if (st != 1 && st != 0) {
            return false;
        }
        if (st == 1) {
            return true;
        }
    }

    if (a->masm) {
        int st = asm86_masm_segment_word(a, s, body, h);
        if (st == 0) {
            st = asm86_masm_directive_word(a, s, body, h);
        }
        if (st == 0 && masm_reject_orphan(h->text)) {
            diag_error_c_at("AS282", a->file, h->line, h->col, "unsupported MASM construct '%s'",
                            h->text);
            st = -1;
        }
        if (st != 0) {
            return st > 0;
        }
    }

    return asm86_stmt_common(a, s, body, h);
}
