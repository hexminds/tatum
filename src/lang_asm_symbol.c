/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "lang_asm_internal.h"

#include "lang_asm_reserved.h"

/* lang_asm_symbol.c: 段、标签、equ、声明、struc 与 ASM86 符号状态。 */

/* ================================================================
 * 段管理
 * ================================================================ */

int sec_find(const Asm *a, const char *name) {
    for (size_t i = 0; i < a->n_secs; i++) {
        if (asm_name_eq(a, a->secs[i].name, name)) {
            return (int)i;
        }
    }
    return -1;
}

/* 公认默认属性（D5）：.text→exec+alloc、.data→write+alloc、
 * .bss→nobits+write+alloc；其余 alloc/progbits/noexec/nowrite/align=1。
 * 默认对齐按节的用途给下限（ADR-0031 D6）：`.text` 16（函数入口与
 * 指令块的通行约定，NASM 3.02 同值）、`.data`/`.rodata`/`.bss` 8
 * （保证 `dq` 与 SSE 对齐访存落在自然边界上；NASM 的 `.data` 只给 4，
 * 本仓刻意更保守）。显式 `align=` 仍是独立的属性声明，最终取
 * `max(attr_align, max_align)`。 */
void sec_default_attrs(const char *name, LangSecType *type, uint32_t *flags, uint64_t *align) {
    *type = LANG_SEC_PROGBITS;
    *flags = ELF64_SHF_ALLOC;
    *align = 1;
    if (strcmp(name, ".text") == 0) {
        *flags |= ELF64_SHF_EXECINSTR;
        *align = 16;
    } else if (strcmp(name, ".data") == 0) {
        *flags |= ELF64_SHF_WRITE;
        *align = 8;
    } else if (strcmp(name, ".bss") == 0) {
        *type = LANG_SEC_NOBITS;
        *flags |= ELF64_SHF_WRITE;
        *align = 8;
    } else if (strcmp(name, ".rodata") == 0) {
        *align = 8;
    } else if (strcmp(name, ".tdata") == 0) {
        /* ADR-0283 D5: .tdata/.tbss carry SHF_TLS (0x403 with write+alloc). */
        *flags |= ELF64_SHF_WRITE | ELF64_SHF_TLS;
        *align = 8;
    } else if (strcmp(name, ".tbss") == 0) {
        *type = LANG_SEC_NOBITS;
        *flags |= ELF64_SHF_WRITE | ELF64_SHF_TLS;
        *align = 8;
    }
}

