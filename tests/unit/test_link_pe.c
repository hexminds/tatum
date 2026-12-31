/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* tatum-link PE32+ 写出与导入表单元测试（TC-308）。 */

#include "test.h"

#include "diag.h"
#include "link_internal.h"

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
static void put_name8(uint8_t *p, const char *s) {
    size_t n = strlen(s);
    memset(p, 0, 8);
    memcpy(p, s, n > 8 ? 8 : n);
}

static void noop_sink(void *user, int level, const char *code,
                      const char *file, int line, int col,
                      const char *message) {
    (void)user;
    (void)level;
    (void)code;
    (void)file;
    (void)line;
    (void)col;
    (void)message;
}

/* 只含一个导出 "Exit" 的假 PE32+/PE32 DLL。 */
static size_t build_dll(uint8_t *buf, bool is32) {
    memset(buf, 0, 0x600);
    buf[0] = 'M';
    buf[1] = 'Z';
    put32(buf + 0x3C, 0x40);
    memcpy(buf + 0x40, "PE\0\0", 4);
    uint8_t *coff = buf + 0x44;
    put16(coff + 0, is32 ? 0x014C : 0x8664);
    put16(coff + 2, 1);
    put16(coff + 16, is32 ? 0xE0 : 0xF0);
    put16(coff + 18, 0x2022);

    uint8_t *opt = buf + 0x58;
    put16(opt + 0, is32 ? 0x10B : 0x20B);
    put32(opt + 32, 0x1000); /* SectionAlignment */
    put32(opt + 36, 0x200);  /* FileAlignment */
    put32(opt + 56, 0x2000); /* SizeOfImage */
    put32(opt + 60, 0x200);  /* SizeOfHeaders */
    put16(opt + 68, 3);      /* Subsystem */
    uint32_t dd = is32 ? 96 : 112;
    put32(opt + dd - 4, 16); /* NumberOfRvaAndSizes */
    put32(opt + dd, 0x1000); /* Export RVA */
    put32(opt + dd + 4, 0x40); /* Export size */

    uint8_t *sh = buf + 0x58 + (is32 ? 0xE0 : 0xF0);
    put_name8(sh + 0, ".edata");
    put32(sh + 8, 0x200);
    put32(sh + 12, 0x1000);
    put32(sh + 16, 0x200);
    put32(sh + 20, 0x400);
    put32(sh + 36, 0x40000040u);

    uint8_t *ed = buf + 0x400; /* RVA 0x1000 */
    put32(ed + 12, 0x1080);    /* Name RVA */
    put32(ed + 20, 1);         /* NumberOfFunctions */
    put32(ed + 24, 1);         /* NumberOfNames */
    put32(ed + 28, 0x1040);    /* AddressOfFunctions */
    put32(ed + 32, 0x1048);    /* AddressOfNames */
    put32(ed + 36, 0x1050);    /* AddressOfNameOrdinals */
    put32(buf + 0x440, 0x1100);/* 函数 RVA（不在导出目录内，非转发） */
    put32(buf + 0x448, 0x1060);/* 名字 RVA */
    put16(buf + 0x450, 0);
    memcpy(buf + 0x460, "Exit", 5);
    memcpy(buf + 0x480, "fake.dll", 9);
    return 0x600;
}

static void test_plain_pe(void) {
    LinkImage img;
    Diag    d;
    diag_init(&d, noop_sink, NULL);
    Diag *prev = diag_bind(&d);
    link_image_init(&img, 0x140000000);

    int text = link_section_find_or_add(&img, ".text", 0x60000020u, 16, false);
    CHECK(text >= 0);
    uint8_t ret = 0xC3;
    CHECK(link_section_append(&img, text, &ret, 1, 16));
    CHECK(link_sym_add(&img, "start", text, 0, 1, true) >= 0);

    CHECK(link_layout(&img, "start"));
    CHECK_I64(img.entry_rva, 0x1000);

    SBuf out;
    sbuf_init(&out);
    CHECK(link_pe_build(&img, 3, &out));
    CHECK(out.len >= 0x201);
    const uint8_t *p = (const uint8_t *)out.data;
    CHECK(p[0] == 'M' && p[1] == 'Z');
    CHECK_I64(link_rd32(p + 0x3C), 0x40);
    CHECK(memcmp(p + 0x40, "PE\0\0", 4) == 0);
    CHECK_I64(link_rd16(p + 0x44), 0x8664);
    CHECK_I64(link_rd16(p + 0x46), 1); /* 空节不写出，仅 .text */
    CHECK_I64(link_rd16(p + 0x54), 0xF0);
    const size_t opt = 0x58;
    CHECK_I64(link_rd16(p + opt + 0), 0x20B);
    CHECK_I64(link_rd32(p + opt + 16), 0x1000); /* AddressOfEntryPoint */
    CHECK_I64(link_rd64(p + opt + 24), 0x140000000ull);
    CHECK_I64(link_rd32(p + opt + 32), 0x1000);
    CHECK_I64(link_rd32(p + opt + 36), 0x200);
    CHECK_I64(link_rd16(p + opt + 68), 3);
    CHECK_I64(link_rd32(p + opt + 60), 0x200); /* SizeOfHeaders */
    CHECK_I64(link_rd32(p + opt + 112), 0);    /* 无导入 */
    const size_t sh = opt + 0xF0;
    CHECK(memcmp(p + sh, ".text\0\0\0", 8) == 0);
    CHECK_I64(link_rd32(p + sh + 8), 1);
    CHECK_I64(link_rd32(p + sh + 12), 0x1000);
    CHECK_I64(link_rd32(p + sh + 16), 0x200);
    CHECK_I64(link_rd32(p + sh + 20), 0x200);
    CHECK(p[0x200] == 0xC3);

    /* 可复现：两次构建逐字节相同。 */
    SBuf out2;
    sbuf_init(&out2);
    CHECK(link_pe_build(&img, 3, &out2));
    CHECK_I64(out.len, out2.len);
    CHECK(memcmp(out.data, out2.data, out.len) == 0);

    sbuf_free(&out2);
    sbuf_free(&out);
    link_image_free(&img);
    diag_unbind(prev);
}

