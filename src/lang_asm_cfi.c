/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* .cfi_* 指令族：DWARF 4 §7.4 调用帧信息，产出 ELF .eh_frame。
 *
 * 字节布局以 GCC 15（binutils）产出的 .eh_frame 为准（2026-12-29 在远端
 * Ubuntu 上取样核对）：CIE = version 1 + 增广串 "zR" + 代码对齐 1 +
 * 数据对齐 -8/-4 + 返回地址寄存器 + 增广数据 "R"=0x1b(pcrel|sdata4) +
 * 初始指令；FDE = CIE 指针 + initial_location(pcrel) + address_range +
 * 增广长度(ULEB) + 指令。记录总长按 4 字节对齐，尾部补 DW_CFA_nop。
 *
 * CIE 指针的值 = 「CIE 指针字段在节内的偏移 − CIE 在节内的偏移」
 * （向后距离，无重定位）；链接器合并时重算（ADR-0282 D4）。
 *
 * NASM 词法把 `.cfi_x` 切成「`.` + 标识符」两个记号（ADR-0037 的局部
 * 引用约定），因此本模块的入口参数 body 指向那个 `.`，指令名在 body+1，
 * 操作数从 body+2 起。 */

#include "lang_asm_cfi.h"

#include "strutil.h"

/* DWARF 4 §7.4 的 CFI 主操作码。 */
#define CFI_NOP 0x00u
#define CFI_REGISTER 0x09u
#define CFI_REMEMBER_STATE 0x0au
#define CFI_RESTORE_STATE 0x0bu
#define CFI_DEF_CFA 0x0cu
#define CFI_DEF_CFA_REGISTER 0x0du
#define CFI_DEF_CFA_OFFSET 0x0eu
#define CFI_RESTORE_EXT 0xc0u /* 与寄存器号或运算：0xc0 | reg */
#define CFI_OFFSET_EXT 0x80u  /* 与寄存器号或运算：0x80 | reg */

/* DW_EH_PE_pcrel | DW_EH_PE_sdata4：FDE 的 initial_location 编码。 */
#define CFI_ENC_PCREL_SDATA4 0x1bu

/* .eh_frame 节的属性：可分配、只读 PROGBITS，8 字节对齐（与 GCC 一致）。 */
#define CFI_SECTION ".eh_frame"

static void cfi_put_uleb(SBuf *b, uint64_t v) {
    do {
        uint8_t byte = (uint8_t)(v & 0x7fu);
        v >>= 7;
        if (v) {
            byte |= 0x80u;
        }
        sbuf_putc(b, (char)byte);
    } while (v);
}

static void cfi_put_sleb(SBuf *b, int64_t v) {
    bool more = true;
    while (more) {
        uint8_t byte = (uint8_t)(v & 0x7f);
        v >>= 7;
        if ((v == 0 && !(byte & 0x40u)) || (v == -1 && (byte & 0x40u))) {
            more = false;
        } else {
            byte |= 0x80u;
        }
        sbuf_putc(b, (char)byte);
    }
}

static void cfi_put_u32(SBuf *b, uint32_t v) {
    sbuf_putc(b, (char)(v & 0xffu));
    sbuf_putc(b, (char)((v >> 8) & 0xffu));
    sbuf_putc(b, (char)((v >> 16) & 0xffu));
    sbuf_putc(b, (char)((v >> 24) & 0xffu));
}

/* 指令名是否属于 .cfi_ 族（名字不带点：NASM 词法已把点切成独立记号）。 */
bool lang_asm_cfi_word(const char *w) {
    static const char k_pfx[] = "cfi_";
    for (size_t i = 0; i < 4; i++) {
        char c = w[i];
        if (c >= 'A' && c <= 'Z') {
            c = (char)(c | 0x20);
        }
        if (c != k_pfx[i]) {
            return false;
        }
    }
    return true;
}

/* 寄存器名 → DWARF 寄存器号。x86-64 与 i386 的编号不同（DWARF 4 §7.4）：
 * x86-64 是 rdx=1、rcx=2、rsp=7、rbp=6，i386 是 eax=0、ecx=1、esp=4、
 * ebp=5。x86 编码号 0..7 在两套 ABI 里含义相同，只有 64 位那套换了序。 */