int sec_ensure(Asm *a, const char *name) {
    int idx = sec_find(a, name);
    if (idx >= 0) {
        return idx;
    }
    if (a->n_secs == a->cap_secs) {
        size_t ncap = a->cap_secs ? a->cap_secs * 2 : 8;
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
    if (lang_fmt_is_obj(a->format)) {
        LangSecType stype;
        uint32_t sflags;
        uint64_t salign;
        sec_default_attrs(name, &stype, &sflags, &salign);
        s->type = stype;
        s->flags = sflags;
        s->attr_align = salign;
    } else if (a->nasm) {
        /* ADR-0082 D2/D3：NASM bin 的初始 .text 与按需节有自己的默认
         * 属性——默认对齐 4，.bss 是 nobits（不写进文件）。 */
        s->type = strcmp(name, ".bss") == 0 ? LANG_SEC_NOBITS : LANG_SEC_PROGBITS;
        s->flags = ELF64_SHF_ALLOC;
        if (strcmp(name, ".data") == 0 || strcmp(name, ".bss") == 0) {
            s->flags |= ELF64_SHF_WRITE;
        } else if (strcmp(name, ".text") == 0) {
            s->flags |= ELF64_SHF_EXECINSTR;
        }
        s->attr_align = 4;
    } else {
        /* tatum 方言的 bin 模式无节属性：保持 flat binary 旧行为。 */
        s->type = LANG_SEC_PROGBITS;
        s->flags = ELF64_SHF_ALLOC;
        s->attr_align = 1;
    }
    s->max_align = 1;
    s->bits = a->bits; /* ADR-0224：新节继承当前位宽 */
    s->attrs_declared = false;
    s->align_declared = false;
    s->absolute = false;
    s->abs_base = 0;
    s->masm_role = 0;
    s->has_init = false;
    s->first_init = 0;
    s->relocs = NULL;
    s->n_relocs = s->cap_relocs = 0;
    /* ADR-0278 D2：COMDAT 声明默认空。 */
    s->comdat_sel = 0;
    s->comdat_assoc = 0;
    s->comdat_leader = NULL;
    s->comdat_assoc_name = NULL;
    s->comdat_line = 0;
    s->comdat_col = 0;
    return (int)a->n_secs++;
}

/* 返回当前段下标；尚未进入任何段时创建默认段 .text。 */
int sec_current(Asm *a) {
    if (a->cur < 0) {
        a->cur = sec_ensure(a, ".text");
    }
    return a->cur;
}

/* ================================================================
 * 标签
 * ================================================================ */

/* 归属基直接指向记号文本（已在池里），不再复制。 */
static void set_last_label(Asm *a, const char *name) { a->last_label = name; }

/* 「基.成员」拼名并驻留进池；返回借用指针，不释放。局部标签
 * （`主标.局部`）与 struc 成员（`结构.成员`）共用这一条。 */
static const char *dotted_name(Asm *a, const char *base, const char *member) {
    size_t len = strlen(base) + 1 + strlen(member);
    char *buf = (char *)xmalloc(len + 1);
    snprintf(buf, len + 1, "%s.%s", base, member);
    const char *full = lang_pool_intern(a->pool, buf, len);
    free(buf);
    return full;
}

/* 组装「归属基.局部名」的完整名；返回借用指针，不释放。 */
const char *local_full_name(Asm *a, const char *local) {
    return dotted_name(a, a->last_label, local);
}

/* MASM 结构/联合/记录字段的「类型.字段」完整名（ADR-0231 B4 / TC-331）。
 * 与局部标签共用 dotted_name 的驻留池拼名。 */
const char *masm_member_name(Asm *a, const char *type, const char *field) {
    return dotted_name(a, type, field);
}

/* NASM 方言 `equ` 常量表（ADR-0074 D3）：查找命中返回 true 并给出数值。
 * 放在符号表之前判——`equ` 名字不进 LangSymtab，二者的命名空间在 NASM
 * 里是同一个，这里按「先常量后标签」处理，重复定义由 NASM 侧报错。 */
/* ASM86/MASM 方言的符号名比较（ADR-0217 D3）：ASCII 大小写不敏感。
 * 其它方言保持逐字节比较，避免改变既有语言行为。 */
bool asm_name_eq(const Asm *a, const char *x, const char *y) {
    if (x == y) {
        return true;
    }
    if (!x || !y) {
        return false;
    }
    bool ci = a->asm86 && !(a->masm && a->masm_casemap == 1);
    return ci ? strcasecmp(x, y) == 0 : strcmp(x, y) == 0;
}

/* 按方言查找符号：asm86/masm 先精确命中，未命中再做大小写折叠扫描；
 * 其它方言只做精确查找。返回借用指针。 */
const LangSymbol *asm_sym_find(const Asm *a, const char *name) {
    const LangSymbol *hit = lang_symtab_find(&a->syms, name);
    if (hit || !a->asm86) {
        return hit;
    }
    for (size_t b = 0; b < a->syms.nbuckets; b++) {
        for (const LangSymNode *n = a->syms.buckets[b]; n; n = n->next) {
            if (asm_name_eq(a, n->sym.name, name)) {
                return &n->sym;
            }
        }
    }
    return NULL;
}

bool asm_equ_find(const Asm *a, const char *name, int64_t *out) {
    for (size_t i = 0; i < a->n_equs; i++) {
        if (asm_name_eq(a, a->equs[i].name, name)) {
            *out = a->equs[i].value;
            return true;
        }
    }
    return false;
}

/* 定义或更新 `equ` 常量。两趟都会走到：第一趟建立，第二趟用新算出的值
 * 覆盖（同一表达式，值必然相同；覆盖比「第二趟跳过」更省一次分支）。 */
void asm_equ_set(Asm *a, const char *name, int64_t value) {
    for (size_t i = 0; i < a->n_equs; i++) {
        if (asm_name_eq(a, a->equs[i].name, name)) {
            a->equs[i].value = value;
            return;
        }
    }
    if (a->n_equs == a->cap_equs) {
        size_t ncap = a->cap_equs ? a->cap_equs * 2 : 8;
        AsmEqu *nv = (AsmEqu *)xrealloc(a->equs, ncap * sizeof *nv);
        a->equs = nv;
        a->cap_equs = ncap;
    }
    a->equs[a->n_equs].name = lang_pool_intern(a->pool, name, strlen(name));
    a->equs[a->n_equs].value = value;
    a->n_equs++;
}

/* 记录标签定义时的 PROC/ENDP 序号（仅 ASM86 相位布局用）。 */
static void asm86_epoch_set(Asm *a, const char *name, int epoch) {
    for (size_t i = 0; i < a->n_lbl_epoch; i++) {
        if (asm_name_eq(a, a->lbl_epoch[i].name, name)) {
            a->lbl_epoch[i].epoch = epoch;
            return;
        }
    }
    if (a->n_lbl_epoch == a->cap_lbl_epoch) {
        size_t ncap = a->cap_lbl_epoch ? a->cap_lbl_epoch * 2 : 8;
        a->lbl_epoch = xrealloc(a->lbl_epoch, ncap * sizeof *a->lbl_epoch);
        a->cap_lbl_epoch = ncap;
    }
    a->lbl_epoch[a->n_lbl_epoch].name = lang_pool_intern(a->pool, name, strlen(name));
    a->lbl_epoch[a->n_lbl_epoch].epoch = epoch;
    a->n_lbl_epoch++;
}

/* -1 = 尚未定义（前向引用）。 */
int asm86_epoch_find(const Asm *a, const char *name) {
    for (size_t i = 0; i < a->n_lbl_epoch; i++) {
        if (asm_name_eq(a, a->lbl_epoch[i].name, name)) {
            return a->lbl_epoch[i].epoch;
        }
    }
    return -1;
}

/* 记录标签定义时的 epoch（define_label 内调用）。 */
static void asm86_note_label(Asm *a, const char *name) {
    if (a->asm86) {
        asm86_epoch_set(a, name, a->proc_epoch);
    }
}

/* 前向 `OFFSET` 相位补偿的语句表（TC-222）：登记与查询需要尾随 `nop`
 * 的语句下标。数量很小，线性查找即可。 */
void asm86_extra_nop_add(Asm *a, size_t stmt) {
    if (a->n_extra_nop == a->cap_extra_nop) {
        size_t ncap = a->cap_extra_nop ? a->cap_extra_nop * 2 : 8;
        a->extra_nop = xrealloc(a->extra_nop, ncap * sizeof *a->extra_nop);
        a->cap_extra_nop = ncap;
    }
    a->extra_nop[a->n_extra_nop++] = stmt;
}

bool asm86_extra_nop_has(const Asm *a, size_t stmt) {
    for (size_t k = 0; k < a->n_extra_nop; k++) {
        if (a->extra_nop[k] == stmt) {
            return true;
        }
    }
    return false;
}

/* `DB/DW/DD` 标签与 `LABEL BYTE/WORD/
 * DWORD` 记录宽度，裸符号作内存操作数时用它选择 8/16 位形式。名字借用
 * 驻留池。 */
void asm86_width_set(Asm *a, const char *name, int width) {
    for (size_t i = 0; i < a->n_sym_w; i++) {
        if (asm_name_eq(a, a->sym_w[i].name, name)) {
            a->sym_w[i].width = width;
            return;
        }
    }
    if (a->n_sym_w == a->cap_sym_w) {
        size_t ncap = a->cap_sym_w ? a->cap_sym_w * 2 : 8;
        a->sym_w = xrealloc(a->sym_w, ncap * sizeof *a->sym_w);
        a->cap_sym_w = ncap;
    }
    a->sym_w[a->n_sym_w].name = lang_pool_intern(a->pool, name, strlen(name));
    a->sym_w[a->n_sym_w].width = width;
    a->n_sym_w++;
}

int asm86_width_find(const Asm *a, const char *name) {
    for (size_t i = 0; i < a->n_sym_w; i++) {
        if (asm_name_eq(a, a->sym_w[i].name, name)) {
            return a->sym_w[i].width;
        }
    }
    return 0;
}

/* MASM `LENGTH`/`SIZE` 的外层 `DUP` 计数（ADR-0217 D3）。 */
void asm86_length_set(Asm *a, const char *name, int64_t length) {
    for (size_t i = 0; i < a->n_sym_len; i++) {
        if (asm_name_eq(a, a->sym_len[i].name, name)) {
            a->sym_len[i].length = length;
            return;
        }
    }
    if (a->n_sym_len == a->cap_sym_len) {
        size_t ncap = a->cap_sym_len ? a->cap_sym_len * 2 : 8;
        a->sym_len = xrealloc(a->sym_len, ncap * sizeof *a->sym_len);
        a->cap_sym_len = ncap;
    }
    a->sym_len[a->n_sym_len].name = lang_pool_intern(a->pool, name, strlen(name));
    a->sym_len[a->n_sym_len].length = length;
    a->n_sym_len++;
}

int64_t asm86_length_find(const Asm *a, const char *name) {
    for (size_t i = 0; i < a->n_sym_len; i++) {
        if (asm_name_eq(a, a->sym_len[i].name, name)) {
            return a->sym_len[i].length;
        }
    }
    return 1;
}

/* ---- MASM 类型注册表（ADR-0231 B4 / TC-331）---- */

MasmType *masm_type_find(const Asm *a, const char *name) {
    for (size_t i = 0; i < a->n_masm_types; i++) {
        if (asm_name_eq(a, a->masm_types[i].name, name)) {
            return &a->masm_types[i];
        }
    }
    return NULL;
}

/* 注册（或复用）一个 MASM 类型名。返回借用指针；字段表与尺寸由调用方
 * 继续填充。 */
MasmType *masm_type_add(Asm *a, const char *name, MasmTypeKind kind) {
    MasmType *t = masm_type_find(a, name);
    if (t) {
        t->kind = kind;
        return t;
    }
    if (a->n_masm_types == a->cap_masm_types) {
        size_t ncap = a->cap_masm_types ? a->cap_masm_types * 2 : 8;
        MasmType *nv = (MasmType *)xrealloc(a->masm_types, ncap * sizeof *nv);
        a->masm_types = nv;
        a->cap_masm_types = ncap;
    }
    t = &a->masm_types[a->n_masm_types++];
    memset(t, 0, sizeof *t);
    t->name = lang_pool_intern(a->pool, name, strlen(name));
    t->kind = kind;
    return t;
}

/* 在指定类型里按名查字段（大小写不敏感）。 */
const MasmField *masm_field_find(const Asm *a, const MasmType *t, const char *name) {
    for (size_t i = 0; i < t->n_fields; i++) {
        if (asm_name_eq(a, t->fields[i].name, name)) {
            return &t->fields[i];
        }
    }
    return NULL;
}

/* 数据标签 -> 类型名 的关联（`p Point <…>` → p 的类型为 Point）。 */
void masm_sym_ty_set(Asm *a, const char *sym, const char *type) {
    for (size_t i = 0; i < a->n_sym_ty; i++) {
        if (asm_name_eq(a, a->sym_ty[i].name, sym)) {
            a->sym_ty[i].type = lang_pool_intern(a->pool, type, strlen(type));
            return;
        }
    }
    if (a->n_sym_ty == a->cap_sym_ty) {
        size_t ncap = a->cap_sym_ty ? a->cap_sym_ty * 2 : 8;
        a->sym_ty = xrealloc(a->sym_ty, ncap * sizeof *a->sym_ty);
        a->cap_sym_ty = ncap;
    }
    a->sym_ty[a->n_sym_ty].name = lang_pool_intern(a->pool, sym, strlen(sym));
    a->sym_ty[a->n_sym_ty].type = lang_pool_intern(a->pool, type, strlen(type));
    a->n_sym_ty++;
}

const char *masm_sym_ty_find(const Asm *a, const char *sym) {
    for (size_t i = 0; i < a->n_sym_ty; i++) {
        if (asm_name_eq(a, a->sym_ty[i].name, sym)) {
            return a->sym_ty[i].type;
        }
    }
    return NULL;
}

/* 类型尺寸：typedef 别名递归指向目标类型，其余取已登记的 size。 */
int64_t masm_type_size(const Asm *a, const char *name) {
    for (int depth = 0; depth < 32; depth++) {
        const MasmType *t = masm_type_find(a, name);
        if (!t) {
            return 0;
        }
        if (t->kind == MASM_TY_TYPEDEF && t->target) {
            name = t->target;
            continue;
        }
        return t->size;
    }
    return 0;
}

/* `LABEL FAR/NEAR` 属性（ADR-0163）：far 标签的直接分支发 `EA/9A`。 */
void asm86_far_set(Asm *a, const char *name, int far) {
    for (size_t i = 0; i < a->n_sym_far; i++) {
        if (asm_name_eq(a, a->sym_far[i].name, name)) {
            a->sym_far[i].far = far;
            return;
        }
    }
    if (a->n_sym_far == a->cap_sym_far) {
        size_t ncap = a->cap_sym_far ? a->cap_sym_far * 2 : 8;
        a->sym_far = xrealloc(a->sym_far, ncap * sizeof *a->sym_far);
        a->cap_sym_far = ncap;
    }
    a->sym_far[a->n_sym_far].name = lang_pool_intern(a->pool, name, strlen(name));
    a->sym_far[a->n_sym_far].far = far;
    a->n_sym_far++;
}

int asm86_far_find(const Asm *a, const char *name) {
    for (size_t i = 0; i < a->n_sym_far; i++) {
        if (asm_name_eq(a, a->sym_far[i].name, name)) {
            return a->sym_far[i].far;
        }
    }
    return 0;
}

/* 表达式里第一个可定宽符号的宽度（`NMI_PTR+2` 取 NMI_PTR 的 WORD）。 */
int asm86_width_of_expr(const Asm *a, const LangExpr *e) {
    if (!e) {
        return 0;
    }
    switch (e->kind) {
    case LANG_EXPR_IDENT:
        return asm86_width_find(a, e->u.text);
    case LANG_EXPR_UNARY:
        if (strcasecmp(e->u.unary.op, "offset") == 0 || strcasecmp(e->u.unary.op, "seg") == 0 ||
            strcasecmp(e->u.unary.op, "type") == 0 || strcasecmp(e->u.unary.op, "length") == 0 ||
            strcasecmp(e->u.unary.op, "size") == 0 || strcasecmp(e->u.unary.op, "mask") == 0 ||
            strcasecmp(e->u.unary.op, "width") == 0) {
            return 0;
        }
        return asm86_width_of_expr(a, e->u.unary.operand);
    case LANG_EXPR_MEMBER: {
        /* `type.field` 是常量偏移（无宽度）；`var.field` 取字段字节宽
         * （ADR-0231 B4）。 */
        const LangExpr *base = e->u.member.base;
        const char *type = NULL;
        if (base && base->kind == LANG_EXPR_IDENT) {
            if (masm_type_find(a, base->u.text)) {
                return 0;
            }
            type = masm_sym_ty_find(a, base->u.text);
        }
        if (!type) {
            return 0;
        }
        const MasmType *t = masm_type_find(a, type);
        for (int depth = 0; t && t->kind == MASM_TY_TYPEDEF && t->target && depth < 32; depth++) {
            t = masm_type_find(a, t->target);
        }
        if (!t) {
            return 0;
        }
        const MasmField *f = masm_field_find(a, t, e->u.member.field);
        return f ? (int)f->size : 0;
    }
    case LANG_EXPR_BINARY: {
        int w = asm86_width_of_expr(a, e->u.binary.lhs);
        return w ? w : asm86_width_of_expr(a, e->u.binary.rhs);
    }
    default:
        return 0;
    }
}

/* ASM86 里裸数据符号（含 `符号+常量`）是内存操作数，而不是立即数；
 * `EQU`/段名求出的常量仍按立即数，`OFFSET`/`SEG` 取地址也按立即数
 * （ADR-0162 D2）。用于把 `MOV AL,NEC_STATUS+3` 认成内存读。 */
bool asm86_expr_refs_data_label(const Asm *a, const LangExpr *e) {
    if (!e) {
        return false;
    }
    switch (e->kind) {
    case LANG_EXPR_IDENT: {
        int64_t v;
        return !asm_equ_find(a, e->u.text, &v);
    }
    case LANG_EXPR_UNARY:
        if (strcasecmp(e->u.unary.op, "offset") == 0 || strcasecmp(e->u.unary.op, "seg") == 0 ||
            strcasecmp(e->u.unary.op, "type") == 0 || strcasecmp(e->u.unary.op, "length") == 0 ||
            strcasecmp(e->u.unary.op, "size") == 0 || strcasecmp(e->u.unary.op, "mask") == 0 ||
            strcasecmp(e->u.unary.op, "width") == 0) {
            return false;
        }
        return asm86_expr_refs_data_label(a, e->u.unary.operand);
    case LANG_EXPR_MEMBER: {
        /* `type.field` 求常量偏移（立即数）；`var.field` 是数据符号的
         * 内存引用（ADR-0231 B4）。 */
        const LangExpr *base = e->u.member.base;
        if (base && base->kind == LANG_EXPR_IDENT && masm_type_find(a, base->u.text)) {
            return false;
        }
        return true;
    }
    case LANG_EXPR_BINARY:
        return asm86_expr_refs_data_label(a, e->u.binary.lhs) ||
               asm86_expr_refs_data_label(a, e->u.binary.rhs);
    default:
        return false;
    }
}

/* 表达式里是否含 `OFFSET <尚未定义的标签>`（可嵌套在 `+常量` 里，
 * `OFFSET VECTOR_TABLE+16`）。用于前向 `OFFSET` 的相位补字节。 */
bool asm86_expr_forward_offset(const Asm *a, const LangExpr *e) {
    if (!e) {
        return false;
    }
    if (e->kind == LANG_EXPR_UNARY) {
        if (strcmp(e->u.unary.op, "offset") == 0 && e->u.unary.operand->kind == LANG_EXPR_IDENT &&
            asm86_epoch_find(a, e->u.unary.operand->u.text) < 0) {
            return true;
        }
        return asm86_expr_forward_offset(a, e->u.unary.operand);
    }
    if (e->kind == LANG_EXPR_BINARY) {
        return asm86_expr_forward_offset(a, e->u.binary.lhs) ||
               asm86_expr_forward_offset(a, e->u.binary.rhs);
    }
    return false;
}

/* ASM86/MASM: indirect call/jmp register operand recognition (BUG-061 / TC-413).
 * Query RegDef (REGS[]) filtered by current mode width so 32/64-bit MASM
 * recognizes GPRs (eax..edi, rax..r15, APX r16..r31) while non-GPR names like
 * AVX-512 k0..k7 (width 0) or vector registers (width >= 16) still resolve as
 * branch labels (preserving 16-bit IBM PC 5150 BIOS labels such as K1..K7). */
bool asm86_indirect_jump_reg(int bits, const char *name) {
    const RegDef *r = reg_lookup(name);
    if (!r || r->sreg) {
        return false;
    }
    if (bits == 16) {
        return r->width == 2 && r->code < 8;
    }
    if (bits == 32) {
        return (r->width == 2 || r->width == 4) && r->code < 8;
    }
    return r->width == 2 || r->width == 4 || r->width == 8;
}

/* 记录节内第一处真实字节的位置（`?` 与 `ORG` 填充不算）。 */
void asm86_mark_init(Section *s, uint64_t off) {
    if (!s->has_init) {
        s->has_init = true;
        s->first_init = off;
    }
}

/* 向符号出现序追加一项并复制 name；返回新表项。 */ static LangObjSym *
asm_sym_order_append(Asm *a, const char *name) {
    if (a->n_sym_order == a->cap_sym_order) {
        size_t ncap = a->cap_sym_order ? a->cap_sym_order * 2 : 8;
        a->sym_order = (LangObjSym *)xrealloc(a->sym_order, ncap * sizeof *a->sym_order);
        a->cap_sym_order = ncap;
    }
    LangObjSym *rec = &a->sym_order[a->n_sym_order++];
    memset(rec, 0, sizeof *rec);
    rec->name = (char *)xmalloc(strlen(name) + 1);
    strcpy(rec->name, name);
    return rec;
}

/* ================================================================
 * OMF 组（ADR-0223 D9）
 * ================================================================ */

int asm_group_find(const Asm *a, const char *name) {
    for (size_t i = 0; i < a->n_groups; i++) {
        if (asm_name_eq(a, a->groups[i].name, name)) {
            return (int)i;
        }
    }
    return -1;
}

int asm_group_of_sec(const Asm *a, int sec) {
    for (size_t i = 0; i < a->n_groups; i++) {
        for (size_t k = 0; k < a->groups[i].n_secs; k++) {
            if (a->groups[i].secs[k] == sec) {
                return (int)i;
            }
        }
    }
    return -1;
}

/* 读一个节/组名（支持前导点的节名）。成功时 *out 指向 buf 或记号文本。 */
static bool group_read_name(const LangIrStmt *s, size_t *i, char *buf, size_t cap,
                            const char **out) {
    if (*i >= s->n) {
        return false;
    }
    if (*i + 1 < s->n && is_punct(&s->v[*i], ".") && s->v[*i + 1].kind == LANG_TOK_IDENT) {
        snprintf(buf, cap, ".%s", s->v[*i + 1].text);
        *out = buf;
        *i += 2;
        return true;
    }
    if (s->v[*i].kind == LANG_TOK_IDENT) {
        *out = s->v[*i].text;
        (*i)++;
        return true;
    }
    return false;
}

bool asm_group(Asm *a, const LangIrStmt *s, size_t body) {
    if (a->pass == 2) {
        return true; /* 第一趟已登记 */
    }
    if ((!a->nasm && !a->masm) || (!a->masm && a->format != LANG_FMT_OMF)) {
        diag_error_c_at("AS284", a->file, s->line, s->col,
                        "group is only supported with --syntax nasm and -f omf");
        return false;
    }
    if (a->masm && a->format != LANG_FMT_OMF) {
        return true;
    }
    size_t i = body;
    char nbuf[300];
    const char *gname = NULL;
    if (!group_read_name(s, &i, nbuf, sizeof nbuf, &gname)) {
        diag_error_c_at("AS284", a->file, s->line, s->col, "group requires a name");
        return false;
    }
    int64_t ev = 0;
    if (asm_group_find(a, gname) >= 0 || asm_sym_find(a, gname) != NULL ||
        asm_equ_find(a, gname, &ev) || sec_find(a, gname) >= 0) {
        diag_error_c_at("AS284", a->file, s->line, s->col, "'%s' is already defined", gname);
        return false;
    }

    int *secs = NULL;
    size_t n_secs = 0, cap_secs = 0;
    while (i < s->n) {
        if (is_punct(&s->v[i], ",")) {
            i++;
            continue;
        }
        char mbuf[300];
        const char *mname = NULL;
        if (!group_read_name(s, &i, mbuf, sizeof mbuf, &mname)) {
            diag_error_c_at("AS284", a->file, s->line, s->col,
                            "group member must be a segment name");
            free(secs);
            return false;
        }
        int si = sec_find(a, mname);
        if (si < 0) {
            diag_error_c_at("AS284", a->file, s->line, s->col,
                            "group member '%s' is not a defined segment", mname);
            free(secs);
            return false;
        }
        bool duplicate = false;
        for (size_t k = 0; k < n_secs; k++) {
            if (secs[k] == si) {
                duplicate = true;
                break;
            }
        }
        if (duplicate) {
            diag_error_c_at("AS284", a->file, s->line, s->col,
                            "segment '%s' appears twice in group '%s'", mname, gname);
            free(secs);
            return false;
        }
        int other = asm_group_of_sec(a, si);
        if (other >= 0) {
            diag_error_c_at("AS284", a->file, s->line, s->col,
                            "segment '%s' already belongs to group '%s'", mname,
                            a->groups[other].name);
            free(secs);
            return false;
        }
        if (n_secs == cap_secs) {
            cap_secs = cap_secs ? cap_secs * 2 : 4;
            secs = (int *)xrealloc(secs, cap_secs * sizeof *secs);
        }
        secs[n_secs++] = si;
    }
    if (n_secs == 0) {
        diag_error_c_at("AS284", a->file, s->line, s->col,
                        "group '%s' requires at least one segment", gname);
        free(secs);
        return false;
    }

    if (a->n_groups == a->cap_groups) {
        size_t ncap = a->cap_groups ? a->cap_groups * 2 : 4;
        a->groups = (AsmGroup *)xrealloc(a->groups, ncap * sizeof *a->groups);
        a->cap_groups = ncap;
    }
    size_t gi = a->n_groups;
    AsmGroup *g = &a->groups[gi];
    memset(g, 0, sizeof *g);
    g->name = lang_pool_intern(a->pool, gname, strlen(gname));
    g->secs = secs;
    g->n_secs = n_secs;
    g->cap_secs = cap_secs;

    /* 组名作为可重定位段值符号进入符号表（section 哨兵 -3）。 */
    if (!lang_symtab_define(&a->syms, a->file, gname, LANG_SEC_GROUP, 0, (uint64_t)gi, s->line,
                            s->col)) {
        free(secs);
        return false;
    }
    LangObjSym *rec = asm_sym_order_append(a, gname);
    rec->section = LANG_SEC_GROUP;
    rec->offset = (uint64_t)gi;
    rec->global = false;
    rec->section_sym = false;
    a->n_groups++;
    return true;
}

/* ================================================================
 * OMF 公共符号（ADR-0223 D11）
 * ================================================================ */

/* 在布局期求一个常量表达式（common 的 size/align 不允许符号引用）。 */
static bool common_eval(Asm *a, const LangTok *v, size_t n, int64_t *out) {
    LangExpr *e = NULL;
    if (!asm_parse_expr(a, v, n, &e)) {
        return false;
    }
    bool ok = asm_eval(a, e, out, REF_ACC_ADDR);
    lang_expr_free(e);
    return ok;
}

/* NASM `common name size[:align]`（ADR-0223 D11）：只在 nasm + OMF 下
 * 有效。符号按 section == -1（像 extern）登记，另带 common 标记与
 * size/align；writer 据此写 COMDEF，链接器在布局前分配 `.common`。 */
bool asm_common(Asm *a, const LangIrStmt *s, size_t body) {
    if (a->pass == 2) {
        return true; /* 第一趟已登记 */
    }
    if (!a->nasm || a->format != LANG_FMT_OMF) {
        diag_error_c_at("AS285", a->file, s->line, s->col,
                        "common is only supported with --syntax nasm and -f omf");
        return false;
    }
    if (body >= s->n || s->v[body].kind != LANG_TOK_IDENT) {
        diag_error_c_at("AS285", a->file, s->line, s->col, "common requires a symbol name");
        return false;
    }
    const LangTok *nt = &s->v[body];
    size_t i = body + 1;
    if (i >= s->n) {
        diag_error_c_at("AS285", a->file, nt->line, nt->col, "common requires a size");
        return false;
    }
    /* 顶层冒号把 size 与 alignment 分开。 */
    int par = 0, brk = 0;
    size_t colon = s->n;
    for (size_t k = i; k < s->n; k++) {
        if (is_punct(&s->v[k], "(")) {
            par++;
        } else if (is_punct(&s->v[k], ")")) {
            if (par > 0) {
                par--;
            }
        } else if (is_punct(&s->v[k], "[")) {
            brk++;
        } else if (is_punct(&s->v[k], "]")) {
            if (brk > 0) {
                brk--;
            }
        } else if (par == 0 && brk == 0 && is_punct(&s->v[k], ":")) {
            colon = k;
            break;
        }
    }
    if (colon == i) {
        diag_error_c_at("AS285", a->file, nt->line, nt->col,
                        "common size must be a constant expression");
        return false;
    }
    int64_t sizev = 0;
    if (!common_eval(a, s->v + i, colon - i, &sizev)) {
        return false;
    }
    if (sizev <= 0 || sizev > 0xFFFF) {
        diag_error_c_at("AS285", a->file, nt->line, nt->col,
                        "common size must be 1..65535 bytes, got %lld", (long long)sizev);
        return false;
    }
    uint32_t size = (uint32_t)sizev;
    uint32_t align = 1;
    if (colon < s->n) {
        if (colon + 1 >= s->n) {
            diag_error_c_at("AS285", a->file, nt->line, nt->col,
                            "common alignment must be a constant expression");
            return false;
        }
        int64_t av = 0;
        if (!common_eval(a, s->v + colon + 1, s->n - colon - 1, &av)) {
            return false;
        }
        if (av <= 0 || av > 0xFFFF || (av & (av - 1)) != 0) {
            diag_error_c_at("AS285", a->file, nt->line, nt->col,
                            "common alignment must be a power of two in "
                            "1..65535, got %lld",
                            (long long)av);
            return false;
        }
        align = (uint32_t)av;
        if (align > size || size % align != 0) {
            diag_error_c_at("AS285", a->file, nt->line, nt->col,
                            "common alignment %u must divide size %u", align, size);
            return false;
        }
    }
    /* 重复定义（含同名的标签/符号/组）走 SY001 与首定义 note。 */
    if (!lang_symtab_define(&a->syms, a->file, nt->text, -1, 0, 0, nt->line, nt->col)) {
        return false;
    }
    LangObjSym *rec = asm_sym_order_append(a, nt->text);
    rec->section = -1;
    rec->offset = 0;
    rec->global = true;
    rec->section_sym = false;
    rec->bind = LANG_BIND_GLOBAL;
    rec->common = true;
    rec->common_size = size;
    rec->common_align = align;
    return true;
}

/* 定义一个标签。struc 上下文里写 equ 常量（绝对偏移，TC-109 / ADR-0074
 * D8），否则走符号表——`asm_labels` 的三个分支都经这里，免得多处漏改。
 * 返回 false 表示重复定义（诊断已发）。 */
bool define_label(Asm *a, const char *name, int line, int col) {
    if (a->struc_depth > 0) {
        asm_equ_set(a, name, a->struc[a->struc_depth - 1].off);
        return true;
    }
    /* NASM 绝对空间里的标签是绝对常量（ADR-0209 D2）：写 equ 表，
     * 不进符号表、不产生重定位，与 struc 成员同一套数值语义。 */
    if (a->abs_depth > 0) {
        asm_equ_set(a, name, a->abs_base + a->abs_off);
        return true;
    }
    int sec = sec_current(a);
    /* ASM86/MASM 的符号名大小写不敏感（ADR-0217 D3）：仅大小写不同的
     * 重复定义按同一次定义处理，交给 lang_symtab_define 发既有 SY001
     * 与首定义 note。 */
    if (a->asm86) {
        const LangSymbol *prev = asm_sym_find(a, name);
        if (prev && strcmp(prev->name, name) != 0) {
            return lang_symtab_define(&a->syms, a->file, prev->name, sec, a->org_base,
                                      a->secs[sec].size, line, col);
        }
    }
    if (!lang_symtab_define(&a->syms, a->file, name, sec, a->org_base, a->secs[sec].size, line,
                            col)) {
        return false;
    }
    LangObjSym *rec = asm_sym_order_append(a, name);
    rec->section = sec;
    rec->offset = a->secs[sec].size;
    rec->global = false;
    rec->section_sym = false;
    /* ASM86 相位布局：记住标签定义时的 PROC/ENDP 序号（ADR-0162 D3）。 */
    asm86_note_label(a, name);
    return true;
}

/* NASM 的伪指令与语句级前缀。单独抽出来给 `{vex}` 用：它后面只允许指令，
 * 不能把这些词当伪指令执行（`{vex} db 1` 必须报错而不是静默吞前缀）。
 * 语句级前缀也在表内：`rep stosb` 里的 `rep` 不能被当成无冒号标签。 */
bool nasm_directive_or_prefix_word(const char *w) {
    static const char *const dirs[] = {"times",
                                       "global",
                                       "extern",
                                       "type",
                                       "group",
                                       "org",
                                       "section",
                                       "align",
                                       "alignb",
                                       "sectalign",
                                       "bits",
                                       "cpu",
                                       "db",
                                       "dw",
                                       "dd",
                                       "dq",
                                       "dt",
                                       "ddq",
                                       "do",
                                       "dy",
                                       "dz",
                                       "incbin",
                                       "resb",
                                       "resw",
                                       "resd",
                                       "resq",
                                       "rest",
                                       "resdq",
                                       "reso",
                                       "resy",
                                       "resz",
                                       "float",
                                       "double",
                                       "default",
                                       "common",
                                       "absolute",
                                       "group",
                                       "static",
                                       "struc",
                                       "endstruc",
                                       "istruc",
                                       "iend",
                                       "at",
                                       "rep",
                                       "repe",
                                       "repz",
                                       "repne",
                                       "repnz",
                                       "lock",
                                       "wait",
                                       "o16",
                                       "o32",
                                       "o64",
                                       "a16",
                                       "a32",
                                       "xacquire",
                                       "xrelease",
                                       "bnd",
                                       "cfi_startproc",
                                       "cfi_endproc",
                                       "cfi_def_cfa",
                                       "cfi_def_cfa_register",
                                       "cfi_def_cfa_offset",
                                       "cfi_offset",
                                       "cfi_register",
                                       "cfi_restore",
                                       "cfi_remember_state",
                                       "cfi_restore_state",
                                       NULL};
    for (size_t k = 0; dirs[k]; k++) {
        if (strcasecmp(w, dirs[k]) == 0) {
            return true;
        }
    }
    return false;
}

/* NASM 认识、tatum 指令表尚未实现的助记符（生成物 lang_asm_reserved.h）。
 * 它们在 nasm 方言下仍必须是语句头：否则 `fptan` 一类无操作数指令会被
 * asm_labels 当成无冒号标签吞掉，退出码 0 且不发射任何字节（TC-273）。 */
static bool nasm_reserved_mnemonic(const char *w) {
    size_t lo = 0;
    size_t hi = LANG_ASM_RESERVED_COUNT;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        int cmp = strcasecmp(w, lang_asm_reserved[mid]);
        if (cmp == 0) {
            return true;
        }
        if (cmp < 0) {
            hi = mid;
        } else {
            lo = mid + 1;
        }
    }
    return false;
}

