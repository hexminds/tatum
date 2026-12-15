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
static void put64(uint8_t *p, uint64_t v) {
    put32(p, (uint32_t)v);
    put32(p + 4, (uint32_t)(v >> 32));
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

static void test_pdata_seh(void) {
    Diag d;
    diag_init(&d, noop_sink, NULL);
    Diag *prev = diag_bind(&d);
    LinkImage img;
    link_image_init(&img, 0x140000000ull);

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

static void run_tests(void) {
    test_plain_pe();
    test_import();
    test_pe32();
    test_pdata_seh();
}

TEST_MAIN()