static void test_import(void) {
    uint8_t dllbuf[0x600];
    size_t  dlllen = build_dll(dllbuf, false);
    LinkDll   dll;
    CHECK(link_dll_load_mem("fake.dll", dllbuf, dlllen, &dll));
    CHECK(link_dll_has(&dll, "Exit"));
    CHECK(!link_dll_has(&dll, "Nope"));

    LinkImage img;
    Diag    d;
    diag_init(&d, noop_sink, NULL);
    Diag *prev = diag_bind(&d);
    link_image_init(&img, 0x140000000);

    int text = link_section_find_or_add(&img, ".text", 0x60000020u, 16, false);
    const uint8_t code[] = {0xE8, 0, 0, 0, 0};
    CHECK(link_section_append(&img, text, code, sizeof code, 16));
    int start = link_sym_add(&img, "start", text, 0, 1, true);
    int exit = link_sym_add(&img, "Exit", -1, 0, 1, false);
    CHECK(start >= 0 && exit >= 0);
    img.syms[exit].used = true;
    CHECK(link_reloc_add(&img, text, LINK_R_REL32, 1, 0, "Exit", -1));

    CHECK(link_imports_resolve(&img, &dll, 1));
    CHECK_I64(img.n_imports, 1);
    CHECK_I64(img.syms[exit].sec, text);
    CHECK_I64(img.syms[exit].off, 16);

    CHECK(link_layout(&img, "start"));
    CHECK(link_import_fixup(&img));
    CHECK(link_relocs_apply(&img));

    SBuf out;
    sbuf_init(&out);
    CHECK(link_pe_build(&img, 3, &out));
    const uint8_t *p = (const uint8_t *)out.data;
    const size_t opt = 0x58;
    uint32_t imp_rva = link_rd32(p + opt + 112 + 8 * 1);
    uint32_t imp_size = link_rd32(p + opt + 112 + 8 * 1 + 4);
    CHECK(imp_rva != 0);
    CHECK_I64(imp_size, 40); /* 1 个描述符 + 终止项 */

    /* .text 中的调用目标已重定位到 16 字节处的桩。 */
    size_t text_off = img.size_of_headers;
    CHECK_I64((int32_t)link_rd32(p + text_off + 1), 11);
    /* 桩为 FF 25 + 指向 IAT 的 RIP 位移。 */
    CHECK(p[text_off + 16] == 0xFF && p[text_off + 17] == 0x25);

    /* 直接在文件内查找 "fake.dll" 与 "Exit"，确认导入表已写入。 */
    int found_dll = 0, found_exit = 0;
    for (size_t i = 0; i + 8 <= out.len; i++) {
        if (memcmp(p + i, "fake.dll", 8) == 0) found_dll = 1;
        if (memcmp(p + i, "Exit\0", 5) == 0) found_exit = 1;
    }
    CHECK(found_dll);
    CHECK(found_exit);

    sbuf_free(&out);
    link_dll_free(&dll);
    link_image_free(&img);
    diag_unbind(prev);
}

static void test_pe32(void) {
    uint8_t dllbuf[0x600];
    size_t  dlllen = build_dll(dllbuf, true);
    LinkDll   dll;
    CHECK(link_dll_load_mem("fake32.dll", dllbuf, dlllen, &dll));
    CHECK(link_dll_has(&dll, "Exit"));

    LinkImage img;
    Diag    d;
    diag_init(&d, noop_sink, NULL);
    Diag *prev = diag_bind(&d);
    link_image_init(&img, 0x400000);
    img.bits = 32;

    int text = link_section_find_or_add(&img, ".text", 0x60000020u, 16, false);
    const uint8_t code[] = {0xE8, 0, 0, 0, 0};
    CHECK(link_section_append(&img, text, code, sizeof code, 16));
    int data = link_section_find_or_add(&img, ".data", 0xC0000040u, 4, false);
    const uint8_t value[] = {42, 0, 0, 0};
    CHECK(link_section_append(&img, data, value, sizeof value, 4));
    int start = link_sym_add(&img, "start", text, 0, 1, true);
    int exit = link_sym_add(&img, "Exit", -1, 0, 1, false);
    CHECK(start >= 0 && exit >= 0);
    img.syms[exit].used = true;
    CHECK(link_reloc_add(&img, text, LINK_R_REL32, 1, 0, "Exit", -1));

    CHECK(link_imports_resolve(&img, &dll, 1));
    CHECK(link_layout(&img, "start"));
    CHECK(link_import_fixup(&img));
    CHECK(link_relocs_apply(&img));

    SBuf out;
    sbuf_init(&out);
    CHECK(link_pe_build(&img, 3, &out));
    const uint8_t *p = (const uint8_t *)out.data;
    CHECK(memcmp(p + 0x40, "PE\0\0", 4) == 0);
    CHECK_I64(link_rd16(p + 0x44), 0x014C); /* i386 */
    CHECK_I64(link_rd16(p + 0x46), 3); /* .text + .data + .idata */
    CHECK_I64(link_rd16(p + 0x54), 0xE0);
    CHECK_I64(link_rd16(p + 0x56), 0x0103);
    const size_t opt = 0x58;
    CHECK_I64(link_rd16(p + opt + 0), 0x10B);
    CHECK_I64(link_rd32(p + opt + 16), 0x1000);
    CHECK_I64(link_rd32(p + opt + 24), img.secs[data].rva);
    CHECK_I64(link_rd32(p + opt + 28), 0x400000);
    CHECK_I64(link_rd32(p + opt + 92), 16);
    uint32_t imp_rva = link_rd32(p + opt + 96 + 8);
    CHECK(imp_rva != 0);
    CHECK_I64(link_rd32(p + opt + 96 + 12), 40);
    uint32_t iat_rva = link_rd32(p + opt + 96 + 12 * 8);
    CHECK(iat_rva != 0);
    CHECK_I64(link_rd32(p + opt + 96 + 12 * 8 + 4), 8);

    size_t text_off = img.size_of_headers;
    CHECK(p[text_off + 16] == 0xFF && p[text_off + 17] == 0x25);
    CHECK_I64(link_rd32(p + text_off + 18), 0x400000 + iat_rva);

    sbuf_free(&out);
    link_dll_free(&dll);
    link_image_free(&img);
    diag_unbind(prev);
}

