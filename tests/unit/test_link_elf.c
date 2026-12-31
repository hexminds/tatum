/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* tatum-link ELF64 ET_REL 读取、合并、布局与重定位单元测试（TC-309）。 */

#include "test.h"

#include "alloc.h"
#include "diag.h"
#include "link_internal.h"

#include <stdlib.h>
#include <string.h>

static void put16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)(v >> 8);
}
static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF);
    p[3] = (uint8_t)((v >> 24) & 0xFF);
}
static void put64(uint8_t *p, uint64_t v) {
    put32(p, (uint32_t)v);
    put32(p + 4, (uint32_t)(v >> 32));
}
static size_t align8(size_t v) { return (v + 7) & ~(size_t)7; }

typedef struct {
    const char *name;
    uint16_t    shndx; /* 0 未定义、1 .text、0xFFF1 绝对 */
    uint64_t    value;
    uint8_t     bind; /* 0 local、1 global、2 weak */
    uint8_t     type; /* 1 object、2 func、0 notype */
} ESym;

typedef struct {
    uint32_t off;
    uint32_t sym; /* 符号表下标（1 起） */
    uint32_t type;
    int64_t  addend;
} ERel;

/* 生成一个只含 .text 的 x86-64 ET_REL。 */
static size_t build_erel(uint8_t *buf, const uint8_t *code, size_t code_len,
                         const ESym *syms, size_t nsyms, const ERel *rels,
                         size_t nrels) {
    memset(buf, 0, 4096);
    bool has_rela = nrels > 0;
    size_t rela_idx = has_rela ? 4 : 0;
    size_t shstr_idx = has_rela ? 5 : 4;
    size_t nsh = shstr_idx + 1;

    size_t code_off = 64;
    size_t off = code_off + code_len;
    size_t rela_off = 0;
    if (has_rela) {
        rela_off = align8(off);
        off = rela_off + nrels * 24;
    }
    size_t sym_off = align8(off);
    size_t nsym_all = nsyms + 1;
    off = sym_off + nsym_all * 24;
    size_t str_off = off;

    uint32_t *name_off = (uint32_t *)tatum_xmalloc(nsym_all * sizeof *name_off);
    uint32_t  cur = 1;
    name_off[0] = 0;
    for (size_t i = 0; i < nsyms; i++) {
        name_off[i + 1] = cur;
        cur += (uint32_t)strlen(syms[i].name) + 1;
    }
    size_t str_len = cur;
    off += str_len;
    size_t shstr_off = off;

    uint32_t text_name = 1;
    uint32_t symtab_name = text_name + 6;
    uint32_t strtab_name = symtab_name + 8;
    uint32_t rela_name = strtab_name + 8;
    uint32_t shstr_name = rela_name + (has_rela ? 11 : 0);
    size_t shstr_len = shstr_name + 10;
    off += shstr_len;
    size_t shoff = align8(off);

    /* ELF header */
    buf[0] = 0x7F;
    buf[1] = 'E';
    buf[2] = 'L';
    buf[3] = 'F';
    buf[4] = 2;
    buf[5] = 1;
    buf[6] = 1;
    put16(buf + 16, 1);  /* ET_REL */
    put16(buf + 18, 62); /* EM_X86_64 */
    put32(buf + 20, 1);
    put64(buf + 40, shoff);
    put16(buf + 52, 64);
    put16(buf + 58, 64);
    put16(buf + 60, (uint16_t)nsh);
    put16(buf + 62, (uint16_t)shstr_idx);

    memcpy(buf + code_off, code, code_len);
    for (size_t i = 0; i < nrels; i++) {
        uint8_t *p = buf + rela_off + i * 24;
        put64(p, rels[i].off);
        put64(p + 8, ((uint64_t)rels[i].sym << 32) | rels[i].type);
        put64(p + 16, (uint64_t)rels[i].addend);
    }
    for (size_t i = 0; i < nsyms; i++) {
        uint8_t *p = buf + sym_off + (i + 1) * 24;
        put32(p, name_off[i + 1]);
        p[4] = (uint8_t)((syms[i].bind << 4) | syms[i].type);
        put16(p + 6, syms[i].shndx);
        put64(p + 8, syms[i].value);
    }
    for (size_t i = 0; i < nsyms; i++) {
        strcpy((char *)buf + str_off + name_off[i + 1], syms[i].name);
    }
    char *ss = (char *)buf + shstr_off;
    ss[0] = '\0';
    strcpy(ss + text_name, ".text");
    strcpy(ss + symtab_name, ".symtab");
    strcpy(ss + strtab_name, ".strtab");
    if (has_rela) {
        strcpy(ss + rela_name, ".rela.text");
    }
    strcpy(ss + shstr_name, ".shstrtab");

    uint8_t *sh = buf + shoff;
    /* [0] NULL */
    /* [1] .text */
    put32(sh + 64 + 0, text_name);
    put32(sh + 64 + 4, 1);
    put64(sh + 64 + 8, 0x6); /* ALLOC | EXECINSTR */
    put64(sh + 64 + 24, code_off);
    put64(sh + 64 + 32, code_len);
    put64(sh + 64 + 48, 16);
    /* [2] .symtab */
    uint32_t first_global = (uint32_t)nsym_all;
    for (size_t i = 0; i < nsyms; i++) {
        if (syms[i].bind != 0) {
            first_global = (uint32_t)(i + 1);
            break;
        }
    }
    put32(sh + 128 + 0, symtab_name);
    put32(sh + 128 + 4, 2);
    put64(sh + 128 + 24, sym_off);
    put64(sh + 128 + 32, (uint64_t)nsym_all * 24);
    put32(sh + 128 + 40, 3); /* sh_link = .strtab */
    put32(sh + 128 + 44, first_global);
    put64(sh + 128 + 48, 8);
    put64(sh + 128 + 56, 24);
    /* [3] .strtab */
    put32(sh + 192 + 0, strtab_name);
    put32(sh + 192 + 4, 3);
    put64(sh + 192 + 24, str_off);
    put64(sh + 192 + 32, str_len);
    put64(sh + 192 + 48, 1);
    /* [4] .rela.text */
    if (has_rela) {
        put32(sh + 256 + 0, rela_name);
        put32(sh + 256 + 4, 4);
        put64(sh + 256 + 24, rela_off);
        put64(sh + 256 + 32, (uint64_t)nrels * 24);
        put32(sh + 256 + 40, 2); /* sh_link = .symtab */
        put32(sh + 256 + 44, 1); /* sh_info = .text */
        put64(sh + 256 + 48, 8);
        put64(sh + 256 + 56, 24);
    }
    /* [shstr_idx] .shstrtab */
    size_t base = (has_rela ? 320 : 256);
    put32(sh + base + 0, shstr_name);
    put32(sh + base + 4, 3);
    put64(sh + base + 24, shstr_off);
    put64(sh + base + 32, shstr_len);
    put64(sh + base + 48, 1);
    (void)rela_idx;

    free(name_off);
    return shoff + nsh * 64;
}

