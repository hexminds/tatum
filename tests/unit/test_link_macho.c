/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* tatum-link Mach-O 64 MH_OBJECT 读取、合并、布局与重定位单元测试
 * （TC-310）。输入为内存中手工构造的对象字节，不依赖 macOS 工具。 */

#include "test.h"

#include "alloc.h"
#include "diag.h"
#include "link_internal.h"

#include <stdlib.h>
#include <string.h>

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

enum {
    OBJ_TEXT_OFF = 368,
    OBJ_TEXT_SIZE = 10,
    OBJ_DATA_OFF = 384,
    OBJ_DATA_SIZE = 16,
    OBJ_REL_T = 400,
    OBJ_REL_D = 416,
    OBJ_SYM = 432,
    OBJ_STR = 480,
    OBJ_LEN = 502
};

/* 构造一个三节对象：__text（两个 call）、__data（两个 dq）、__bss。
 * 重定位：text 0/5 处的 BRANCH 指向 _puts/_helper；data 0 处本地
 * UNSIGNED 指向 __text 节号 1，data 8 处 UNSIGNED 指向 _start。 */
static size_t build_object(uint8_t *buf, size_t cap, uint32_t first_type) {
    memset(buf, 0, cap);
    put32(buf + 0, 0xFEEDFACFu);
    put32(buf + 4, 0x01000007u);
    put32(buf + 8, 3);
    put32(buf + 12, 1); /* MH_OBJECT */
    put32(buf + 16, 2); /* ncmds */
    put32(buf + 20, 336);

    uint8_t *seg = buf + 32;
    put32(seg + 0, 0x19);
    put32(seg + 4, 312);
    put64(seg + 24, 0);
    put64(seg + 32, 48);
    put64(seg + 40, OBJ_TEXT_OFF);
    put64(seg + 48, OBJ_DATA_OFF + OBJ_DATA_SIZE - OBJ_TEXT_OFF);
    put32(seg + 56, 7);
    put32(seg + 60, 7);
    put32(seg + 64, 3);

    uint8_t *s0 = seg + 72;
    memcpy(s0 + 0, "__text", 6);
    memcpy(s0 + 16, "__TEXT", 6);
    put64(s0 + 32, 0);
    put64(s0 + 40, OBJ_TEXT_SIZE);
    put32(s0 + 48, OBJ_TEXT_OFF);
    put32(s0 + 52, 4);
    put32(s0 + 56, OBJ_REL_T);
    put32(s0 + 60, 2);
    put32(s0 + 64, 0x80000400u);

    uint8_t *s1 = s0 + 80;
    memcpy(s1 + 0, "__data", 6);
    memcpy(s1 + 16, "__DATA", 6);
    put64(s1 + 32, 16);
    put64(s1 + 40, OBJ_DATA_SIZE);
    put32(s1 + 48, OBJ_DATA_OFF);
    put32(s1 + 52, 3);
    put32(s1 + 56, OBJ_REL_D);
    put32(s1 + 60, 2);
    put32(s1 + 64, 0);

    uint8_t *s2 = s1 + 80;
    memcpy(s2 + 0, "__bss", 5);
    memcpy(s2 + 16, "__DATA", 6);
    put64(s2 + 32, 32);
    put64(s2 + 40, 16);
    put32(s2 + 48, 0);
    put32(s2 + 52, 3);
    put32(s2 + 64, 1); /* S_ZEROFILL */

    uint8_t *symcmd = buf + 344;
    put32(symcmd + 0, 2);
    put32(symcmd + 4, 24);
    put32(symcmd + 8, OBJ_SYM);
    put32(symcmd + 12, 3);
    put32(symcmd + 16, OBJ_STR);
    put32(symcmd + 20, 22);

    uint8_t *code = buf + OBJ_TEXT_OFF;
    code[0] = 0xE8; /* call _puts */
    code[5] = 0xE8; /* call _helper */

    uint32_t branch_word = 0x01000000u | 0x04000000u | 0x08000000u |
                           (2u << 28);
    uint8_t *rt = buf + OBJ_REL_T;
    put32(rt + 0, 1);
    put32(rt + 4, branch_word | 2u);
    if (first_type != 2) {
        put32(rt + 4, (branch_word & 0x0FFFFFFFu) | (first_type << 28) | 2u);
    }
    put32(rt + 8, 6);
    put32(rt + 12, branch_word | 1u);

    uint8_t *rd = buf + OBJ_REL_D;
    put32(rd + 0, 0);
    put32(rd + 4, 1u | (3u << 25)); /* UNSIGNED，extern=0，节号 1 */
    put32(rd + 8, 8);
    put32(rd + 12, 0x08000000u | (3u << 25)); /* UNSIGNED _start */

    uint8_t *sym = buf + OBJ_SYM;
    put32(sym + 0, 1);  /* _start */
    sym[4] = 0x0F;      /* N_SECT | N_EXT */
    sym[5] = 1;
    put64(sym + 8, 0);
    put32(sym + 16, 8); /* _helper */
    sym[20] = 0x0E;     /* N_SECT */
    sym[21] = 1;
    put64(sym + 24, 5);
    put32(sym + 32, 16); /* _puts */
    sym[36] = 0x01;      /* N_UNDF | N_EXT */
    put64(sym + 40, 0);

    static const char strtab[] = "\0_start\0_helper\0_puts\0";
    memcpy(buf + OBJ_STR, strtab, sizeof strtab);
    (void)cap;
    return OBJ_LEN;
}

