/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "lang_asm_internal.h"

/* lang_asm_output.c: 清单渲染、对象收尾、ROM 构建与资源释放。 */

/* ================================================================
 * 两趟汇编
 * ================================================================ */

void asm_init(Asm *a, const char *file, LangPool *pool, int *branch_near, bool *failed_stmt,
              LangAsmFormat format, int number_overflow, int max_rep, int nasm, int asm86, int masm,
              int compat_asm86, int opt_level, int bin_gap_fill, const char *const *include_dirs,
              int n_include_dirs) {
    a->file = file;
    a->pool = pool;
    a->secs = NULL;
    a->n_secs = 0;
    a->cap_secs = 0;
    a->cur = -1;
    a->org_base = 0;
    a->last_label = NULL;
    lang_symtab_init(&a->syms);
    a->equs = NULL; /* 新增字段必须在这里显式初始化：asm_init 不 memset，
                     * 松弛轮用的是栈上的 Asm（2026-11-23 踩过段错误） */
    a->n_equs = 0;
    a->cap_equs = 0;
    a->groups = NULL; /* OMF 组（ADR-0223 D9）：同上，显式置初值 */
    a->n_groups = 0;
    a->cap_groups = 0;
    /* struc 一族的上下文（TC-109）：同上，不 memset 就必须逐个置初值，
     * 否则 struc_depth 是栈上垃圾值，`struc NAME` 会写穿 struc[] 数组。 */
    a->struc_depth = 0;
    a->abs_depth = 0; /* 同上：不 memset 就必须逐个置初值（ADR-0209） */
    /* ADR-0282 D2：.cfi_* 帧状态，同样必须逐字段置初值。 */
    a->cfi.active = false;
    a->cfi.code_sec = -1;
    a->cfi.code_off = 0;
    a->cfi.eh_sec = -1;
    a->cfi.has_saved = false;
    /* `--report-isa` 收集器（TC-531 / ADR-0311）：松弛轮的栈上 Asm 默认
     * 不挂收集器，由 lang_asm_assemble 在第二趟前显式赋值。 */
    a->audit = NULL;
    a->cfi.line = 0;
    a->cfi.col = 0;
    a->cfi.cie_len = 0;
    a->cfi.cie_off = 0;
    a->cfi.cie_valid = false;
    a->cfi.pass_seen = 0;
    a->cfi.last_fde_len_off = -1;
    a->cfi.left_open = false;
    sbuf_init(&a->cfi.instr);
    a->abs_base = 0;
    a->abs_off = 0;
    a->list_on = true;     /* `[list]` 默认打开（ADR-0210） */
    a->warn_overflow = -1; /* 跟随 --number-overflow（ADR-0211） */
    a->map_seen = false;   /* `[map]` 第一条生效（ADR-0212） */
    a->map_all = false;
    a->map_path = NULL;
    a->in_istruc = false;
    a->istruc_name = NULL;
    a->istruc_base = 0;
    a->istruc_size = 0;
    a->istruc_start = 0;
    a->in_assert = false; /* #assert context (ADR-0250 D3); asm_init does not memset */
    a->deps_ir = NULL;    /* incbin dependency sink (ADR-0266); asm_init does not memset */
    a->assert_sec = -1;
    a->assert_off = 0;
    a->tatum_symtab = -1; /* reflect metadata (ADR-0251): lazy sections */
    a->tatum_strtab = -1;
    a->tatum_strs = NULL;
    a->n_tatum_strs = 0;
    a->cap_tatum_strs = 0;
    a->pass = 1;
    a->format = format;
    a->number_overflow = number_overflow;
    a->opt_level = opt_level;
    a->max_rep = max_rep > 0 ? max_rep : TATUM_DEFAULT_MAX_REP;
    a->nasm = nasm;
    a->asm86 = asm86;
    a->masm = masm;
    a->masm_model = 0;
    a->masm_stack_size = 1024;
    a->masm_bss = false;
    a->masm_radix = 10;
    a->masm_dosseg = false;
    a->masm_entry = NULL;
    a->masm_casemap = 0;
    a->masm_dotname = false;
    a->masm_expr32 = false;
    a->masm_proc_vis = 0;
    a->n_masm_hll = 0;
    a->masm_hll_id = 0;
    a->masm_types = NULL; /* TC-331：类型注册表，同上不 memset 需逐个置初值 */
    a->n_masm_types = 0;
    a->cap_masm_types = 0;
    a->masm_ty = NULL;
    a->n_masm_ty = 0;
    a->cap_masm_ty = 0;
    a->sym_ty = NULL;
    a->n_sym_ty = 0;
    a->cap_sym_ty = 0;
    memset(&a->masm_frame, 0, sizeof a->masm_frame);
    a->masm_protos = NULL;
    a->n_masm_protos = 0;
    a->cap_masm_protos = 0;
    a->compat_asm86 = compat_asm86;
    a->bin_gap_fill = bin_gap_fill;
    a->asm86_branch = 0;
    a->asm86_no_width = 0;
    a->sym_w = NULL;
    a->n_sym_w = 0;
    a->cap_sym_w = 0;
    a->sym_len = NULL;
    a->n_sym_len = 0;
    a->cap_sym_len = 0;
    a->sym_far = NULL;
    a->n_sym_far = 0;
    a->cap_sym_far = 0;
    a->proc_depth = 0;
    a->proc_epoch = 0;
    a->lbl_epoch = NULL;
    a->n_lbl_epoch = 0;
    a->cap_lbl_epoch = 0;
    a->phase = NULL;
    a->n_phase = 0;
    a->cap_phase = 0;
    a->nop_after = 0;
    a->extra_nop = NULL;
    a->n_extra_nop = 0;
    a->cap_extra_nop = 0;
    a->default_mode = -1;
    a->include_dirs = include_dirs;
    a->n_include_dirs = n_include_dirs;
    /* 默认位宽随格式：ASM86 固定 16 位；MASM 的 bin 沿用 DOS 传统取 16 位，
     * 其余格式与默认方言一致（32 位格式 32、64 位格式 64）。显式 `bits`
     * 仍受上面的门控约束（ADR-0217 D2）。 */
    a->bits = asm86 && !masm
                  ? 16
                  : (masm && format == LANG_FMT_BIN
                         ? 16
                         : (format == LANG_FMT_OMF ? 16 : (lang_fmt_is_obj32(format) ? 32 : 64)));
    /* ADR-0082 D2：NASM bin 解析器一开始就有空 .text 节，且它是当前节。
     * 这样「先写 .data 再写 .text」的输出顺序与 NASM 一致；空节不占
     * 文件字节，单节源码的产物不变。 */
    if (a->nasm && format == LANG_FMT_BIN) {
        a->cur = sec_ensure(a, ".text");
    }
    a->sym_order = NULL;
    a->n_sym_order = 0;
    a->cap_sym_order = 0;
    a->global_decls = NULL;
    a->extern_decls = NULL;
    a->n_globals = a->cap_globals = 0;
    a->n_externs = a->cap_externs = 0;
    a->type_decls = NULL;
    a->n_types = a->cap_types = 0;
    a->seen_org = false;
    a->seen_stmt = false;
    a->cpu_restricted = false;
    a->cpu_feat = cpu_feat_zero();
    a->cpu_name = "all";
    a->branch_near = branch_near;
    a->failed_stmt = failed_stmt;
    a->cur_index = 0;
    a->collect_branches = false;
    a->branches = NULL;
    a->n_branches = 0;
    a->cap_branches = 0;
    a->cur_override = 0;
    a->has_cur_override = false;
    a->rip_fixes = NULL;
    a->n_rip_fixes = 0;
    a->cap_rip_fixes = 0;
    a->want_list = false;
    a->list = NULL;
    a->xrefs = NULL;
    a->n_xrefs = 0;
    a->cap_xrefs = 0;
    a->xref_slots = NULL;
    a->xref_nbuckets = 0;
}