/* NASM 允许省略标签冒号（`名字 指令/伪指令`）。判据反着写：只有**后一个
 * 记号是已知语句头**时，前一个裸标识符才算标签——这样 `mov eax, ebx`
 * 的 `mov` 不会被误当标签。只认语句头，不去枚举「所有非语句头的名字」。 */
static bool nasm_opens_stmt(const LangTok *t) {
    if (!t || t->kind != LANG_TOK_IDENT) {
        return false;
    }
    const char *w = t->text;
    /* 字符串指令走手写编码路径，不在 insns.dat 里（string_lookup 在本文件
     * 后半段才定义，这里按名字判即可）。 */
    static const char *const strs[] = {
        "movsb", "movsw", "movsd", "movsq", "cmpsb", "cmpsw", "cmpsd", "cmpsq", "scasb",
        "scasw", "scasd", "scasq", "lodsb", "lodsw", "lodsd", "lodsq", "stosb", "stosw",
        "stosd", "stosq", "insb",  "insw",  "insd",  "outsb", "outsw", "outsd", NULL};
    if (nasm_directive_or_prefix_word(w)) {
        return true;
    }
    for (size_t k = 0; strs[k]; k++) {
        if (strcasecmp(w, strs[k]) == 0) {
            return true;
        }
    }
    if (nasm_reserved_mnemonic(w)) {
        return true;
    }
    return insn_db_lookup(w) != NULL;
}