/* 生成一个只含 .text 的 i386 ELF32 ET_REL（SHT_REL，隐式加数）。 */
static size_t build_erel32(uint8_t *buf, const uint8_t *code, size_t code_len,
                           const ESym *syms, size_t nsyms, const ERel *rels,
                           size_t nrels) {
    memset(buf, 0, 4096);
    bool has_rel = nrels > 0;
    size_t shstr_idx = has_rel ? 5 : 4;
    size_t nsh = shstr_idx + 1;

    size_t code_off = 52;
    size_t off = code_off + code_len;
    size_t rel_off = 0;
    if (has_rel) {
        rel_off = (off + 3) & ~(size_t)3;
        off = rel_off + nrels * 8;
    }
    size_t sym_off = (off + 3) & ~(size_t)3;
    size_t nsym_all = nsyms + 1;
    off = sym_off + nsym_all * 16;
    size_t str_off = off;

    uint32_t *name_off = (uint32_t *)tatum_xmalloc(nsym_all * sizeof *name_off);
    uint32_t  cur = 1;
    name_off[0] = 0;
    for (size_t i = 0; i < nsyms; i++) {
        name_off[i + 1] = cur;
        cur += (uint32_t)strlen(syms[i].name) + 1;
    }
    size_t str_len = cur;
    off += str_len;
    size_t shstr_off = off;

    uint32_t text_name = 1;
    uint32_t symtab_name = text_name + 6;
    uint32_t strtab_name = symtab_name + 8;
    uint32_t rel_name = strtab_name + 8;
    uint32_t shstr_name = rel_name + (has_rel ? 10 : 0);
    size_t shstr_len = shstr_name + 10;
    off += shstr_len;
    size_t shoff = (off + 3) & ~(size_t)3;

    buf[0] = 0x7F;
    buf[1] = 'E';
    buf[2] = 'L';
    buf[3] = 'F';
    buf[4] = 1;
    buf[5] = 1;
    buf[6] = 1;
    put16(buf + 16, 1);  /* ET_REL */
    put16(buf + 18, 3);  /* EM_386 */
    put32(buf + 20, 1);
    put32(buf + 32, (uint32_t)shoff);
    put16(buf + 40, 52);
    put16(buf + 46, 40);
    put16(buf + 48, (uint16_t)nsh);
    put16(buf + 50, (uint16_t)shstr_idx);

    memcpy(buf + code_off, code, code_len);
    for (size_t i = 0; i < nrels; i++) {
        uint8_t *p = buf + rel_off + i * 8;
        put32(p, rels[i].off);
        put32(p + 4, (rels[i].sym << 8) | rels[i].type);
    }
    for (size_t i = 0; i < nsyms; i++) {
        uint8_t *p = buf + sym_off + (i + 1) * 16;
        put32(p, name_off[i + 1]);
        put32(p + 4, (uint32_t)syms[i].value);
        put32(p + 8, 0);
        p[12] = (uint8_t)((syms[i].bind << 4) | syms[i].type);
        p[13] = 0;
        put16(p + 14, syms[i].shndx);
    }
    for (size_t i = 0; i < nsyms; i++) {
        strcpy((char *)buf + str_off + name_off[i + 1], syms[i].name);
    }
    char *ss = (char *)buf + shstr_off;
    ss[0] = '\0';
    strcpy(ss + text_name, ".text");
    strcpy(ss + symtab_name, ".symtab");
    strcpy(ss + strtab_name, ".strtab");
    if (has_rel) {
        strcpy(ss + rel_name, ".rel.text");
    }
    strcpy(ss + shstr_name, ".shstrtab");

    uint8_t *sh = buf + shoff;
    uint32_t first_global = (uint32_t)nsym_all;
    for (size_t i = 0; i < nsyms; i++) {
        if (syms[i].bind != 0) {
            first_global = (uint32_t)(i + 1);
            break;
        }
    }
    put32(sh + 40 + 0, text_name);
    put32(sh + 40 + 4, 1);
    put32(sh + 40 + 8, 0x6);
    put32(sh + 40 + 16, (uint32_t)code_off);
    put32(sh + 40 + 20, (uint32_t)code_len);
    put32(sh + 40 + 32, 16);
    put32(sh + 80 + 0, symtab_name);
    put32(sh + 80 + 4, 2);
    put32(sh + 80 + 16, (uint32_t)sym_off);
    put32(sh + 80 + 20, (uint32_t)nsym_all * 16);
    put32(sh + 80 + 24, 3);
    put32(sh + 80 + 28, first_global);
    put32(sh + 80 + 32, 4);
    put32(sh + 80 + 36, 16);
    put32(sh + 120 + 0, strtab_name);
    put32(sh + 120 + 4, 3);
    put32(sh + 120 + 16, (uint32_t)str_off);
    put32(sh + 120 + 20, (uint32_t)str_len);
    put32(sh + 120 + 32, 1);
    if (has_rel) {
        put32(sh + 160 + 0, rel_name);
        put32(sh + 160 + 4, 9); /* SHT_REL */
        put32(sh + 160 + 16, (uint32_t)rel_off);
        put32(sh + 160 + 20, (uint32_t)nrels * 8);
        put32(sh + 160 + 24, 2);
        put32(sh + 160 + 28, 1);
        put32(sh + 160 + 32, 4);
        put32(sh + 160 + 36, 8);
    }
    size_t base = (has_rel ? 200 : 160);
    put32(sh + base + 0, shstr_name);
    put32(sh + base + 4, 3);
    put32(sh + base + 16, (uint32_t)shstr_off);
    put32(sh + base + 20, (uint32_t)shstr_len);
    put32(sh + base + 32, 1);

    free(name_off);
    return shoff + nsh * 40;
}

/* 生成含 .text、.debug_info 与 .rela.debug_info 的 x86-64 ET_REL。
 * 符号表：[1] .text 节符号（STT_SECTION），随后是调用者提供的命名符号；
 * rels 为 .rela.debug_info 重定位，sym=1 指向 .text 节符号。 */
static size_t build_erel_dbg(uint8_t *buf, const uint8_t *code, size_t code_len,
                             const uint8_t *dbg, size_t dbg_len, const ESym *syms,
                             size_t nsyms, const ERel *rels, size_t nrels) {
    memset(buf, 0, 8192);
    const size_t nsh = 7; /* NULL + .text + .debug_info + .rela.debug_info + .symtab +
                             .strtab + .shstrtab */

    size_t code_off = 64;
    size_t debug_off = code_off + code_len;
    size_t rela_off = align8(debug_off + dbg_len);
    size_t nsym_all = nsyms + 2; /* NULL + .text 节符号 + 命名符号 */
    size_t sym_off = align8(rela_off + nrels * 24);
    size_t str_off = sym_off + nsym_all * 24;

    uint32_t *name_off = (uint32_t *)tatum_xmalloc(nsym_all * sizeof *name_off);
    uint32_t  cur = 1;
    name_off[0] = 0;
    name_off[1] = 0; /* .text 节符号：空名 */
    for (size_t i = 0; i < nsyms; i++) {
        name_off[i + 2] = cur;
        cur += (uint32_t)strlen(syms[i].name) + 1;
    }
    size_t str_len = cur;
    size_t shstr_off = str_off + str_len;

    uint32_t text_name = 1;
    uint32_t dbg_name = text_name + (uint32_t)strlen(".text") + 1;
    uint32_t rela_name = dbg_name + (uint32_t)strlen(".debug_info") + 1;
    uint32_t symtab_name = rela_name + (uint32_t)strlen(".rela.debug_info") + 1;
    uint32_t strtab_name = symtab_name + (uint32_t)strlen(".symtab") + 1;
    uint32_t shstr_name = strtab_name + (uint32_t)strlen(".strtab") + 1;
    size_t shstr_len = shstr_name + strlen(".shstrtab") + 1;
    size_t shoff = align8(shstr_off + shstr_len);

    buf[0] = 0x7F;
    buf[1] = 'E';
    buf[2] = 'L';
    buf[3] = 'F';
    buf[4] = 2;
    buf[5] = 1;
    buf[6] = 1;
    put16(buf + 16, 1);  /* ET_REL */
    put16(buf + 18, 62); /* EM_X86_64 */
    put32(buf + 20, 1);
    put64(buf + 40, shoff);
    put16(buf + 52, 64);
    put16(buf + 58, 64);
    put16(buf + 60, (uint16_t)nsh);
    put16(buf + 62, 6); /* shstrndx = .shstrtab */

    memcpy(buf + code_off, code, code_len);
    memcpy(buf + debug_off, dbg, dbg_len);
    for (size_t i = 0; i < nrels; i++) {
        uint8_t *p = buf + rela_off + i * 24;
        put64(p, rels[i].off);
        put64(p + 8, ((uint64_t)rels[i].sym << 32) | rels[i].type);
        put64(p + 16, (uint64_t)rels[i].addend);
    }
    /* [1] .text 节符号（STT_SECTION）。 */
    uint8_t *secsym = buf + sym_off + 24;
    put32(secsym, 0);
    secsym[4] = 3;       /* local, STT_SECTION */
    put16(secsym + 6, 1); /* shndx = .text */
    put64(secsym + 8, 0);
    put64(secsym + 16, 0);
    for (size_t i = 0; i < nsyms; i++) {
        uint8_t *p = buf + sym_off + (i + 2) * 24;
        put32(p, name_off[i + 2]);
        p[4] = (uint8_t)((syms[i].bind << 4) | syms[i].type);
        put16(p + 6, syms[i].shndx);
        put64(p + 8, syms[i].value);
    }
    for (size_t i = 0; i < nsyms; i++) {
        strcpy((char *)buf + str_off + name_off[i + 2], syms[i].name);
    }
    char *ss = (char *)buf + shstr_off;
    ss[0] = '\0';
    strcpy(ss + text_name, ".text");
    strcpy(ss + dbg_name, ".debug_info");
    strcpy(ss + rela_name, ".rela.debug_info");
    strcpy(ss + symtab_name, ".symtab");
    strcpy(ss + strtab_name, ".strtab");
    strcpy(ss + shstr_name, ".shstrtab");

    uint8_t *sh = buf + shoff;
    /* [1] .text */
    put32(sh + 64 + 0, text_name);
    put32(sh + 64 + 4, 1);
    put64(sh + 64 + 8, 0x6); /* ALLOC | EXECINSTR */
    put64(sh + 64 + 24, code_off);
    put64(sh + 64 + 32, code_len);
    put64(sh + 64 + 48, 16);
    /* [2] .debug_info */
    put32(sh + 128 + 0, dbg_name);
    put32(sh + 128 + 4, 1);
    put64(sh + 128 + 24, debug_off);
    put64(sh + 128 + 32, dbg_len);
    put64(sh + 128 + 48, 1);
    /* [3] .rela.debug_info */
    put32(sh + 192 + 0, rela_name);
    put32(sh + 192 + 4, 4); /* SHT_RELA */
    put64(sh + 192 + 24, rela_off);
    put64(sh + 192 + 32, (uint64_t)nrels * 24);
    put32(sh + 192 + 40, 4); /* sh_link = .symtab */
    put32(sh + 192 + 44, 2); /* sh_info = .debug_info */
    put64(sh + 192 + 48, 8);
    put64(sh + 192 + 56, 24);
    /* [4] .symtab */
    uint32_t first_global = (uint32_t)nsym_all;
    for (size_t i = 0; i < nsyms; i++) {
        if (syms[i].bind != 0) {
            first_global = (uint32_t)(i + 2);
            break;
        }
    }
    put32(sh + 256 + 0, symtab_name);
    put32(sh + 256 + 4, 2); /* SHT_SYMTAB */
    put64(sh + 256 + 24, sym_off);
    put64(sh + 256 + 32, (uint64_t)nsym_all * 24);
    put32(sh + 256 + 40, 5); /* sh_link = .strtab */
    put32(sh + 256 + 44, first_global);
    put64(sh + 256 + 48, 8);
    put64(sh + 256 + 56, 24);
    /* [5] .strtab */
    put32(sh + 320 + 0, strtab_name);
    put32(sh + 320 + 4, 3);
    put64(sh + 320 + 24, str_off);
    put64(sh + 320 + 32, str_len);
    put64(sh + 320 + 48, 1);
    /* [6] .shstrtab */
    put32(sh + 384 + 0, shstr_name);
    put32(sh + 384 + 4, 3);
    put64(sh + 384 + 24, shstr_off);
    put64(sh + 384 + 32, shstr_len);
    put64(sh + 384 + 48, 1);

    free(name_off);
    return shoff + nsh * 64;
}