/* 释放节的汇编期重定位表（name 为 reloc_add 的副本）。 */
static void asm_dispose_relocs(Section *s) {
    for (size_t r = 0; r < s->n_relocs; r++) {
        free(s->relocs[r].name);
    }
    free(s->relocs);
    s->relocs = NULL;
    s->n_relocs = s->cap_relocs = 0;
}

void asm_dispose(Asm *a) {
    lang_asm_cfi_free(a);
    for (size_t k = 0; k < a->n_secs; k++) {
        free(a->secs[k].name);
        sbuf_free(&a->secs[k].bytes);
        asm_dispose_relocs(&a->secs[k]);
    }
    free(a->secs);
    free(a->equs); /* 名字借用驻留池，只释放数组（ADR-0074 D3） */
    a->equs = NULL;
    a->n_equs = a->cap_equs = 0;
    free(a->sym_w); /* ASM86 宽度表：名字借用驻留池（ADR-0162） */
    a->sym_w = NULL;
    a->n_sym_w = a->cap_sym_w = 0;
    free(a->sym_len); /* MASM 长度表（ADR-0217） */
    a->sym_len = NULL;
    a->n_sym_len = a->cap_sym_len = 0;
    free(a->sym_far); /* ASM86 远近表：名字借用驻留池（ADR-0163） */
    a->sym_far = NULL;
    a->n_sym_far = a->cap_sym_far = 0;
    free(a->lbl_epoch); /* ASM86 相位：名字借用驻留池 */
    a->lbl_epoch = NULL;
    a->n_lbl_epoch = a->cap_lbl_epoch = 0;
    free(a->phase);
    a->phase = NULL;
    a->n_phase = a->cap_phase = 0;
    free(a->extra_nop);
    a->extra_nop = NULL;
    a->n_extra_nop = a->cap_extra_nop = 0;
    free(a->tatum_strs); /* 名字借用驻留池（ADR-0251） */
    a->tatum_strs = NULL;
    a->n_tatum_strs = a->cap_tatum_strs = 0;
    lang_symtab_free(&a->syms); /* last_label 借用池，不释放 */
    for (size_t k = 0; k < a->n_sym_order; k++) {
        free(a->sym_order[k].name);
    }
    free(a->sym_order);
    a->sym_order = NULL;
    a->n_sym_order = a->cap_sym_order = 0;
    for (size_t k = 0; k < a->n_groups; k++) {
        free(a->groups[k].secs); /* 组名借用驻留池 */
    }
    free(a->groups);
    a->groups = NULL;
    a->n_groups = a->cap_groups = 0;
    for (size_t k = 0; k < a->n_globals; k++) {
        free(a->global_decls[k].name);
    }
    free(a->global_decls);
    a->global_decls = NULL;
    a->n_globals = a->cap_globals = 0;
    for (size_t k = 0; k < a->n_externs; k++) {
        free(a->extern_decls[k].name);
    }
    free(a->extern_decls);
    a->extern_decls = NULL;
    a->n_externs = a->cap_externs = 0;
    for (size_t k = 0; k < a->n_types; k++) {
        free(a->type_decls[k].name);
    }
    free(a->type_decls);
    a->type_decls = NULL;
    a->n_types = a->cap_types = 0;
    for (size_t k = 0; k < a->n_branches; k++) {
        lang_expr_free(a->branches[k].target);
    }
    free(a->branches);
    for (size_t k = 0; k < a->n_rip_fixes; k++) {
        lang_expr_free(a->rip_fixes[k].expr);
    }
    free(a->rip_fixes);
    for (size_t k = 0; k < a->n_xrefs; k++) {
        free(a->xrefs[k].name);
    }
    free(a->xrefs);
    a->xrefs = NULL;
    a->n_xrefs = a->cap_xrefs = 0;
    free(a->xref_slots); /* 名字归 xrefs[]，槽只存指针 */
    a->xref_slots = NULL;
    a->xref_nbuckets = 0;
    for (size_t k = 0; k < a->n_masm_types; k++) {
        free(a->masm_types[k].fields); /* 字段名借用驻留池（ADR-0231 B4） */
    }
    free(a->masm_frame.vars);
    a->masm_frame.vars = NULL;
    a->masm_frame.n_vars = a->masm_frame.cap_vars = 0;
    free(a->masm_protos);
    a->masm_protos = NULL;
    a->n_masm_protos = a->cap_masm_protos = 0;
    free(a->masm_types); /* 类型名借用驻留池 */
    a->masm_types = NULL;
    a->n_masm_types = a->cap_masm_types = 0;
    free(a->masm_ty); /* 名字借用驻留池 */
    a->masm_ty = NULL;
    a->n_masm_ty = a->cap_masm_ty = 0;
    free(a->sym_ty); /* 名字借用驻留池 */
    a->sym_ty = NULL;
    a->n_sym_ty = a->cap_sym_ty = 0;
    a->secs = NULL;
    a->n_secs = a->cap_secs = 0;
    a->last_label = NULL;
    a->branches = NULL;
    a->n_branches = a->cap_branches = 0;
    a->rip_fixes = NULL;
    a->n_rip_fixes = a->cap_rip_fixes = 0;
    a->want_list = false;
    a->list = NULL;
}

/* MASM 简化段的确定性基址（ADR-0218 D3）：第一趟布局后按固定角色顺序
 * 分配 16 字节对齐的段落基址，并写入 @code/@data/@stack/DGROUP 等
 * 数值 EQU。符号值仍是段内偏移，`SEG` 由 abs_base 得到段落值。 */