/* NASM 的语句级编码选择前缀：三个连续记号 `{` / 名字 / `}`，大小写不敏感。
 * 它不是操作数装饰器，故只在这里与 `extract_tail_decorator` 的独立组里识别。
 * 返回值是位掩码：1 = `{vex}`（ADR-0143）、2 = `{evex}`、4 = `{nf}`、
 * 8 = `{rex2}`（ADR-0177）；0 表示不是选择前缀（例如掩码 `{k1}`）。
 * ADR-0174 起，`{evex}`/`{nf}` 也走这条通道——APX 整数指令的 EVEX 形式
 * 与同名传统形式同签名，只能靠显式选择区分。 */
unsigned head_prefix_at(const LangTok *v, size_t n, size_t i) {
    if (i + 2 >= n || !is_punct(&v[i], "{") || v[i + 1].kind != LANG_TOK_IDENT ||
        !is_punct(&v[i + 2], "}")) {
        return 0;
    }
    if (strcasecmp(v[i + 1].text, "vex") == 0) {
        return 1u;
    }
    if (strcasecmp(v[i + 1].text, "evex") == 0) {
        return 2u;
    }
    if (strcasecmp(v[i + 1].text, "nf") == 0) {
        return 4u;
    }
    if (strcasecmp(v[i + 1].text, "rex2") == 0) {
        return 8u;
    }
    return 0;
}