typedef struct {
    int  errors;
    char last_code[8];
} Capture;

static void capture_sink(void *user, int level, const char *code,
                         const char *file, int line, int col,
                         const char *message) {
    Capture *c = (Capture *)user;
    (void)file;
    (void)line;
    (void)col;
    (void)message;
    if (level > 0) {
        c->errors++;
    }
    snprintf(c->last_code, sizeof c->last_code, "%s", code ? code : "");
}

/* 在已生成的输出 ELF 里按名字定位节头下标，找不到返回 -1。 */
static int out_find_sh(const uint8_t *e, const char *name) {
    uint64_t shoff = link_rd64(e + 40);
    uint16_t shentsize = link_rd16(e + 58);
    uint16_t shnum = link_rd16(e + 60);
    uint16_t shstrndx = link_rd16(e + 62);
    if (shstrndx >= shnum) {
        return -1;
    }
    const uint8_t *shstr =
        e + link_rd64(e + shoff + (size_t)shstrndx * shentsize + 24);
    for (uint16_t i = 0; i < shnum; i++) {
        const uint8_t *sh = e + shoff + (size_t)i * shentsize;
        const char *nm = (const char *)(shstr + link_rd32(sh + 0));
        if (strcmp(nm, name) == 0) {
            return (int)i;
        }
    }
    return -1;
}

static void test_merge_pc32(void) {
    uint8_t a[4096], b[4096];
    const uint8_t code_a[] = {0xE8, 0, 0, 0, 0, 0xC3};
    const uint8_t code_b[] = {0xC3};
    const ESym syms_a[] = {{"_start", 1, 0, 1, 2}, {"ext", 0, 0, 1, 2}};
    const ESym syms_b[] = {{"ext", 1, 0, 1, 2}};
    const ERel rels_a[] = {{1, 2, 2 /* R_X86_64_PC32 */, -4}};
    size_t len_a = build_erel(a, code_a, sizeof code_a, syms_a, 2, rels_a, 1);
    size_t len_b = build_erel(b, code_b, sizeof code_b, syms_b, 1, NULL, 0);

    LinkImage img;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    link_image_init(&img, 0x400000);
    CHECK(link_elf_load_mem("a.o", a, len_a, &img));
    CHECK(link_elf_load_mem("b.o", b, len_b, &img));
    CHECK_I64(cap.errors, 0);
    CHECK_I64(img.n_inputs, 2);
    int text = -1;
    for (size_t i = 0; i < img.n_secs; i++) {
        if (strcmp(img.secs[i].name, ".text") == 0) {
            text = (int)i;
        }
    }
    CHECK(text >= 0);
    CHECK_I64(img.secs[text].size, 17); /* 6 + 对齐到 16 + 1 */
    CHECK_I64(img.secs[text].n_relocs, 1);
    int ext = link_sym_find(&img, "ext");
    CHECK(ext >= 0);
    CHECK_I64(img.syms[ext].off, 16);

    CHECK(link_elf_layout(&img, "_start", NULL));
    CHECK_I64(img.entry_rva, img.secs[text].rva);
    CHECK(link_elf_relocs_apply(&img));
    CHECK_I64(img.secs[text].data[1], 0x0B); /* 16 - 4 - 1 */
    CHECK_I64(img.secs[text].data[2], 0);
    CHECK_I64(img.secs[text].data[3], 0);
    CHECK_I64(img.secs[text].data[4], 0);

    SBuf one, two;
    sbuf_init(&one);
    sbuf_init(&two);
    CHECK(link_elf_build(&img, &one));
    CHECK(link_elf_build(&img, &two));
    CHECK(one.len == two.len && memcmp(one.data, two.data, one.len) == 0);
    CHECK(one.len >= 64 && one.data[0] == 0x7F && one.data[1] == 'E');
    CHECK_I64(link_rd16((const uint8_t *)one.data + 16), 2);  /* ET_EXEC */
    CHECK_I64(link_rd16((const uint8_t *)one.data + 18), 62); /* x86-64 */
    CHECK_I64(link_rd64((const uint8_t *)one.data + 24),
              0x400000 + img.entry_rva);
    sbuf_free(&one);
    sbuf_free(&two);

    link_image_free(&img);
    diag_unbind(prev);
}

static void test_abs_relocs(void) {
    uint8_t obj[4096];
    uint8_t code[19];
    memset(code, 0, sizeof code);
    const ESym syms[] = {{"_start", 1, 0, 1, 2},
                         {"absval", 0xFFF1, 0x1234, 1, 1},
                         {"absbyte", 0xFFF1, 0x56, 1, 1}};
    const ERel rels[] = {
        {0, 1, 1, 0},   /* R_X86_64_64 */
        {8, 1, 10, 0},  /* R_X86_64_32 */
        {12, 1, 11, 0}, /* R_X86_64_32S */
        {16, 2, 12, 0}, /* R_X86_64_16：绝对符号 0x1234 */
        {18, 3, 14, 0}  /* R_X86_64_8：绝对符号 0x56 */
    };
    size_t len = build_erel(obj, code, sizeof code, syms, 3, rels, 5);

    LinkImage img;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);
    link_image_init(&img, 0x400000);
    CHECK(link_elf_load_mem("abs.o", obj, len, &img));
    CHECK(link_elf_layout(&img, "_start", NULL));
    CHECK(link_elf_relocs_apply(&img));
    int text = -1;
    for (size_t i = 0; i < img.n_secs; i++) {
        if (strcmp(img.secs[i].name, ".text") == 0) {
            text = (int)i;
        }
    }
    CHECK(text >= 0);
    uint64_t addr = 0x400000 + img.secs[text].rva;
    const uint8_t *p = img.secs[text].data;
    CHECK(link_rd64(p + 0) == addr);
    CHECK(link_rd32(p + 8) == (uint32_t)addr);
    CHECK(link_rd32(p + 12) == (uint32_t)addr);
    CHECK(link_rd16(p + 16) == 0x1234);
    CHECK_I64(p[18], 0x56);
    CHECK_I64(cap.errors, 0);
    link_image_free(&img);
    diag_unbind(prev);
}