/* ADR-0283 D2: an undefined __imp_<name> matching a DLL export resolves to
 * the .idata IAT slot with no .text thunk and the import recorded as <name>. */
typedef struct {
    char last_code[8];
} PeCapture;

static void pe_capture_sink(void *user, int level, const char *code, const char *file, int line,
                            int col, const char *message) {
    PeCapture *c = (PeCapture *)user;
    (void)file;
    (void)line;
    (void)col;
    (void)message;
    if (level > 0) {
        snprintf(c->last_code, sizeof c->last_code, "%s", code ? code : "");
    }
}

static int sec_named(const LinkImage *img, const char *name) {
    for (size_t i = 0; i < img->n_secs; i++) {
        if (strcmp(img->secs[i].name, name) == 0) {
            return (int)i;
        }
    }
    return -1;
}

static void test_imp_data_import(void) {
    uint8_t dllbuf[0x600];
    size_t dlllen = build_dll(dllbuf, false);
    LinkDll dll;
    CHECK(link_dll_load_mem("fake.dll", dllbuf, dlllen, &dll));

    LinkImage img;
    PeCapture cap = {{0}};
    Diag d;
    diag_init(&d, pe_capture_sink, &cap);
    Diag *prev = diag_bind(&d);
    link_image_init(&img, 0x140000000ull);
    img.bits = 64;

    int text = link_section_find_or_add(&img, ".text", 0x60000020u, 16, false);
    const uint8_t ret = 0xC3;
    CHECK(link_section_append(&img, text, &ret, 1, 16));
    CHECK(link_sym_add(&img, "start", text, 0, 1, true) >= 0);
    int data = link_section_find_or_add(&img, ".data", 0xC0000040u, 8, false);
    uint8_t zero8[8] = {0};
    CHECK(link_section_append(&img, data, zero8, sizeof zero8, 8));
    int imp = link_sym_add(&img, "__imp_Exit", -1, 0, 1, false);
    CHECK(imp >= 0);
    img.syms[imp].used = true;
    CHECK(link_reloc_add(&img, data, LINK_R_ADDR64, 0, 0, "__imp_Exit", -1));

    CHECK(link_imports_resolve(&img, &dll, 1));
    CHECK_I64(cap.last_code[0], 0);
    CHECK_I64(img.n_imports, 1);
    CHECK(img.imports[0].data);
    CHECK_STR(img.imports[0].name, "Exit");
    CHECK_I64(img.secs[text].size, 1); /* no 6-byte thunk appended */
    int idata = sec_named(&img, ".idata");
    CHECK(idata >= 0);
    CHECK_I64(img.syms[imp].sec, idata);
    CHECK_I64(img.syms[imp].off, img.imports[0].iat_off);

    CHECK(link_layout(&img, "start"));
    CHECK(link_import_fixup(&img));
    CHECK(link_relocs_apply(&img));
    CHECK_I64(cap.last_code[0], 0);
    uint64_t slot_va = 0x140000000ull + img.secs[idata].rva + img.imports[0].iat_off;
    CHECK(link_rd64(img.secs[data].data) == slot_va);
    CHECK_I64(img.secs[text].size, 1);
    /* The IAT slot holds the hint/name RVA (not the symbol VA). */
    CHECK(link_rd64(img.secs[idata].data + img.imports[0].iat_off) ==
          (uint64_t)(img.secs[idata].rva + img.imports[0].hintname_off));
    CHECK_STR((const char *)img.secs[idata].data + img.imports[0].hintname_off + 2, "Exit");

    SBuf out;
    sbuf_init(&out);
    CHECK(link_pe_build(&img, 3, &out));
    sbuf_free(&out);
    link_image_free(&img);

    /* __imp_ with no matching export stays LK005. */
    link_image_init(&img, 0x140000000ull);
    img.bits = 64;
    text = link_section_find_or_add(&img, ".text", 0x60000020u, 16, false);
    CHECK(link_section_append(&img, text, &ret, 1, 16));
    CHECK(link_sym_add(&img, "start", text, 0, 1, true) >= 0);
    data = link_section_find_or_add(&img, ".data", 0xC0000040u, 8, false);
    CHECK(link_section_append(&img, data, zero8, sizeof zero8, 8));
    int bad = link_sym_add(&img, "__imp_Nope", -1, 0, 1, false);
    CHECK(bad >= 0);
    img.syms[bad].used = true;
    CHECK(link_reloc_add(&img, data, LINK_R_ADDR64, 0, 0, "__imp_Nope", -1));
    CHECK(!link_imports_resolve(&img, &dll, 1));
    CHECK_STR(cap.last_code, "LK005");
    link_image_free(&img);

    link_dll_free(&dll);
    diag_unbind(prev);
}