/* 最小 MH_DYLIB：导出函数 _puts。 */
static size_t build_dylib(uint8_t *buf, size_t cap, uint8_t sym_type) {
    memset(buf, 0, cap);
    put32(buf + 0, 0xFEEDFACFu);
    put32(buf + 4, 0x01000007u);
    put32(buf + 8, 3);
    put32(buf + 12, 6); /* MH_DYLIB */
    put32(buf + 16, 2);
    put32(buf + 20, 176);

    uint8_t *seg = buf + 32;
    put32(seg + 0, 0x19);
    put32(seg + 4, 152);
    put64(seg + 32, 16);
    put64(seg + 40, 208);
    put64(seg + 48, 16);
    put32(seg + 56, 5);
    put32(seg + 60, 5);
    put32(seg + 64, 1);

    uint8_t *s0 = seg + 72;
    memcpy(s0 + 0, "__text", 6);
    memcpy(s0 + 16, "__TEXT", 6);
    put64(s0 + 40, 16);
    put32(s0 + 48, 208);
    put32(s0 + 52, 4);
    put32(s0 + 64, 0x80000400u);

    uint8_t *symcmd = buf + 184;
    put32(symcmd + 0, 2);
    put32(symcmd + 4, 24);
    put32(symcmd + 8, 224);
    put32(symcmd + 12, 1);
    put32(symcmd + 16, 240);
    put32(symcmd + 20, 7);

    uint8_t *sym = buf + 224;
    put32(sym + 0, 1);
    sym[4] = (uint8_t)sym_type;
    sym[5] = 1;
    put64(sym + 8, 0);
    memcpy(buf + 240, "\0_puts\0", 7);
    return 247;
}

static int sec_of(const LinkImage *img, const char *name) {
    for (size_t i = 0; i < img->n_secs; i++) {
        if (strcmp(img->secs[i].name, name) == 0) {
            return (int)i;
        }
    }
    return -1;
}

/* 从已构建的 Mach-O 64 镜像里按段名读取 LC_SEGMENT_64 的虚拟与文件范围。 */
typedef struct {
    uint64_t vmaddr;
    uint64_t vmsize;
    uint64_t fileoff;
    uint64_t filesize;
} MachSeg;