static void test_local_names(void) {
    uint8_t a[4096], b[4096];
    const uint8_t code[] = {0xC3};
    const ESym syms[] = {{"L", 1, 0, 0, 0}};
    size_t len_a = build_erel(a, code, 1, syms, 1, NULL, 0);
    size_t len_b = build_erel(b, code, 1, syms, 1, NULL, 0);

    LinkImage img;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);
    link_image_init(&img, 0x400000);
    CHECK(link_elf_load_mem("a.o", a, len_a, &img));
    CHECK(link_elf_load_mem("b.o", b, len_b, &img));
    CHECK(link_sym_find(&img, "@0.1") >= 0);
    CHECK(link_sym_find(&img, "@1.1") >= 0);
    CHECK_I64(cap.errors, 0);
    link_image_free(&img);
    diag_unbind(prev);
}

static void test_errors(void) {
    uint8_t obj[4096];
    const uint8_t code[] = {0xC3};
    const ESym syms[] = {{"_start", 1, 0, 1, 2}};
    const ERel got[] = {{0, 1, 27 /* R_X86_64_GOT64: still unsupported */, 0}};
    size_t len = build_erel(obj, code, 1, syms, 1, got, 1);

    LinkImage img;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);
    link_image_init(&img, 0x400000);
    CHECK(!link_elf_load_mem("got.o", obj, len, &img));
    CHECK_STR(cap.last_code, "LK016");
    link_image_free(&img);

    /* 非 ET_REL。 */
    len = build_erel(obj, code, 1, syms, 1, NULL, 0);
    obj[16] = 2; /* ET_EXEC */
    link_image_init(&img, 0x400000);
    CHECK(!link_elf_load_mem("exec.o", obj, len, &img));
    CHECK_STR(cap.last_code, "LK012");
    link_image_free(&img);

    /* 不是 ELF。 */
    const uint8_t junk[] = {0x4D, 0x5A, 0, 0};
    link_image_init(&img, 0x400000);
    CHECK(!link_elf_load_mem("junk.o", junk, sizeof junk, &img));
    CHECK_STR(cap.last_code, "LK012");
    link_image_free(&img);
    diag_unbind(prev);
}