static void test_pdata_seh(void) {
    Diag d;
    diag_init(&d, noop_sink, NULL);
    Diag *prev = diag_bind(&d);
    LinkImage img;
    link_image_init(&img, 0x140000000ull);
    img.bits = 64;

    int text = link_section_find_or_add(&img, ".text", 0x60000020u, 16, false);
    const uint8_t code[4] = {0xC3, 0x90, 0x90, 0x90};
    CHECK(link_section_append(&img, text, code, sizeof code, 16));
    CHECK(link_sym_add(&img, "start", text, 0, 1, true) >= 0);

    int xdata = link_section_find_or_add(&img, ".xdata", 0x40000040u, 4, false);
    const uint8_t xbuf[4] = {1, 0, 0, 0};
    CHECK(link_section_append(&img, xdata, xbuf, sizeof xbuf, 4));

    int pdata = link_section_find_or_add(&img, ".pdata", 0x40000040u, 4, false);
    const uint8_t pbuf[12] = {0};
    CHECK(link_section_append(&img, pdata, pbuf, sizeof pbuf, 4));
    CHECK(link_reloc_add(&img, pdata, LINK_R_ADDR32NB, 0, 0, "start", -1));
    CHECK(link_reloc_add(&img, pdata, LINK_R_ADDR32NB, 4, 4, "start", -1));
    CHECK(link_reloc_add(&img, pdata, LINK_R_ADDR32NB, 8, 0, NULL, xdata));

    int data = link_section_find_or_add(&img, ".data", 0xC0000040u, 4, false);
    const uint8_t dbuf[2] = {0};
    CHECK(link_section_append(&img, data, dbuf, sizeof dbuf, 4));
    CHECK(link_reloc_add(&img, data, LINK_R_SECTION, 0, 0, NULL, pdata));

    CHECK(link_layout(&img, "start"));
    CHECK(link_relocs_apply(&img));

    SBuf out;
    sbuf_init(&out);
    CHECK(link_pe_build(&img, 3, &out));
    const uint8_t *p = (const uint8_t *)out.data;
    const size_t opt = 0x58;
    uint32_t exc_rva = link_rd32(p + opt + 112 + 24);
    uint32_t exc_sz = link_rd32(p + opt + 112 + 28);
    CHECK_I64(exc_rva, img.secs[pdata].rva);
    CHECK_I64(exc_sz, 12);
    CHECK_I64(img.secs[pdata].flags, 0x40000040u);
    CHECK_I64(img.secs[xdata].flags, 0x40000040u);
    /* .pdata follows .text(1) and .data(2) in build_order -> 1-based index >= 3 */
    CHECK(link_rd16(img.secs[data].data) >= 3);

    sbuf_free(&out);
    link_image_free(&img);
    diag_unbind(prev);
}

/* P25-M3: a .pdata array with several RUNTIME_FUNCTION entries and two distinct
 * .xdata unwind records. The Exception Directory must expose every entry, each
 * ADDR32NB field must be relocated to the right RVA, and the build must be
 * reproducible. */
static void test_pdata_multi(void) {
    Diag d;
    diag_init(&d, noop_sink, NULL);
    Diag *prev = diag_bind(&d);
    LinkImage img;
    link_image_init(&img, 0x140000000ull);
    img.bits = 64;

    /* Three functions, 8 bytes each, in .text. */
    int text = link_section_find_or_add(&img, ".text", 0x60000020u, 16, false);
    const uint8_t code[24] = {0xC3,0,0,0,0,0,0,0, 0xC3,0,0,0,0,0,0,0,
                              0xC3,0,0,0,0,0,0,0};
    CHECK(link_section_append(&img, text, code, sizeof code, 16));
    CHECK(link_sym_add(&img, "f0", text, 0, 1, true) >= 0);
    CHECK(link_sym_add(&img, "f1", text, 8, 1, true) >= 0);
    CHECK(link_sym_add(&img, "f2", text, 16, 1, true) >= 0);

    /* Two unwind records in .xdata (4 bytes each). */
    int xdata = link_section_find_or_add(&img, ".xdata", 0x40000040u, 4, false);
    const uint8_t xbuf[8] = {1,0,0,0, 2,0,0,0};
    CHECK(link_section_append(&img, xdata, xbuf, sizeof xbuf, 4));

    /* Three 12-byte RUNTIME_FUNCTIONs: {BeginAddress, EndAddress, UnwindData}.
     * f0/f1 share xdata+0; f2 uses xdata+4. */
    int pdata = link_section_find_or_add(&img, ".pdata", 0x40000040u, 4, false);
    const uint8_t pbuf[36] = {0};
    CHECK(link_section_append(&img, pdata, pbuf, sizeof pbuf, 4));
    CHECK(link_reloc_add(&img, pdata, LINK_R_ADDR32NB, 0, 0, "f0", -1));
    CHECK(link_reloc_add(&img, pdata, LINK_R_ADDR32NB, 4, 8, "f0", -1));
    CHECK(link_reloc_add(&img, pdata, LINK_R_ADDR32NB, 8, 0, NULL, xdata));
    CHECK(link_reloc_add(&img, pdata, LINK_R_ADDR32NB, 12, 0, "f1", -1));
    CHECK(link_reloc_add(&img, pdata, LINK_R_ADDR32NB, 16, 8, "f1", -1));
    CHECK(link_reloc_add(&img, pdata, LINK_R_ADDR32NB, 20, 0, NULL, xdata));
    CHECK(link_reloc_add(&img, pdata, LINK_R_ADDR32NB, 24, 0, "f2", -1));
    CHECK(link_reloc_add(&img, pdata, LINK_R_ADDR32NB, 28, 8, "f2", -1));
    CHECK(link_reloc_add(&img, pdata, LINK_R_ADDR32NB, 32, 4, NULL, xdata));

    CHECK(link_layout(&img, "f0"));
    CHECK(link_relocs_apply(&img));

    /* Every ADDR32NB field must carry the expected RVA (base subtracted). */
    const uint8_t *pd = img.secs[pdata].data;
    CHECK_I64(link_rd32(pd + 0), img.secs[text].rva);
    CHECK_I64(link_rd32(pd + 4), img.secs[text].rva + 8);
    CHECK_I64(link_rd32(pd + 8), img.secs[xdata].rva);
    CHECK_I64(link_rd32(pd + 12), img.secs[text].rva + 8);
    CHECK_I64(link_rd32(pd + 16), img.secs[text].rva + 16);
    CHECK_I64(link_rd32(pd + 20), img.secs[xdata].rva);
    CHECK_I64(link_rd32(pd + 24), img.secs[text].rva + 16);
    CHECK_I64(link_rd32(pd + 28), img.secs[text].rva + 24);
    CHECK_I64(link_rd32(pd + 32), img.secs[xdata].rva + 4);

    SBuf out;
    sbuf_init(&out);
    CHECK(link_pe_build(&img, 3, &out));
    const uint8_t *p = (const uint8_t *)out.data;
    const size_t opt = 0x58;
    CHECK_I64(link_rd32(p + opt + 112 + 24), img.secs[pdata].rva);
    CHECK_I64(link_rd32(p + opt + 112 + 28), 36); /* all three entries */

    SBuf out2;
    sbuf_init(&out2);
    CHECK(link_pe_build(&img, 3, &out2));
    CHECK_I64(out.len, out2.len);
    CHECK(memcmp(out.data, out2.data, out.len) == 0);

    sbuf_free(&out2);
    sbuf_free(&out);
    link_image_free(&img);
    diag_unbind(prev);
}

