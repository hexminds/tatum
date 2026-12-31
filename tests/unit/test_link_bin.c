/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* tatum-link 平二进制输出与节排序单元测试（TC-392 / ADR-0246）。 */

#include "test.h"

#include "alloc.h"
#include "diag.h"
#include "link_internal.h"
#include "strutil.h"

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

/* 查找节名对应的下标，未找到返回 -1。 */
static int sec_idx(const LinkImage *img, const char *name) {
    for (size_t i = 0; i < img->n_secs; i++) {
        if (strcmp(img->secs[i].name, name) == 0) {
            return (int)i;
        }
    }
    return -1;
}

/* 建节并追加字节；bss 节 data 传 NULL。 */
static int add_sec(LinkImage *img, const char *name, uint32_t flags, uint32_t align,
                   bool bss, const uint8_t *data, size_t len) {
    int s = link_section_find_or_add(img, name, flags, align, bss);
    if (s < 0 || !link_section_append(img, s, data, len, align)) {
        return -1;
    }
    return s;
}

/* 设置 --section-first 列表（由 link_image_free 释放）。 */
static void set_section_first(LinkImage *img, const char *const *names, size_t n) {
    img->n_section_first = n;
    img->section_first = (char **)tatum_xmalloc((n ? n : 1) * sizeof *img->section_first);
    for (size_t i = 0; i < n; i++) {
        img->section_first[i] = str_dup(names[i]);
    }
}

/* 固定折叠顺序 .text → .rodata → .data → .bss，与创建顺序无关。 */
static void test_bin_layout_order(void) {
    LinkImage img;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    link_image_init(&img, 0);
    img.bits = 64;
    const uint8_t d1[4] = {1, 2, 3, 4};
    const uint8_t d2[16] = {0};
    const uint8_t d3[8] = {0};
    /* 故意按颠倒顺序建节，证明布局按名字重排。 */
    CHECK(add_sec(&img, ".bss", 3, 16, true, NULL, 16) >= 0);
    CHECK(add_sec(&img, ".data", 3, 4, false, d1, sizeof d1) >= 0);
    CHECK(add_sec(&img, ".rodata", 2, 8, false, d3, sizeof d3) >= 0);
    CHECK(add_sec(&img, ".text", 6, 16, false, d2, sizeof d2) >= 0);

    CHECK(link_bin_layout(&img, NULL));
    CHECK_I64(cap.errors, 0);

    int t = sec_idx(&img, ".text");
    int r = sec_idx(&img, ".rodata");
    int a = sec_idx(&img, ".data");
    int b = sec_idx(&img, ".bss");
    CHECK(t >= 0 && r >= 0 && a >= 0 && b >= 0);
    CHECK_I64(img.secs[t].rva, 0);
    CHECK(img.secs[t].rva < img.secs[r].rva);
    CHECK(img.secs[r].rva < img.secs[a].rva);
    CHECK(img.secs[a].rva < img.secs[b].rva);
    /* 非 bss 节文件偏移与 RVA 重合；bss 只占内存。 */
    CHECK_I64(img.secs[t].file_off, img.secs[t].rva);
    CHECK_I64(img.secs[a].file_off, img.secs[a].rva);
    CHECK_I64(img.secs[b].file_off, 0);
    CHECK_I64(img.secs[b].raw_size, 0);
    CHECK_I64(img.size_of_image, img.secs[b].rva + img.secs[b].size);

    link_image_free(&img);
    diag_unbind(prev);
}

