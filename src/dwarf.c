/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "dwarf.h"

#include "diag.h"
#include "tatum/tatum.h"

#include <stdlib.h>
#include <string.h>

/* DWARF 3 常量（DWARF 3 spec §2/§6）。 */
#define DW_TAG_COMPILE_UNIT 0x11
#define DW_TAG_SUBPROGRAM 0x2e
#define DW_AT_PRODUCER 0x25
#define DW_AT_NAME 0x03
#define DW_AT_COMP_DIR 0x1b
#define DW_AT_LANGUAGE 0x13
#define DW_AT_LOW_PC 0x11
#define DW_AT_HIGH_PC 0x12
#define DW_AT_STMT_LIST 0x10
#define DW_AT_EXTERNAL 0x3f
#define DW_FORM_ADDR 0x01
#define DW_FORM_DATA2 0x05
#define DW_FORM_DATA4 0x06
#define DW_FORM_STRING 0x08
#define DW_FORM_STRX 0x0e /* DW_FORM_strp（Mach-O DWARF 2） */
#define DW_FORM_FLAG 0x0c
#define DW_LANG_MIPS_ASM 0x8001

#define DW_LNS_COPY 0x01
#define DW_LNS_ADVANCE_LINE 0x03
#define DW_LNE_END_SEQUENCE 0x01
#define DW_LNE_SET_ADDRESS 0x02

/* flavor：ELF = DWARF 3 / 地址挂重定位 / 第 4 节 aranges；
 * Mach-O = DWARF 2 / 地址写节内偏移不挂重定位 / 第 4 节 str。 */
typedef enum { DF_ELF, DF_MACHO } DwarfFlavor;

typedef struct {
    uint32_t offset;
    uint32_t type;
    uint32_t sym;
    int64_t addend;
} DwarfReloc;

typedef struct {
    DwarfReloc *v;
    size_t n, cap;
} DwarfRelocs;

static void put_u8(SBuf *b, unsigned v) { sbuf_putc(b, (char)(unsigned char)v); }

static void put_u16(SBuf *b, unsigned v) {
    put_u8(b, v & 0xffu);
    put_u8(b, (v >> 8) & 0xffu);
}

static void put_u32(SBuf *b, uint32_t v) {
    put_u16(b, v & 0xffffu);
    put_u16(b, (v >> 16) & 0xffffu);
}

static void put_addr(SBuf *b, uint64_t v, bool is64) {
    put_u32(b, (uint32_t)(v & 0xffffffffu));
    if (is64) {
        put_u32(b, (uint32_t)(v >> 32));
    }
}

static void put_uleb(SBuf *b, uint64_t v) {
    do {
        unsigned char x = (unsigned char)(v & 0x7fu);
        v >>= 7;
        if (v) {
            x |= 0x80u;
        }
        put_u8(b, x);
    } while (v);
}

static void put_sleb(SBuf *b, int64_t v) {
    bool more = true;
    while (more) {
        unsigned char x = (unsigned char)(v & 0x7fu);
        v >>= 7;
        if ((v == 0 && !(x & 0x40u)) || (v == -1 && (x & 0x40u))) {
            more = false;
        } else {
            x |= 0x80u;
        }
        put_u8(b, x);
    }
}

static void put_cstr(SBuf *b, const char *s) {
    if (s) {
        sbuf_putn(b, s, strlen(s));
    }
    put_u8(b, 0);
}

/* 记录一个待挂到调试节上的重定位：offset 是本次写入前的缓冲区长度。 */
static void reloc_at(DwarfRelocs *rs, size_t offset, uint32_t type, uint32_t sym, int64_t addend) {
    if (rs->n == rs->cap) {
        size_t ncap = rs->cap ? rs->cap * 2 : 16;
        DwarfReloc *nv = (DwarfReloc *)realloc(rs->v, ncap * sizeof *nv);
        if (!nv) {
            diag_oom();
        }
        rs->v = nv;
        rs->cap = ncap;
    }
    rs->v[rs->n].offset = (uint32_t)offset;
    rs->v[rs->n].type = type;
    rs->v[rs->n].sym = sym;
    rs->v[rs->n].addend = addend;
    rs->n++;
}

static uint32_t addr_reloc(bool is64) { return is64 ? LANG_R_X86_64_64 : LANG_R_X86_64_32; }

/* 找到 .text 节与其节符号：调试节的地址字段都对它做重定位。 */
static int text_section(const LangObj *obj) {
    for (size_t i = 0; i < obj->n_secs; i++) {
        if (strcmp(obj->secs[i].name, ".text") == 0) {
            return (int)i;
        }
    }
    return -1;
}