bool masm_assign_bases(Asm *a) {
    if (!a->masm || a->masm_model == 0) {
        return true;
    }
    int64_t code_sz = (a->masm_model == 4 || a->masm_model == 5 || a->masm_model == 6) ? 1 : 0;
    int64_t data_sz = (a->masm_model == 3 || a->masm_model == 5) ? 1 : (a->masm_model == 6 ? 2 : 0);
    asm_equ_set(a, "@CodeSize", code_sz);
    asm_equ_set(a, "@DataSize", data_sz);
    if (lang_fmt_is_obj(a->format) || a->masm_model == 7) {
        return true;
    }
    uint64_t cursor = 0;
    for (int role = 1; role <= 6; role++) {
        for (size_t i = 0; i < a->n_secs; i++) {
            Section *s = &a->secs[i];
            if (s->masm_role != role) {
                continue;
            }
            cursor = (cursor + 15u) & ~(uint64_t)15u;
            s->absolute = true;
            s->abs_base = cursor;
            cursor += s->size;
        }
    }
    int code = -1, data = -1, stack = -1;
    for (size_t i = 0; i < a->n_secs; i++) {
        int role = a->secs[i].masm_role;
        if (role == 1 && code < 0) {
            code = (int)i;
        } else if (role == 2 && data < 0) {
            data = (int)i;
        } else if (role == 5 && stack < 0) {
            stack = (int)i;
        }
    }
    if (a->masm_model == 1) { /* tiny：代码/数据/栈同段 */
        if (code >= 0) {
            data = code;
            stack = code;
        }
    }
    if (code >= 0) {
        asm_equ_set(a, "@code", (int64_t)(a->secs[code].abs_base >> 4));
    }
    if (data >= 0) {
        int64_t dg = (int64_t)(a->secs[data].abs_base >> 4);
        asm_equ_set(a, "@data", dg);
        asm_equ_set(a, "DGROUP", dg);
    }
    if (stack >= 0) {
        asm_equ_set(a, "@stack", (int64_t)(a->secs[stack].abs_base >> 4));
    }
    return true;
}

static int name_idx_cmp(const void *pa, const void *pb) {
    return strcmp(((const NameIdx *)pa)->name, ((const NameIdx *)pb)->name);
}

/* 把名字数组映射成排序下标表。skip_section 为真时跳过节符号：
 * 节名可能与用户符号同名，而节符号只经 sec_idx 引用，按名解析必须
 * 命中用户/extern 符号。返回的数组由调用方 free。 */
NameIdx *name_idx_build(const LangObjSym *syms, size_t n, bool skip_section, size_t *out_n) {
    *out_n = 0;
    if (n == 0) {
        return NULL;
    }
    NameIdx *map = (NameIdx *)xmalloc(n * sizeof *map);
    for (size_t k = 0; k < n; k++) {
        if (skip_section && syms[k].section_sym) {
            continue;
        }
        map[*out_n].name = syms[k].name;
        map[*out_n].idx = (uint32_t)k;
        (*out_n)++;
    }
    if (*out_n > 1) {
        qsort(map, *out_n, sizeof *map, name_idx_cmp);
    }
    return map;
}

const NameIdx *name_idx_find(const NameIdx *map, size_t n, const char *name) {
    NameIdx key;
    key.name = name;
    key.idx = 0;
    return n ? (const NameIdx *)bsearch(&key, map, n, sizeof *map, name_idx_cmp) : NULL;
}

/* 重定位项 -> 最终符号下标：sec_idx >= 0 时为节符号（下标 1+sec_idx），
 * 否则在排序表里二分。 */
static uint32_t asm_reloc_sym_index(const AsmReloc *r, const NameIdx *map, size_t nmap) {
    if (r->sec_idx >= 0) {
        return (uint32_t)(1 + r->sec_idx);
    }
    const NameIdx *hit = name_idx_find(map, nmap, r->name);
    return hit ? hit->idx : 0; /* 未命中不可达：名字必然来自定义/声明表 */
}

/* 把汇编状态转换为目标对象 IR。
 * 符号表顺序：NULL → 节符号（按节序）→ 用户 LOCAL 符号（按出现序）
 * → 用户 GLOBAL 符号（按出现序）。 */
/* ================================================================
 * 清单（listing）渲染
 *
 * 格式（--list）：
 *   ; tatum listing for <input>
 *   ; format <bin|elf64>
 *   ; section <name>                     ← 段切换时出现
 *   <行号>  <地址>  <字节>                <源码>
 *
 * 约定：
 *   - 地址 = org + 文件拼接偏移 + 段内偏移；地址列宽取文件末尾的位宽
 *     （16 位模式 4 位、64 位模式 8 位），值超出列宽时自然变宽。
 *   - 字节列每行最多 8 个，超出部分续行（续行行号/地址留空）。
 *   - 源码是该语句的记号连接文本：标点前后按汇编习惯收紧空白，
 *     与 `--emit-asm` 的规范化文本（一律单空格）不完全相同。
 *   - nobits 段（res* 占位）的语句不产生字节，字节列留空。
 * ================================================================ */

#define LST_BYTES_PER_ROW 8

#define LST_BYTES_WIDTH 23 /* 8 字节十六进制加分隔空格：8*3-1 */

#define LST_LINE_WIDTH 5

/* 语句源码文本：记号之间单个空格，但逗号、冒号、点号、右括号、右方
 * 括号前不留空格，左括号、左方括号、点号后不留空格（与汇编源码习惯
 * 一致：`mov dx, msg`、`section .text`、`[bp+si]`）。 */
static void lst_stmt_src(const LangIrStmt *s, SBuf *out) {
    for (size_t j = 0; j < s->n; j++) {
        const char *t = s->v[j].text;
        if (j > 0) {
            const char *prev = s->v[j - 1].text;
            size_t plen = strlen(prev);
            bool prev_digit = plen > 0 && prev[plen - 1] >= '0' && prev[plen - 1] <= '9';
            /* 远指针的 `seg:off` 冒号后不留空格（ADR-0030 D5）；标签的
             * `label:` 后面要留一空格。二者靠冒号**之前**那个记号区分：
             * 远指针的段是数值字面量（首字符是数字），标签是名字。 */
            bool after_colon = strcmp(prev, ":") == 0 && j >= 2 && s->v[j - 2].text[0] >= '0' &&
                               s->v[j - 2].text[0] <= '9';
            bool tight = strcmp(t, ",") == 0 || strcmp(t, ":") == 0 || after_colon ||
                         (strcmp(t, ".") == 0 && prev_digit) || strcmp(t, ")") == 0 ||
                         strcmp(t, "]") == 0 || strcmp(prev, "(") == 0 || strcmp(prev, "[") == 0 ||
                         strcmp(prev, ".") == 0;
            if (!tight) {
                sbuf_putc(out, ' ');
            }
        }
        sbuf_puts(out, t);
    }
}

static void lst_indent(SBuf *out, size_t n) {
    for (size_t i = 0; i < n; i++) {
        sbuf_putc(out, ' ');
    }
}

