/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* tatum-link Mach-O 动态链接单元测试（TC-310）：假 dylib 导出、
 * __stubs/__got、绑定 opcodes 与错误路径。 */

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

/* dylib：__TEXT,__text 导出 _puts（函数），__DATA,__data 导出 _value。 */
static size_t build_dylib(uint8_t *buf, size_t cap) {
    memset(buf, 0, cap);
    put32(buf + 0, 0xFEEDFACFu);
    put32(buf + 4, 0x01000007u);
    put32(buf + 8, 3);
    put32(buf + 12, 6);
    put32(buf + 16, 2);
    put32(buf + 20, 256);

    uint8_t *seg = buf + 32;
    put32(seg + 0, 0x19);
    put32(seg + 4, 232);
    put64(seg + 24, 0);
    put64(seg + 32, 24);
    put64(seg + 40, 288);
    put64(seg + 48, 24);
    put32(seg + 56, 5);
    put32(seg + 60, 5);
    put32(seg + 64, 2);

    uint8_t *s0 = seg + 72;
    memcpy(s0 + 0, "__text", 6);
    memcpy(s0 + 16, "__TEXT", 6);
    put64(s0 + 40, 16);
    put32(s0 + 48, 288);
    put32(s0 + 52, 4);
    put32(s0 + 64, 0x80000400u);

    uint8_t *s1 = s0 + 80;
    memcpy(s1 + 0, "__data", 6);
    memcpy(s1 + 16, "__DATA", 6);
    put64(s1 + 32, 16);
    put64(s1 + 40, 8);
    put32(s1 + 48, 304);
    put32(s1 + 52, 3);
    put32(s1 + 64, 0);

    uint8_t *symcmd = buf + 264;
    put32(symcmd + 0, 2);
    put32(symcmd + 4, 24);
    put32(symcmd + 8, 312);
    put32(symcmd + 12, 2);
    put32(symcmd + 16, 344);
    put32(symcmd + 20, 14);

    uint8_t *sym = buf + 312;
    put32(sym + 0, 1);
    sym[4] = 0x0F;
    sym[5] = 1;
    put32(sym + 16, 7);
    sym[20] = 0x0F;
    sym[21] = 2;
    memcpy(buf + 344, "\0_puts\0_value\0", 14);
    return 358;
}

static int sec_of(const LinkImage *img, const char *name) {
    for (size_t i = 0; i < img->n_secs; i++) {
        if (strcmp(img->secs[i].name, name) == 0) {
            return (int)i;
        }
    }
    return -1;
}

/* 造一个只有一个 call 的最小链接输入；sym 为未定义引用。 */
static void make_image(LinkImage *img, const char *sym, bool with_reloc) {
    link_image_init(img, 0x100000000ull);
    int text = link_section_find_or_add(img, ".text", 0x4, 16, false);
    const uint8_t code[6] = {0xE8, 0, 0, 0, 0, 0xC3};
    link_section_append(img, text, code, sizeof code, 16);
    link_sym_add(img, "_start", text, 0, 1, true);
    int s = link_sym_add(img, sym, -1, 0, 1, false);
    img->syms[s].used = true;
    if (with_reloc) {
        link_reloc_add(img, text, LINK_R_PC32, 1, -4, sym, -1);
    }
}

static void test_exports(void) {
    uint8_t dyl[4096];
    size_t len = build_dylib(dyl, sizeof dyl);
    LinkMachLib lib;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    CHECK(link_macho_lib_load_mem("libSystem.B.dylib", dyl, len, &lib));
    int type = 0;
    CHECK(link_macho_lib_has(&lib, "_puts", &type));
    CHECK_I64(type, 2);
    CHECK(link_macho_lib_has(&lib, "_value", &type));
    CHECK_I64(type, 1);
    CHECK(!link_macho_lib_has(&lib, "_nope", NULL));
    link_macho_lib_free(&lib);

    uint8_t bad[32] = {0};
    CHECK(!link_macho_lib_load_mem("bad.dylib", bad, sizeof bad, &lib));
    CHECK_STR(cap.last_code, "LK019");
    link_macho_lib_free(&lib);
    diag_unbind(prev);
}