static uint32_t section_symbol(const LangObj *obj, int sec) {
    for (size_t i = 1; i < obj->n_syms; i++) {
        if (obj->syms[i].section_sym && obj->syms[i].section == sec) {
            return (uint32_t)i;
        }
    }
    return 1; /* 兜底：所有对象都至少有 NULL 符号 + 节符号 */
}

/* 写一个地址字段：ELF 走重定位；Mach-O 直接写节内偏移（NASM 实测
 * 4 个 __debug_* 节 nreloc 全 0，ADR-0101 D2）。 */
static void put_patch_addr(SBuf *b, DwarfRelocs *rs, DwarfFlavor flavor, uint64_t value, bool is64,
                           uint32_t sym) {
    if (flavor == DF_MACHO) {
        put_addr(b, value, is64);
        return;
    }
    size_t at = b->len;
    put_addr(b, 0, is64);
    reloc_at(rs, at, addr_reloc(is64), sym, (int64_t)value);
}

/* 写一个字符串属性：ELF 用 DW_FORM_string 内联，Mach-O 用 DW_FORM_strp
 * 指向 .debug_str 的偏移。 */
static void put_str_attr(SBuf *b, SBuf *str, DwarfFlavor flavor, const char *s) {
    if (flavor == DF_MACHO) {
        uint32_t off = (uint32_t)str->len;
        put_cstr(str, s);
        put_u32(b, off);
    } else {
        put_cstr(b, s);
    }
}

static void emit_abbrev(SBuf *b, DwarfFlavor flavor) {
    unsigned sf = (flavor == DF_MACHO) ? DW_FORM_STRX : DW_FORM_STRING;
    /* CU */
    put_uleb(b, 1);
    put_uleb(b, DW_TAG_COMPILE_UNIT);
    put_uleb(b, 1);
    put_uleb(b, DW_AT_PRODUCER);
    put_uleb(b, sf);
    put_uleb(b, DW_AT_NAME);
    put_uleb(b, sf);
    put_uleb(b, DW_AT_COMP_DIR);
    put_uleb(b, sf);
    put_uleb(b, DW_AT_LANGUAGE);
    put_uleb(b, DW_FORM_DATA2);
    put_uleb(b, DW_AT_LOW_PC);
    put_uleb(b, DW_FORM_ADDR);
    put_uleb(b, DW_AT_HIGH_PC);
    put_uleb(b, DW_FORM_ADDR);
    put_uleb(b, DW_AT_STMT_LIST);
    put_uleb(b, DW_FORM_DATA4);
    put_uleb(b, 0);
    put_uleb(b, 0);
    /* subprogram */
    put_uleb(b, 2);
    put_uleb(b, DW_TAG_SUBPROGRAM);
    put_uleb(b, 0);
    put_uleb(b, DW_AT_NAME);
    put_uleb(b, sf);
    put_uleb(b, DW_AT_LOW_PC);
    put_uleb(b, DW_FORM_ADDR);
    put_uleb(b, DW_AT_EXTERNAL);
    put_uleb(b, DW_FORM_FLAG);
    put_uleb(b, 0);
    put_uleb(b, 0);
    put_uleb(b, 0); /* abbrev 表结束 */
}

/* CU DIE + 全局函数 subprogram DIE，最后补 null DIE。 */
static void emit_info(SBuf *b, SBuf *str, DwarfRelocs *rs, const LangObj *obj, int text_sec,
                      const char *name, uint32_t sym, uint64_t text_size, bool is64,
                      DwarfFlavor flavor) {
    size_t unit_start = b->len;
    put_u32(b, 0); /* unit_length，回填 */
    put_u16(b, flavor == DF_MACHO ? 2 : 3);
    put_u32(b, 0); /* abbrev offset */
    put_u8(b, is64 ? 8 : 4);

    put_uleb(b, 1);
    put_str_attr(b, str, flavor, "Tatum");
    put_str_attr(b, str, flavor, name);
    put_str_attr(b, str, flavor, "");
    put_u16(b, DW_LANG_MIPS_ASM);
    put_patch_addr(b, rs, flavor, 0, is64, sym);
    put_patch_addr(b, rs, flavor, text_size, is64, sym);
    put_u32(b, 0); /* stmt_list */

    /* NASM 为 `.text` 里定义的每个标签生成 subprogram，不限于 global。
     * 排除节符号与未定义符号；`equ` 一类常量没有节，自然被过滤。 */
    for (size_t i = 1; i < obj->n_syms; i++) {
        const LangObjSym *s = &obj->syms[i];
        if (s->section_sym || s->section != text_sec) {
            continue;
        }
        put_uleb(b, 2);
        put_str_attr(b, str, flavor, s->name);
        put_patch_addr(b, rs, flavor, s->offset, is64, sym);
        put_u8(b, 1); /* DW_AT_external */
    }
    put_uleb(b, 0); /* 结束 DIE 树 */

    uint32_t total = (uint32_t)(b->len - unit_start - 4);
    memcpy(b->data + unit_start, &total, 4);
}