static bool find_segment(const uint8_t *b, const char *name, MachSeg *out) {
    uint32_t ncmds = link_rd32(b + 16);
    uint32_t off = 32;
    for (uint32_t c = 0; c < ncmds; c++) {
        uint32_t cmd = link_rd32(b + off);
        uint32_t cmdsize = link_rd32(b + off + 4);
        if (cmdsize < 8) {
            return false;
        }
        if (cmd == 0x19 && strncmp((const char *)b + off + 8, name, 16) == 0) {
            out->vmaddr = link_rd64(b + off + 24);
            out->vmsize = link_rd64(b + off + 32);
            out->fileoff = link_rd64(b + off + 40);
            out->filesize = link_rd64(b + off + 48);
            return true;
        }
        off += cmdsize;
    }
    return false;
}

/* 把 build_object() 产出的 __bss 节大小改写为 size（按节名定位节头）。 */
static void set_bss_size(uint8_t *buf, size_t len, uint64_t size) {
    for (size_t i = 32; i + 72 <= len; i++) {
        if (memcmp(buf + i, "__bss", 6) == 0) {
            put64(buf + i + 40, size);
            return;
        }
    }
}

/* 构造一个只含 __text 与 __bss（zerofill）的 Mach-O 64 对象：
 * _start 在 __text 内，LC_SYMTAB 提供入口符号，便于链接出仅含 zerofill
 * 的 __DATA 布局。 */
static size_t build_bss_only_object(uint8_t *buf, size_t cap, uint64_t bss_size) {
    enum {
        HDR = 32,
        SEG_CMD = 72 + 2 * 80,
        SYMCMD = HDR + SEG_CMD,
        DATA_OFF = 288,
        SYMOFF = 304,
        STROFF = 320,
        LEN = 328
    };
    memset(buf, 0, cap);
    put32(buf + 0, 0xFEEDFACFu);
    put32(buf + 4, 0x01000007u);
    put32(buf + 8, 3);
    put32(buf + 12, 1); /* MH_OBJECT */
    put32(buf + 16, 2);
    put32(buf + 20, SEG_CMD + 24);

    uint8_t *seg = buf + HDR;
    put32(seg + 0, 0x19);
    put32(seg + 4, SEG_CMD);
    put64(seg + 40, DATA_OFF);
    put64(seg + 48, 1);
    put32(seg + 56, 7);
    put32(seg + 60, 7);
    put32(seg + 64, 2);

    uint8_t *s0 = seg + 72;
    memcpy(s0 + 0, "__text", 7);
    memcpy(s0 + 16, "__TEXT", 7);
    put64(s0 + 32, 0);
    put64(s0 + 40, 1);
    put32(s0 + 48, DATA_OFF);
    put32(s0 + 52, 4);
    put32(s0 + 64, 0x80000400u);

    uint8_t *s1 = s0 + 80;
    memcpy(s1 + 0, "__bss", 6);
    memcpy(s1 + 16, "__DATA", 7);
    put64(s1 + 32, 1);
    put64(s1 + 40, bss_size);
    put32(s1 + 48, 0);
    put32(s1 + 52, 3);
    put32(s1 + 64, 1); /* S_ZEROFILL */

    uint8_t *symcmd = buf + SYMCMD;
    put32(symcmd + 0, 2);
    put32(symcmd + 4, 24);
    put32(symcmd + 8, SYMOFF);
    put32(symcmd + 12, 1);
    put32(symcmd + 16, STROFF);
    put32(symcmd + 20, 8);

    buf[DATA_OFF] = 0xC3; /* ret */
    uint8_t *sym = buf + SYMOFF;
    put32(sym + 0, 1);  /* _start */
    sym[4] = 0x0F;      /* N_SECT | N_EXT */
    sym[5] = 1;
    memcpy(buf + STROFF, "\0_start", 8);
    return LEN;
}