static int add_data_section(LinkImage *img) {
    int ds = link_section_find_or_add(img, ".data", 3 /* ALLOC|WRITE */, 8, false);
    static const uint8_t payload[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    if (ds < 0 || !link_section_append(img, ds, payload, sizeof payload, 8)) {
        return -1;
    }
    return ds;
}

/* 基址 + 镜像长度越过位宽时必须报 LK008，不能静默回绕（ADR-0240 D1）。 */
static void test_base_overflow(void) {
    uint8_t obj[4096];
    const uint8_t code[] = {0xC3};
    const ESym syms[] = {{"_start", 1, 0, 1, 2}};
    size_t len = build_erel(obj, code, 1, syms, 1, NULL, 0);

    LinkImage img;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    /* ELF64：image_base + rw_start 回绕为 0。 */
    link_image_init(&img, 0xFFFFFFFFFFFFF000ull);
    CHECK(link_elf_load_mem("a.o", obj, len, &img));
    CHECK(add_data_section(&img) >= 0);
    CHECK(!link_elf_layout(&img, "_start", NULL));
    CHECK_STR(cap.last_code, "LK008");
    link_image_free(&img);

    /* ELF64：可容纳时不报错（锁住边界）。 */
    cap.errors = 0;
    cap.last_code[0] = '\0';
    link_image_init(&img, 0xFFFFFFFFFFFF0000ull);
    CHECK(link_elf_load_mem("a.o", obj, len, &img));
    CHECK(add_data_section(&img) >= 0);
    CHECK(link_elf_layout(&img, "_start", NULL));
    CHECK_I64(cap.errors, 0);
    link_image_free(&img);

    /* ELF32：基址 0xFFFFF000 + rw_start 越过 32 位。 */
    size_t len32 = build_erel32(obj, code, 1, syms, 1, NULL, 0);
    link_image_init(&img, 0xFFFFF000ull);
    CHECK(link_elf_load_mem("a32.o", obj, len32, &img));
    CHECK(add_data_section(&img) >= 0);
    CHECK(!link_elf_layout(&img, "_start", NULL));
    CHECK_STR(cap.last_code, "LK008");
    link_image_free(&img);

    diag_unbind(prev);
}

/* VMA/LMA 分离：PT_LOAD 的 p_paddr = lma_base + 段偏移，p_vaddr 不变
 * （ADR-0240 D2）；LMA 越过位宽同样报 LK008。 */
static void test_lma_split(void) {
    uint8_t obj[4096];
    const uint8_t code[] = {0xC3};
    const ESym syms[] = {{"_start", 1, 0, 1, 2}};
    size_t len = build_erel(obj, code, 1, syms, 1, NULL, 0);

    LinkImage img;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    const uint64_t base = 0xFFFFFFFF80100000ull;
    const uint64_t lma = 0x100000ull;

    /* ELF64：默认 p_paddr == p_vaddr。 */
    link_image_init(&img, base);
    CHECK(link_elf_load_mem("k.o", obj, len, &img));
    CHECK(add_data_section(&img) >= 0);
    CHECK(link_elf_layout(&img, "_start", NULL));
    SBuf out;
    sbuf_init(&out);
    CHECK(link_elf_build(&img, &out));
    const uint8_t *e = (const uint8_t *)out.data;
    uint64_t phoff = link_rd64(e + 32);
    uint16_t phnum = link_rd16(e + 56);
    int loads = 0;
    for (uint16_t i = 0; i < phnum; i++) {
        const uint8_t *ph = e + phoff + (size_t)i * 56;
        if (link_rd32(ph) != 1) {
            continue;
        }
        loads++;
        uint64_t off = loads == 1 ? 0 : 0x1000;
        CHECK(link_rd64(ph + 16) == base + off);
        CHECK(link_rd64(ph + 24) == base + off);
    }
    CHECK_I64(loads, 2);
    sbuf_free(&out);
    link_image_free(&img);

    /* ELF64：显式 LMA。 */
    link_image_init(&img, base);
    CHECK(link_elf_load_mem("k.o", obj, len, &img));
    CHECK(add_data_section(&img) >= 0);
    img.lma_base = lma;
    img.has_lma = true;
    CHECK(link_elf_layout(&img, "_start", NULL));
    sbuf_init(&out);
    CHECK(link_elf_build(&img, &out));
    e = (const uint8_t *)out.data;
    CHECK_I64(e[4], 2);
    CHECK(link_rd64(e + 24) == base + img.entry_rva);
    phoff = link_rd64(e + 32);
    phnum = link_rd16(e + 56);
    loads = 0;
    for (uint16_t i = 0; i < phnum; i++) {
        const uint8_t *ph = e + phoff + (size_t)i * 56;
        uint32_t type = link_rd32(ph);
        if (type != 1) {
            /* 非 PT_LOAD 头保持 p_paddr = p_vaddr。 */
            CHECK(link_rd64(ph + 24) == link_rd64(ph + 16));
            continue;
        }
        loads++;
        uint64_t off = loads == 1 ? 0 : 0x1000;
        CHECK(link_rd64(ph + 16) == base + off);
        CHECK(link_rd64(ph + 24) == lma + off);
    }
    CHECK_I64(loads, 2);
    sbuf_free(&out);
    link_image_free(&img);

    /* ELF64：LMA 越过 64 位 → LK008。 */
    link_image_init(&img, base);
    CHECK(link_elf_load_mem("k.o", obj, len, &img));
    CHECK(add_data_section(&img) >= 0);
    img.lma_base = 0xFFFFFFFFFFFFF000ull;
    img.has_lma = true;
    CHECK(!link_elf_layout(&img, "_start", NULL));
    CHECK_STR(cap.last_code, "LK008");
    link_image_free(&img);

    /* ELF32：显式 LMA 与越过 32 位。 */
    size_t len32 = build_erel32(obj, code, 1, syms, 1, NULL, 0);
    link_image_init(&img, 0x80100000ull);
    CHECK(link_elf_load_mem("k32.o", obj, len32, &img));
    CHECK(add_data_section(&img) >= 0);
    img.lma_base = 0x200000ull;
    img.has_lma = true;
    CHECK(link_elf_layout(&img, "_start", NULL));
    sbuf_init(&out);
    CHECK(link_elf_build(&img, &out));
    e = (const uint8_t *)out.data;
    CHECK_I64(e[4], 1);
    uint32_t phoff32 = link_rd32(e + 28);
    uint16_t phnum32 = link_rd16(e + 44);
    loads = 0;
    for (uint16_t i = 0; i < phnum32; i++) {
        const uint8_t *ph = e + phoff32 + (size_t)i * 32;
        if (link_rd32(ph) != 1) {
            continue;
        }
        loads++;
        uint32_t off = loads == 1 ? 0 : 0x1000;
        CHECK_I64(link_rd32(ph + 8), (uint32_t)(0x80100000u + off));
        CHECK_I64(link_rd32(ph + 12), (uint32_t)(0x200000u + off));
    }
    CHECK_I64(loads, 2);
    sbuf_free(&out);
    link_image_free(&img);

    link_image_init(&img, 0x80100000ull);
    CHECK(link_elf_load_mem("k32.o", obj, len32, &img));
    CHECK(add_data_section(&img) >= 0);
    img.lma_base = 0xFFFFF000ull;
    img.has_lma = true;
    CHECK(!link_elf_layout(&img, "_start", NULL));
    CHECK_STR(cap.last_code, "LK008");
    link_image_free(&img);

    diag_unbind(prev);
}

static void test_elf32(void) {
    uint8_t obj[4096];
    const uint8_t code[] = {0xB8, 0, 0, 0, 0,   /* mov eax, absval */
                            0xE8, 0, 0, 0, 0,   /* call ext */
                            0xC3};
    const ESym syms[] = {{"_start", 1, 0, 1, 2},
                         {"absval", 0xFFF1, 0x1234, 1, 1},
                         {"ext", 1, 10, 1, 2}};
    const ERel rels[] = {{1, 2, 1 /* R_386_32 */, 0},
                         {6, 3, 2 /* R_386_PC32 */, 0}};
    size_t len = build_erel32(obj, code, sizeof code, syms, 3, rels, 2);

    LinkImage img;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);
    link_image_init(&img, 0x08048000);
    CHECK(link_elf_load_mem("a32.o", obj, len, &img));
    CHECK_I64(img.bits, 32);
    CHECK_I64(img.n_inputs, 1);
    int text = -1;
    for (size_t i = 0; i < img.n_secs; i++) {
        if (strcmp(img.secs[i].name, ".text") == 0) {
            text = (int)i;
        }
    }
    CHECK(text >= 0);
    if (text >= 0) {
        CHECK_I64(img.secs[text].n_relocs, 2);
        CHECK_I64(img.secs[text].relocs[0].kind, LINK_R_ADDR32);
        CHECK_I64(img.secs[text].relocs[1].kind, LINK_R_PC32);
    }

    CHECK(link_elf_layout(&img, "_start", NULL));
    CHECK(link_elf_relocs_apply(&img));
    const uint8_t *p = img.secs[text].data;
    CHECK_I64(link_rd32(p + 1), 0x1234);
    CHECK_I64(link_rd32(p + 6), 4); /* ext(10) - P(6) */

    SBuf out;
    sbuf_init(&out);
    CHECK(link_elf_build(&img, &out));
    const uint8_t *e = (const uint8_t *)out.data;
    CHECK(e[4] == 1); /* ELFCLASS32 */
    CHECK_I64(link_rd16(e + 16), 2);
    CHECK_I64(link_rd16(e + 18), 3);
    CHECK_I64(link_rd32(e + 24), 0x08048000 + img.entry_rva);
    CHECK_I64(link_rd16(e + 40), 52);
    CHECK_I64(link_rd16(e + 42), 32);
    CHECK_I64(link_rd16(e + 46), 40);

    /* 32/64 位混链：LK023。 */
    uint8_t obj64[4096];
    const ESym syms64[] = {{"_start", 1, 0, 1, 2}};
    size_t len64 = build_erel(obj64, code, 1, syms64, 1, NULL, 0);
    LinkImage mix;
    link_image_init(&mix, 0x400000);
    CHECK(link_elf_load_mem("a32.o", obj, len, &mix));
    CHECK(!link_elf_load_mem("a64.o", obj64, len64, &mix));
    CHECK_STR(cap.last_code, "LK023");
    link_image_free(&mix);

    sbuf_free(&out);
    link_image_free(&img);
    diag_unbind(prev);
}

/* TC-391 / ADR-0245: boundary symbols referenced from .text. With no other
 * sections the zero-length rule puts every range at the end of .text. */
static void test_boundary_symbols(void) {
    uint8_t obj[4096];
    uint8_t code[32];
    memset(code, 0, sizeof code);
    const ESym syms[] = {{"_start", 1, 0, 1, 2},
                         {"__text_start", 0, 0, 1, 1},
                         {"__text_end", 0, 0, 1, 1},
                         {"__bss_start", 0, 0, 1, 1},
                         {"__bss_end", 0, 0, 1, 1},
                         {"_end", 0, 0, 1, 1}};
    const ERel rels[] = {{0, 2, 1, 0}, {8, 3, 1, 0}, {16, 4, 1, 0}, {24, 5, 1, 0}};
    size_t len = build_erel(obj, code, sizeof code, syms, 6, rels, 4);

    LinkImage img;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);
    link_image_init(&img, 0x400000);
    CHECK(link_elf_load_mem("b.o", obj, len, &img));
    CHECK(link_elf_layout(&img, "_start", NULL));
    CHECK(link_elf_relocs_apply(&img));
    int text = -1;
    for (size_t i = 0; i < img.n_secs; i++) {
        if (strcmp(img.secs[i].name, ".text") == 0) {
            text = (int)i;
        }
    }
    CHECK(text >= 0);
    uint64_t ts = 0x400000ull + img.secs[text].rva;
    uint64_t te = ts + img.secs[text].size;
    const uint8_t *p = img.secs[text].data;
    CHECK(link_rd64(p + 0) == ts);
    CHECK(link_rd64(p + 8) == te);
    CHECK(link_rd64(p + 16) == te); /* empty .bss */
    CHECK(link_rd64(p + 24) == te); /* _end */
    CHECK_I64(cap.errors, 0);
    link_image_free(&img);
    diag_unbind(prev);
}

/* A user definition wins over the synthesized candidate, silently (no LK004). */
static void test_boundary_override(void) {
    uint8_t obj[4096];
    uint8_t code[16];
    memset(code, 0, sizeof code);
    const ESym syms[] = {{"_start", 1, 0, 1, 2}, {"__bss_start", 0xFFF1, 0x1234, 1, 1}};
    const ERel rels[] = {{8, 2, 1, 0}};
    size_t len = build_erel(obj, code, sizeof code, syms, 2, rels, 1);

    LinkImage img;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);
    link_image_init(&img, 0x400000);
    CHECK(link_elf_load_mem("o.o", obj, len, &img));
    CHECK(link_elf_layout(&img, "_start", NULL));
    CHECK(link_elf_relocs_apply(&img));
    int text = link_sym_find(&img, "_start");
    CHECK(text >= 0);
    const uint8_t *p = img.secs[img.syms[text].sec].data;
    CHECK(link_rd64(p + 8) == 0x1234);
    CHECK_I64(cap.errors, 0);
    link_image_free(&img);
    diag_unbind(prev);
}