static void test_import_ok(void) {
    uint8_t dyl[4096];
    size_t dlen = build_dylib(dyl, sizeof dyl);
    LinkMachLib lib;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);
    CHECK(link_macho_lib_load_mem("libSystem.B.dylib", dyl, dlen, &lib));

    LinkImage img;
    make_image(&img, "_puts", true);
    CHECK(link_macho_imports_resolve(&img, &lib, 1));
    int stubs = sec_of(&img, ".stubs");
    int got = sec_of(&img, ".got");
    CHECK(stubs >= 0 && got >= 0);
    CHECK_I64(img.secs[stubs].size, 6);
    CHECK_I64(img.secs[got].size, 8);
    CHECK_I64(img.n_imports, 1);
    int ps = link_sym_find(&img, "_puts");
    CHECK(ps >= 0 && img.syms[ps].sec == stubs);

    CHECK(link_macho_layout(&img, "_start"));
    CHECK(link_macho_fixup(&img));
    CHECK(link_macho_relocs_apply(&img));
    CHECK_I64(cap.errors, 0);

    int32_t call;
    memcpy(&call, img.secs[sec_of(&img, ".text")].data + 1, 4);
    CHECK_I64(call, (int64_t)img.secs[stubs].rva -
                        (int64_t)img.secs[sec_of(&img, ".text")].rva - 5);

    CHECK(img.bind_size > 0 && img.bind_data);
    CHECK_I64(img.bind_data[0], 0x11); /* SET_DYLIB_ORDINAL_IMM 1 */
    CHECK_I64(img.bind_data[1], 0x40); /* SET_SYMBOL_TRAILING_FLAGS_IMM */
    CHECK(memcmp(img.bind_data + 2, "_puts", 5) == 0);
    CHECK_I64(img.bind_data[2 + 6], 0x51); /* SET_TYPE_IMM(POINTER) */
    CHECK_I64(img.bind_data[2 + 7], 0x72); /* SET_SEGMENT_AND_OFFSET_ULEB */
    CHECK_I64(img.bind_data[img.bind_size - 1], 0x00); /* DONE */

    SBuf out;
    sbuf_init(&out);
    CHECK(link_macho_build(&img, &out));
    const uint8_t *b = (const uint8_t *)out.data;
    bool saw_dylib = false, saw_info = false;
    uint32_t off = 32;
    for (uint32_t c = 0; c < link_rd32(b + 16); c++) {
        uint32_t cmd = link_rd32(b + off);
        uint32_t cmdsize = link_rd32(b + off + 4);
        if (cmd == 0x0C) {
            saw_dylib = true;
            const char *n = (const char *)(b + off + link_rd32(b + off + 8));
            CHECK_STR(n, "libSystem.B.dylib");
        } else if (cmd == 0x80000022u) {
            saw_info = true;
            CHECK(link_rd32(b + off + 16) > 0);
            CHECK(link_rd32(b + off + 16) < img.sig_off);
            CHECK(link_rd32(b + off + 20) == img.bind_size);
        }
        off += cmdsize;
    }
    CHECK(saw_dylib && saw_info);
    sbuf_free(&out);

    link_image_free(&img);
    link_macho_lib_free(&lib);
    diag_unbind(prev);
}

static void test_data_import(void) {
    uint8_t dyl[4096];
    size_t dlen = build_dylib(dyl, sizeof dyl);
    LinkMachLib lib;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);
    CHECK(link_macho_lib_load_mem("libSystem.B.dylib", dyl, dlen, &lib));

    /* ADR-0283 D4: an OBJECT export gets a __got pointer slot, no __stubs. */
    LinkImage img;
    make_image(&img, "_value", false);
    CHECK(link_macho_imports_resolve(&img, &lib, 1));
    CHECK_I64(cap.errors, 0);
    int got = sec_of(&img, ".got");
    CHECK(got >= 0);
    CHECK(sec_of(&img, ".stubs") < 0);
    CHECK_I64(img.secs[got].size, 8);
    CHECK_I64(img.n_imports, 1);
    CHECK(img.imports[0].data);
    int vs = link_sym_find(&img, "_value");
    CHECK(vs >= 0 && img.syms[vs].sec == got && img.syms[vs].off == 0);

    CHECK(link_macho_layout(&img, "_start"));
    CHECK(link_macho_fixup(&img));
    CHECK(link_macho_relocs_apply(&img));
    CHECK_I64(cap.errors, 0);
    CHECK(img.bind_size > 0 && img.bind_data);
    CHECK_I64(img.bind_data[0], 0x11);
    CHECK_I64(img.bind_data[1], 0x40);
    CHECK(memcmp(img.bind_data + 2, "_value", 6) == 0);
    CHECK_I64(img.bind_data[2 + 7], 0x51); /* POINTER */
    SBuf out;
    sbuf_init(&out);
    CHECK(link_macho_build(&img, &out));
    sbuf_free(&out);
    link_image_free(&img);

    /* TLS export (type 3) stays LK017. */
    static const char tbd[] =
        "--- !tapi-tbd\n"
        "tbd-version: 4\n"
        "targets: [ x86_64-macos ]\n"
        "install-name: '/usr/lib/libSystem.B.dylib'\n"
        "exports:\n"
        "  - targets: [ x86_64-macos ]\n"
        "    thread-local: [ _tls_slot ]\n";
    LinkMachLib tlib;
    CHECK(link_macho_lib_load_mem("libSystem.B.tbd", (const uint8_t *)tbd, strlen(tbd),
                                  &tlib));
    make_image(&img, "_tls_slot", true);
    CHECK(!link_macho_imports_resolve(&img, &tlib, 1));
    CHECK_STR(cap.last_code, "LK017");
    link_image_free(&img);
    link_macho_lib_free(&tlib);
    link_macho_lib_free(&lib);
    diag_unbind(prev);
}