static int srcref_cmp(const void *pa, const void *pb) {
    const SrcRef *x = (const SrcRef *)pa;
    const SrcRef *y = (const SrcRef *)pb;
    if (x->line != y->line) {
        return (x->line > y->line) - (x->line < y->line);
    }
    const int cx = x->col < 0 ? 0 : x->col; /* 无列排在带列之前 */
    const int cy = y->col < 0 ? 0 : y->col;
    if (cx != cy) {
        return (cx > cy) - (cx < cy);
    }
    return (x->acc > y->acc) - (x->acc < y->acc);
}

static int xref_order_cmp(const void *pa, const void *pb) {
    const XrefOrder *x = (const XrefOrder *)pa;
    const XrefOrder *y = (const XrefOrder *)pb;
    int c = strcmp(x->name, y->name);
    if (c) {
        return c;
    }
    if (x->line != y->line) {
        return (x->line > y->line) - (x->line < y->line);
    }
    return (x->col > y->col) - (x->col < y->col);
}

/* 聚合排序：(最小引用行, 首次引用序)。第二个键不能省——原先的插入排序
 * 在最小行相等时保持创建序，只按最小行排会让「同一行引用两个符号」
 * （如 `dw A-B`）的输出次序变得不确定（ADR-0034 D3）。 */
static int xref_agg_cmp(const void *pa, const void *pb) {
    const XrefAgg *x = (const XrefAgg *)pa;
    const XrefAgg *y = (const XrefAgg *)pb;
    if (x->refs[0].line != y->refs[0].line) {
        return (x->refs[0].line > y->refs[0].line) - (x->refs[0].line < y->refs[0].line);
    }
    if (x->refs[0].col != y->refs[0].col) {
        return (x->refs[0].col > y->refs[0].col) - (x->refs[0].col < y->refs[0].col);
    }
    return (x->first_seen > y->first_seen) - (x->first_seen < y->first_seen);
}

/* 清单里的位置一律过一遍源位置表（ADR-0063 D5/D6）：输入带 `%line` 标记时
 * 给出源行，不带时原样返回 `.pp` 行号（既有 golden 因此零改动）。 */
static int src_line_of(const LangSrcMap *m, int pp_line) {
    const LangSrcMark *mk = lang_srcmap_find(m, pp_line);
    return mk ? mk->src_line : pp_line;
}

/* 该 `.pp` 行的引用是否落在宏体内；是则列号没有源意义（ADR-0063 D6）。
 * 不能由「链非空」推出来：顶层 `%rep` 的链只有 `@n`，它的列号有效
 * （ADR-0064 D4）。 */
static bool src_in_macro(const LangSrcMap *m, int pp_line) {
    const LangSrcMark *mk = lang_srcmap_find(m, pp_line);
    return mk && mk->in_macro;
}

static void render_listing_symbols(const Asm *a, const LangSrcMap *smap, SBuf *out, int addr_w) {
    size_t name_w = 16;
    size_t sec_w = 4;
    for (size_t k = 0; k < a->n_sym_order; k++) {
        size_t l = strlen(a->sym_order[k].name);
        if (l > name_w) {
            name_w = l;
        }
        int sec = a->sym_order[k].section;
        if (sec >= 0) {
            size_t sl = strlen(a->secs[sec].name);
            if (sl > sec_w) {
                sec_w = sl;
            }
        }
    }

    /* 符号表：定义行从符号表里取（sym_order 只记段与偏移）。
     * 空表只留一行计数，不打空表头——空表头看着像坏了。 */
    size_t n_def = 0;
    for (size_t k = 0; k < a->n_sym_order; k++) {
        if (a->sym_order[k].section >= 0) {
            n_def++;
        }
    }
    sbuf_printf(out, "\n; symbols (%zu)\n", n_def);
    if (n_def > 0) {
        sbuf_printf(out, "%-*s  %-*s  %-*s  %s\n", (int)name_w, "name", addr_w, "value", (int)sec_w,
                    "sec", "line");
    }
    for (size_t k = 0; k < a->n_sym_order; k++) {
        const LangObjSym *sy = &a->sym_order[k];
        if (sy->section < 0) {
            continue;
        }
        const LangSymbol *def = lang_symtab_find(&a->syms, sy->name);
        uint64_t v = a->org_base + a->secs[sy->section].file_off + sy->offset;
        sbuf_printf(out, "%-*s  %0*" PRIX64 "  %-*s  %d\n", (int)name_w, sy->name, addr_w, v,
                    (int)sec_w, a->secs[sy->section].name, def ? src_line_of(smap, def->line) : 0);
    }

    /* 交叉引用：按符号聚合。xrefs 已按 (名字, 行) 去重（ADR-0034 D1），
     * 这里把下标按 (名字, 行) 排一次，同名相邻即为一组——组内行号天然
     * 升序且无重复，不必再查重、也不必逐组 qsort（ADR-0034 D2）。 */
    XrefOrder *ord = NULL;
    if (a->n_xrefs > 0) {
        ord = (XrefOrder *)xmalloc(a->n_xrefs * sizeof *ord);
        for (size_t k = 0; k < a->n_xrefs; k++) {
            ord[k].name = a->xrefs[k].name;
            ord[k].line = a->xrefs[k].line;
            ord[k].col = a->xrefs[k].col;
            ord[k].rec = k;
        }
        qsort(ord, a->n_xrefs, sizeof *ord, xref_order_cmp);
    }
    XrefAgg *aggs = NULL;
    size_t n_aggs = 0, cap_aggs = 0;
    for (size_t k = 0; k < a->n_xrefs;) {
        size_t end = k + 1;
        while (end < a->n_xrefs && strcmp(ord[end].name, ord[k].name) == 0) {
            end++;
        }
        if (n_aggs == cap_aggs) {
            size_t ncap = cap_aggs ? cap_aggs * 2 : 8;
            aggs = (XrefAgg *)xrealloc(aggs, ncap * sizeof *aggs);
            cap_aggs = ncap;
        }
        XrefAgg *g = &aggs[n_aggs++];
        g->name = ord[k].name;
        g->n = end - k;
        g->refs = (XrefPos *)xmalloc(g->n * sizeof *g->refs);
        g->first_seen = ord[k].rec;
        for (size_t q = k; q < end; q++) {
            g->refs[q - k].line = ord[q].line;
            g->refs[q - k].col = ord[q].col;
            g->refs[q - k].acc = a->xrefs[ord[q].rec].acc;
            if (ord[q].rec < g->first_seen) {
                g->first_seen = ord[q].rec;
            }
        }
        k = end;
    }
    free(ord);
    /* 按最小引用行升序：与清单自上而下的阅读顺序一致。 */
    if (n_aggs > 1) {
        qsort(aggs, n_aggs, sizeof *aggs, xref_agg_cmp);
    }

    sbuf_printf(out, "\n; xref (%zu)\n", n_aggs);
    if (n_aggs > 0) {
        sbuf_printf(out, "%-*s  %s\n", (int)name_w, "symbol", "refs");
    }
    for (size_t k = 0; k < n_aggs; k++) {
        sbuf_printf(out, "%-*s  ", (int)name_w, aggs[k].name);
        /* 位置过源坐标后**重排一次**（ADR-0064 D6）：分组用的键是 `.pp`
         * 位置，映射到源坐标后顺序可能反过来（宏内行 9 落在宏外行 5 之前）。
         * 宏体内的引用只到行（列在展开文本里没有源意义），无列按列 0 排；
         * 映射后同一位置可能重复（宏体两处引用共用一个调用点），打印前再
         * 去一次——这是 xref 去重键的第三次应用（ADR-0034 D1 → ADR-0062
         * D3 → 本处）。 */
        SrcRef *refs = (SrcRef *)xmalloc(aggs[k].n * sizeof *refs);
        for (size_t q = 0; q < aggs[k].n; q++) {
            refs[q].line = src_line_of(smap, aggs[k].refs[q].line);
            refs[q].col = src_in_macro(smap, aggs[k].refs[q].line) ? -1 : aggs[k].refs[q].col;
            refs[q].acc = aggs[k].refs[q].acc;
        }
        qsort(refs, aggs[k].n, sizeof *refs, srcref_cmp);
        int prev_line = -1;
        int prev_col = -1; /* -1 = 该条不带列 */
        RefAccess prev_acc = REF_ACC_NONE;
        bool any = false;
        for (size_t q = 0; q < aggs[k].n; q++) {
            /* 同位置同访问只印一次；同位置上不同访问的两条都留（ADR-0065
             * D5：宏体里的读与写会映射到同一个调用点行）。 */
            if (any && refs[q].line == prev_line && refs[q].col == prev_col &&
                refs[q].acc == prev_acc) {
                continue;
            }
            const char *acc_text = ref_access_text(refs[q].acc);
            if (refs[q].col < 0) {
                sbuf_printf(out, any ? ", %d %s" : "%d %s", refs[q].line, acc_text);
            } else {
                sbuf_printf(out, any ? ", %d:%d %s" : "%d:%d %s", refs[q].line, refs[q].col,
                            acc_text);
            }
            any = true;
            prev_line = refs[q].line;
            prev_col = refs[q].col;
            prev_acc = refs[q].acc;
        }
        free(refs);
        sbuf_putc(out, '\n');
        free(aggs[k].refs);
    }
    free(aggs);
}