static size_t build_coff64_obj(uint8_t *buf, const char *def_name) {
    /* Minimal COFF64 object: 1 .text section (1 byte ret=0xC3), 1 EXTERNAL sym at sec 1. */
    memset(buf, 0, 0x200);
    link_wr16(buf + 0, 0x8664); /* AMD64 */
    link_wr16(buf + 2, 1);      /* nsec = 1 */
    link_wr32(buf + 8, 0x60);   /* PointerToSymbolTable */
    link_wr32(buf + 12, 1);     /* NumberOfSymbols = 1 */
    /* Section header at 20..60 */
    memcpy(buf + 20, ".text\0\0\0", 8);
    link_wr32(buf + 20 + 16, 1);          /* SizeOfRawData = 1 */
    link_wr32(buf + 20 + 20, 0x50);       /* PointerToRawData */
    link_wr32(buf + 20 + 36, 0x60000020); /* CODE | EXECUTE | READ */
    buf[0x50] = 0xC3;
    /* Symbol at 0x60 (18 bytes); string table at 0x72 */
    size_t nlen = strlen(def_name);
    if (nlen <= 8) {
        memcpy(buf + 0x60, def_name, nlen);
    } else {
        link_wr32(buf + 0x60 + 4, 4);
        memcpy(buf + 0x72 + 4, def_name, nlen + 1);
    }
    link_wr16(buf + 0x60 + 12, 1); /* SectionNumber = 1 */
    buf[0x60 + 16] = 2;            /* IMAGE_SYM_CLASS_EXTERNAL */
    link_wr32(buf + 0x72, (uint32_t)(4 + (nlen > 8 ? nlen + 1 : 0)));
    return 0x72 + (uint32_t)(4 + (nlen > 8 ? nlen + 1 : 0));
}

static size_t build_short_import(uint8_t *buf, const char *sym, const char *dll) {
    memset(buf, 0, 0x100);
    size_t slen = strlen(sym) + 1;
    size_t dlen = strlen(dll) + 1;
    link_wr16(buf + 0, 0x0000);
    link_wr16(buf + 2, 0xFFFF);
    link_wr16(buf + 6, 0x8664); /* AMD64 */
    link_wr32(buf + 12, (uint32_t)(slen + dlen));
    link_wr16(buf + 18, (uint16_t)((1 << 2) | 0)); /* code, name */
    memcpy(buf + 20, sym, slen);
    memcpy(buf + 20 + slen, dll, dlen);
    return 20 + slen + dlen;
}

static void ar_put_hdr(SBuf *b, const char *name, size_t sz) {
    char hdr[61];
    snprintf(hdr, sizeof hdr, "%-16s0           0     0     100666  %-10zu`\n", name, sz);
    sbuf_putn(b, hdr, 60);
}