static void test_read_merge(void) {
    uint8_t obj[4096];
    size_t len = build_object(obj, sizeof obj, 2);
    LinkImage img;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    link_image_init(&img, 0x100000000ull);
    CHECK(link_macho_load_mem("a.o", obj, len, &img));
    CHECK_I64(cap.errors, 0);
    int text = sec_of(&img, ".text");
    int data = sec_of(&img, ".data");
    int bss = sec_of(&img, ".bss");
    CHECK(text >= 0 && data >= 0 && bss >= 0);
    CHECK_I64(img.secs[text].size, 10);
    CHECK_I64(img.secs[data].size, 16);
    CHECK_I64(img.secs[bss].size, 16);
    CHECK(img.secs[bss].bss);
    CHECK_I64(img.secs[text].n_relocs, 2);
    CHECK_I64(img.secs[data].n_relocs, 2);

    int start = link_sym_find(&img, "_start");
    int helper = link_sym_find(&img, "@0.1");
    int puts_ = link_sym_find(&img, "_puts");
    CHECK(start >= 0 && helper >= 0 && puts_ >= 0);
    CHECK_I64(img.syms[start].sec, text);
    CHECK_I64(img.syms[helper].off, 5);
    CHECK_I64(img.syms[puts_].sec, -1);
    CHECK(img.syms[puts_].used);

    CHECK_I64(img.secs[text].relocs[0].kind, LINK_R_PC32);
    CHECK_I64(img.secs[text].relocs[0].addend, -4);
    CHECK_STR(img.secs[text].relocs[0].sym, "_puts");
    CHECK_I64(img.secs[text].relocs[1].kind, LINK_R_PC32);
    CHECK_STR(img.secs[text].relocs[1].sym, "@0.1");
    CHECK_I64(img.secs[data].relocs[0].kind, LINK_R_ADDR64);
    CHECK_I64(img.secs[data].relocs[0].target_sec, text);
    CHECK_I64(img.secs[data].relocs[1].addend, 0);

    link_image_free(&img);
    diag_unbind(prev);
}

static void test_link_static(void) {
    uint8_t obj[4096];
    size_t len = build_object(obj, sizeof obj, 2);
    LinkImage img;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    link_image_init(&img, 0x100000000ull);
    CHECK(link_macho_load_mem("a.o", obj, len, &img));
    int text = sec_of(&img, ".text");
    int data = sec_of(&img, ".data");
    CHECK(link_macho_layout(&img, "_start"));

    /* 静态时仍要解析 _puts：给一个最小 dylib。 */
    uint8_t dyl[4096];
    size_t dlen = build_dylib(dyl, sizeof dyl, 0x0F);
    LinkMachLib lib;
    CHECK(link_macho_lib_load_mem("libSystem.B.dylib", dyl, dlen, &lib));
    int type = 0;
    CHECK(link_macho_lib_has(&lib, "_puts", &type));
    CHECK_I64(type, 2);
    CHECK(link_macho_imports_resolve(&img, &lib, 1));
    int puts_ = link_sym_find(&img, "_puts");
    CHECK(puts_ >= 0 && img.syms[puts_].sec == sec_of(&img, ".stubs"));

    CHECK(link_macho_layout(&img, "_start"));
    CHECK(link_macho_fixup(&img));
    CHECK(link_macho_relocs_apply(&img));
    CHECK_I64(cap.errors, 0);

    int stubs = sec_of(&img, ".stubs");
    int got = sec_of(&img, ".got");
    CHECK(link_macho_relocs_apply(&img));
    CHECK_I64(img.secs[stubs].data[0], 0xFF);
    CHECK_I64(img.secs[stubs].data[1], 0x25);
    int32_t disp;
    memcpy(&disp, img.secs[stubs].data + 2, 4);
    CHECK_I64(disp, (int64_t)img.secs[got].rva -
                        (int64_t)img.secs[stubs].rva - 6);
    int32_t call;
    memcpy(&call, img.secs[text].data + 1, 4);
    CHECK_I64(call, (int64_t)img.secs[stubs].rva -
                        (int64_t)img.secs[text].rva - 5);

    uint64_t local_q, start_q;
    memcpy(&local_q, img.secs[data].data, 8);
    memcpy(&start_q, img.secs[data].data + 8, 8);
    CHECK(local_q == 0x100000000ull + img.secs[text].rva);
    CHECK(local_q == start_q);

    SBuf one, two;
    sbuf_init(&one);
    sbuf_init(&two);
    CHECK(link_macho_build(&img, &one));
    CHECK(link_macho_build(&img, &two));
    CHECK(one.len == two.len &&
          memcmp(one.data, two.data, one.len) == 0);
    const uint8_t *b = (const uint8_t *)one.data;
    CHECK(link_rd32(b) == 0xFEEDFACFu);
    CHECK(link_rd32(b + 12) == 2); /* MH_EXECUTE */
    CHECK(link_rd32(b + 16) > 0);

    bool saw_main = false, saw_sig = false;
    uint32_t sig_off = 0, sig_size = 0;
    uint32_t off = 32;
    for (uint32_t c = 0; c < link_rd32(b + 16); c++) {
        uint32_t cmd = link_rd32(b + off);
        uint32_t cmdsize = link_rd32(b + off + 4);
        if (cmd == 0x80000028u) {
            saw_main = true;
            CHECK(link_rd64(b + off + 8) == img.entry_rva);
        } else if (cmd == 0x1D) {
            saw_sig = true;
            sig_off = link_rd32(b + off + 8);
            sig_size = link_rd32(b + off + 12);
        }
        off += cmdsize;
    }
    CHECK(saw_main && saw_sig);
    CHECK_I64(sig_off, img.sig_off);
    CHECK_I64(sig_size, img.sig_size);
    CHECK(link_rd32(b + sig_off) == 0xFADE0CC0u);
    const uint8_t *cd = b + sig_off + 36;
    CHECK(link_rd32(cd) == 0xFADE0C02u);
    CHECK(link_rd32(cd + 32) == sig_off); /* codeLimit */
    uint32_t hash_off = link_rd32(cd + 16);
    uint8_t h[32];
    link_sha256(b, 4096, h);
    CHECK(memcmp(b + sig_off + 36 + hash_off, h, 32) == 0);

    sbuf_free(&one);
    sbuf_free(&two);
    link_macho_lib_free(&lib);
    link_image_free(&img);
    diag_unbind(prev);
}