/* 统计附录（ADR-0060 / TC-091）：每段一行 + 总计一行。
 *
 * 口径（ADR-0060 D2）：`size` 是字节，其余三列都是「条」。`stmts` 是
 * **展开后**落进该段的语句数，与清单行一一对应；`insns` 是类别为指令的
 * 语句数；`data` 是数据声明语句数（`db`/`dw`/`dd`/`dq`/`float`/`double`）。
 * 差额 = 布局类语句（`section`/`org`/`align`/`global`/`extern`/`type`/
 * `res*`/`bits`/`cpu`/纯标签行）。
 *
 * 段号无效的记录（第一趟失败的语句，`sec == -1`）计入总计但不进任何段行，
 * 所以**总计可能大于各行之和**——那正是「有语句没归到段」的意思。
 * `nobits` 段与空段照列：前者 `size` 有值而两条为 0，后者全 0。 */
static void render_listing_stats(const Asm *a, const LangIr *ir, SBuf *out, int addr_w) {
    size_t nsec = a->n_secs;
    size_t *stmts = (size_t *)xmalloc((nsec ? nsec : 1) * sizeof *stmts);
    size_t *insns = (size_t *)xmalloc((nsec ? nsec : 1) * sizeof *insns);
    size_t *data = (size_t *)xmalloc((nsec ? nsec : 1) * sizeof *data);
    memset(stmts, 0, (nsec ? nsec : 1) * sizeof *stmts);
    memset(insns, 0, (nsec ? nsec : 1) * sizeof *insns);
    memset(data, 0, (nsec ? nsec : 1) * sizeof *data);

    size_t t_stmts = 0, t_insns = 0, t_data = 0;
    for (size_t i = 0; i < ir->n; i++) {
        const LstRec *r = &a->list[i];
        const bool ok = (r->sec >= 0) && ((size_t)r->sec < nsec);
        const bool is_data = (r->kind == LST_KIND_DATA);
        const bool is_insn = (r->kind == LST_KIND_INSN) && r->b_len > 0;
        t_stmts++;
        t_insns += is_insn ? 1 : 0;
        t_data += is_data ? 1 : 0;
        if (ok) {
            stmts[r->sec]++;
            insns[r->sec] += is_insn ? 1 : 0;
            data[r->sec] += is_data ? 1 : 0;
        }
    }

    size_t name_w = 16;
    for (size_t k = 0; k < nsec; k++) {
        size_t l = strlen(a->secs[k].name);
        if (l > name_w) {
            name_w = l;
        }
    }

    sbuf_printf(out, "\n; stats (%zu section%s)\n", nsec, nsec == 1 ? "" : "s");
    if (nsec > 0) {
        sbuf_printf(out, "%-*s  %-*s  %5s  %5s  %5s\n", (int)name_w, "name", addr_w, "size",
                    "stmts", "insns", "data");
        uint64_t t_size = 0;
        for (size_t k = 0; k < nsec; k++) {
            t_size += a->secs[k].size;
            sbuf_printf(out, "%-*s  %0*" PRIX64 "  %5zu  %5zu  %5zu\n", (int)name_w,
                        a->secs[k].name, addr_w, a->secs[k].size, stmts[k], insns[k], data[k]);
        }
        sbuf_printf(out, "%-*s  %0*" PRIX64 "  %5zu  %5zu  %5zu\n", (int)name_w, "; total", addr_w,
                    t_size, t_stmts, t_insns, t_data);
    } else {
        sbuf_printf(out, "%-*s  %0*" PRIX64 "  %5zu  %5zu  %5zu\n", (int)name_w, "; total", addr_w,
                    (uint64_t)0, t_stmts, t_insns, t_data);
    }
    free(stmts);
    free(insns);
    free(data);
}

/* 源位置表里出现过的不同源文件数（0 表示没有标记）。`*first` 给出第一个。 */
static size_t smap_sources(const LangSrcMap *m, const char **first) {
    const char *prev = NULL;
    size_t n = 0;
    for (size_t i = 0; i < m->n; i++) {
        const char *f = m->v[i].file;
        if (!f || (prev && strcmp(prev, f) == 0)) {
            prev = f;
            continue;
        }
        if (n++ == 0) {
            *first = f;
        }
        prev = f;
    }
    return n;
}

/* ADR-0242 D3: render a native `#macro` expansion chain inner -> outer for
 * listing rows, capped at 8 rendered levels with a trailing ` <- ...`. */
#define LST_EXP_CHAIN_MAX 8