static void test_boundary_elf32(void) {
    uint8_t obj[4096];
    uint8_t code[12] = {0xB8, 0, 0, 0, 0, 0xB8, 0, 0, 0, 0, 0xC3, 0};
    const ESym syms[] = {{"_start", 1, 0, 1, 2},
                         {"__bss_start", 0, 0, 1, 1},
                         {"__bss_end", 0, 0, 1, 1}};
    const ERel rels[] = {{1, 2, 1, 0}, {6, 3, 1, 0}};
    size_t len = build_erel32(obj, code, sizeof code, syms, 3, rels, 2);

    LinkImage img;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);
    link_image_init(&img, 0x08048000);
    CHECK(link_elf_load_mem("b32.o", obj, len, &img));
    CHECK(link_elf_layout(&img, "_start", NULL));
    CHECK(link_elf_relocs_apply(&img));
    int text = -1;
    for (size_t i = 0; i < img.n_secs; i++) {
        if (strcmp(img.secs[i].name, ".text") == 0) {
            text = (int)i;
        }
    }
    CHECK(text >= 0);
    uint32_t te = 0x08048000u + img.secs[text].rva + (uint32_t)img.secs[text].size;
    const uint8_t *p = img.secs[text].data;
    CHECK(link_rd32(p + 1) == te);
    CHECK(link_rd32(p + 6) == te);
    CHECK_I64(cap.errors, 0);
    link_image_free(&img);
    diag_unbind(prev);
}

/* TC-393 / ADR-0247：-g 输出 .symtab/.strtab，保留并重定位 .debug_* 非可分配节。 */
static void test_elf64_emit_debug(void) {
    uint8_t obj[8192];
    uint8_t code[16];
    memset(code, 0, sizeof code); /* _start@0, foo@8 */
    const uint8_t dbg[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    const ESym syms[] = {{"_start", 1, 0, 1, 2}, {"foo", 1, 8, 0, 2}};
    const ERel rels[] = {{0, 1, 1 /* R_X86_64_64 */, 8}};
    size_t len = build_erel_dbg(obj, code, sizeof code, dbg, sizeof dbg, syms, 2, rels, 1);

    LinkImage img;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);
    link_image_init(&img, 0x400000);
    img.emit_debug = true;
    CHECK(link_elf_load_mem("d.o", obj, len, &img));
    CHECK_I64(cap.errors, 0);

    int dbg_sec = -1, text = -1;
    for (size_t i = 0; i < img.n_secs; i++) {
        if (strcmp(img.secs[i].name, ".debug_info") == 0) {
            dbg_sec = (int)i;
        }
        if (strcmp(img.secs[i].name, ".text") == 0) {
            text = (int)i;
        }
    }
    CHECK(dbg_sec >= 0);
    CHECK(text >= 0);
    CHECK(img.secs[dbg_sec].debug);
    CHECK_I64(img.secs[dbg_sec].flags, 0);
    CHECK_I64(img.secs[dbg_sec].size, 8);
    CHECK_I64(img.n_dbg_syms, 2);

    CHECK(link_elf_layout(&img, "_start", NULL));
    CHECK(link_elf_relocs_apply(&img));
    uint64_t foo_vma = 0x400000ull + img.secs[text].rva + 8;
    CHECK(link_rd64(img.secs[dbg_sec].data + 0) == foo_vma);

    SBuf out;
    sbuf_init(&out);
    CHECK(link_elf_build(&img, &out));
    const uint8_t *e = (const uint8_t *)out.data;
    CHECK(e[0] == 0x7F && e[1] == 'E');
    int sh_dbg = out_find_sh(e, ".debug_info");
    int sh_sym = out_find_sh(e, ".symtab");
    int sh_str = out_find_sh(e, ".strtab");
    int sh_text = out_find_sh(e, ".text");
    CHECK(sh_dbg >= 0);
    CHECK(sh_sym >= 0);
    CHECK(sh_str >= 0);
    CHECK(sh_text >= 0);

    uint64_t shoff = link_rd64(e + 40);
    uint16_t shentsize = link_rd16(e + 58);

    /* .debug_info 非可分配：PROGBITS、flags=0、sh_addr=0。 */
    const uint8_t *dsh = e + shoff + (size_t)sh_dbg * shentsize;
    CHECK_I64(link_rd32(dsh + 4), 1);  /* SHT_PROGBITS */
    CHECK_I64(link_rd64(dsh + 8), 0);  /* flags */
    CHECK_I64(link_rd64(dsh + 16), 0); /* sh_addr */

    /* .symtab：SHT_SYMTAB、sh_link 指向 .strtab、sh_entsize=24。 */
    const uint8_t *ssh = e + shoff + (size_t)sh_sym * shentsize;
    CHECK_I64(link_rd32(ssh + 4), 2);        /* SHT_SYMTAB */
    CHECK_I64(link_rd32(ssh + 40), sh_str);  /* sh_link = .strtab */
    CHECK_I64(link_rd64(ssh + 56), 24);      /* sh_entsize */

    /* foo 与 _start 的最终 VMA、节下标与绑定。 */
    uint64_t sym_off = link_rd64(ssh + 24);
    uint64_t sym_size = link_rd64(ssh + 32);
    size_t nsym = (size_t)(sym_size / 24);
    const uint8_t *strtab =
        e + link_rd64(e + shoff + (size_t)sh_str * shentsize + 24);
    bool found_foo = false, found_start = false;
    for (size_t i = 0; i < nsym; i++) {
        const uint8_t *se = e + sym_off + i * 24;
        const char *nm = (const char *)(strtab + link_rd32(se));
        uint64_t v = link_rd64(se + 8);
        uint16_t sndx = link_rd16(se + 6);
        if (strcmp(nm, "foo") == 0) {
            found_foo = true;
            CHECK(v == foo_vma);
            CHECK_I64(sndx, sh_text);
        } else if (strcmp(nm, "_start") == 0) {
            found_start = true;
            CHECK(v == 0x400000ull + img.secs[text].rva);
            CHECK_I64(sndx, sh_text);
        }
    }
    CHECK(found_foo);
    CHECK(found_start);

    sbuf_free(&out);
    link_image_free(&img);
    diag_unbind(prev);
}

/* 未开 -g 时 .debug_* 与 .symtab 均不参与链接，输出不含它们（原路径字节不变）。 */
static void test_elf64_emit_debug_off(void) {
    uint8_t obj[8192];
    uint8_t code[16];
    memset(code, 0, sizeof code);
    const uint8_t dbg[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    const ESym syms[] = {{"_start", 1, 0, 1, 2}, {"foo", 1, 8, 0, 2}};
    const ERel rels[] = {{0, 1, 1 /* R_X86_64_64 */, 8}};
    size_t len = build_erel_dbg(obj, code, sizeof code, dbg, sizeof dbg, syms, 2, rels, 1);

    LinkImage img;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);
    link_image_init(&img, 0x400000);
    CHECK(link_elf_load_mem("d.o", obj, len, &img));
    CHECK_I64(img.n_dbg_syms, 0);
    int dbg_sec = -1;
    for (size_t i = 0; i < img.n_secs; i++) {
        if (strcmp(img.secs[i].name, ".debug_info") == 0) {
            dbg_sec = (int)i;
        }
    }
    CHECK_I64(dbg_sec, -1);

    CHECK(link_elf_layout(&img, "_start", NULL));
    CHECK(link_elf_relocs_apply(&img));
    SBuf out;
    sbuf_init(&out);
    CHECK(link_elf_build(&img, &out));
    const uint8_t *e = (const uint8_t *)out.data;
    CHECK_I64(out_find_sh(e, ".symtab"), -1);
    CHECK_I64(out_find_sh(e, ".debug_info"), -1);
    CHECK_I64(out_find_sh(e, ".text"), 1);
    CHECK_I64(cap.errors, 0);
    sbuf_free(&out);
    link_image_free(&img);
    diag_unbind(prev);
}

/* ---- ELF64 静态归档按需拉取（ADR-0248 D5） ---- */

static void ar_hdr(uint8_t *p, const char *field, size_t size) {
    memset(p, ' ', 60);
    memcpy(p, field, strlen(field));
    char tmp[16];
    int n = snprintf(tmp, sizeof tmp, "%zu", size);
    memcpy(p + 48, tmp, (size_t)n);
    p[58] = '`';
    p[59] = '\n';
}