static void test_errors(void) {
    uint8_t obj[4096];
    size_t len = build_object(obj, sizeof obj, 2);

    {
        uint8_t bad[4096];
        memcpy(bad, obj, len);
        bad[0] = 0;
        LinkImage img;
        Capture cap = {0};
        Diag d;
        diag_init(&d, capture_sink, &cap);
        Diag *prev = diag_bind(&d);
        link_image_init(&img, 0x100000000ull);
        CHECK(!link_macho_load_mem("bad.o", bad, len, &img));
        CHECK_STR(cap.last_code, "LK018");
        link_image_free(&img);
        diag_unbind(prev);
    }
    {
        uint8_t bad[4096];
        size_t blen = build_object(bad, sizeof bad, 3);
        LinkImage img;
        Capture cap = {0};
        Diag d;
        diag_init(&d, capture_sink, &cap);
        Diag *prev = diag_bind(&d);
        link_image_init(&img, 0x100000000ull);
        CHECK(!link_macho_load_mem("bad.o", bad, blen, &img));
        CHECK_STR(cap.last_code, "LK021");
        link_image_free(&img);
        diag_unbind(prev);
    }
    {
        LinkImage img;
        Capture cap = {0};
        Diag d;
        diag_init(&d, capture_sink, &cap);
        Diag *prev = diag_bind(&d);
        link_image_init(&img, 0x100000000ull);
        CHECK(link_macho_load_mem("a.o", obj, len, &img));
        CHECK(!link_macho_layout(&img, "nope"));
        CHECK_STR(cap.last_code, "LK010");
        link_image_free(&img);
        diag_unbind(prev);
    }
}

/* 32 位对象：__text 一次 call _puts（pcrel 32），__data 一个 dd 本地
 * 指针（绝对 32）。 */