/* 处理语句的标签前缀链，返回首个非标签记号的下标。两趟都会更新
 * 归属基；只有第一趟真正定义符号。失败时 *ok 为 false。 */
size_t asm_labels(Asm *a, const LangIrStmt *s, bool *ok) {
    const LangTok *v = s->v;
    size_t n = s->n;
    size_t i = 0;

    *ok = true;
    for (;;) {
        if (i + 1 < n && v[i].kind == LANG_TOK_IDENT && is_punct(&v[i + 1], ":")) {
            /* name: 或 ..@N.name:（新鲜名按完整名处理） */
            const char *name = v[i].text;
            bool fresh = strncmp(name, "..@", 3) == 0;
            /* 名字在操作数位置会被优先解释成寄存器或尺寸前缀时，这个
             * 标签定义出来也永远引用不到（ADR-0015）：`ax:` 之后的
             * `jmp ax` 其实是 FF E0；`byte:` 之后的 `jmp byte` 直接报
             * 「尺寸前缀需要内存操作数」。只判顶层裸名——`.name:` 的
             * `.name` 是另一个记号，实测可正常引用，不在此列。 */
            if (!fresh) {
                int bad = label_name_operand_word(name);
                if (bad == 1 && !a->asm86) {
                    diag_error_c_at("AS001", a->file, v[i].line, v[i].col,
                                    "label name '%s' is a register", name);
                    *ok = false;
                    return i;
                }
                if (bad == 2) {
                    diag_error_c_at("AS002", a->file, v[i].line, v[i].col,
                                    "label name '%s' is a size specifier", name);
                    *ok = false;
                    return i;
                }
            }
            if (a->struc_depth > 0 || a->abs_depth > 0 || a->pass == 1) {
                if (!define_label(a, name, v[i].line, v[i].col)) {
                    *ok = false;
                    return i;
                }
            }
            if (!fresh) {
                set_last_label(a, name);
            }
            i += 2;
        } else if (i + 2 < n && is_punct(&v[i], ".") && v[i + 1].kind == LANG_TOK_IDENT &&
                   is_punct(&v[i + 2], ":")) {
            /* .name:：局部标签，完整名 <归属基>.name */
            if (!a->last_label) {
                if (!a->nasm) {
                    diag_error_c_at("AS003", a->file, v[i].line, v[i].col,
                                    "local label '.%s' without preceding "
                                    "non-local label",
                                    v[i + 1].text);
                    *ok = false;
                    return i;
                }
                /* NASM 允许孤立的局部标签（文件开头直接 `.start:`，实测
                 * `-f bin` 通过）：它们是某个匿名归属基的成员。这里给一个
                 * 稳定的合成基名，后续 `.name` 引用与定义才对得上。 */
                set_last_label(a, "..@orphan");
            }
            const char *full = local_full_name(a, v[i + 1].text);
            if (a->struc_depth > 0 || a->abs_depth > 0 || a->pass == 1) {
                if (!define_label(a, full, v[i].line, v[i].col)) {
                    *ok = false;
                    return i;
                }
            }
            i += 3; /* full 借用驻留池，不释放 */
        } else if (a->nasm && is_punct(&v[i], ".") && i + 1 < n &&
                   v[i + 1].kind == LANG_TOK_IDENT && !lang_asm_cfi_word(v[i + 1].text) &&
                   ((i + 2 < n && nasm_opens_stmt(&v[i + 2])) || i + 2 >= n)) {
            /* 无冒号的局部标签（NASM：`.member resd 1`，TC-109）：完整名
             * `<归属基>.<member>`。`.` 是 PUNCT、后面才是 IDENT，上面
             * 两个分支都接不住。判据与无冒号非局部标签同源：后一个词必须
             * 是语句头，否则不当标签（`[eax] + 4` 一类不会走到这里，但
             * 保守起见仍按同一判据）。 */
            if (!a->last_label) {
                set_last_label(a, "..@orphan");
            }
            const char *full = local_full_name(a, v[i + 1].text);
            if (a->struc_depth > 0 || a->abs_depth > 0 || a->pass == 1) {
                if (!define_label(a, full, v[i].line, v[i].col)) {
                    *ok = false;
                    return i;
                }
            }
            i += 2;
        } else if (a->nasm && v[i].kind == LANG_TOK_IDENT && !nasm_opens_stmt(&v[i]) &&
                   ((i + 1 < n && v[i + 1].kind == LANG_TOK_IDENT &&
                     strcasecmp(v[i + 1].text, "equ") != 0 && nasm_opens_stmt(&v[i + 1])) ||
                    i + 1 >= n)) {
            /* NASM 无冒号标签（ADR-0074 D3）：`名字 指令/伪指令` 或独占一行
             * 的裸名。`name equ expr` 归 asm_equ，不走这里。
             * 首个词本身是语句头（指令、伪指令、前缀）时不是标签：
             * `rep stosb` 的两个词都是关键字，少了这一条会把 `rep` 定义成
             * 标签，随后 `.local` 全挂到 `rep` 名下（jcsample 实测）。 */
            const char *name = v[i].text;
            int bad = label_name_operand_word(name);
            if (bad == 1) {
                diag_error_c_at("AS001", a->file, v[i].line, v[i].col,
                                "label name '%s' is a register", name);
                *ok = false;
                return i;
            }
            if (bad == 2) {
                diag_error_c_at("AS002", a->file, v[i].line, v[i].col,
                                "label name '%s' is a size specifier", name);
                *ok = false;
                return i;
            }
            if (a->struc_depth > 0 || a->abs_depth > 0 || a->pass == 1) {
                if (!define_label(a, name, v[i].line, v[i].col)) {
                    *ok = false;
                    return i;
                }
            }
            set_last_label(a, name);
            i += 1;
        } else {
            break;
        }
    }
    return i;
}

/* 在声明数组中查找（线性；声明数小）。 */
bool decl_find(const DeclEntry *decls, size_t n, const char *name) {
    for (size_t i = 0; i < n; i++) {
        if (strcmp(decls[i].name, name) == 0) {
            return true;
        }
    }
    return false;
}

/* ADR-0089：下面两个 helper 在 asm_global_extern 之前定义，供 nasm 方言
 * 的 `name:type` 与 tatum 既有的 `type NAME KIND` 共用同一 TypeDecl 路径。 */
static const char *sym_type_name(LangSymType t);

static TypeDecl *type_decl_find(TypeDecl *arr, size_t n, const char *name);

static const char *sym_attr_name(SymAttrKind kind, LangSymType type, LangSymVis vis) {
    switch (kind) {
    case SYM_ATTR_TYPE:
        return sym_type_name(type);
    case SYM_ATTR_BIND:
        return "weak";
    case SYM_ATTR_VIS:
        switch (vis) {
        case LANG_VIS_INTERNAL:
            return "internal";
        case LANG_VIS_HIDDEN:
            return "hidden";
        case LANG_VIS_PROTECTED:
            return "protected";
        default:
            return "default";
        }
    default:
        return "private_extern";
    }
}