/* ADR-0099 D2/D3: the single CU / file_names table name. When the first
 * byte-producing .text statement is governed by a `%line` marker carrying a
 * file name, that name is used; otherwise (no marker) the assembler input
 * path. The line table keeps one file entry, so the first emitted row decides
 * deterministically when markers name several files. */
static const char *dwarf_source_file(const LangIr *ir, const LangAsmSpans *spans, int text_sec,
                                     const char *fallback) {
    if (spans && ir) {
        for (size_t i = 0; i < spans->n; i++) {
            const LangAsmSpan *sp = &spans->v[i];
            if (sp->len == 0 || sp->sec != text_sec) {
                continue;
            }
            const char *file = (i < ir->n) ? lang_ir_debug_file(ir, i) : NULL;
            return (file && file[0]) ? file : fallback;
        }
    }
    return fallback;
}

/* 行表：每条产生字节的语句一条 set_address + advance_line + copy。 */
static void emit_line(SBuf *b, DwarfRelocs *rs, const LangAsmSpans *spans, const LangIr *ir,
                      const char *name, uint32_t sym, int text_sec, uint64_t text_size, bool is64,
                      DwarfFlavor flavor) {
    size_t unit_start = b->len;
    put_u32(b, 0);
    put_u16(b, flavor == DF_MACHO ? 2 : 3);
    size_t hlen_off = b->len;
    put_u32(b, 0);
    put_u8(b, 1);    /* min_inst_length */
    put_u8(b, 1);    /* default_is_stmt */
    put_u8(b, 0xfb); /* line_base = -5 */
    put_u8(b, 14);   /* line_range */
    put_u8(b, 13);   /* opcode_base */
    static const unsigned char std_len[12] = {0, 1, 1, 1, 1, 0, 0, 0, 1, 0, 0, 1};
    sbuf_putn(b, (const char *)std_len, sizeof std_len);
    put_u8(b, 0); /* include_directories 结束 */
    put_cstr(b, name);
    put_uleb(b, 0); /* dir index */
    put_uleb(b, 0); /* mtime */
    put_uleb(b, 0); /* length */
    put_u8(b, 0);   /* file_names 结束 */
    uint32_t hlen = (uint32_t)(b->len - hlen_off - 4);
    memcpy(b->data + hlen_off, &hlen, 4);

    int line = 1;
    if (spans) {
        for (size_t i = 0; i < spans->n; i++) {
            const LangAsmSpan *sp = &spans->v[i];
            if (sp->len == 0 || sp->sec != text_sec) {
                continue;
            }
            int src_line = (ir && i < ir->n) ? lang_ir_debug_line(ir, i) : sp->line;
            put_u8(b, 0);
            put_uleb(b, (uint64_t)(is64 ? 9 : 5));
            put_u8(b, DW_LNE_SET_ADDRESS);
            put_patch_addr(b, rs, flavor, sp->addr, is64, sym);
            put_u8(b, DW_LNS_ADVANCE_LINE);
            put_sleb(b, src_line - line);
            line = src_line;
            put_u8(b, DW_LNS_COPY);
        }
    }
    /* NASM 在 end_sequence 前先把地址推进到节尾，否则结束地址会停在
     * 最后一条语句的起点（对拍实测差 1 字节）。 */
    put_u8(b, 0);
    put_uleb(b, (uint64_t)(is64 ? 9 : 5));
    put_u8(b, DW_LNE_SET_ADDRESS);
    put_patch_addr(b, rs, flavor, text_size, is64, sym);
    put_u8(b, 0);
    put_uleb(b, 1);
    put_u8(b, DW_LNE_END_SEQUENCE);

    uint32_t total = (uint32_t)(b->len - unit_start - 4);
    memcpy(b->data + unit_start, &total, 4);
}

static void emit_aranges(SBuf *b, DwarfRelocs *rs, uint32_t sym, uint64_t text_size, bool is64) {
    size_t unit_start = b->len;
    put_u32(b, 0);
    put_u16(b, 3);
    put_u32(b, 0); /* debug_info offset */
    put_u8(b, is64 ? 8 : 4);
    put_u8(b, 0); /* segment selector size */
    /* ADR-0102 D1：首项必须落在「单个项大小」的整数倍上（32 位也是
     * 8 字节一项）。ELF32 头只有 12 字节，同样要补到 16；否则 LLVM 报
     * `length that is not a multiple of the tuple size`，NASM 同位置补 4 个 0。 */
    while ((b->len & 7u) != 0) {
        put_u8(b, 0);
    }
    put_patch_addr(b, rs, DF_ELF, 0, is64, sym);
    /* ADR-0102 D1：NASM 只给 low_pc 挂重定位，high_pc 直接写常量。
     * 未链接对象里若两项都是 0，LLVM 会把表首项当提前终止项。 */
    put_addr(b, text_size, is64);
    put_addr(b, 0, is64);
    put_addr(b, 0, is64);
    uint32_t total = (uint32_t)(b->len - unit_start - 4);
    memcpy(b->data + unit_start, &total, 4);
}