static size_t build_object32(uint8_t *buf, size_t cap) {
    enum { HDR = 28, SEG = 56, SEC = 68, SYMCMD = 220, SYM = 244,
           NSYM = 2, STR = 268, TEXT = 300, DATA = 320, REL_T = 340,
           REL_D = 348, LEN = 356 };
    memset(buf, 0, cap);
    put32(buf + 0, 0xFEEDFACEu);
    put32(buf + 4, 7);
    put32(buf + 8, 3);
    put32(buf + 12, 1); /* MH_OBJECT */
    put32(buf + 16, 2);
    put32(buf + 20, (SEG + 2 * SEC) + 24);

    uint8_t *seg = buf + HDR;
    put32(seg + 0, 0x1);
    put32(seg + 4, SEG + 2 * SEC);
    put32(seg + 24, 0);
    put32(seg + 28, 24);
    put32(seg + 32, TEXT);
    put32(seg + 36, 24);
    put32(seg + 40, 7);
    put32(seg + 44, 7);
    put32(seg + 48, 2);

    uint8_t *s0 = seg + SEG;
    memcpy(s0 + 0, "__text", 6);
    memcpy(s0 + 16, "__TEXT", 6);
    put32(s0 + 32, 0);
    put32(s0 + 36, 6);
    put32(s0 + 40, TEXT);
    put32(s0 + 44, 2);
    put32(s0 + 48, REL_T);
    put32(s0 + 52, 1);
    put32(s0 + 56, 0x80000400u);

    uint8_t *s1 = s0 + SEC;
    memcpy(s1 + 0, "__data", 6);
    memcpy(s1 + 16, "__DATA", 6);
    put32(s1 + 32, 16);
    put32(s1 + 36, 4);
    put32(s1 + 40, DATA);
    put32(s1 + 44, 2);
    put32(s1 + 48, REL_D);
    put32(s1 + 52, 1);
    put32(s1 + 56, 0);

    uint8_t *symcmd = buf + SYMCMD;
    put32(symcmd + 0, 2);
    put32(symcmd + 4, 24);
    put32(symcmd + 8, SYM);
    put32(symcmd + 12, NSYM);
    put32(symcmd + 16, STR);
    put32(symcmd + 20, 14);

    uint8_t *sym = buf + SYM;
    put32(sym + 0, 1);
    sym[4] = 0x0F;
    sym[5] = 1;
    put32(sym + 8, 0);
    put32(sym + 12, 8);
    sym[16] = 0x01;
    sym[17] = 0;
    put32(sym + 20, 0);

    memcpy(buf + STR, "\0_start\0_puts\0", 14);
    buf[TEXT] = 0xE8;
    buf[TEXT + 5] = 0xC3;
    put32(buf + REL_T, 1);
    put32(buf + REL_T + 4, 0x0D000001u); /* pcrel|len4|ext|VANILLA */
    put32(buf + REL_D, 0);
    put32(buf + REL_D + 4, 1u | (2u << 25)); /* abs|len4|本地节 1 */
    (void)LEN;
    return 356;
}

/* 32 位 dylib：导出函数 _puts。 */
static size_t build_dylib32(uint8_t *buf, size_t cap) {
    enum { HDR = 28, SEG = 56, SEC = 68, SYMCMD = 152, SYM = 176,
           STR = 188, LEN = 195 };
    memset(buf, 0, cap);
    put32(buf + 0, 0xFEEDFACEu);
    put32(buf + 4, 7);
    put32(buf + 8, 3);
    put32(buf + 12, 6); /* MH_DYLIB */
    put32(buf + 16, 2);
    put32(buf + 20, SEG + SEC + 24);

    uint8_t *seg = buf + HDR;
    put32(seg + 0, 0x1);
    put32(seg + 4, SEG + SEC);
    put32(seg + 24, 16);
    put32(seg + 28, 16);
    put32(seg + 32, 208);
    put32(seg + 36, 16);
    put32(seg + 40, 5);
    put32(seg + 44, 5);
    put32(seg + 48, 1);

    uint8_t *s0 = seg + SEG;
    memcpy(s0 + 0, "__text", 6);
    memcpy(s0 + 16, "__TEXT", 6);
    put32(s0 + 32, 16);
    put32(s0 + 36, 16);
    put32(s0 + 40, 208);
    put32(s0 + 44, 2);
    put32(s0 + 56, 0x80000400u);

    uint8_t *symcmd = buf + SYMCMD;
    put32(symcmd + 0, 2);
    put32(symcmd + 4, 24);
    put32(symcmd + 8, SYM);
    put32(symcmd + 12, 1);
    put32(symcmd + 16, STR);
    put32(symcmd + 20, 7);

    uint8_t *sym = buf + SYM;
    put32(sym + 0, 1);
    sym[4] = 0x0F;
    sym[5] = 1;
    put32(sym + 8, 16);
    memcpy(buf + STR, "\0_puts\0", 7);
    return LEN;
}