static void test_coff_lib(void) {
    Diag d;
    diag_init(&d, noop_sink, NULL);
    Diag *prev = diag_bind(&d);

    uint8_t obj[0x200], imp[0x100];
    size_t obj_len = build_coff64_obj(obj, "helper");
    size_t imp_len = build_short_import(imp, "Exit", "fake.dll");

    /* Build !<arch>\n with 1st linker member (`/`) + obj + short-import. */
    SBuf libbuf;
    sbuf_init(&libbuf);
    sbuf_putn(&libbuf, "!<arch>\n", 8);
    /* 1st linker member: 2 symbols ("helper", "Exit"). */
    uint8_t lm[4 + 8 + 7 + 5] = {0};
    lm[3] = 2;
    size_t lm_hdr_off = libbuf.len;
    ar_put_hdr(&libbuf, "/", sizeof lm);
    size_t lm_data_off = libbuf.len;
    sbuf_putn(&libbuf, (const char *)lm, sizeof lm);
    if (sizeof lm & 1) sbuf_putc(&libbuf, '\n');

    size_t obj_hdr_off = libbuf.len;
    ar_put_hdr(&libbuf, "helper.obj/", obj_len);
    sbuf_putn(&libbuf, (const char *)obj, obj_len);
    if (obj_len & 1) sbuf_putc(&libbuf, '\n');

    size_t imp_hdr_off = libbuf.len;
    ar_put_hdr(&libbuf, "fake.dll/", imp_len);
    sbuf_putn(&libbuf, (const char *)imp, imp_len);
    if (imp_len & 1) sbuf_putc(&libbuf, '\n');

    /* Patch 1st linker member BE offsets & names. */
    uint8_t *p = (uint8_t *)libbuf.data + lm_data_off;
    p[4] = (uint8_t)(obj_hdr_off >> 24);
    p[5] = (uint8_t)(obj_hdr_off >> 16);
    p[6] = (uint8_t)(obj_hdr_off >> 8);
    p[7] = (uint8_t)obj_hdr_off;
    p[8] = (uint8_t)(imp_hdr_off >> 24);
    p[9] = (uint8_t)(imp_hdr_off >> 16);
    p[10] = (uint8_t)(imp_hdr_off >> 8);
    p[11] = (uint8_t)imp_hdr_off;
    memcpy(p + 12, "helper\0Exit\0", 12);
    (void)lm_hdr_off;

    LinkLib lib;
    CHECK(link_lib_load_mem("test.lib", (const uint8_t *)libbuf.data, libbuf.len, &lib));

    LinkImage img;
    link_image_init(&img, 0x140000000ull);
    img.bits = 64;
    int text = link_section_find_or_add(&img, ".text", 0x60000020u, 16, false);
    const uint8_t code[16] = {0xE8, 0, 0, 0, 0, 0xE8, 0, 0, 0, 0, 0xC3};
    CHECK(link_section_append(&img, text, code, sizeof code, 16));
    CHECK(link_sym_add(&img, "start", text, 0, 1, true) >= 0);
    int hsym = link_sym_add(&img, "helper", -1, 0, 1, false);
    int esym = link_sym_add(&img, "Exit", -1, 0, 1, false);
    img.syms[hsym].used = true;
    img.syms[esym].used = true;
    CHECK(link_reloc_add(&img, text, LINK_R_REL32, 1, 0, "helper", -1));
    CHECK(link_reloc_add(&img, text, LINK_R_REL32, 6, 0, "Exit", -1));

    CHECK(link_lib_resolve_coff(&img, &lib, 1));
    CHECK(link_imports_resolve(&img, NULL, 0));
    CHECK_I64(img.n_imports, 1);
    CHECK(img.syms[hsym].sec >= 0);
    CHECK(img.syms[esym].sec >= 0);
    CHECK(link_layout(&img, "start"));
    CHECK(link_import_fixup(&img));
    CHECK(link_relocs_apply(&img));

    SBuf out;
    sbuf_init(&out);
    CHECK(link_pe_build(&img, 3, &out));
    sbuf_free(&out);
    sbuf_free(&libbuf);
    link_lib_free(&lib);
    link_image_free(&img);
    diag_unbind(prev);
}

/* Build a one-member COFF archive with a single first-linker-member symbol. */
static void build_one_member_lib(SBuf *libbuf, const char *member_name,
                                 const uint8_t *member, size_t mlen,
                                 const char *sym) {
    sbuf_init(libbuf);
    sbuf_putn(libbuf, "!<arch>\n", 8);
    size_t symlen = strlen(sym) + 1;
    size_t lmsz = 4 + 4 + symlen; /* BE count + 1 BE offset + NUL-terminated name */
    uint8_t lm[64] = {0};
    lm[3] = 1; /* one symbol */
    ar_put_hdr(libbuf, "/", lmsz);
    size_t lm_data = libbuf->len;
    sbuf_putn(libbuf, (const char *)lm, lmsz);
    if (lmsz & 1) sbuf_putc(libbuf, '\n');
    size_t mem_hdr = libbuf->len;
    ar_put_hdr(libbuf, member_name, mlen);
    sbuf_putn(libbuf, (const char *)member, mlen);
    if (mlen & 1) sbuf_putc(libbuf, '\n');
    /* Patch BE offset of the member and the symbol name. */
    uint8_t *p = (uint8_t *)libbuf->data + lm_data;
    p[4] = (uint8_t)(mem_hdr >> 24);
    p[5] = (uint8_t)(mem_hdr >> 16);
    p[6] = (uint8_t)(mem_hdr >> 8);
    p[7] = (uint8_t)mem_hdr;
    memcpy(p + 8, sym, symlen);
}

/* P25-M3: a static COFF object library and a separate short-import library are
 * both pulled from (n_libs=2): the object member defines "helper" and the import
 * member defines "Exit". Both calls must be relocated and the PE built. */