static void render_exp_chain(const LangIr *ir, int exp_id, SBuf *out) {
    int id = exp_id;
    size_t shown = 0;
    while (id > 0) {
        const LangExpNode *n = lang_exp_node(ir, id);
        if (!n) {
            break;
        }
        if (shown == LST_EXP_CHAIN_MAX) {
            sbuf_puts(out, " <- ...");
            break;
        }
        if (shown) {
            sbuf_puts(out, " <- ");
        }
        sbuf_printf(out, "#%s (%s:%d)", n->name ? n->name : "?", n->call_file ? n->call_file : "?",
                    n->call_line);
        shown++;
        id = n->parent;
    }
}

void render_listing(const Asm *a, const LangIr *ir, SBuf *out) {
    const LangSrcMap *smap = &ir->srcmap;
    const char *src0 = NULL;
    const size_t n_src = smap_sources(smap, &src0);

    sbuf_printf(out, "; tatum listing for %s", a->file ? a->file : "<input>");
    /* 有标记才补源文件（ADR-0063 D7）：无标记时表头一字不动，既有 golden
     * 零改动。多源（%include）时只点第一个，其余在中途用 `; source` 标出。
     * 流水线模式（ADR-0071 D8）下喂给 lang 的输入名就是源文件本身，此时
     * `(source ...)` 会与 `for ...` 重复同一路径，整个后缀省略。 */
    const bool src_is_input = src0 && a->file && strcmp(src0, a->file) == 0;
    if (!src_is_input) {
        if (n_src == 1) {
            sbuf_printf(out, " (source %s)", src0);
        } else if (n_src > 1) {
            sbuf_printf(out, " (source %s +%zu more)", src0, n_src - 1);
        }
    }
    sbuf_putc(out, '\n');
    sbuf_printf(out, "; format %s\n", lang_fmt_name(a->format));

    /* 地址列宽按文件末尾的位宽决定：同一份清单内列宽一致，便于逐行对照 */
    const int addr_w = (a->bits == 16) ? 4 : 8;

    int last_sec = -2;                             /* -1 也合法：尚未进入任何段 */
    const char *last_src = n_src ? src0 : a->file; /* 中途换源文件时打一行 */
    for (size_t i = 0; i < ir->n; i++) {
        const LangIrStmt *s = &ir->v[i];
        const LstRec *r = &a->list[i];
        /* `[list -]` 之后的行不输出（ADR-0210 D3）；布局、字节、符号区与
         * 统计不受影响，只跳过这一行的渲染。 */
        if (!r->listed) {
            continue;
        }
        const LangSrcMark *mk = lang_srcmap_find(smap, s->line);
        const int row_line = mk ? mk->src_line : s->line;

        /* 第一趟失败的语句（ADR-0039 D5 继续收错之后可能出现）记录停在初值
         * 上：sec = -1、无地址无字节。段号只在这里越界一次判定，下面沿用。 */
        const bool has_sec = r->sec >= 0 && (size_t)r->sec < a->n_secs;

        const char *row_file = (mk && mk->file) ? mk->file : s->file;
        if (row_file && (!last_src || strcmp(last_src, row_file) != 0)) {
            sbuf_printf(out, "; source %s\n", row_file);
            last_src = row_file;
        }

        if (r->sec != last_sec) {
            if (has_sec) {
                sbuf_printf(out, "; section %s\n", a->secs[r->sec].name);
            }
            last_sec = r->sec;
        }

        uint64_t addr = r->base;
        if (has_sec) {
            addr += a->secs[r->sec].file_off + r->off;
        }
        const unsigned char *bytes = NULL;
        size_t n = 0;
        if (has_sec && r->b_len > 0) {
            bytes = (const unsigned char *)a->secs[r->sec].bytes.data + r->b_off;
            n = r->b_len;
        }

        SBuf src;
        sbuf_init(&src);
        lst_stmt_src(s, &src);

        size_t rows = (n + LST_BYTES_PER_ROW - 1) / LST_BYTES_PER_ROW;
        if (rows == 0) {
            rows = 1;
        }
        for (size_t row = 0; row < rows; row++) {
            if (row == 0) {
                sbuf_printf(out, "%*d", LST_LINE_WIDTH, row_line);
                sbuf_puts(out, "  ");
                sbuf_printf(out, "%0*" PRIX64, addr_w, addr);
            } else {
                lst_indent(out, LST_LINE_WIDTH + 2 + (size_t)addr_w);
            }
            sbuf_puts(out, "  ");

            SBuf hex;
            sbuf_init(&hex);
            for (size_t j = row * LST_BYTES_PER_ROW; j < n && j < (row + 1) * LST_BYTES_PER_ROW;
                 j++) {
                if (j > row * LST_BYTES_PER_ROW) {
                    sbuf_putc(&hex, ' ');
                }
                sbuf_printf(&hex, "%02X", bytes[j]);
            }
            if (hex.len > 0) {
                sbuf_putn(out, hex.data, hex.len);
            }
            sbuf_free(&hex);

            if (row == 0 && src.len > 0) {
                size_t hexlen = n > LST_BYTES_PER_ROW ? LST_BYTES_WIDTH : (n ? n * 3 - 1 : 0);
                if (hexlen < LST_BYTES_WIDTH) {
                    lst_indent(out, LST_BYTES_WIDTH - hexlen);
                }
                sbuf_puts(out, "  ");
                sbuf_putn(out, src.data, src.len);
                /* ADR-0106 D4：「有大小、没字节」的行（nobits 段的 `res*`、
                 * 段内 `align`）把占用量写出来。`size` 取第一趟布局的结果，
                 * 与地址列同源——`resb 4*N` 与 `align` 的填充量只有布局后
                 * 才确定，按源码里的数量重算会算错。只在 `b_len == 0` 时
                 * 追加：有字节的行由字节列说明长度，再加一遍是噪声。 */
                if (r->b_len == 0 && r->size > 0) {
                    sbuf_printf(out, "  ; 占 %" PRIu64 " 字节", r->size);
                }
                /* 宏展开来源（ADR-0063 D5）：只标在语句首行，跟在源码文本
                 * 之后，不参与列对齐——末列追加不影响前面的列。 */
                if (mk && mk->chain) {
                    sbuf_printf(out, "  ; <- %s", mk->chain);
                } else if (s->exp_id != 0) {
                    /* ADR-0242 D3: native expansion chain when no `%line`
                     * chain exists (or the mark has no chain to fall back on). */
                    SBuf chain;
                    sbuf_init(&chain);
                    render_exp_chain(ir, s->exp_id, &chain);
                    if (chain.len > 0) {
                        sbuf_puts(out, "  ; <- ");
                        sbuf_putn(out, chain.data, chain.len);
                    }
                    sbuf_free(&chain);
                }
            }
            sbuf_putc(out, '\n');
        }
        sbuf_free(&src);
    }

    render_listing_symbols(a, smap, out, addr_w);
    render_listing_stats(a, ir, out, addr_w);
}