static void test_macho32(void) {
    uint8_t obj[4096];
    size_t len = build_object32(obj, sizeof obj);
    LinkImage img;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    link_image_init(&img, 0x1000);
    CHECK(link_macho_load_mem("a32.o", obj, len, &img));
    CHECK_I64(img.bits, 32);
    int text = sec_of(&img, ".text");
    int data = sec_of(&img, ".data");
    CHECK(text >= 0 && data >= 0);
    CHECK_I64(img.secs[text].n_relocs, 1);
    CHECK_I64(img.secs[text].relocs[0].kind, LINK_R_PC32);
    CHECK_I64(img.secs[text].relocs[0].addend, -4);
    CHECK_I64(img.secs[data].relocs[0].kind, LINK_R_ADDR32);
    CHECK_I64(img.secs[data].relocs[0].target_sec, text);

    uint8_t dyl[4096];
    size_t dlen = build_dylib32(dyl, sizeof dyl);
    LinkMachLib lib;
    CHECK(link_macho_lib_load_mem("libSystem.B.dylib", dyl, dlen, &lib));
    int type = 0;
    CHECK(link_macho_lib_has(&lib, "_puts", &type));
    CHECK_I64(type, 2);

    CHECK(link_macho_layout(&img, "_start"));
    CHECK(link_macho_imports_resolve(&img, &lib, 1));
    CHECK(link_macho_layout(&img, "_start"));
    CHECK(link_macho_fixup(&img));
    CHECK(link_macho_relocs_apply(&img));
    CHECK_I64(cap.errors, 0);

    int stubs = sec_of(&img, ".stubs");
    int got = sec_of(&img, ".got");
    CHECK(stubs >= 0 && got >= 0);
    CHECK(img.secs[stubs].data[0] == 0xFF);
    CHECK(img.secs[stubs].data[1] == 0x25);
    CHECK_I64(link_rd32(img.secs[stubs].data + 2),
              0x1000 + img.secs[got].rva);
    CHECK_I64(link_rd32(img.secs[data].data), 0x1000 + img.secs[text].rva);
    CHECK_I64(img.secs[got].size, 4);

    SBuf one, two;
    sbuf_init(&one);
    sbuf_init(&two);
    CHECK(link_macho_build(&img, &one));
    CHECK(link_macho_build(&img, &two));
    CHECK(one.len == two.len && memcmp(one.data, two.data, one.len) == 0);
    const uint8_t *b = (const uint8_t *)one.data;
    CHECK_I64(link_rd32(b), 0xFEEDFACEu);
    CHECK_I64(link_rd32(b + 4), 7);
    CHECK_I64(link_rd32(b + 8), 3);
    CHECK_I64(link_rd32(b + 12), 2);
    CHECK(link_rd32(b + 16) > 0);
    bool saw_main = false;
    uint32_t off = 28;
    for (uint32_t c = 0; c < link_rd32(b + 16); c++) {
        uint32_t cmd = link_rd32(b + off);
        uint32_t cmdsize = link_rd32(b + off + 4);
        CHECK(cmdsize >= 8);
        if (cmd == 0x80000028u) {
            saw_main = true;
            CHECK_I64(link_rd32(b + off + 8), img.entry_rva);
        }
        off += cmdsize;
    }
    CHECK(saw_main);

    /* 32/64 位混链：LK023。 */
    uint8_t obj64[4096];
    size_t len64 = build_object(obj64, sizeof obj64, 2);
    LinkImage mix;
    link_image_init(&mix, 0x1000);
    CHECK(link_macho_load_mem("a32.o", obj, len, &mix));
    CHECK(!link_macho_load_mem("a64.o", obj64, len64, &mix));
    CHECK_STR(cap.last_code, "LK023");
    link_image_free(&mix);

    sbuf_free(&one);
    sbuf_free(&two);
    link_macho_lib_free(&lib);
    link_image_free(&img);
    diag_unbind(prev);
}