static void test_coff_two_libs(void) {
    Diag d;
    diag_init(&d, noop_sink, NULL);
    Diag *prev = diag_bind(&d);

    uint8_t obj[0x200], imp[0x100];
    size_t obj_len = build_coff64_obj(obj, "helper");
    size_t imp_len = build_short_import(imp, "Exit", "fake.dll");
    SBuf sta, dyn;
    build_one_member_lib(&sta, "helper.obj/", obj, obj_len, "helper");
    build_one_member_lib(&dyn, "fake.dll/", imp, imp_len, "Exit");

    LinkLib libs[2];
    CHECK(link_lib_load_mem("static.lib", (const uint8_t *)sta.data, sta.len, &libs[0]));
    CHECK(link_lib_load_mem("import.lib", (const uint8_t *)dyn.data, dyn.len, &libs[1]));

    LinkImage img;
    link_image_init(&img, 0x140000000ull);
    img.bits = 64;
    int text = link_section_find_or_add(&img, ".text", 0x60000020u, 16, false);
    const uint8_t code[16] = {0xE8,0,0,0,0, 0xE8,0,0,0,0, 0xC3};
    CHECK(link_section_append(&img, text, code, sizeof code, 16));
    CHECK(link_sym_add(&img, "start", text, 0, 1, true) >= 0);
    int hsym = link_sym_add(&img, "helper", -1, 0, 1, false);
    int esym = link_sym_add(&img, "Exit", -1, 0, 1, false);
    img.syms[hsym].used = true;
    img.syms[esym].used = true;
    CHECK(link_reloc_add(&img, text, LINK_R_REL32, 1, 0, "helper", -1));
    CHECK(link_reloc_add(&img, text, LINK_R_REL32, 6, 0, "Exit", -1));

    CHECK(link_lib_resolve_coff(&img, libs, 2));
    CHECK(link_imports_resolve(&img, NULL, 0));
    CHECK_I64(img.n_imports, 1);
    CHECK(img.syms[hsym].sec >= 0);
    CHECK(img.syms[esym].sec >= 0);
    CHECK(link_layout(&img, "start"));
    CHECK(link_import_fixup(&img));
    CHECK(link_relocs_apply(&img));

    SBuf out;
    sbuf_init(&out);
    CHECK(link_pe_build(&img, 3, &out));
    sbuf_free(&out);

    link_lib_free(&libs[0]);
    link_lib_free(&libs[1]);
    sbuf_free(&sta);
    sbuf_free(&dyn);
    link_image_free(&img);
    diag_unbind(prev);
}

/* TC-391 / ADR-0245: boundary symbols resolve from the PE layout; empty
 * .rdata/.data/.bss keep the zero-length rule at the end of .text. */
static void test_boundary_pe64(void) {
    LinkImage img;
    Diag d;
    diag_init(&d, noop_sink, NULL);
    Diag *prev = diag_bind(&d);
    link_image_init(&img, 0x140000000);
    img.coff = true; /* 模拟 COFF 输入：边界符号只在该格式合成（ADR-0245 D5） */

    int text = link_section_find_or_add(&img, ".text", 0x60000020u, 16, false);
    CHECK(text >= 0);
    uint8_t code[24] = {0};
    code[23] = 0xC3;
    CHECK(link_section_append(&img, text, code, sizeof code, 16));
    CHECK(link_sym_add(&img, "start", text, 0, 1, true) >= 0);
    CHECK(link_sym_add(&img, "__text_end", -1, 0, 1, false) >= 0);
    CHECK(link_sym_add(&img, "__bss_start", -1, 0, 1, false) >= 0);
    CHECK(link_sym_add(&img, "_end", -1, 0, 1, false) >= 0);
    CHECK(link_reloc_add(&img, text, LINK_R_ADDR64, 0, 0, "__text_end", -1));
    CHECK(link_reloc_add(&img, text, LINK_R_ADDR64, 8, 0, "__bss_start", -1));
    CHECK(link_reloc_add(&img, text, LINK_R_ADDR64, 16, 0, "_end", -1));

    CHECK(link_layout(&img, "start"));
    CHECK(link_relocs_apply(&img));
    const uint8_t *p = img.secs[text].data;
    uint64_t te = 0x140000000ull + img.secs[text].rva + img.secs[text].size;
    CHECK(link_rd64(p + 0) == te);
    CHECK(link_rd64(p + 8) == te);   /* empty .bss */
    CHECK(link_rd64(p + 16) == te);  /* _end */
    link_image_free(&img);
    diag_unbind(prev);
}

/* A user definition wins over the synthesized candidate, silently (no LK004). */
static void test_boundary_pe32_override(void) {
    LinkImage img;
    Diag d;
    diag_init(&d, noop_sink, NULL);
    Diag *prev = diag_bind(&d);
    link_image_init(&img, 0x400000);
    img.bits = 32;
    img.coff = true;

    int text = link_section_find_or_add(&img, ".text", 0x60000020u, 16, false);
    CHECK(text >= 0);
    uint8_t code[5] = {0, 0, 0, 0, 0xC3};
    CHECK(link_section_append(&img, text, code, sizeof code, 16));
    CHECK(link_sym_add(&img, "start", text, 0, 1, true) >= 0);
    CHECK(link_sym_add(&img, "__bss_start", -2, 0x1234, 1, true) >= 0);
    CHECK(link_reloc_add(&img, text, LINK_R_ADDR32, 0, 0, "__bss_start", -1));

    CHECK(link_layout(&img, "start"));
    CHECK(link_relocs_apply(&img));
    CHECK(link_rd32(img.secs[text].data + 0) == 0x1234);
    link_image_free(&img);
    diag_unbind(prev);
}

/* TC-445 / ADR-0270 Slice A: COFF short import by ordinal (NameType=0) for PE64 and PE32. */
static size_t build_short_import_ordinal(uint8_t *buf, uint16_t machine, uint16_t ordinal,
                                         const char *sym, const char *dll) {
    memset(buf, 0, 0x100);
    size_t slen = strlen(sym) + 1;
    size_t dlen = strlen(dll) + 1;
    link_wr16(buf + 0, 0x0000);
    link_wr16(buf + 2, 0xFFFF);
    link_wr16(buf + 6, machine);
    link_wr32(buf + 12, (uint32_t)(slen + dlen));
    link_wr16(buf + 16, ordinal);
    link_wr16(buf + 18, 0); /* code, IMPORT_OBJECT_ORDINAL (NameType=0) */
    memcpy(buf + 20, sym, slen);
    memcpy(buf + 20 + slen, dll, dlen);
    return 20 + slen + dlen;
}