/* NASM `[map]` 的文本骨架（ADR-0212 / TC-300）：以 tatum 自己的首行
 * 声明来源，列宽与 NASM 3.02 实测对齐；缺失的段属性写 `not defined`。 */
static void map_rule(SBuf *out, const char *prefix, const char *text) {
    size_t n = strlen(prefix) + strlen(text);
    sbuf_printf(out, "%s%s", prefix, text);
    while (n < 80) {
        sbuf_putc(out, '-');
        n++;
    }
    sbuf_putc(out, '\n');
}

static const char *map_sec_name(const Section *s) {
    return s->name && s->name[0] ? s->name : ".text";
}

static void map_section_rule(SBuf *out, const char *name) {
    size_t n = 13 + strlen(name) + 1; /* "---- Section " + 名字 + 空格 */
    sbuf_printf(out, "\n---- Section %s ", name);
    while (n < 80) {
        sbuf_putc(out, '-');
        n++;
    }
    sbuf_putc(out, '\n');
}

static void map_kv_hex(SBuf *out, const char *key, uint64_t v) {
    sbuf_printf(out, "%-8s%19llX\n", key, (unsigned long long)v);
}

static void map_kv_dec(SBuf *out, const char *key, uint64_t v) {
    sbuf_printf(out, "%-8s%19llu\n", key, (unsigned long long)v);
}

void render_map(const Asm *a, const char *output_name, SBuf *out) {
    map_rule(out, "- ", "tatum Map file ");
    sbuf_printf(out, "\nSource file:  %s\n", a->file ? a->file : "");
    sbuf_printf(out, "Output file:  %s\n", output_name && output_name[0] ? output_name : "-");
    map_rule(out, "\n-- Program origin ", "");
    sbuf_printf(out, "\n%08llX\n", (unsigned long long)a->org_base);
    map_rule(out, "\n-- Sections (summary) ", "");
    sbuf_printf(out, "\nVstart            Start             Stop              "
                     "Length    Class     Name\n");
    for (size_t i = 0; i < a->n_secs; i++) {
        const Section *s = &a->secs[i];
        uint64_t start = a->org_base + s->file_off;
        uint64_t stop = start + s->size;
        const char *cls = s->type == LANG_SEC_NOBITS ? "nobits" : "progbits";
        sbuf_printf(out, "%16llX%18llX%18llX  %08llX  %-8s  %s\n", (unsigned long long)start,
                    (unsigned long long)start, (unsigned long long)stop,
                    (unsigned long long)s->size, cls, map_sec_name(s));
    }
    if (a->map_all) {
        map_rule(out, "\n-- Sections (detailed) ", "");
        for (size_t i = 0; i < a->n_secs; i++) {
            const Section *s = &a->secs[i];
            uint64_t start = a->org_base + s->file_off;
            const char *cls = s->type == LANG_SEC_NOBITS ? "nobits" : "progbits";
            map_section_rule(out, map_sec_name(s));
            sbuf_putc(out, '\n');
            sbuf_printf(out, "%-11s%s\n", "class:", cls);
            map_kv_dec(out, "length:", s->size);
            map_kv_hex(out, "start:", start);
            if (s->align_declared) {
                map_kv_dec(out, "align:", s->attr_align);
            } else {
                sbuf_printf(out, "%-11snot defined\n", "align:");
            }
            sbuf_printf(out, "%-11snot defined\n", "follows:");
            map_kv_hex(out, "vstart:", start);
            if (s->align_declared) {
                map_kv_dec(out, "valign:", s->attr_align);
            } else {
                sbuf_printf(out, "%-11snot defined\n", "valign:");
            }
            sbuf_printf(out, "%-11snot defined\n", "vfollows:");
        }
    }
    map_rule(out, "\n-- Symbols ", "");
    if (a->map_all) {
        for (size_t si = 0; si < a->n_secs; si++) {
            bool any = false;
            for (size_t k = 0; k < a->n_sym_order; k++) {
                const LangObjSym *y = &a->sym_order[k];
                if (y->section == (int)si && !y->section_sym) {
                    any = true;
                    break;
                }
            }
            if (!any) {
                continue;
            }
            map_section_rule(out, map_sec_name(&a->secs[si]));
            sbuf_printf(out, "\nReal              Virtual           Name\n");
            for (size_t k = 0; k < a->n_sym_order; k++) {
                const LangObjSym *y = &a->sym_order[k];
                if (y->section != (int)si || y->section_sym) {
                    continue;
                }
                uint64_t addr = a->org_base + a->secs[si].file_off + y->offset;
                sbuf_printf(out, "%16llX%18llX  %s\n", (unsigned long long)addr,
                            (unsigned long long)addr, y->name);
            }
        }
    }
    sbuf_putc(out, '\n');
}

/* ASM86 绝对段的 ROM 映像（ADR-0162 D4）。把各绝对段的初始化区间复制到
 * 一个连续窗口，替换所有节缓冲；随后既有的 bin writer 直接输出该窗口。
 * 无 `--rom-size` 时按 [最小初始化地址, 最大结束地址] 紧凑输出。 */