static void ar_be32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

/* 生成 GNU/SVR4 归档（短成员名）：单个 `/` 符号索引指向成员头。 */
static size_t build_gnu_ar(uint8_t *buf, const char *const *names, const uint8_t *const *datas,
                           const size_t *lens, size_t nmemb, const char *const *sym_names,
                           const size_t *sym_member, size_t nsyms) {
    memset(buf, 0, 8192);
    memcpy(buf, "!<arch>\n", 8);
    size_t index_len = 4 + 4 * nsyms;
    for (size_t i = 0; i < nsyms; i++) {
        index_len += strlen(sym_names[i]) + 1;
    }
    size_t moff[8];
    size_t pos = 8 + 60 + index_len + (index_len & 1);
    for (size_t i = 0; i < nmemb; i++) {
        moff[i] = pos;
        pos += 60 + lens[i] + (lens[i] & 1);
    }
    ar_hdr(buf + 8, "/", index_len);
    uint8_t *idx = buf + 8 + 60;
    ar_be32(idx, (uint32_t)nsyms);
    for (size_t i = 0; i < nsyms; i++) {
        ar_be32(idx + 4 + 4 * i, (uint32_t)moff[sym_member[i]]);
    }
    size_t namepos = 4 + 4 * nsyms;
    for (size_t i = 0; i < nsyms; i++) {
        memcpy(idx + namepos, sym_names[i], strlen(sym_names[i]) + 1);
        namepos += strlen(sym_names[i]) + 1;
    }
    if (index_len & 1) {
        buf[8 + 60 + index_len] = '\n';
    }
    for (size_t i = 0; i < nmemb; i++) {
        char field[32];
        snprintf(field, sizeof field, "%s/", names[i]);
        ar_hdr(buf + moff[i], field, lens[i]);
        memcpy(buf + moff[i] + 60, datas[i], lens[i]);
        if (lens[i] & 1) {
            buf[moff[i] + 60 + lens[i]] = '\n';
        }
    }
    return pos;
}

static void test_elf_archive_pull(void) {
    /* main 引用 fa；liba 定义 fa、引用 fb；libb 定义 fb。 */
    uint8_t main_o[4096], liba_o[4096], libb_o[4096];
    const uint8_t call_fa[] = {0xE8, 0, 0, 0, 0, 0xC3};
    const uint8_t call_fb[] = {0xE8, 0, 0, 0, 0, 0xC3};
    const uint8_t ret[] = {0xC3};
    const ESym main_syms[] = {{"_start", 1, 0, 1, 2}, {"fa", 0, 0, 1, 2}};
    const ERel main_rels[] = {{1, 2, 2, -4}};
    const ESym liba_syms[] = {{"fa", 1, 0, 1, 2}, {"fb", 0, 0, 1, 2}};
    const ERel liba_rels[] = {{1, 2, 2, -4}};
    const ESym libb_syms[] = {{"fb", 1, 0, 1, 2}};
    size_t len_main = build_erel(main_o, call_fa, sizeof call_fa, main_syms, 2, main_rels, 1);
    size_t len_a = build_erel(liba_o, call_fb, sizeof call_fb, liba_syms, 2, liba_rels, 1);
    size_t len_b = build_erel(libb_o, ret, sizeof ret, libb_syms, 1, NULL, 0);

    const char *const names[] = {"liba.o", "libb.o"};
    const uint8_t *const datas[] = {liba_o, libb_o};
    const size_t lens[] = {len_a, len_b};
    const char *const sym_names[] = {"fa", "fb"};
    const size_t sym_member[] = {0, 1};
    uint8_t ar[8192];
    size_t ar_len = build_gnu_ar(ar, names, datas, lens, 2, sym_names, sym_member, 2);

    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    LinkImage img;
    link_image_init(&img, 0x400000);
    CHECK(link_elf_load_mem("main.o", main_o, len_main, &img));
    LinkLib lib;
    CHECK(link_lib_load_mem("libx.a", ar, ar_len, &lib));
    CHECK(link_lib_resolve_elf(&img, &lib, 1));
    CHECK_I64(cap.errors, 0);
    CHECK(lib.members[0].loaded);
    CHECK(lib.members[1].loaded);
    int fa = link_sym_find(&img, "fa");
    int fb = link_sym_find(&img, "fb");
    CHECK(fa >= 0 && img.syms[fa].sec >= 0);
    CHECK(fb >= 0 && img.syms[fb].sec >= 0);
    CHECK(link_elf_layout(&img, "_start", NULL));
    CHECK(link_elf_fixup(&img));
    CHECK(link_elf_relocs_apply(&img));
    SBuf via;
    sbuf_init(&via);
    CHECK(link_elf_build(&img, &via));
    link_lib_free(&lib);
    link_image_free(&img);

    /* 直接链接三个对象：产物必须逐字节相同。 */
    LinkImage direct;
    link_image_init(&direct, 0x400000);
    CHECK(link_elf_load_mem("main.o", main_o, len_main, &direct));
    CHECK(link_elf_load_mem("liba.o", liba_o, len_a, &direct));
    CHECK(link_elf_load_mem("libb.o", libb_o, len_b, &direct));
    CHECK(link_elf_layout(&direct, "_start", NULL));
    CHECK(link_elf_fixup(&direct));
    CHECK(link_elf_relocs_apply(&direct));
    SBuf ref;
    sbuf_init(&ref);
    CHECK(link_elf_build(&direct, &ref));
    CHECK_I64(via.len, ref.len);
    CHECK(via.len > 0 && memcmp(via.data, ref.data, via.len) == 0);
    sbuf_free(&via);
    sbuf_free(&ref);
    link_image_free(&direct);
    diag_unbind(prev);
}

static void test_elf_archive_unused_and_bad_member(void) {
    uint8_t main_o[4096], lib_o[4096];
    const uint8_t ret[] = {0xC3};
    const ESym main_syms[] = {{"_start", 1, 0, 1, 2}, {"used_unused", 0, 0, 1, 2}};
    const ESym lib_syms[] = {{"unused", 1, 0, 1, 2}};
    size_t len_main = build_erel(main_o, ret, sizeof ret, main_syms, 2, NULL, 0);
    size_t len_lib = build_erel(lib_o, ret, sizeof ret, lib_syms, 1, NULL, 0);
    const char *const names[] = {"lib.o"};
    const uint8_t *const datas[] = {lib_o};
    const size_t lens[] = {len_lib};
    const char *const sym_names[] = {"unused"};
    const size_t sym_member[] = {0};
    (void)datas;
    (void)lens;

    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    /* 未被引用的成员不拉取；即使成员体不是 ELF 也不报错。 */
    static const uint8_t junk[] = {0xAB, 0xAB, 0xAB, 0xAB};
    const uint8_t *const jdatas[] = {junk};
    const size_t jlens[] = {sizeof junk};
    uint8_t bad[8192];
    size_t bad_len = build_gnu_ar(bad, names, jdatas, jlens, 1, sym_names, sym_member, 1);

    LinkImage img;
    link_image_init(&img, 0x400000);
    CHECK(link_elf_load_mem("main.o", main_o, len_main, &img));
    LinkLib lib;
    CHECK(link_lib_load_mem("libx.a", bad, bad_len, &lib));
    CHECK(link_lib_resolve_elf(&img, &lib, 1));
    CHECK_I64(cap.errors, 0);
    CHECK(!lib.members[0].loaded);
    link_lib_free(&lib);
    link_image_free(&img);

    /* 被引用成员的体不是 ELF64 ET_REL → LK030。 */
    const uint8_t call_code[] = {0xE8, 0, 0, 0, 0};
    const ESym need_syms[] = {{"_start", 1, 0, 1, 2}, {"unused", 0, 0, 1, 2}};
    const ERel need_rels[] = {{0, 2, 2, -4}};
    len_main = build_erel(main_o, call_code, sizeof call_code, need_syms, 2, need_rels, 1);
    link_image_init(&img, 0x400000);
    CHECK(link_elf_load_mem("main.o", main_o, len_main, &img));
    CHECK(link_lib_load_mem("libx.a", bad, bad_len, &lib));
    CHECK(!link_lib_resolve_elf(&img, &lib, 1));
    CHECK_STR(cap.last_code, "LK030");
    link_lib_free(&lib);
    link_image_free(&img);
    diag_unbind(prev);
}