static bool cfi_reg_num(const Asm *a, const char *name, uint64_t *out) {
    if (strcasecmp(name, "rip") == 0 || strcasecmp(name, "eip") == 0) {
        *out = (a->bits == 64) ? 16u : 8u;
        return true;
    }
    const RegDef *r = reg_lookup(name);
    if (!r || r->code > 15) {
        return false;
    }
    static const uint8_t k_dw64[8] = {0, 2, 1, 3, 7, 6, 4, 5};
    if (a->bits == 64) {
        *out = (r->code < 8) ? k_dw64[r->code] : (uint64_t)r->code;
    } else {
        *out = (uint64_t)r->code;
    }
    return true;
}

/* 第 1 个操作数（寄存器名）：记号在指令名之后。 */
static bool cfi_reg_operand(Asm *a, const LangIrStmt *s, size_t name_idx, const char *dir,
                            uint64_t *out, int *line, int *col) {
    if (name_idx + 1 >= s->n || s->v[name_idx + 1].kind != LANG_TOK_IDENT) {
        diag_error_c_at("AS301", a->file, s->v[name_idx].line, s->v[name_idx].col,
                        "%s requires a register operand", dir);
        return false;
    }
    if (!cfi_reg_num(a, s->v[name_idx + 1].text, out)) {
        diag_error_c_at("AS301", a->file, s->v[name_idx + 1].line, s->v[name_idx + 1].col,
                        "'%s' is not a register usable in call frame information",
                        s->v[name_idx + 1].text);
        return false;
    }
    *line = s->v[name_idx + 1].line;
    *col = s->v[name_idx + 1].col;
    return true;
}

/* 第 2 个操作数是整数值：跳过逗号后交给表达式求值。 */
static bool cfi_int_operand(Asm *a, const LangIrStmt *s, size_t name_idx, size_t first,
                            const char *dir, int64_t *out) {
    /* first 指向整数值操作数的起始记号（跳过寄存器与逗号）。 */
    size_t i = first;
    while (i < s->n && s->v[i].kind == LANG_TOK_PUNCT && s->v[i].text[0] == ',') {
        i++;
    }
    if (i >= s->n) {
        diag_error_c_at("AS301", a->file, s->v[name_idx].line, s->v[name_idx].col,
                        "%s requires an integer operand", dir);
        return false;
    }
    LangExpr *e = NULL;
    if (!asm_parse_expr(a, s->v + i, s->n - i, &e)) {
        return false;
    }
    int64_t v = 0;
    bool ok = asm_eval(a, e, &v, REF_ACC_ADDR);
    lang_expr_free(e);
    if (!ok) {
        diag_error_c_at("AS301", a->file, s->v[i].line, s->v[i].col,
                        "%s requires a constant integer operand", dir);
        return false;
    }
    *out = v;
    return true;
}

/* 当前 ABI 的 CIE 内容（不含 4 字节长度字段）。 */
static size_t cfi_cie_content(Asm *a, SBuf *out) {
    bool is64 = a->bits == 64;
    int64_t data_align = is64 ? -8 : -4;
    uint64_t ra_reg = is64 ? 16u : 8u;
    uint64_t sp = is64 ? 7u : 4u;
    uint64_t frame = is64 ? 8u : 4u;
    sbuf_init(out);
    cfi_put_u32(out, 0);     /* CIE_id = 0（.eh_frame） */
    sbuf_putc(out, (char)1); /* version */
    sbuf_putc(out, 'z');
    sbuf_putc(out, 'R');
    sbuf_putc(out, '\0');
    cfi_put_uleb(out, 1);          /* code alignment factor */
    cfi_put_sleb(out, data_align); /* data alignment factor */
    cfi_put_uleb(out, ra_reg);
    cfi_put_uleb(out, 1);                       /* 增广数据长度 */
    sbuf_putc(out, (char)CFI_ENC_PCREL_SDATA4); /* 'R' = pcrel|sdata4 */
    /* 初始指令：CFA = rsp+8（x86-64）/ esp+4（i386），返回地址在 CFA-8/-4。 */
    sbuf_putc(out, (char)CFI_DEF_CFA);
    cfi_put_uleb(out, sp);
    cfi_put_uleb(out, frame);
    sbuf_putc(out, (char)(CFI_OFFSET_EXT | (unsigned)ra_reg));
    cfi_put_uleb(out, 1);
    while (out->len % 4u) {
        sbuf_putc(out, (char)CFI_NOP);
    }
    return out->len;
}

/* 保证 .eh_frame 节存在，属性与 GCC 一致。 */
static int cfi_ensure_section(Asm *a) {
    int idx = sec_ensure(a, CFI_SECTION);
    Section *s = &a->secs[idx];
    s->type = LANG_SEC_PROGBITS;
    s->flags = ELF64_SHF_ALLOC;
    s->attr_align = 8;
    s->max_align = 8;
    return idx;
}