/* 建节、写字节、挂重定位。ELF 顺序固定 abbrev/info/line/aranges。 */
static bool commit_section(LangObj *obj, const char *name, const SBuf *data,
                           const DwarfRelocs *rs) {
    int idx = lang_obj_add_section(obj, name);
    if (idx < 0) {
        return false;
    }
    LangObjSection *s = &obj->secs[idx];
    s->type = LANG_SEC_PROGBITS;
    s->flags = 0;
    s->align = 1;
    s->size = data->len;
    sbuf_putn(&s->bytes, data->data ? data->data : "", data->len);
    for (size_t i = 0; i < rs->n; i++) {
        lang_obj_add_reloc(obj, idx, rs->v[i].offset, rs->v[i].type, rs->v[i].addend, rs->v[i].sym);
    }
    return true;
}

bool dwarf_emit_elf(LangObj *obj, const LangAsmSpans *spans, const LangIr *ir, const char *name,
                    bool is64) {
    static const DwarfRelocs empty = {0};
    if (!obj || !name) {
        return false;
    }
    int sec = text_section(obj);
    if (sec < 0) {
        return false;
    }
    uint32_t sym = section_symbol(obj, sec);
    uint64_t text_size = obj->secs[sec].size;
    const char *file = dwarf_source_file(ir, spans, sec, name);

    SBuf abbrev, info, line, aranges;
    DwarfRelocs ri, rl, ra;
    sbuf_init(&abbrev);
    sbuf_init(&info);
    sbuf_init(&line);
    sbuf_init(&aranges);
    memset(&ri, 0, sizeof ri);
    memset(&rl, 0, sizeof rl);
    memset(&ra, 0, sizeof ra);

    emit_abbrev(&abbrev, DF_ELF);
    emit_info(&info, NULL, &ri, obj, sec, file, sym, text_size, is64, DF_ELF);
    emit_line(&line, &rl, spans, ir, file, sym, sec, text_size, is64, DF_ELF);
    emit_aranges(&aranges, &ra, sym, text_size, is64);

    bool ok = commit_section(obj, ".debug_abbrev", &abbrev, &empty) &&
              commit_section(obj, ".debug_info", &info, &ri) &&
              commit_section(obj, ".debug_line", &line, &rl) &&
              commit_section(obj, ".debug_aranges", &aranges, &ra);

    sbuf_free(&abbrev);
    sbuf_free(&info);
    sbuf_free(&line);
    sbuf_free(&aranges);
    free(ri.v);
    free(rl.v);
    free(ra.v);
    return ok;
}

bool dwarf_emit_macho(LangObj *obj, const LangAsmSpans *spans, const LangIr *ir, const char *name,
                      bool is64) {
    static const DwarfRelocs empty = {0};
    if (!obj || !name) {
        return false;
    }
    int sec = text_section(obj);
    if (sec < 0) {
        return false;
    }
    uint32_t sym = section_symbol(obj, sec);
    uint64_t text_size = obj->secs[sec].size;
    const char *file = dwarf_source_file(ir, spans, sec, name);

    SBuf abbrev, info, line, str;
    DwarfRelocs ri, rl;
    sbuf_init(&abbrev);
    sbuf_init(&info);
    sbuf_init(&line);
    sbuf_init(&str);
    memset(&ri, 0, sizeof ri);
    memset(&rl, 0, sizeof rl);

    emit_abbrev(&abbrev, DF_MACHO);
    emit_info(&info, &str, &ri, obj, sec, file, sym, text_size, is64, DF_MACHO);
    emit_line(&line, &rl, spans, ir, file, sym, sec, text_size, is64, DF_MACHO);

    /* 4 节均不挂重定位：地址字段在 emit 阶段已写死为节内偏移。 */
    bool ok = commit_section(obj, ".debug_abbrev", &abbrev, &empty) &&
              commit_section(obj, ".debug_info", &info, &empty) &&
              commit_section(obj, ".debug_line", &line, &empty) &&
              commit_section(obj, ".debug_str", &str, &empty);
    (void)ri;
    (void)rl;

    sbuf_free(&abbrev);
    sbuf_free(&info);
    sbuf_free(&line);
    sbuf_free(&str);
    free(ri.v);
    free(rl.v);
    return ok;
}