/* 登记一条符号特殊属性（ADR-0046 / ADR-0089 / ADR-0093）。同一符号只允许
 * 一种属性：同值幂等，类型词之间冲突报 AS160，其余（跨种类或可见性不同）
 * 报 AS257。 */
static bool sym_attr_set(Asm *a, const LangTok *nm, const TypeDecl *val) {
    TypeDecl *dup = type_decl_find(a->type_decls, a->n_types, nm->text);
    if (dup) {
        bool same;
        if (dup->kind != val->kind) {
            same = false;
        } else {
            switch (val->kind) {
            case SYM_ATTR_TYPE:
                same = dup->type == val->type;
                break;
            case SYM_ATTR_BIND:
                same = dup->bind == val->bind;
                break;
            case SYM_ATTR_VIS:
                same = dup->vis == val->vis;
                break;
            default:
                same = true;
                break; /* PRIVEXT 幂等 */
            }
        }
        if (same) {
            return true; /* 重复声明同值幂等 */
        }
        if (dup->kind == SYM_ATTR_TYPE && val->kind == SYM_ATTR_TYPE) {
            diag_error_c_at("AS160", a->file, nm->line, nm->col,
                            "symbol '%s' already has type '%s'", nm->text,
                            sym_type_name(dup->type));
        } else {
            diag_error_c_at("AS257", a->file, nm->line, nm->col,
                            "symbol '%s' has inconsistent attributes '%s' and '%s'", nm->text,
                            sym_attr_name(dup->kind, dup->type, dup->vis),
                            sym_attr_name(val->kind, val->type, val->vis));
        }
        return false;
    }
    if (a->n_types == a->cap_types) {
        size_t ncap = a->cap_types ? a->cap_types * 2 : 8;
        a->type_decls = (TypeDecl *)xrealloc(a->type_decls, ncap * sizeof *a->type_decls);
        a->cap_types = ncap;
    }
    TypeDecl *d = &a->type_decls[a->n_types++];
    d->name = (char *)xmalloc(strlen(nm->text) + 1);
    strcpy(d->name, nm->text);
    d->line = nm->line;
    d->col = nm->col;
    d->kind = val->kind;
    d->type = val->type;
    d->bind = val->bind;
    d->vis = val->vis;
    return true;
}

/* ADR-0089 D2 / ADR-0093 D2：特殊词的可接受面按输出格式收口。
 * ELF32/64 收 function/data/object/notype（类型）、weak（绑定）、
 * hidden/protected/internal/default（可见性）与 gnu_ifunc（STT_GNU_IFUNC）；
 * COFF 只收 function；Mach-O 只收 private_extern。其余一律 AS255，不静默
 * 丢链接语义。`out` 只填 kind 与对应字段。 */
static bool nasm_parse_sym_attr(Asm *a, const LangTok *word, const char *sym, TypeDecl *out) {
    bool elf = a->format == LANG_FMT_ELF64 || a->format == LANG_FMT_ELF32;
    bool coff = a->format == LANG_FMT_WIN64 || a->format == LANG_FMT_WIN32;

    out->kind = SYM_ATTR_TYPE;
    out->type = LANG_SYM_NOTYPE;
    out->bind = LANG_BIND_GLOBAL;
    out->vis = LANG_VIS_DEFAULT;

    if (elf) {
        if (strcasecmp(word->text, "function") == 0) {
            out->type = LANG_SYM_FUNC;
            return true;
        }
        if (strcasecmp(word->text, "data") == 0 || strcasecmp(word->text, "object") == 0) {
            out->type = LANG_SYM_OBJECT;
            return true;
        }
        if (strcasecmp(word->text, "notype") == 0) {
            out->type = LANG_SYM_NOTYPE;
            return true;
        }
        if (strcasecmp(word->text, "gnu_ifunc") == 0) {
            out->type = LANG_SYM_IFUNC;
            return true;
        }
        if (strcasecmp(word->text, "weak") == 0) {
            out->kind = SYM_ATTR_BIND;
            out->bind = LANG_BIND_WEAK;
            return true;
        }
        if (strcasecmp(word->text, "hidden") == 0 || strcasecmp(word->text, "protected") == 0 ||
            strcasecmp(word->text, "internal") == 0 || strcasecmp(word->text, "default") == 0) {
            out->kind = SYM_ATTR_VIS;
            out->vis = strcasecmp(word->text, "hidden") == 0      ? LANG_VIS_HIDDEN
                       : strcasecmp(word->text, "protected") == 0 ? LANG_VIS_PROTECTED
                       : strcasecmp(word->text, "internal") == 0  ? LANG_VIS_INTERNAL
                                                                  : LANG_VIS_DEFAULT;
            return true;
        }
    } else if (coff) {
        if (strcasecmp(word->text, "function") == 0) {
            out->type = LANG_SYM_FUNC;
            return true;
        }
    } else { /* macho32 / macho64 */
        if (strcasecmp(word->text, "private_extern") == 0) {
            out->kind = SYM_ATTR_PRIVEXT;
            return true;
        }
    }
    diag_error_c_at("AS255", a->file, word->line, word->col,
                    "unsupported special symbol type '%s' on '%s'", word->text, sym);
    return false;
}

/* 登记一条 global/extern 声明；重复声明幂等。 */
bool decl_add(Asm *a, const LangTok *t, bool is_global) {
    DeclEntry *arr = is_global ? a->global_decls : a->extern_decls;
    size_t *np = is_global ? &a->n_globals : &a->n_externs;
    size_t *cap = is_global ? &a->cap_globals : &a->cap_externs;
    if (decl_find(arr, *np, t->text)) {
        return true;
    }
    if (*np == *cap) {
        size_t ncap = *cap ? *cap * 2 : 8;
        arr = (DeclEntry *)xrealloc(arr, ncap * sizeof *arr);
        *cap = ncap;
        if (is_global) {
            a->global_decls = arr;
        } else {
            a->extern_decls = arr;
        }
    }
    arr[*np].name = (char *)xmalloc(strlen(t->text) + 1);
    strcpy(arr[*np].name, t->text);
    arr[*np].line = t->line;
    arr[*np].col = t->col;
    (*np)++;
    if (!is_global) {
        /* extern 即进符号表（SHN_UNDEF），即使从未被引用 */
        LangObjSym *rec = asm_sym_order_append(a, t->text);
        rec->section = -1;
        rec->global = true;
    }
    return true;
}

/* ADR-0089 D3：`--syntax=nasm` 对象格式下的符号列表。逗号或空白都可分隔，
 * 每项形如 `name` / `name:type`；末尾空冒号按无类型。 */
static bool asm_global_extern_nasm_obj(Asm *a, const LangIrStmt *s, size_t body, bool is_global) {
    const LangTok *merged = NULL;
    size_t m = 0;
    bool merged_owned = false;
    bool ok = true;
    if (!merge_local_refs(a, s->v + body, s->n - body, &merged, &m, &merged_owned)) {
        return false;
    }
    size_t i = 0;
    while (ok && i < m) {
        if (is_punct(&merged[i], ",")) {
            i++;
            continue;
        }
        if (merged[i].kind != LANG_TOK_IDENT) {
            diag_error_c_at("AS156", a->file, merged[i].line, merged[i].col,
                            "%s requires a list of symbol names", is_global ? "global" : "extern");
            ok = false;
            break;
        }
        const LangTok *nm = &merged[i++];
        TypeDecl attr;
        bool typed = false;
        if (i < m && is_punct(&merged[i], ":")) {
            i++;
            if (i < m && merged[i].kind == LANG_TOK_IDENT) {
                const LangTok *word = &merged[i++];
                ok = nasm_parse_sym_attr(a, word, nm->text, &attr);
                typed = ok;
            }
            /* 末尾空冒号按无类型（ADR-0086 D3 的同款判据） */
        }
        if (ok) {
            ok = decl_add(a, nm, is_global);
        }
        if (ok && typed) {
            ok = sym_attr_set(a, nm, &attr);
        }
    }
    if (merged_owned) {
        free((void *)merged); /* 文本借用池，只释放数组 */
    }
    return ok;
}

/* global/extern 语句：逗号分隔的符号名列表（.name 先归属当前归属基）。
 * 第一趟收集声明；第二趟为空操作（语法已在第一趟校验）。 */
bool asm_global_extern(Asm *a, const LangIrStmt *s, size_t body, bool is_global) {
    const char *dir = is_global ? "global" : "extern";

    if (!lang_fmt_is_obj(a->format)) {
        if (!a->nasm) {
            diag_error_c_at("AS155", a->file, s->line, s->col,
                            "'%s' requires an object format "
                            "(elf64, win64, macho64, elf32, win32, macho32 "
                            "or omf)",
                            dir);
            return false;
        }
        /* ADR-0086 D1–D4：NASM 的 bin 后端接受无类型 global/extern，只是把
         * 名字记进 map 文件标签表，不产任何字节。带类型的写法在 NASM 里
         * 要到符号定义处才报错；这里在声明处就拒收（不会静默错字节，见
         * ADR-0086 D3 的登记偏离）。末尾空冒号 `foo:` 不算类型。 */
        if (a->pass == 1) {
            for (size_t i = body; i < s->n; i++) {
                const LangTok *t = &s->v[i];
                if (is_punct(t, ":") && i + 1 < s->n) {
                    diag_error_c_at("AS253", a->file, t->line, t->col,
                                    "binary output format does not support "
                                    "special symbol types");
                    return false;
                }
                if (t->kind == LANG_TOK_IDENT && strncmp(t->text, "..", 2) == 0 && t->text[2] &&
                    t->text[2] != '@') {
                    diag_error_c_at("AS253", a->file, t->line, t->col,
                                    "unrecognised special symbol '%s'", t->text);
                    return false;
                }
            }
        }
        return true;
    }
    if (a->pass == 2) {
        return true;
    }
    if (a->nasm) {
        /* ADR-0089 D1：对象格式 + NASM 方言走独立的符号列表解析；默认
         * 方言仍用下面这段只认裸符号名的旧路径。 */
        return asm_global_extern_nasm_obj(a, s, body, is_global);
    }
    if (body >= s->n) {
        diag_error_c_at("AS156", a->file, s->line, s->col, "%s requires a list of symbol names",
                        dir);
        return false;
    }
    const LangTok *merged = NULL;
    size_t m = 0;
    bool merged_owned = false;
    if (!merge_local_refs(a, s->v + body, s->n - body, &merged, &m, &merged_owned)) {
        return false;
    }
    Slice *slices = NULL;
    size_t count = 0;
    bool ok = split_operands(a, merged, m, 0, s->line, s->col, &slices, &count);
    for (size_t k = 0; ok && k < count; k++) {
        const LangTok *t = &merged[slices[k].start];
        if (slices[k].len != 1 || t->kind != LANG_TOK_IDENT) {
            diag_error_c_at("AS156", a->file, t->line, t->col, "%s requires a list of symbol names",
                            dir);
            ok = false;
            break;
        }
        if (!decl_add(a, t, is_global)) {
            ok = false;
            break;
        }
    }
    free(slices);
    if (merged_owned) {
        free((void *)merged); /* 文本借用池，只释放数组 */
    }
    return ok;
}