/* FDE 的「长度字段之后」部分长度：initial_location(4) + address_range(4)
 * + 增广长度(1) + 指令，末尾补 DW_CFA_nop 到 4 字节边界（与 binutils 一致：
 * 记录总长含填充，故长度字段的值也要含填充）。 */
static size_t cfi_fde_content_len(size_t instr_len) {
    size_t n = 4u + 4u + 1u + instr_len;
    while (n % 4u) {
        n++;
    }
    return n;
}

/* 帧的代码区间终点（第二趟用实际字节数，第一趟用累计尺寸）。 */
static uint64_t cfi_code_end(const Asm *a, int sec) {
    return (a->pass == 2) ? (uint64_t)a->secs[sec].bytes.len : (uint64_t)a->secs[sec].size;
}

bool lang_asm_cfi_stmt(Asm *a, const LangIrStmt *s, size_t body) {
    if (body + 1 >= s->n) {
        return false;
    }
    const LangTok *nm = &s->v[body + 1];
    const char *w = nm->text;
    LangCfiState *st = &a->cfi;

    /* 两趟共用同一个 Asm：换趟必须重置帧状态与 CIE 缓存，否则第二趟会误判
     * 「CIE 已写出」而不再落字节（第一趟只记尺寸，不写字节）。第一趟结束时
     * 仍未闭合的帧记下来，由 lang_asm_cfi_finish 统一报一次。 */
    if (st->pass_seen != a->pass) {
        st->pass_seen = a->pass;
        if (st->active) {
            st->left_open = true;
        }
        st->active = false;
        st->has_saved = false;
        sbuf_free(&st->instr);
        sbuf_init(&st->instr);
        st->cie_valid = false;
        st->cie_len = 0;
        st->cie_off = 0;
        st->last_fde_len_off = -1;
    }

    if (!a->nasm) {
        diag_error_c_at("AS301", a->file, nm->line, nm->col,
                        "'%s' is only available under --syntax=nasm", w);
        return false;
    }
    if (a->format != LANG_FMT_ELF64 && a->format != LANG_FMT_ELF32) {
        diag_error_c_at("AS301", a->file, nm->line, nm->col, "%s requires ELF object output", w);
        return false;
    }

    bool is_start = strcasecmp(w, "cfi_startproc") == 0;
    bool is_end = strcasecmp(w, "cfi_endproc") == 0;
    bool is_def_cfa = strcasecmp(w, "cfi_def_cfa") == 0;
    bool is_def_cfa_reg = strcasecmp(w, "cfi_def_cfa_register") == 0;
    bool is_def_cfa_off = strcasecmp(w, "cfi_def_cfa_offset") == 0;
    bool is_offset = strcasecmp(w, "cfi_offset") == 0;
    bool is_register = strcasecmp(w, "cfi_register") == 0;
    bool is_restore = strcasecmp(w, "cfi_restore") == 0;
    bool is_remember = strcasecmp(w, "cfi_remember_state") == 0;
    bool is_restore_state = strcasecmp(w, "cfi_restore_state") == 0;

    if (!is_start && !is_end && !is_def_cfa && !is_def_cfa_reg && !is_def_cfa_off && !is_offset &&
        !is_register && !is_restore && !is_remember && !is_restore_state) {
        diag_error_c_at("AS301", a->file, nm->line, nm->col,
                        "unsupported call frame directive '.%s'", w);
        return false;
    }

    if (is_start) {
        if (st->active) {
            diag_error_c_at("AS301", a->file, nm->line, nm->col,
                            ".cfi_startproc inside an open frame");
            return false;
        }
        int sec = sec_current(a);
        if (sec < 0) {
            diag_error_c_at("AS301", a->file, nm->line, nm->col,
                            ".cfi_startproc requires a current section");
            return false;
        }
        st->active = true;
        st->code_sec = sec;
        st->code_off = cfi_code_end(a, sec);
        st->eh_sec = cfi_ensure_section(a);
        st->has_saved = false;
        st->line = nm->line;
        st->col = nm->col;
        sbuf_free(&st->instr);
        sbuf_init(&st->instr);
        /* CIE：同一 ABI 的内容恒定，重复帧复用上一条（与 GCC 的行为一致）。 */
        SBuf cie;
        size_t clen = cfi_cie_content(a, &cie);
        bool same = st->cie_valid && clen == st->cie_len && memcmp(cie.data, st->cie, clen) == 0;
        if (!same) {
            Section *es = &a->secs[st->eh_sec];
            if (a->pass == 1) {
                /* 第一趟只记尺寸：节大小取自第一趟累计值（ADR-0282 D3）。 */
                st->cie_off = es->size;
                es->size += (uint64_t)(4u + clen);
            } else {
                uint64_t off = (uint64_t)es->bytes.len;
                SBuf rec;
                sbuf_init(&rec);
                cfi_put_u32(&rec, (uint32_t)clen);
                sbuf_putn(&rec, cie.data, cie.len);
                sbuf_putn(&es->bytes, rec.data, rec.len);
                sbuf_free(&rec);
                st->cie_off = off;
            }
            memcpy(st->cie, cie.data, clen);
            st->cie_len = clen;
            st->cie_valid = true;
        }
        sbuf_free(&cie);
        return true;
    }

    if (!st->active) {
        diag_error_c_at("AS301", a->file, nm->line, nm->col, ".%s outside a call frame", w);
        return false;
    }

    if (is_end) {
        if (a->pass == 1) {
            /* 第一趟记 FDE 尺寸：长度字段(4) + CIE 指针(4) + 内容（已含 4 字节填充）。 */
            a->secs[st->eh_sec].size += (uint64_t)(8u + cfi_fde_content_len(st->instr.len));
        } else {
            uint64_t start = (uint64_t)a->secs[st->eh_sec].bytes.len;
            uint64_t code_end = cfi_code_end(a, st->code_sec);
            uint64_t range = code_end > st->code_off ? code_end - st->code_off : 0;
            SBuf content;
            sbuf_init(&content);
            cfi_put_u32(&content, 0); /* initial_location：重定位填 */
            cfi_put_u32(&content, (uint32_t)range);
            cfi_put_uleb(&content, 0); /* 增广长度 */
            sbuf_putn(&content, st->instr.data, st->instr.len);
            while (content.len % 4u) {
                sbuf_putc(&content, (char)CFI_NOP);
            }
            SBuf rec;
            sbuf_init(&rec);
            /* 长度字段覆盖「长度字段之后」的全部内容，CIE 指针也在内
             * （binutils 的口径：记录总长含 4 字节填充，长度值也含填充）。 */
            cfi_put_u32(&rec, (uint32_t)(4u + content.len));
            cfi_put_u32(&rec, (uint32_t)((start + 4u) - st->cie_off)); /* CIE 指针 */
            sbuf_putn(&rec, content.data, content.len);
            sbuf_putn(&a->secs[st->eh_sec].bytes, rec.data, rec.len);
            sbuf_free(&rec);
            sbuf_free(&content);
            /* 记录最后一个 FDE 的长度字段位置：节收尾补 nop 时要同步加。 */
            st->last_fde_len_off = (int)start;
            /* initial_location 是 pcrel（S + A - P）：字段在 .eh_frame 内，
             * 目标是函数所在节的节符号 + 节内偏移。 */
            reloc_add(a, st->eh_sec, (uint32_t)(start + 8u), LANG_R_X86_64_PC32, "", st->code_sec,
                      (int64_t)st->code_off, nm->line, nm->col);
        }
        st->active = false;
        st->has_saved = false;
        sbuf_free(&st->instr);
        sbuf_init(&st->instr);
        return true;
    }

    if (is_remember) {
        st->has_saved = true;
        sbuf_putc(&st->instr, (char)CFI_REMEMBER_STATE);
        return true;
    }
    if (is_restore_state) {
        if (!st->has_saved) {
            diag_error_c_at("AS301", a->file, nm->line, nm->col,
                            ".cfi_restore_state without .cfi_remember_state");
            return false;
        }
        sbuf_putc(&st->instr, (char)CFI_RESTORE_STATE);
        return true;
    }

    uint64_t reg = 0;
    int rline = nm->line, rcol = nm->col;
    if (is_def_cfa || is_def_cfa_reg || is_offset || is_register || is_restore) {
        if (!cfi_reg_operand(a, s, body + 1, w, &reg, &rline, &rcol)) {
            return false;
        }
    }

    if (is_def_cfa) {
        int64_t off = 0;
        if (!cfi_int_operand(a, s, body + 1, body + 3, w, &off)) {
            return false;
        }
        sbuf_putc(&st->instr, (char)CFI_DEF_CFA);
        cfi_put_uleb(&st->instr, reg);
        cfi_put_uleb(&st->instr, (uint64_t)off);
        return true;
    }
    if (is_def_cfa_reg) {
        sbuf_putc(&st->instr, (char)CFI_DEF_CFA_REGISTER);
        cfi_put_uleb(&st->instr, reg);
        return true;
    }
    if (is_def_cfa_off) {
        int64_t off = 0;
        if (!cfi_int_operand(a, s, body + 1, body + 2, w, &off)) {
            return false;
        }
        sbuf_putc(&st->instr, (char)CFI_DEF_CFA_OFFSET);
        cfi_put_uleb(&st->instr, (uint64_t)off);
        return true;
    }
    if (is_offset) {
        int64_t off = 0;
        if (!cfi_int_operand(a, s, body + 1, body + 3, w, &off)) {
            return false;
        }
        /* 操作数是「相对 CFA 的字节偏移」，编码里是数据对齐因子的倍数：
         * x86-64 的 -8 意味着 -16 记成因子 2。 */
        int64_t data_align = (a->bits == 64) ? -8 : -4;
        if (data_align == 0 || (off % data_align) != 0) {
            diag_error_c_at("AS301", a->file, rline, rcol,
                            ".cfi_offset must be a multiple of the data alignment factor");
            return false;
        }
        int64_t factor = off / data_align;
        sbuf_putc(&st->instr, (char)(CFI_OFFSET_EXT | (unsigned)reg));
        cfi_put_uleb(&st->instr, (uint64_t)factor);
        return true;
    }
    if (is_register) {
        uint64_t reg2 = 0;
        size_t i = body + 3;
        while (i < s->n && s->v[i].kind == LANG_TOK_PUNCT && s->v[i].text[0] == ',') {
            i++;
        }
        if (i >= s->n || s->v[i].kind != LANG_TOK_IDENT || !cfi_reg_num(a, s->v[i].text, &reg2)) {
            diag_error_c_at("AS301", a->file, nm->line, nm->col,
                            ".cfi_register requires two register operands");
            return false;
        }
        sbuf_putc(&st->instr, (char)CFI_REGISTER);
        cfi_put_uleb(&st->instr, reg);
        cfi_put_uleb(&st->instr, reg2);
        return true;
    }
    /* .cfi_restore：恢复该寄存器到 CIE 的初始规则（GCC 用扩展形式）。 */
    sbuf_putc(&st->instr, (char)(CFI_RESTORE_EXT | (unsigned)reg));
    return true;
}