/* TC-446 / ADR-0270 Slice B: ELF32 .a static archive on-demand pull and class mismatch LK030. */
static void test_elf32_archive_pull(void) {
    uint8_t main_o[4096], liba_o[4096], libb_o[4096], bad64_o[4096], ar[16384];
    const uint8_t main_code[] = {0xE8, 0, 0, 0, 0, 0xC3};
    const uint8_t a_code[] = {0xE8, 0, 0, 0, 0, 0xC3};
    const uint8_t b_code[] = {0xC3};
    const ESym main_syms[] = {{"_start", 1, 0, 1, 2}, {"fa", 0, 0, 1, 2}};
    const ERel main_rels[] = {{1, 2, 2, -4}}; /* R_386_PC32 */
    const ESym a_syms[] = {{"fa", 1, 0, 1, 2}, {"fb", 0, 0, 1, 2}};
    const ERel a_rels[] = {{1, 2, 2, -4}};
    const ESym b_syms[] = {{"fb", 1, 0, 1, 2}};
    size_t len_main = build_erel32(main_o, main_code, sizeof main_code, main_syms, 2, main_rels, 1);
    size_t len_a = build_erel32(liba_o, a_code, sizeof a_code, a_syms, 2, a_rels, 1);
    size_t len_b = build_erel32(libb_o, b_code, sizeof b_code, b_syms, 1, NULL, 0);

    const char *const names[] = {"liba.o", "libb.o"};
    const uint8_t *const datas[] = {liba_o, libb_o};
    const size_t lens[] = {len_a, len_b};
    const char *const sym_names[] = {"fa", "fb"};
    const size_t sym_member[] = {0, 1};
    size_t ar_len = build_gnu_ar(ar, names, datas, lens, 2, sym_names, sym_member, 2);

    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    LinkImage img;
    link_image_init(&img, 0x08048000);
    CHECK(link_elf_load_mem("main32.o", main_o, len_main, &img));
    CHECK_I64(img.bits, 32);
    LinkLib lib;
    CHECK(link_lib_load_mem("libx32.a", ar, ar_len, &lib));
    CHECK(link_lib_resolve_elf(&img, &lib, 1));
    CHECK_I64(cap.errors, 0);
    CHECK(lib.members[0].loaded);
    CHECK(lib.members[1].loaded);
    CHECK(link_elf_layout(&img, "_start", NULL));
    CHECK(link_elf_fixup(&img));
    CHECK(link_elf_relocs_apply(&img));
    SBuf via;
    sbuf_init(&via);
    CHECK(link_elf_build(&img, &via));
    link_lib_free(&lib);
    link_image_free(&img);

    LinkImage direct;
    link_image_init(&direct, 0x08048000);
    CHECK(link_elf_load_mem("main32.o", main_o, len_main, &direct));
    CHECK(link_elf_load_mem("liba.o", liba_o, len_a, &direct));
    CHECK(link_elf_load_mem("libb.o", libb_o, len_b, &direct));
    CHECK(link_elf_layout(&direct, "_start", NULL));
    CHECK(link_elf_fixup(&direct));
    CHECK(link_elf_relocs_apply(&direct));
    SBuf ref;
    sbuf_init(&ref);
    CHECK(link_elf_build(&direct, &ref));
    CHECK_I64(via.len, ref.len);
    CHECK(via.len > 0 && memcmp(via.data, ref.data, via.len) == 0);
    sbuf_free(&via);
    sbuf_free(&ref);
    link_image_free(&direct);

    /* ELF64 member pulled into ELF32 link must fail with LK030. */
    size_t len_bad64 = build_erel(bad64_o, b_code, sizeof b_code, a_syms, 1, NULL, 0);
    const char *const bnames[] = {"bad64.o"};
    const uint8_t *const bdatas[] = {bad64_o};
    const size_t blens[] = {len_bad64};
    const char *const bsyms[] = {"fa"};
    const size_t bmem[] = {0};
    size_t bad_len = build_gnu_ar(ar, bnames, bdatas, blens, 1, bsyms, bmem, 1);
    link_image_init(&img, 0x08048000);
    CHECK(link_elf_load_mem("main32.o", main_o, len_main, &img));
    CHECK(link_lib_load_mem("bad64.a", ar, bad_len, &lib));
    CHECK(!link_lib_resolve_elf(&img, &lib, 1));
    CHECK_STR(cap.last_code, "LK030");
    link_lib_free(&lib);
    link_image_free(&img);
    diag_unbind(prev);
}

/* TC-448 / ADR-0270 Slice D: ELF64 GOT relocations synthesize .got slots. */
static void test_elf64_got_relocs(void) {
    uint8_t obj[4096];
    uint8_t code[24];
    memset(code, 0, sizeof code);
    /* offset 0: GOTPCREL(target, -4)
     * offset 4: GOTPCRELX(target, -4)
     * offset 8: GOTPC32(_GLOBAL_OFFSET_TABLE_, 0)
     * offset 12: GOTOFF64(target, 0) [8 bytes]
     * offset 20: target label (ret) */
    code[20] = 0xC3;
    const ESym syms[] = {{"_start", 1, 0, 1, 2}, {"target", 1, 20, 1, 2}};
    const ERel rels[] = {
        {0, 2, 9 /* GOTPCREL */, -4},
        {4, 2, 41 /* GOTPCRELX */, -4},
        {8, 2, 26 /* GOTPC32 */, 0},
        {12, 2, 25 /* GOTOFF64 */, 0},
    };
    size_t len = build_erel(obj, code, sizeof code, syms, 2, rels, 4);

    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    const uint64_t base = 0x400000;
    LinkImage img;
    link_image_init(&img, base);
    CHECK(link_elf_load_mem("got.o", obj, len, &img));
    CHECK(link_elf_layout(&img, "_start", NULL));
    CHECK(link_elf_fixup(&img));
    CHECK(link_elf_relocs_apply(&img));
    CHECK_I64(cap.errors, 0);

    int text = -1, got = -1;
    for (size_t i = 0; i < img.n_secs; i++) {
        if (strcmp(img.secs[i].name, ".text") == 0) {
            text = (int)i;
        } else if (strcmp(img.secs[i].name, ".got") == 0) {
            got = (int)i;
        }
    }
    CHECK(text >= 0 && got >= 0);
    if (text >= 0 && got >= 0) {
        uint64_t text_va = base + img.secs[text].rva;
        uint64_t target_va = text_va + 20;
        uint64_t got_va = base + img.secs[got].rva;
        /* Single deduplicated GOT slot holding target_va. */
        CHECK_I64(img.n_got_entries, 1);
        CHECK(link_rd64(img.secs[got].data) == target_va);
        /* Verify each relocated field. */
        int32_t d0 = (int32_t)link_rd32(img.secs[text].data + 0);
        int32_t d1 = (int32_t)link_rd32(img.secs[text].data + 4);
        int32_t d2 = (int32_t)link_rd32(img.secs[text].data + 8);
        int64_t d3 = (int64_t)link_rd64(img.secs[text].data + 12);
        CHECK(d0 == (int32_t)((int64_t)got_va - 4 - (int64_t)(text_va + 0)));
        CHECK(d1 == (int32_t)((int64_t)got_va - 4 - (int64_t)(text_va + 4)));
        CHECK(d2 == (int32_t)((int64_t)got_va - (int64_t)(text_va + 8)));
        CHECK(d3 == (int64_t)(target_va - got_va));
    }
    SBuf out;
    sbuf_init(&out);
    CHECK(link_elf_build(&img, &out));
    CHECK(out.len > 0);
    sbuf_free(&out);
    link_image_free(&img);
    diag_unbind(prev);
}

static void run_tests(void) {
    test_merge_pc32();
    test_abs_relocs();
    test_local_names();
    test_errors();
    test_base_overflow();
    test_lma_split();
    test_elf32();
    test_boundary_symbols();
    test_boundary_override();
    test_boundary_elf32();
    test_elf64_emit_debug();
    test_elf64_emit_debug_off();
    test_elf_archive_pull();
    test_elf_archive_unused_and_bad_member();
    test_elf32_archive_pull();
    test_elf64_got_relocs();
}

TEST_MAIN()