/* .bss 不写文件字节：输出只含 .text。 */
static void test_bin_omit_bss(void) {
    LinkImage img;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    link_image_init(&img, 0);
    img.bits = 64;
    const uint8_t code[5] = {0x90, 0x90, 0x90, 0x90, 0xC3};
    CHECK(add_sec(&img, ".text", 6, 16, false, code, sizeof code) >= 0);
    CHECK(add_sec(&img, ".bss", 3, 16, true, NULL, 16) >= 0);

    CHECK(link_bin_layout(&img, NULL));
    CHECK_I64(cap.errors, 0);
    int b = sec_idx(&img, ".bss");
    CHECK(b >= 0);
    CHECK_I64(img.secs[b].rva, 16); /* .text 5 字节对齐到 16 */

    SBuf out;
    sbuf_init(&out);
    CHECK(link_bin_build(&img, &out));
    CHECK_I64(out.len, 5);
    if (out.len == 5) {
        CHECK(memcmp(out.data, code, 5) == 0);
    }
    sbuf_free(&out);

    link_image_free(&img);
    diag_unbind(prev);
}

/* --section-first 把指定节置于 .text 之前。 */
static void test_bin_section_first(void) {
    LinkImage img;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    link_image_init(&img, 0);
    img.bits = 64;
    const uint8_t magic[4] = {0xD6, 0x50, 0x52, 0xE8}; /* LE 0xE85250D6 */
    const uint8_t code[4] = {0x90, 0x90, 0x90, 0xC3};
    const uint8_t data[4] = {0xAA, 0xBB, 0xCC, 0xDD};
    CHECK(add_sec(&img, ".text", 6, 4, false, code, sizeof code) >= 0);
    CHECK(add_sec(&img, ".data", 3, 4, false, data, sizeof data) >= 0);
    CHECK(add_sec(&img, ".multiboot", 2, 4, false, magic, sizeof magic) >= 0);
    const char *first[] = {".multiboot"};
    set_section_first(&img, first, 1);

    CHECK(link_bin_layout(&img, NULL));
    CHECK_I64(cap.errors, 0);

    int mb = sec_idx(&img, ".multiboot");
    int t = sec_idx(&img, ".text");
    int a = sec_idx(&img, ".data");
    CHECK(mb >= 0 && t >= 0 && a >= 0);
    CHECK_I64(img.secs[mb].rva, 0);
    CHECK(img.secs[mb].rva < img.secs[t].rva);
    CHECK(img.secs[t].rva < img.secs[a].rva);

    SBuf out;
    sbuf_init(&out);
    CHECK(link_bin_build(&img, &out));
    CHECK(out.len >= 4);
    if (out.len >= 4) {
        CHECK(memcmp(out.data, magic, 4) == 0); /* Multiboot2 魔数在偏移 0 */
    }
    sbuf_free(&out);

    link_image_free(&img);
    diag_unbind(prev);
}

/* --section-first 的名字未命中任何输入节 → LK009。 */
static void test_bin_section_first_missing(void) {
    LinkImage img;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    link_image_init(&img, 0);
    img.bits = 64;
    const uint8_t code[1] = {0xC3};
    CHECK(add_sec(&img, ".text", 6, 16, false, code, 1) >= 0);
    const char *first[] = {".nope"};
    set_section_first(&img, first, 1);

    CHECK(!link_bin_layout(&img, NULL));
    CHECK_STR(cap.last_code, "LK009");

    link_image_free(&img);
    diag_unbind(prev);
}