/* .eh_frame 节收尾：binutils 把节总长补到 8 的倍数（节的 sh_addralign），
 * 补的 DW_CFA_nop 记在最后一个 FDE 里（长度字段同步加），因此本函数同时
 * 修正第一趟累计的节尺寸。 */
void lang_asm_cfi_section_finalize(Asm *a, Section *s) {
    if (!s->name || strcmp(s->name, CFI_SECTION) != 0) {
        return;
    }
    uint64_t total = (uint64_t)s->bytes.len;
    uint64_t slack = (8u - (total % 8u)) % 8u;
    if (slack == 0) {
        return;
    }
    for (uint64_t i = 0; i < slack; i++) {
        sbuf_putc(&s->bytes, (char)CFI_NOP);
    }
    s->size += slack;
    int off = a->cfi.last_fde_len_off;
    if (off >= 0 && (size_t)off + 4 <= s->bytes.len) {
        unsigned char *p = (unsigned char *)s->bytes.data + off;
        uint32_t len = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
                       ((uint32_t)p[3] << 24);
        len += (uint32_t)slack;
        p[0] = (unsigned char)(len & 0xffu);
        p[1] = (unsigned char)((len >> 8) & 0xffu);
        p[2] = (unsigned char)((len >> 16) & 0xffu);
        p[3] = (unsigned char)((len >> 24) & 0xffu);
    }
}

bool lang_asm_cfi_finish(Asm *a) {
    bool ok = true;
    if (a->cfi.active || a->cfi.left_open) {
        diag_error_c_at("AS301", a->file, a->cfi.line, a->cfi.col,
                        ".cfi_startproc without a matching .cfi_endproc");
        a->cfi.active = false;
        a->cfi.left_open = false;
        ok = false;
    }
    return ok;
}

void lang_asm_cfi_free(Asm *a) {
    sbuf_free(&a->cfi.instr);
    sbuf_init(&a->cfi.instr);
}