static void test_coff_ordinal_import_pe64(void) {
    Diag d;
    diag_init(&d, noop_sink, NULL);
    Diag *prev = diag_bind(&d);

    uint8_t imp[0x100];
    size_t imp_len = build_short_import_ordinal(imp, 0x8664, 42, "OrdFn", "ord.dll");
    SBuf libbuf;
    build_one_member_lib(&libbuf, "ord.dll/", imp, imp_len, "OrdFn");

    LinkLib lib;
    CHECK(link_lib_load_mem("ord64.lib", (const uint8_t *)libbuf.data, libbuf.len, &lib));

    LinkImage img;
    link_image_init(&img, 0x140000000ull);
    img.bits = 64;
    int text = link_section_find_or_add(&img, ".text", 0x60000020u, 16, false);
    const uint8_t code[8] = {0xE8, 0, 0, 0, 0, 0xC3};
    CHECK(link_section_append(&img, text, code, sizeof code, 16));
    CHECK(link_sym_add(&img, "start", text, 0, 1, true) >= 0);
    int sym = link_sym_add(&img, "OrdFn", -1, 0, 1, false);
    img.syms[sym].used = true;
    CHECK(link_reloc_add(&img, text, LINK_R_REL32, 1, 0, "OrdFn", -1));

    CHECK(link_lib_resolve_coff(&img, &lib, 1));
    CHECK(link_imports_resolve(&img, NULL, 0));
    CHECK_I64(img.n_imports, 1);
    CHECK(img.imports[0].by_ordinal);
    CHECK_I64(img.imports[0].hint, 42);
    CHECK(link_layout(&img, "start"));
    CHECK(link_import_fixup(&img));
    CHECK(link_relocs_apply(&img));

    int idata = link_section_find_or_add(&img, ".idata", 0xC0000040u, 4, false);
    uint64_t ilt = link_rd64(img.secs[idata].data + img.imports[0].ilt_off);
    uint64_t iat = link_rd64(img.secs[idata].data + img.imports[0].iat_off);
    CHECK(ilt == (0x8000000000000000ull | 42ull));
    CHECK(iat == (0x8000000000000000ull | 42ull));

    SBuf out;
    sbuf_init(&out);
    CHECK(link_pe_build(&img, 3, &out));
    sbuf_free(&out);
    sbuf_free(&libbuf);
    link_lib_free(&lib);
    link_image_free(&img);
    diag_unbind(prev);
}

static void test_coff_ordinal_import_pe32(void) {
    Diag d;
    diag_init(&d, noop_sink, NULL);
    Diag *prev = diag_bind(&d);

    uint8_t imp[0x100];
    size_t imp_len = build_short_import_ordinal(imp, 0x014C, 7, "OrdFn32", "ord32.dll");
    SBuf libbuf;
    build_one_member_lib(&libbuf, "ord32.dll/", imp, imp_len, "OrdFn32");

    LinkLib lib;
    CHECK(link_lib_load_mem("ord32.lib", (const uint8_t *)libbuf.data, libbuf.len, &lib));

    LinkImage img;
    link_image_init(&img, 0x400000ull);
    img.bits = 32;
    int text = link_section_find_or_add(&img, ".text", 0x60000020u, 16, false);
    const uint8_t code[8] = {0xE8, 0, 0, 0, 0, 0xC3};
    CHECK(link_section_append(&img, text, code, sizeof code, 16));
    CHECK(link_sym_add(&img, "start", text, 0, 1, true) >= 0);
    int sym = link_sym_add(&img, "OrdFn32", -1, 0, 1, false);
    img.syms[sym].used = true;
    CHECK(link_reloc_add(&img, text, LINK_R_REL32, 1, 0, "OrdFn32", -1));

    CHECK(link_lib_resolve_coff(&img, &lib, 1));
    CHECK(link_imports_resolve(&img, NULL, 0));
    CHECK_I64(img.n_imports, 1);
    CHECK(img.imports[0].by_ordinal);
    CHECK_I64(img.imports[0].hint, 7);
    CHECK(link_layout(&img, "start"));
    CHECK(link_import_fixup(&img));
    CHECK(link_relocs_apply(&img));

    int idata = link_section_find_or_add(&img, ".idata", 0xC0000040u, 4, false);
    uint32_t ilt = link_rd32(img.secs[idata].data + img.imports[0].ilt_off);
    uint32_t iat = link_rd32(img.secs[idata].data + img.imports[0].iat_off);
    CHECK(ilt == (0x80000000u | 7u));
    CHECK(iat == (0x80000000u | 7u));

    SBuf out;
    sbuf_init(&out);
    CHECK(link_pe_build(&img, 3, &out));
    sbuf_free(&out);
    sbuf_free(&libbuf);
    link_lib_free(&lib);
    link_image_free(&img);
    diag_unbind(prev);
}

static void run_tests(void) {
    test_plain_pe();
    test_import();
    test_imp_data_import();
    test_pe32();
    test_pdata_seh();
    test_pdata_multi();
    test_coff_lib();
    test_coff_two_libs();
    test_coff_ordinal_import_pe64();
    test_coff_ordinal_import_pe32();
    test_boundary_pe64();
    test_boundary_pe32_override();
}

TEST_MAIN()