/* 符号类型的规范拼写（诊断用，ADR-0093 起含 gnu_ifunc/notype）。 */
static const char *sym_type_name(LangSymType t) {
    switch (t) {
    case LANG_SYM_FUNC:
        return "function";
    case LANG_SYM_OBJECT:
        return "object";
    case LANG_SYM_IFUNC:
        return "gnu_ifunc";
    default:
        return "notype";
    }
}

static TypeDecl *type_decl_find(TypeDecl *arr, size_t n, const char *name) {
    for (size_t i = 0; i < n; i++) {
        if (strcmp(arr[i].name, name) == 0) {
            return &arr[i];
        }
    }
    return NULL;
}

/* `type <name> <kind>` 语句（ADR-0046）。
 * 名字操作数走 merge_local_refs，所以 `.name` 形式可用；kind 词表只有
 * `function` 与 `object`（大小写不敏感）。重复声明同值幂等、异值报错。
 * 第一趟收集，第二趟空操作（符号存在性在第一趟末统一校验）。 */
bool asm_symbol_type(Asm *a, const LangIrStmt *s, size_t body) {
    if (!lang_fmt_is_obj(a->format)) {
        diag_error_c_at("AS157", a->file, s->line, s->col,
                        "'type' requires an object format "
                        "(elf64, win64, macho64, elf32, win32, macho32 "
                        "or omf)");
        return false;
    }
    if (a->pass == 2) {
        return true;
    }
    if (body >= s->n) {
        diag_error_c_at("AS158", a->file, s->line, s->col,
                        "type requires a symbol name and a type");
        return false;
    }
    const LangTok *merged = NULL;
    size_t m = 0;
    bool merged_owned = false;
    if (!merge_local_refs(a, s->v + body, s->n - body, &merged, &m, &merged_owned)) {
        return false;
    }
    /* 不用 split_operands：它按逗号切，而 `type add function` 是
     * 「名字 类型」两个以空白分隔的记号，中间没有逗号。这里直接要求
     * 恰好两个标识符记号。 */
    LangSymType kind = LANG_SYM_NOTYPE;
    bool ok = true;
    if (m != 2 || merged[0].kind != LANG_TOK_IDENT || merged[1].kind != LANG_TOK_IDENT) {
        const LangTok *at = m > 0 ? &merged[m - 1] : &s->v[s->n - 1];
        diag_error_c_at("AS158", a->file, at->line, at->col,
                        "type requires a symbol name and a type");
        ok = false;
    } else if (strcasecmp(merged[1].text, "function") == 0) {
        kind = LANG_SYM_FUNC;
    } else if (strcasecmp(merged[1].text, "object") == 0) {
        kind = LANG_SYM_OBJECT;
    } else {
        diag_error_c_at("AS159", a->file, merged[1].line, merged[1].col,
                        "unknown symbol type '%s'; expected 'function' "
                        "or 'object'",
                        merged[1].text);
        ok = false;
    }
    if (ok) {
        TypeDecl attr;
        attr.kind = SYM_ATTR_TYPE;
        attr.type = kind;
        attr.bind = LANG_BIND_GLOBAL;
        attr.vis = LANG_VIS_DEFAULT;
        ok = sym_attr_set(a, &merged[0], &attr);
    }
    if (merged_owned) {
        free((void *)merged); /* 文本借用池，只释放数组 */
    }
    return ok;
}

/* 第一趟末校验 global/extern 与定义的一致性（设计 3.1 规则 1-3）。 */
bool asm_validate_decls(Asm *a) {
    bool ok = true;

    for (size_t i = 0; i < a->n_globals; i++) {
        const char *name = a->global_decls[i].name;
        if (decl_find(a->extern_decls, a->n_externs, name)) {
            diag_error_c_at("AS161", a->file, a->global_decls[i].line, a->global_decls[i].col,
                            "symbol '%s' is declared both global and extern", name);
            ok = false;
            continue;
        }
        if (!lang_symtab_find(&a->syms, name)) {
            diag_error_c_at("AS162", a->file, a->global_decls[i].line, a->global_decls[i].col,
                            "global symbol '%s' is not defined", name);
            ok = false;
        }
    }
    for (size_t i = 0; i < a->n_externs; i++) {
        const char *name = a->extern_decls[i].name;
        if (lang_symtab_find(&a->syms, name)) {
            diag_error_c_at("AS163", a->file, a->extern_decls[i].line, a->extern_decls[i].col,
                            "extern symbol '%s' is also defined in this file", name);
            ok = false;
        }
    }
    /* common 隐含全局（ADR-0223 D11）：再声明 global/extern 属冲突。 */
    for (size_t i = 0; i < a->n_sym_order; i++) {
        const LangObjSym *r = &a->sym_order[i];
        if (!r->common) {
            continue;
        }
        const DeclEntry *hit = NULL;
        for (size_t k = 0; k < a->n_globals && !hit; k++) {
            if (strcmp(a->global_decls[k].name, r->name) == 0) {
                hit = &a->global_decls[k];
            }
        }
        for (size_t k = 0; k < a->n_externs && !hit; k++) {
            if (strcmp(a->extern_decls[k].name, r->name) == 0) {
                hit = &a->extern_decls[k];
            }
        }
        if (hit) {
            diag_error_c_at("AS285", a->file, hit->line, hit->col,
                            "symbol '%s' is declared both common and "
                            "global/extern",
                            r->name);
            ok = false;
        }
    }
    /* `type` 的目标必须「有定义」或「已 extern 声明」二者之一（ADR-0046
     * D3）：否则它既不会进符号表、也不会进重定位，类型无处落地。 */
    for (size_t i = 0; i < a->n_types; i++) {
        const char *name = a->type_decls[i].name;
        if (!lang_symtab_find(&a->syms, name) && !decl_find(a->extern_decls, a->n_externs, name)) {
            diag_error_c_at("AS164", a->file, a->type_decls[i].line, a->type_decls[i].col,
                            "type symbol '%s' is not defined", name);
            ok = false;
        }
    }
    return ok;
}

/* 从 body 索引开始分派一条语句的「主体」（标签已由 asm_stmt_inner 剥掉）。
 * 抽成独立函数是为了 `times` 能对同一段 body 反复调用（ADR-0073 D1）。 */
/* NASM 方言的 `equ`（ADR-0074 D3）：`name equ expr`。值必须在布局期可
 * 求值——这是 NASM 的 critical expression 口径，前向引用报 AS012
 * （undefined symbol），不推迟到下一趟。 */
bool asm_equ(Asm *a, const LangIrStmt *s, size_t body) {
    const char *name = s->v[body].text;
    size_t start = body + 2;

    LangExpr *e = NULL;
    if (!asm_parse_expr(a, s->v + start, s->n - start, &e)) {
        return false;
    }
    int64_t v = 0;
    bool ok = asm_eval(a, e, &v, REF_ACC_ADDR);
    lang_expr_free(e);
    if (!ok) {
        return false;
    }
    asm_equ_set(a, name, v);
    a->seen_stmt = true;
    return true;
}

/* MASM 的 `name = expr`（ADR-0231 D2、TC-327）：可重定义的数值等价。
 * 值必须在该语句处可求（与 `EQU` 同口径，前向引用报 AS012）；重复赋值
 * 走 `asm_equ_set()` 的覆盖语义，因此同名可以反复出现。 */
bool masm_assign(Asm *a, const LangIrStmt *s, size_t body) {
    const char *name = s->v[body].text;
    size_t start = body + 2;
    size_t cnt = start < s->n ? s->n - start : 0;

    LangExpr *e = NULL;
    if (!asm_parse_expr(a, s->v + (start < s->n ? start : s->n), cnt, &e)) {
        return false;
    }
    int64_t v = 0;
    bool ok = asm_eval(a, e, &v, REF_ACC_ADDR);
    lang_expr_free(e);
    if (!ok) {
        return false;
    }
    asm_equ_set(a, name, v);
    a->seen_stmt = true;
    return true;
}