/* 边界符号在 binary 下按 image_base=0 解析，重定位写入绝对 RVA。 */
static void test_bin_boundary_symbols(void) {
    LinkImage img;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    link_image_init(&img, 0);
    img.bits = 64;
    const uint8_t text[16] = {0};
    const uint8_t data[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    int t = add_sec(&img, ".text", 6, 16, false, text, sizeof text);
    CHECK(t >= 0);
    CHECK(add_sec(&img, ".data", 3, 8, false, data, sizeof data) >= 0);
    CHECK(add_sec(&img, ".bss", 3, 16, true, NULL, 16) >= 0);
    CHECK(link_sym_add(&img, "_start", t, 0, 1, true) >= 0);
    CHECK(link_sym_add(&img, "__text_start", -1, 0, 1, false) >= 0);
    CHECK(link_sym_add(&img, "__bss_end", -1, 0, 1, false) >= 0);
    CHECK(link_reloc_add(&img, t, LINK_R_ADDR64, 0, 0, "__text_start", -1));
    CHECK(link_reloc_add(&img, t, LINK_R_ADDR64, 8, 0, "__bss_end", -1));

    CHECK(link_bin_layout(&img, "_start"));
    CHECK(link_elf_relocs_apply(&img));
    CHECK_I64(cap.errors, 0);

    /* 布局：.text@0(16) .data@16(8) .bss@32(16)。 */
    int si = link_sym_find(&img, "__text_start");
    CHECK(si >= 0);
    if (si >= 0) {
        CHECK_I64(img.syms[si].sec, -2);
        CHECK_I64(img.syms[si].off, 0);
    }
    si = link_sym_find(&img, "__bss_end");
    CHECK(si >= 0);
    if (si >= 0) {
        CHECK_I64(img.syms[si].sec, -2);
        CHECK_I64(img.syms[si].off, 48);
    }
    CHECK(link_rd64(img.secs[t].data + 0) == 0);
    CHECK(link_rd64(img.secs[t].data + 8) == 48);
    CHECK_I64(img.entry_rva, 0);

    link_image_free(&img);
    diag_unbind(prev);
}

/* ELF32 目标 → binary：读取、布局、写出字节与入口。 */
static size_t build_elf32(uint8_t *buf, const uint8_t *code, size_t code_len) {
    memset(buf, 0, 4096);
    size_t code_off = 52;
    size_t sym_off = (52 + code_len + 3) & ~(size_t)3;
    size_t str_off = sym_off + 32; /* 2 个符号 * 16 */
    size_t shstr_off = str_off + 8; /* "\0_start\0" */
    size_t shoff = (shstr_off + 33 + 3) & ~(size_t)3;

    buf[0] = 0x7F;
    buf[1] = 'E';
    buf[2] = 'L';
    buf[3] = 'F';
    buf[4] = 1; /* 32 位 */
    buf[5] = 1; /* 小端 */
    buf[6] = 1;
    put16(buf + 16, 1); /* ET_REL */
    put16(buf + 18, 3); /* EM_386 */
    put32(buf + 20, 1);
    put32(buf + 32, (uint32_t)shoff);
    put16(buf + 40, 52);
    put16(buf + 46, 40);
    put16(buf + 48, 5); /* nsh */
    put16(buf + 50, 4); /* shstrndx */

    memcpy(buf + code_off, code, code_len);

    /* 符号 _start（下标 1）。 */
    put32(buf + sym_off + 16 + 0, 1);          /* st_name */
    buf[sym_off + 16 + 12] = (uint8_t)((1 << 4) | 2); /* global func */
    put16(buf + sym_off + 16 + 14, 1);         /* st_shndx = .text */

    /* 字符串表 "\0_start\0"。 */
    memcpy(buf + str_off + 1, "_start", 7);

    /* 节名表。 */
    char *ss = (char *)buf + shstr_off;
    ss[0] = '\0';
    strcpy(ss + 1, ".text");
    strcpy(ss + 7, ".symtab");
    strcpy(ss + 15, ".strtab");
    strcpy(ss + 23, ".shstrtab");

    uint8_t *sh = buf + shoff;
    /* [1] .text */
    put32(sh + 40 + 0, 1);
    put32(sh + 40 + 4, 1); /* PROGBITS */
    put32(sh + 40 + 8, 0x6);
    put32(sh + 40 + 16, (uint32_t)code_off);
    put32(sh + 40 + 20, (uint32_t)code_len);
    put32(sh + 40 + 32, 16);
    /* [2] .symtab */
    put32(sh + 80 + 0, 7);
    put32(sh + 80 + 4, 2);
    put32(sh + 80 + 16, (uint32_t)sym_off);
    put32(sh + 80 + 20, 32);
    put32(sh + 80 + 24, 3); /* link = .strtab */
    put32(sh + 80 + 28, 1); /* info = first global */
    put32(sh + 80 + 32, 4);
    put32(sh + 80 + 36, 16);
    /* [3] .strtab */
    put32(sh + 120 + 0, 15);
    put32(sh + 120 + 4, 3);
    put32(sh + 120 + 16, (uint32_t)str_off);
    put32(sh + 120 + 20, 8);
    put32(sh + 120 + 32, 1);
    /* [4] .shstrtab */
    put32(sh + 160 + 0, 23);
    put32(sh + 160 + 4, 3);
    put32(sh + 160 + 16, (uint32_t)shstr_off);
    put32(sh + 160 + 20, 33);
    put32(sh + 160 + 32, 1);

    return shoff + 5 * 40;
}

static void test_bin_elf32(void) {
    uint8_t obj[4096];
    const uint8_t code[6] = {0xB8, 0x01, 0, 0, 0, 0xC3}; /* mov eax,1; ret */
    size_t len = build_elf32(obj, code, sizeof code);

    LinkImage img;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    link_image_init(&img, 0);
    CHECK(link_elf_load_mem("a32.o", obj, len, &img));
    CHECK_I64(img.bits, 32);
    CHECK_I64(cap.errors, 0);
    CHECK(link_bin_layout(&img, "_start"));
    CHECK(link_elf_relocs_apply(&img));
    CHECK_I64(img.entry_rva, 0);

    SBuf out;
    sbuf_init(&out);
    CHECK(link_bin_build(&img, &out));
    CHECK_I64(out.len, sizeof code);
    if (out.len == sizeof code) {
        CHECK(memcmp(out.data, code, sizeof code) == 0);
    }
    sbuf_free(&out);

    link_image_free(&img);
    diag_unbind(prev);
}

/* COFF64 目标 → binary：读取、导入解析、布局、写出。 */
static size_t build_coff64(uint8_t *buf) {
    memset(buf, 0, 0x200);
    link_wr16(buf + 0, 0x8664); /* AMD64 */
    link_wr16(buf + 2, 1);      /* nsec = 1 */
    link_wr32(buf + 8, 0x60);   /* PointerToSymbolTable */
    link_wr32(buf + 12, 1);     /* NumberOfSymbols */
    memcpy(buf + 20, ".text\0\0\0", 8);
    link_wr32(buf + 20 + 16, 1);          /* SizeOfRawData = 1 */
    link_wr32(buf + 20 + 20, 0x50);       /* PointerToRawData */
    link_wr32(buf + 20 + 36, 0x60000020); /* CODE | EXECUTE | READ */
    buf[0x50] = 0xC3;                     /* ret */
    memcpy(buf + 0x60, "main", 4);        /* 已定义符号 */
    link_wr16(buf + 0x60 + 12, 1);        /* SectionNumber = 1 */
    buf[0x60 + 16] = 2;                   /* IMAGE_SYM_CLASS_EXTERNAL */
    link_wr32(buf + 0x72, 4);             /* 空字符串表 */
    return 0x76;
}

static void test_bin_coff64(void) {
    uint8_t obj[0x200];
    size_t len = build_coff64(obj);

    LinkImage img;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    link_image_init(&img, 0);
    CHECK(link_coff_load_mem("c64.obj", obj, len, &img));
    CHECK(link_coff_flush(&img));
    CHECK_I64(img.bits, 64);
    CHECK_I64(cap.errors, 0);
    CHECK(link_imports_resolve(&img, NULL, 0));
    CHECK(link_bin_layout(&img, NULL));
    CHECK(link_relocs_apply(&img));
    CHECK_I64(cap.errors, 0);

    SBuf out;
    sbuf_init(&out);
    CHECK(link_bin_build(&img, &out));
    CHECK_I64(out.len, 1);
    if (out.len == 1) {
        CHECK_I64((unsigned char)out.data[0], 0xC3);
    }
    sbuf_free(&out);

    link_image_free(&img);
    diag_unbind(prev);
}

/* 模块级门控：入口符号缺失/未定义 → LK010。 */
static void test_bin_reject_gates(void) {
    LinkImage img;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    link_image_init(&img, 0);
    img.bits = 64;
    const uint8_t code[1] = {0xC3};
    CHECK(add_sec(&img, ".text", 6, 16, false, code, 1) >= 0);
    CHECK(link_sym_add(&img, "ext", -1, 0, 1, false) >= 0);

    /* 入口不存在。 */
    CHECK(!link_bin_layout(&img, "nosuch"));
    CHECK_STR(cap.last_code, "LK010");

    /* 入口未定义。 */
    CHECK(!link_bin_layout(&img, "ext"));
    CHECK_STR(cap.last_code, "LK010");

    link_image_free(&img);
    diag_unbind(prev);
}

/* reflect 元数据（ADR-0251）：.tatum.symtab/.tatum.strtab 排在 .rdata
 * 之后、.data 之前；name_off 按来源对象的 strtab 基址修正；四个边界符号
 * 解析到节起止。 */
static void test_bin_tatum_metadata(void) {
    LinkImage img;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    link_image_init(&img, 0);
    img.bits = 64;
    uint8_t rec0[24], rec1[24];
    memset(rec0, 0, sizeof rec0);
    memset(rec1, 0, sizeof rec1);
    put32(rec1 + 16, 0); /* beta 在第二个输入 strtab 内的偏移（首名） */
    const uint8_t text[3] = {0x90, 0x90, 0xC3};
    const uint8_t data[32] = {0};
    CHECK(add_sec(&img, ".text", 6, 16, false, text, sizeof text) >= 0);
    CHECK(add_sec(&img, ".data", 3, 8, false, data, sizeof data) >= 0);
    img.n_inputs = 0;
    CHECK(add_sec(&img, ".tatum.symtab", 2, 8, false, rec0, sizeof rec0) >= 0);
    CHECK(add_sec(&img, ".tatum.strtab", 2, 1, false, (const uint8_t *)"alpha\0", 6) >= 0);
    img.n_inputs = 1;
    CHECK(add_sec(&img, ".tatum.symtab", 2, 8, false, rec1, sizeof rec1) >= 0);
    CHECK(add_sec(&img, ".tatum.strtab", 2, 1, false, (const uint8_t *)"beta\0", 5) >= 0);

    int da = sec_idx(&img, ".data");
    CHECK(da >= 0);
    CHECK(link_sym_add(&img, "_start", 0, 0, 1, true) >= 0);
    CHECK(link_sym_add(&img, "__tatum_symtab_start", -1, 0, 1, false) >= 0);
    CHECK(link_sym_add(&img, "__tatum_symtab_end", -1, 0, 1, false) >= 0);
    CHECK(link_sym_add(&img, "__tatum_strtab_start", -1, 0, 1, false) >= 0);
    CHECK(link_sym_add(&img, "__tatum_strtab_end", -1, 0, 1, false) >= 0);
    CHECK(link_reloc_add(&img, da, LINK_R_ADDR64, 0, 0, "__tatum_symtab_start", -1));
    CHECK(link_reloc_add(&img, da, LINK_R_ADDR64, 8, 0, "__tatum_symtab_end", -1));
    CHECK(link_reloc_add(&img, da, LINK_R_ADDR64, 16, 0, "__tatum_strtab_start", -1));
    CHECK(link_reloc_add(&img, da, LINK_R_ADDR64, 24, 0, "__tatum_strtab_end", -1));

    CHECK(link_bin_layout(&img, "_start"));
    CHECK(link_elf_relocs_apply(&img));
    CHECK_I64(cap.errors, 0);

    int t = sec_idx(&img, ".text");
    int ts = sec_idx(&img, ".tatum.symtab");
    int tst = sec_idx(&img, ".tatum.strtab");
    CHECK(t >= 0 && ts >= 0 && tst >= 0 && da >= 0);
    if (t >= 0 && ts >= 0 && tst >= 0 && da >= 0) {
        /* 布局：.text@0(3)、.tatum.symtab@8(48)、.tatum.strtab@56(11)、.data@72(32)。 */
        CHECK_I64(img.secs[t].rva, 0);
        CHECK_I64(img.secs[ts].rva, 8);
        CHECK_I64(img.secs[tst].rva, 56);
        CHECK_I64(img.secs[da].rva, 72);
        CHECK(link_rd32(img.secs[ts].data + 16) == 0);
        CHECK(link_rd32(img.secs[ts].data + 24 + 16) == 6); /* 0 + 第二个 strtab 基址 6 */
        CHECK(memcmp(img.secs[tst].data, "alpha\0beta\0", 11) == 0);
    }
    static const char *const names[4] = {"__tatum_symtab_start", "__tatum_symtab_end",
                                         "__tatum_strtab_start", "__tatum_strtab_end"};
    static const uint64_t vals[4] = {8, 56, 56, 67};
    for (int i = 0; i < 4; i++) {
        int si = link_sym_find(&img, names[i]);
        CHECK(si >= 0);
        if (si >= 0) {
            CHECK_I64(img.syms[si].sec, -2);
            CHECK(img.syms[si].off == vals[i]);
        }
    }
    if (da >= 0) {
        for (int i = 0; i < 4; i++) {
            CHECK(link_rd64(img.secs[da].data + (size_t)i * 8) == vals[i]);
        }
    }
    link_image_free(&img);

    /* 畸形输入：记录长度不是 24 的倍数 → LK008。 */
    LinkImage bad;
    link_image_init(&bad, 0);
    bad.bits = 64;
    CHECK(add_sec(&bad, ".text", 6, 16, false, text, sizeof text) >= 0);
    bad.n_inputs = 0;
    /* link_section_append() copies the declared length, so the buffer must
     * actually hold those bytes — the malformed part is the length value
     * (25 is not a multiple of 24), not the buffer size (BUG-072). */
    uint8_t badlen[25];
    memcpy(badlen, rec0, sizeof rec0);
    CHECK(add_sec(&bad, ".tatum.symtab", 2, 8, false, badlen, sizeof badlen) >= 0);
    CHECK(add_sec(&bad, ".tatum.strtab", 2, 1, false, (const uint8_t *)"alpha\0", 6) >= 0);
    CHECK(!link_bin_layout(&bad, NULL));
    CHECK_STR(cap.last_code, "LK008");
    link_image_free(&bad);

    /* 畸形输入：name_off 超出所属对象的 strtab → LK008。 */
    LinkImage oob;
    link_image_init(&oob, 0);
    oob.bits = 64;
    uint8_t badrec[24];
    memset(badrec, 0, sizeof badrec);
    put32(badrec + 16, 6);
    CHECK(add_sec(&oob, ".text", 6, 16, false, text, sizeof text) >= 0);
    oob.n_inputs = 0;
    CHECK(add_sec(&oob, ".tatum.symtab", 2, 8, false, badrec, sizeof badrec) >= 0);
    CHECK(add_sec(&oob, ".tatum.strtab", 2, 1, false, (const uint8_t *)"alpha\0", 6) >= 0);
    CHECK(!link_bin_layout(&oob, NULL));
    CHECK_STR(cap.last_code, "LK008");
    link_image_free(&oob);

    diag_unbind(prev);
}

static void run_tests(void) {
    test_bin_layout_order();
    test_bin_omit_bss();
    test_bin_section_first();
    test_bin_section_first_missing();
    test_bin_boundary_symbols();
    test_bin_tatum_metadata();
    test_bin_elf32();
    test_bin_coff64();
    test_bin_reject_gates();
}

TEST_MAIN()