bool asm86_build_rom(Asm *a, const LangAsmOptions *opt) {
    uint64_t min_addr = 0, max_addr = 0;
    bool have = false;

    for (size_t k = 0; k < a->n_secs; k++) {
        Section *s = &a->secs[k];
        if (!s->absolute || !s->has_init) {
            continue;
        }
        uint64_t start = s->abs_base + s->first_init;
        uint64_t end = s->abs_base + s->size;
        if (!have) {
            min_addr = start;
            max_addr = end;
            have = true;
        } else {
            if (start < min_addr) {
                min_addr = start;
            }
            if (end > max_addr) {
                max_addr = end;
            }
        }
    }
    if (!have) {
        return true;
    }

    uint64_t size = opt ? opt->rom_size : 0;
    uint64_t win_start = min_addr;
    uint64_t win_len = max_addr - min_addr;
    if (size > 0) {
        if ((size & (size - 1)) != 0) {
            diag_error_c_at("AS263", a->file, 0, 0, "ROM size must be a power of two");
            return false;
        }
        win_start = (min_addr / size) * size;
        win_len = size;
        if (max_addr > win_start + win_len) {
            diag_error_c_at("AS262", a->file, 0, 0,
                            "initialised segments do not fit in the ROM window "
                            "[0x%llX, 0x%llX)",
                            (unsigned long long)win_start,
                            (unsigned long long)(win_start + win_len));
            return false;
        }
    }

    /* 初始化区间不得重叠：两个绝对段写到同一物理字节是源错误。 */
    for (size_t i = 0; i < a->n_secs; i++) {
        Section *si = &a->secs[i];
        if (!si->absolute || !si->has_init) {
            continue;
        }
        uint64_t b0 = si->abs_base + si->first_init;
        uint64_t e0 = si->abs_base + si->size;
        for (size_t j = i + 1; j < a->n_secs; j++) {
            Section *sj = &a->secs[j];
            if (!sj->absolute || !sj->has_init) {
                continue;
            }
            uint64_t b1 = sj->abs_base + sj->first_init;
            uint64_t e1 = sj->abs_base + sj->size;
            if (b0 < e1 && b1 < e0) {
                diag_error_c_at("AS262", a->file, 0, 0,
                                "absolute segments '%s' and '%s' overlap in the "
                                "ROM image",
                                si->name, sj->name);
                return false;
            }
        }
    }

    unsigned char fill = 0;
    if (opt && opt->rom_fill_set) {
        fill = (unsigned char)(opt->rom_fill & 0xFF);
    } else if (size > 0) {
        fill = 0xFF;
    }

    SBuf img;
    sbuf_init(&img);
    sbuf_fill(&img, fill, win_len);

    for (size_t k = 0; k < a->n_secs; k++) {
        Section *s = &a->secs[k];
        if (!s->absolute || !s->has_init) {
            continue;
        }
        uint64_t off = s->abs_base + s->first_init - win_start;
        uint64_t n = s->size - s->first_init;
        if (s->first_init + n > s->bytes.len) {
            n = s->bytes.len > s->first_init ? s->bytes.len - s->first_init : 0;
        }
        if (n > 0 && off + n <= img.len) {
            memcpy(img.data + off, s->bytes.data + s->first_init, (size_t)n);
        }
    }
    if (opt && opt->rom_checksum && img.len > 0) {
        unsigned sum = 0;
        for (size_t i = 0; i + 1 < img.len; i++) {
            sum += (unsigned char)img.data[i];
        }
        img.data[img.len - 1] = (char)((0u - sum) & 0xFFu);
    }

    /* 清空原有节：符号仍保留（bin 不消费），只留一个映像节。 */
    for (size_t k = 0; k < a->n_secs; k++) {
        sbuf_free(&a->secs[k].bytes);
        sbuf_init(&a->secs[k].bytes);
        a->secs[k].size = 0;
        a->secs[k].has_init = false;
        a->secs[k].first_init = 0;
    }
    int idx = sec_ensure(a, ".rom");
    Section *rs = &a->secs[idx];
    rs->type = LANG_SEC_PROGBITS;
    rs->size = win_len;
    rs->absolute = false;
    rs->has_init = true;
    rs->first_init = 0;
    rs->abs_base = win_start;
    rs->bytes = img;
    a->cur = idx;
    return true;
}

void asm_finalize_obj(Asm *a, LangObj *obj) {
    obj->bin_section_align = a->nasm && a->format == LANG_FMT_BIN;
    obj->org_base = obj->bin_section_align ? a->org_base : 0;
    for (size_t k = 0; k < a->n_secs; k++) {
        Section *s = &a->secs[k];
        int idx = lang_obj_add_section(obj, s->name);
        LangObjSection *os = &obj->secs[(size_t)idx];
        os->type = s->type;
        os->flags = s->flags;
        /* ADR-0082：bin 的节间对齐只认 `section align=`，不把节内
         * `align N` 伪指令的最大对齐混进来（NASM 的 outbin 也只读
         * 节属性）；对象格式仍维持 sh_addralign 的既有口径。 */
        if (obj->bin_section_align) {
            os->align = s->attr_align;
        } else {
            os->align = s->attr_align > s->max_align ? s->attr_align : s->max_align;
        }
        os->align_declared = s->align_declared;
        os->bits = (uint8_t)s->bits;    /* ADR-0224：OMF 按节位宽写 P 位 */
        os->comdat_sel = s->comdat_sel; /* ADR-0278 D2：COFF COMDAT */
        os->comdat_assoc = s->comdat_assoc;
        /* ADR-0282 D3：.eh_frame 收尾（补齐到 8 的倍数）会改节尺寸，
         * 必须在取 os->size 之前做。 */
        lang_asm_cfi_section_finalize(a, s);
        os->size = s->size;
        os->bytes = s->bytes;
        sbuf_init(&s->bytes); /* 所有权移交，asm_dispose 不再释放内容 */
    }
    for (size_t k = 0; k < a->n_groups; k++) {
        int g = lang_obj_add_group(obj, a->groups[k].name);
        for (size_t m = 0; m < a->groups[k].n_secs; m++) {
            lang_obj_group_add_sec(obj, g, a->groups[k].secs[m]);
        }
    }
    lang_obj_add_sym(obj, "", -1, 0, false, false); /* NULL 符号 */
    for (size_t k = 0; k < a->n_secs; k++) {
        lang_obj_add_sym(obj, a->secs[k].name, (int)k, 0, false, true);
    }
    for (int pass = 0; pass < 2; pass++) {
        for (size_t k = 0; k < a->n_sym_order; k++) {
            LangObjSym *rec = &a->sym_order[k];
            if ((pass == 0) == rec->global) { /* pass0=LOCAL, pass1=GLOBAL */
                continue;
            }
            size_t si =
                lang_obj_add_sym(obj, rec->name, rec->section, rec->offset, rec->global, false);
            obj->syms[si].sym_type = rec->sym_type;
            /* ADR-0283 D5: symbols defined in a TLS section are STT_TLS. */
            if (rec->section >= 0 && rec->section < (int)a->n_secs &&
                (a->secs[rec->section].flags & ELF64_SHF_TLS) != 0) {
                obj->syms[si].sym_type = LANG_SYM_TLS;
            }
            /* 默认 bind 已由 lang_obj_add_sym 按 global 派生；只有 weak 这类
             * 显式非 LOCAL 声明才覆盖（ADR-0093 D4）。 */
            if (rec->bind != LANG_BIND_LOCAL) {
                obj->syms[si].bind = rec->bind;
            }
            obj->syms[si].vis = rec->vis;
            obj->syms[si].private_extern = rec->private_extern;
            obj->syms[si].common = rec->common;
            obj->syms[si].common_size = rec->common_size;
            obj->syms[si].common_align = rec->common_align;
        }
    }
    /* 重定位转换必须在符号表就绪后：普通/外部符号按名解析下标。
     * 名字表只建一次，循环内二分（ADR-0033 D3）。 */
    size_t reloc_map_n = 0;
    NameIdx *reloc_map = name_idx_build(obj->syms, obj->n_syms, true, &reloc_map_n);
    for (size_t k = 0; k < a->n_secs; k++) {
        Section *s = &a->secs[k];
        for (size_t r = 0; r < s->n_relocs; r++) {
            lang_obj_add_reloc(obj, (int)k, s->relocs[r].offset, s->relocs[r].type,
                               s->relocs[r].addend,
                               asm_reloc_sym_index(&s->relocs[r], reloc_map, reloc_map_n));
        }
    }
    free(reloc_map);
}