/* ---------------- NASM 的 struc 一族（ADR-0074 D8 / TC-109） ----------------
 *
 * NASM 把它当 macros/standard.mac 里的标准宏（`nasm -e` 实测展开）：
 *   struc NAME         →  `[absolute 0]` + `NAME:`
 *   `.member res*`     →  推进绝对偏移
 *   endstruc           →  `NAME_size equ ($-NAME)` + 恢复进入时**具名**的节
 *   istruc / at / iend →  按成员绝对偏移补零后写数据
 *
 * tatum 没有绝对段，改用已有的 equ 常量表（ADR-0074 D3）：成员值是纯数值，
 * 求值器不用改，`[esi + NAME.member]` 与 `dd NAME.member` 照旧。
 * **已知偏离**：这些名字不进符号表（`-l` 的符号区与 ELF `.symtab` 里没有），
 * 与 NASM 的绝对值符号不同；节字节不受影响。
 *
 * **`struc` 只收一个名字**（NASM 3.02 的宏是 `%imacro struc 1`，`%1` 贪婪吞掉
 * 其余记号：`struc point 4` 展开成标签 `point 4:`，随后 `point_size` 未定义）。
 * 不支持嵌套：NASM 的 `endstruc` 恢复的是**进入时具名的节**，内层 `endstruc`
 * 会把当前空间从绝对段拽回该节，于是外层 `NAME_size = $-NAME` 变成「节偏移
 * 减 0」，内层之后写的 `.member` 也落进真实节、且归属仍是内层名字（宏上下文
 * 没有 `%pop`）。实测 `struc outer / .x resd 1 / struc inner / .y resd 1 /
 * endstruc / endstruc` 给出 `outer_size = 0`（.text 空）或 `= 1`（.data 已有
 * 1 字节），是宏实现的副产物而非可用语义。这里直接拒绝（AS246），并在
 * `tests/compare_nasm/nasm_syntax_matrix.py` 里登记为 gap。
 */

/* `NAME_size`（NASM 的 `%{$strucname}_size`）。 */
static const char *struc_size_name(Asm *a, const char *name) {
    size_t len = strlen(name) + 5; /* "_size" */
    char *buf = (char *)xmalloc(len + 1);
    snprintf(buf, len + 1, "%s_size", name);
    const char *out = lang_pool_intern(a->pool, buf, len);
    free(buf);
    return out;
}

/* 在段里补 count 个零字节（布局期只加长度，第二趟才真写）。 */
static void emit_zero_fill(Asm *a, int sec, uint64_t count) {
    if (count == 0) {
        return;
    }
    if (a->pass == 1) {
        a->secs[sec].size += count;
    } else if (a->secs[sec].type != LANG_SEC_NOBITS) {
        sbuf_fill(&a->secs[sec].bytes, 0, count);
    }
}

/* `struc NAME`：进入绝对偏移上下文。 */
bool asm_struc(Asm *a, const LangIrStmt *s, size_t body) {
    if (a->struc_depth > 0) {
        diag_error_c_at("AS246", a->file, s->line, s->col,
                        "'%s' is inside a struc definition; nested struc is "
                        "not supported (NASM's endstruc restores the enclosing "
                        "section)",
                        s->v[body].text);
        return false;
    }
    if (body + 1 >= s->n || s->v[body + 1].kind != LANG_TOK_IDENT) {
        diag_error_c_at("AS244", a->file, s->line, s->col, "struc requires a structure name");
        return false;
    }
    /* NASM 3.02 的宏是 `struc 1-2.nolist 0`：第二参数可选，但必须带逗号
     * （`struc pt, -40` 有效、`struc pt -40` 无效；TC-109 卡「只收一个
     * 参数」的结论已由 ADR-0080 D6 勘误）。 */
    int64_t base = 0;
    /* 名字记号已在驻留池里，直接借用。 */
    const char *name = s->v[body + 1].text;
    if (body + 2 < s->n) {
        if (!is_punct(&s->v[body + 2], ",") || body + 3 >= s->n) {
            diag_error_c_at("AS244", a->file, s->line, s->col,
                            "struc takes an optional ', <base>' after its name");
            return false;
        }
        LangExpr *e = NULL;
        if (!asm_parse_expr(a, s->v + body + 3, s->n - body - 3, &e)) {
            return false;
        }
        if (expr_has_symbol(a, e)) {
            diag_error_c_at("AS244", a->file, s->line, s->col,
                            "struc base must be a constant expression");
            lang_expr_free(e);
            return false;
        }
        bool ok = asm_eval(a, e, &base, REF_ACC_ADDR);
        lang_expr_free(e);
        if (!ok) {
            return false;
        }
    }
    a->struc[a->struc_depth].name = name;
    a->struc[a->struc_depth].base = base;
    a->struc[a->struc_depth].off = base;
    a->struc[a->struc_depth].sec = a->cur;
    a->struc_depth++;
    asm_equ_set(a, name, base);
    /* NASM 的宏在 `[absolute N]` 之后发一条 `NAME:`，它就是后续 `.member`
     * 的归属基。 */
    set_last_label(a, name);
    a->seen_stmt = true;
    return true;
}

/* `endstruc`：定义 `NAME_size`，回到进入 struc 前的段。 */
bool asm_endstruc(Asm *a, const LangIrStmt *s) {
    if (a->struc_depth <= 0) {
        diag_error_c_at("AS244", a->file, s->line, s->col, "endstruc without matching struc");
        return false;
    }
    int k = a->struc_depth - 1;
    int64_t size = a->struc[k].off - a->struc[k].base;
    asm_equ_set(a, struc_size_name(a, a->struc[k].name), size);
    a->cur = a->struc[k].sec;
    a->struc_depth--;
    a->seen_stmt = true;
    return true;
}

/* `istruc NAME`：记下结构名与实例化起点，其后由 `at`/`iend` 补零。 */
bool asm_istruc(Asm *a, const LangIrStmt *s, size_t body) {
    if (a->in_istruc) {
        diag_error_c_at("AS245", a->file, s->line, s->col, "istruc inside another istruc");
        return false;
    }
    if (body + 1 >= s->n || s->v[body + 1].kind != LANG_TOK_IDENT) {
        diag_error_c_at("AS244", a->file, s->line, s->col, "istruc requires a structure name");
        return false;
    }
    const char *name = s->v[body + 1].text;
    int64_t base = 0;
    int64_t size = 0;
    if (!asm_equ_find(a, name, &base)) {
        diag_error_c_at("AS245", a->file, s->line, s->col, "unknown structure '%s'", name);
        return false;
    }
    if (!asm_equ_find(a, struc_size_name(a, name), &size)) {
        diag_error_c_at("AS245", a->file, s->line, s->col,
                        "'%s' is not a complete structure (missing its "
                        "endstruc)",
                        name);
        return false;
    }
    int sec = sec_current(a);
    a->in_istruc = true;
    a->istruc_name = name;
    a->istruc_base = base;
    a->istruc_size = size;
    a->istruc_start = stmt_pos(a, sec);
    a->seen_stmt = true;
    return true;
}

/* `at <成员>[, <语句>]`：补零到成员偏移，再把右侧语句交给 asm_body。
 *
 * 成员名以 `.` 开头时拼成 `结构.成员`（NASM 的 at 宏对 `.` 开头单独处理），
 * 否则按独立名字查。 */
bool asm_at(Asm *a, const LangIrStmt *s, size_t body) {
    if (!a->in_istruc) {
        diag_error_c_at("AS245", a->file, s->line, s->col, "at outside istruc");
        return false;
    }
    if (body + 1 >= s->n) {
        diag_error_c_at("AS245", a->file, s->line, s->col, "at requires a member name");
        return false;
    }
    /* 第一个顶层逗号切开：左边成员名，右边要写的语句。 */
    size_t comma = s->n;
    int depth = 0;
    for (size_t k = body + 1; k < s->n; k++) {
        if (is_punct(&s->v[k], "[") || is_punct(&s->v[k], "(")) {
            depth++;
        } else if (is_punct(&s->v[k], "]") || is_punct(&s->v[k], ")")) {
            depth--;
        } else if (depth == 0 && is_punct(&s->v[k], ",")) {
            comma = k;
            break;
        }
    }
    const char *mname = NULL;
    if (is_punct(&s->v[body + 1], ".") && body + 2 < s->n &&
        s->v[body + 2].kind == LANG_TOK_IDENT) {
        mname = dotted_name(a, a->istruc_name, s->v[body + 2].text);
    } else {
        mname = s->v[body + 1].text;
    }
    int64_t target = 0;
    if (!asm_equ_find(a, mname, &target)) {
        diag_error_c_at("AS245", a->file, s->line, s->col, "'%s' is not a member of '%s'", mname,
                        a->istruc_name);
        return false;
    }
    int sec = sec_current(a);
    int64_t here = (int64_t)stmt_pos(a, sec);
    int64_t pad = (target - a->istruc_base) - (here - (int64_t)a->istruc_start);
    if (pad < 0) {
        diag_error_c_at("AS245", a->file, s->line, s->col,
                        "at member '%s' overlaps data already written", mname);
        return false;
    }
    emit_zero_fill(a, sec, (uint64_t)pad);
    a->seen_stmt = true;
    if (comma < s->n) {
        return asm_body(a, s, comma + 1);
    }
    return true;
}

/* `iend`：补零到结构总长度。 */
bool asm_iend(Asm *a, const LangIrStmt *s) {
    if (!a->in_istruc) {
        diag_error_c_at("AS245", a->file, s->line, s->col, "iend without matching istruc");
        return false;
    }
    int sec = sec_current(a);
    int64_t here = (int64_t)stmt_pos(a, sec);
    int64_t pad = a->istruc_size - (here - (int64_t)a->istruc_start);
    if (pad < 0) {
        diag_error_c_at("AS245", a->file, s->line, s->col,
                        "istruc of '%s' wrote past the end of the structure", a->istruc_name);
        return false;
    }
    emit_zero_fill(a, sec, (uint64_t)pad);
    a->in_istruc = false;
    a->seen_stmt = true;
    return true;
}