static void test_missing_export(void) {
    uint8_t dyl[4096];
    size_t dlen = build_dylib(dyl, sizeof dyl);
    LinkMachLib lib;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);
    CHECK(link_macho_lib_load_mem("libSystem.B.dylib", dyl, dlen, &lib));

    LinkImage img;
    make_image(&img, "_nope", false);
    CHECK(!link_macho_imports_resolve(&img, &lib, 1));
    CHECK_STR(cap.last_code, "LK020");
    link_image_free(&img);
    link_macho_lib_free(&lib);
    diag_unbind(prev);
}

static void test_tbd_v3_stub(void) {
    static const char tbd[] =
        "--- !tapi-tbd-v3\n"
        "archs:           [ x86_64 ]\n"
        "install-name:    '/usr/lib/libSystem.B.dylib'\n"
        "exports:\n"
        "  - archs:           [ x86_64 ]\n"
        "    re-exports:      [ '/usr/lib/system/libcache.dylib',\n"
        "                       '/usr/lib/system/libsystem_c.dylib' ]\n"
        "    symbols:         [ _exit, '$ld$hide$os10.15$_foo', _puts ]\n";
    LinkMachLib lib;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    CHECK(link_macho_lib_load_mem("libSystem.B.tbd", (const uint8_t *)tbd,
                                  strlen(tbd), &lib));
    CHECK_STR(lib.name, "/usr/lib/libSystem.B.dylib");
    int type = 0;
    CHECK(link_macho_lib_has(&lib, "_exit", &type));
    CHECK_I64(type, 2);
    CHECK(link_macho_lib_has(&lib, "_puts", &type));
    CHECK_I64(type, 2);
    CHECK(!link_macho_lib_has(&lib, "$ld$hide$os10.15$_foo", NULL));
    CHECK(!link_macho_lib_has(&lib, "R8289209$_close", NULL));
    CHECK_I64(cap.errors, 0);

    LinkImage img;
    make_image(&img, "_exit", true);
    CHECK(link_macho_imports_resolve(&img, &lib, 1));
    CHECK_I64(img.n_imports, 1);
    link_image_free(&img);
    link_macho_lib_free(&lib);
    diag_unbind(prev);
}

static void test_tbd_v4_and_data(void) {
    static const char tbd[] =
        "--- !tapi-tbd\n"
        "tbd-version: 4\n"
        "targets: [ x86_64-macos, arm64-macos ]\n"
        "install-name: '/usr/lib/libSystem.B.dylib'\n"
        "exports:\n"
        "  - targets: [ x86_64-macos ]\n"
        "    symbols: [ _exit, _puts ]\n"
        "    data: [ _errno, _environ ]\n"
        "    thread-local: [ _tls_slot ]\n";
    LinkMachLib lib;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    CHECK(link_macho_lib_load_mem("libSystem.B.tbd", (const uint8_t *)tbd,
                                  strlen(tbd), &lib));
    CHECK_STR(lib.name, "/usr/lib/libSystem.B.dylib");
    int type = 0;
    CHECK(link_macho_lib_has(&lib, "_exit", &type));
    CHECK_I64(type, 2);
    CHECK(link_macho_lib_has(&lib, "_errno", &type));
    CHECK_I64(type, 1);
    CHECK(link_macho_lib_has(&lib, "_tls_slot", &type));
    CHECK_I64(type, 3);

    /* ADR-0283 D4: data export accepted; TLS export stays LK017. */
    LinkImage img;
    make_image(&img, "_errno", true);
    CHECK(link_macho_imports_resolve(&img, &lib, 1));
    CHECK_I64(cap.errors, 0);
    CHECK_I64(img.n_imports, 1);
    CHECK(img.imports[0].data);
    link_image_free(&img);

    make_image(&img, "_tls_slot", true);
    CHECK(!link_macho_imports_resolve(&img, &lib, 1));
    CHECK_STR(cap.last_code, "LK017");
    link_image_free(&img);
    link_macho_lib_free(&lib);
    diag_unbind(prev);
}

static void test_tbd_malformed(void) {
    static const char tbd[] =
        "--- !tapi-tbd-v3\n"
        "install-name: '/usr/lib/libSystem.B.dylib'\n"
        "exports:\n";
    LinkMachLib lib;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    CHECK(!link_macho_lib_load_mem("libSystem.B.tbd", (const uint8_t *)tbd,
                                   strlen(tbd), &lib));
    CHECK_STR(cap.last_code, "LK019");
    link_macho_lib_free(&lib);
    diag_unbind(prev);
}

static void run_tests(void) {
    test_exports();
    test_import_ok();
    test_data_import();
    test_missing_export();
    test_tbd_v3_stub();
    test_tbd_v4_and_data();
    test_tbd_malformed();
}

TEST_MAIN()