/* __DATA 的 zerofill（__bss）让 data_vmsize 大于 data_filesize 时，
 * __LINKEDIT 的虚拟地址必须越过 __DATA 的 vmsize，而文件偏移只按
 * filesize 前进（TC-456 / matum TC-0187）。 */
static void test_bss_layout(void) {
    /* 情况 1：__data（16 B）+ 大 __bss（5000 B），vmsize 0x2000 > filesize 0x1000。 */
    {
        uint8_t obj[4096];
        size_t len = build_object(obj, sizeof obj, 2);
        set_bss_size(obj, len, 5000);
        LinkImage img;
        Capture cap = {0};
        Diag d;
        diag_init(&d, capture_sink, &cap);
        Diag *prev = diag_bind(&d);
        link_image_init(&img, 0x100000000ull);
        CHECK(link_macho_load_mem("bss.o", obj, len, &img));
        CHECK(link_macho_layout(&img, "_start"));
        CHECK_I64(cap.errors, 0);
        SBuf out;
        sbuf_init(&out);
        CHECK(link_macho_build(&img, &out));
        const uint8_t *b = (const uint8_t *)out.data;
        MachSeg data, link;
        CHECK(find_segment(b, "__DATA", &data));
        CHECK(find_segment(b, "__LINKEDIT", &link));
        CHECK(data.filesize == 0x1000 && data.vmsize == 0x2000);
        CHECK(link.vmaddr >= data.vmaddr + data.vmsize);
        CHECK(link.vmaddr % 0x1000 == 0);
        CHECK(link.fileoff == data.fileoff + data.filesize);
        sbuf_free(&out);
        link_image_free(&img);
        diag_unbind(prev);
    }
    /* 情况 2：只有 __bss（100 B），__DATA filesize 为 0。 */
    {
        uint8_t obj[512];
        size_t len = build_bss_only_object(obj, sizeof obj, 100);
        LinkImage img;
        Capture cap = {0};
        Diag d;
        diag_init(&d, capture_sink, &cap);
        Diag *prev = diag_bind(&d);
        link_image_init(&img, 0x100000000ull);
        CHECK(link_macho_load_mem("bss-only.o", obj, len, &img));
        CHECK(link_macho_layout(&img, "_start"));
        CHECK_I64(cap.errors, 0);
        SBuf out;
        sbuf_init(&out);
        CHECK(link_macho_build(&img, &out));
        const uint8_t *b = (const uint8_t *)out.data;
        MachSeg text, data, link;
        CHECK(find_segment(b, "__TEXT", &text));
        CHECK(find_segment(b, "__DATA", &data));
        CHECK(find_segment(b, "__LINKEDIT", &link));
        CHECK(data.filesize == 0 && data.vmsize == 0x1000);
        CHECK(link.vmaddr >= data.vmaddr + data.vmsize);
        CHECK(link.vmaddr % 0x1000 == 0);
        CHECK(link.fileoff == data.fileoff + data.filesize);
        CHECK(link.fileoff == text.fileoff + text.filesize);
        CHECK_I64(img.secs[sec_of(&img, ".bss")].rva, 0x1000);
        sbuf_free(&out);
        link_image_free(&img);
        diag_unbind(prev);
    }
}

static void run_tests(void) {
    test_read_merge();
    test_link_static();
    test_errors();
    test_macho32();
    test_bss_layout();
}

TEST_MAIN()
