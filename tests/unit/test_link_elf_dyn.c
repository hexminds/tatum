/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* tatum-link ELF64 动态库导出与 .dynamic/.rela.plt 单元测试（TC-309）。 */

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
    uint8_t     bind;
    uint8_t     type;
    uint16_t    shndx;
} DSym;

static int sec_index(const LinkImage *img, const char *name) {
    for (size_t i = 0; i < img->n_secs; i++) {
        if (strcmp(img->secs[i].name, name) == 0) {
            return (int)i;
        }
    }
    return -1;
}

/* 生成只含 .dynsym/.dynstr 的 ET_DYN（无程序头）。 */
static size_t build_etdyn(uint8_t *buf, const DSym *syms, size_t nsyms) {
    memset(buf, 0, 2048);
    size_t nsym_all = nsyms + 1;
    size_t dynsym_off = 64;
    size_t dynsym_size = nsym_all * 24;
    size_t dynstr_off = dynsym_off + dynsym_size;
    uint32_t *name_off =
        (uint32_t *)tatum_xmalloc(nsym_all * sizeof *name_off);
    uint32_t cur = 1;
    name_off[0] = 0;
    for (size_t i = 0; i < nsyms; i++) {
        name_off[i + 1] = cur;
        cur += (uint32_t)strlen(syms[i].name) + 1;
    }
    size_t dynstr_size = cur;
    size_t shstr_off = dynstr_off + dynstr_size;
    uint32_t name_dynsym = 1;
    uint32_t name_dynstr = name_dynsym + 8;  /* ".dynsym\0" */
    uint32_t name_shstr = name_dynstr + 8;   /* ".dynstr\0" */
    size_t shstr_size = name_shstr + 10;     /* ".shstrtab\0" */
    size_t shoff = align8(shstr_off + shstr_size);

    buf[0] = 0x7F;
    buf[1] = 'E';
    buf[2] = 'L';
    buf[3] = 'F';
    buf[4] = 2;
    buf[5] = 1;
    buf[6] = 1;
    put16(buf + 16, 3);  /* ET_DYN */
    put16(buf + 18, 62); /* EM_X86_64 */
    put32(buf + 20, 1);
    put64(buf + 40, shoff);
    put16(buf + 52, 64);
    put16(buf + 58, 64);
    put16(buf + 60, 4);
    put16(buf + 62, 3);

    for (size_t i = 0; i < nsyms; i++) {
        uint8_t *p = buf + dynsym_off + (i + 1) * 24;
        put32(p, name_off[i + 1]);
        p[4] = (uint8_t)((syms[i].bind << 4) | syms[i].type);
        put16(p + 6, syms[i].shndx);
    }
    for (size_t i = 0; i < nsyms; i++) {
        strcpy((char *)buf + dynstr_off + name_off[i + 1], syms[i].name);
    }
    char *ss = (char *)buf + shstr_off;
    ss[0] = '\0';
    strcpy(ss + name_dynsym, ".dynsym");
    strcpy(ss + name_dynstr, ".dynstr");
    strcpy(ss + name_shstr, ".shstrtab");

    uint8_t *sh = buf + shoff;
    /* [1] .dynsym */
    put32(sh + 64 + 0, name_dynsym);
    put32(sh + 64 + 4, 11);
    put64(sh + 64 + 24, dynsym_off);
    put64(sh + 64 + 32, dynsym_size);
    put32(sh + 64 + 40, 2); /* sh_link = .dynstr */
    put32(sh + 64 + 44, 1);
    put64(sh + 64 + 48, 8);
    put64(sh + 64 + 56, 24);
    /* [2] .dynstr */
    put32(sh + 128 + 0, name_dynstr);
    put32(sh + 128 + 4, 3);
    put64(sh + 128 + 24, dynstr_off);
    put64(sh + 128 + 32, dynstr_size);
    put64(sh + 128 + 48, 1);
    /* [3] .shstrtab */
    put32(sh + 192 + 0, name_shstr);
    put32(sh + 192 + 4, 3);
    put64(sh + 192 + 24, shstr_off);
    put64(sh + 192 + 32, shstr_size);
    put64(sh + 192 + 48, 1);

    free(name_off);
    return shoff + 4 * 64;
}

/* 生成只含 .dynsym/.dynstr 的 ELF32 ET_DYN（无程序头）。 */
static size_t build_etdyn32(uint8_t *buf, const DSym *syms, size_t nsyms) {
    memset(buf, 0, 2048);
    size_t nsym_all = nsyms + 1;
    size_t dynsym_off = 52;
    size_t dynsym_size = nsym_all * 16;
    size_t dynstr_off = dynsym_off + dynsym_size;
    uint32_t *name_off =
        (uint32_t *)tatum_xmalloc(nsym_all * sizeof *name_off);
    uint32_t cur = 1;
    name_off[0] = 0;
    for (size_t i = 0; i < nsyms; i++) {
        name_off[i + 1] = cur;
        cur += (uint32_t)strlen(syms[i].name) + 1;
    }
    size_t dynstr_size = cur;
    size_t shstr_off = dynstr_off + dynstr_size;
    uint32_t name_dynsym = 1;
    uint32_t name_dynstr = name_dynsym + 8;
    uint32_t name_shstr = name_dynstr + 8;
    size_t shstr_size = name_shstr + 10;
    size_t shoff = (shstr_off + shstr_size + 3) & ~(size_t)3;

    buf[0] = 0x7F;
    buf[1] = 'E';
    buf[2] = 'L';
    buf[3] = 'F';
    buf[4] = 1;
    buf[5] = 1;
    buf[6] = 1;
    put16(buf + 16, 3); /* ET_DYN */
    put16(buf + 18, 3); /* EM_386 */
    put32(buf + 20, 1);
    put32(buf + 32, (uint32_t)shoff);
    put16(buf + 40, 52);
    put16(buf + 46, 40);
    put16(buf + 48, 4);
    put16(buf + 50, 3);

    for (size_t i = 0; i < nsyms; i++) {
        uint8_t *p = buf + dynsym_off + (i + 1) * 16;
        put32(p, name_off[i + 1]);
        p[12] = (uint8_t)((syms[i].bind << 4) | syms[i].type);
        put16(p + 14, syms[i].shndx);
    }
    for (size_t i = 0; i < nsyms; i++) {
        strcpy((char *)buf + dynstr_off + name_off[i + 1], syms[i].name);
    }
    char *ss = (char *)buf + shstr_off;
    ss[0] = '\0';
    strcpy(ss + name_dynsym, ".dynsym");
    strcpy(ss + name_dynstr, ".dynstr");
    strcpy(ss + name_shstr, ".shstrtab");

    uint8_t *sh = buf + shoff;
    put32(sh + 40 + 0, name_dynsym);
    put32(sh + 40 + 4, 11);
    put32(sh + 40 + 16, (uint32_t)dynsym_off);
    put32(sh + 40 + 20, (uint32_t)dynsym_size);
    put32(sh + 40 + 24, 2);
    put32(sh + 40 + 28, 1);
    put32(sh + 40 + 32, 4);
    put32(sh + 40 + 36, 16);
    put32(sh + 80 + 0, name_dynstr);
    put32(sh + 80 + 4, 3);
    put32(sh + 80 + 16, (uint32_t)dynstr_off);
    put32(sh + 80 + 20, (uint32_t)dynstr_size);
    put32(sh + 80 + 32, 1);
    put32(sh + 120 + 0, name_shstr);
    put32(sh + 120 + 4, 3);
    put32(sh + 120 + 16, (uint32_t)shstr_off);
    put32(sh + 120 + 20, (uint32_t)shstr_size);
    put32(sh + 120 + 32, 1);

    free(name_off);
    return shoff + 4 * 40;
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

static void make_used(LinkImage *img, const char *name) {
    int idx = link_sym_add(img, name, -1, 0, 1, false);
    CHECK(idx >= 0);
    if (idx >= 0) {
        img->syms[idx].used = true;
    }
}

static void test_lib_load(void) {
    uint8_t buf[2048];
    const DSym syms[] = {
        {"puts", 1, 2, 1}, {"data_sym", 1, 1, 1}, {"hidden", 0, 2, 1}};
    size_t len = build_etdyn(buf, syms, 3);
    LinkElfLib lib;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    CHECK(link_elf_lib_load_mem("libfake.so", buf, len, &lib));
    CHECK_STR(lib.name, "libfake.so");
    int type = 0;
    CHECK(link_elf_lib_has(&lib, "puts", &type));
    CHECK_I64(type, 2);
    CHECK(link_elf_lib_has(&lib, "data_sym", &type));
    CHECK_I64(type, 1);
    CHECK(!link_elf_lib_has(&lib, "hidden", NULL));
    CHECK(!link_elf_lib_has(&lib, "nope", NULL));
    CHECK_I64(cap.errors, 0);
    link_elf_lib_free(&lib);

    /* 非 ET_DYN。 */
    buf[16] = 1;
    CHECK(!link_elf_lib_load_mem("bad.so", buf, len, &lib));
    CHECK_STR(cap.last_code, "LK014");
    link_elf_lib_free(&lib);
    diag_unbind(prev);
}

static void test_dynamic_output(void) {
    uint8_t buf[2048];
    const DSym syms[] = {{"puts", 1, 2, 1}};
    size_t len = build_etdyn(buf, syms, 1);
    LinkElfLib lib;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);
    CHECK(link_elf_lib_load_mem("libfake.so", buf, len, &lib));

    LinkImage img;
    link_image_init(&img, 0x400000);
    make_used(&img, "puts");
    CHECK(link_elf_imports_resolve(&img, &lib, 1));
    CHECK_I64(img.n_imports, 1);
    CHECK_I64(img.n_needed, 1);
    CHECK_STR(img.needed[0], "libfake.so");
    int plt = sec_index(&img, ".plt");
    CHECK(plt >= 0);
    CHECK_I64(img.secs[plt].size, 6);
    CHECK_I64(img.imports[0].thunk_off, 0);

    CHECK(link_elf_layout(&img, "puts", "/lib64/ld-linux-x86-64.so.2"));
    CHECK(link_elf_fixup(&img));
    CHECK_I64(cap.errors, 0);

    int got = sec_index(&img, ".got.plt");
    int dynsym = sec_index(&img, ".dynsym");
    int dynstr = sec_index(&img, ".dynstr");
    int rela = sec_index(&img, ".rela.plt");
    int dyn = sec_index(&img, ".dynamic");
    int interp = sec_index(&img, ".interp");
    CHECK(got >= 0 && dynsym >= 0 && dynstr >= 0 && rela >= 0 && dyn >= 0);
    CHECK(interp >= 0);
    CHECK_I64(img.secs[interp].size,
              (int64_t)strlen("/lib64/ld-linux-x86-64.so.2") + 1);

    /* .dynstr / .dynsym */
    CHECK_STR((const char *)img.secs[dynstr].data + 1, "puts");
    const uint8_t *de = img.secs[dynsym].data + 24;
    CHECK_I64(link_rd32(de + 0), 1);
    CHECK_I64(de[4], 0x12);
    CHECK_I64(link_rd16(de + 6), 0);

    /* .rela.plt */
    const uint8_t *re = img.secs[rela].data;
    CHECK(link_rd64(re + 0) == 0x400000 + img.secs[got].rva + 24);
    CHECK(link_rd64(re + 8) == (((uint64_t)1 << 32) | 7));
    CHECK(link_rd64(re + 16) == 0);

    /* PLT 桩：FF 25 disp32，指向 GOT 槽。 */
    const uint8_t *pt = img.secs[plt].data;
    CHECK_I64(pt[0], 0xFF);
    CHECK_I64(pt[1], 0x25);
    int64_t disp = (int32_t)link_rd32(pt + 2);
    int64_t want = (int64_t)(0x400000 + img.secs[got].rva + 24) -
                   (int64_t)(0x400000 + img.secs[plt].rva + 6);
    CHECK_I64(disp, want);

    /* .dynamic 里应有 DT_NEEDED、DT_STRTAB、DT_SYMTAB、DT_JMPREL、DT_BIND_NOW。 */
    bool seen_needed = false, seen_strtab = false, seen_symtab = false,
         seen_jmprel = false, seen_now = false, seen_null = false;
    const uint8_t *dy = img.secs[dyn].data;
    for (size_t off = 0; off + 16 <= img.secs[dyn].size; off += 16) {
        uint64_t tag = link_rd64(dy + off);
        uint64_t val = link_rd64(dy + off + 8);
        if (tag == 0) {
            seen_null = true;
            break;
        }
        if (tag == 1) {
            seen_needed = true;
            CHECK(val >= 1 && val < img.secs[dynstr].size);
            CHECK_STR((const char *)img.secs[dynstr].data + val, "libfake.so");
        } else if (tag == 5) {
            seen_strtab = true;
            CHECK(val == 0x400000 + img.secs[dynstr].rva);
        } else if (tag == 6) {
            seen_symtab = true;
            CHECK(val == 0x400000 + img.secs[dynsym].rva);
        } else if (tag == 23) {
            seen_jmprel = true;
            CHECK(val == 0x400000 + img.secs[rela].rva);
        } else if (tag == 24) {
            seen_now = true;
        }
    }
    CHECK(seen_needed && seen_strtab && seen_symtab && seen_jmprel &&
          seen_now && seen_null);

    SBuf a, b;
    sbuf_init(&a);
    sbuf_init(&b);
    CHECK(link_elf_build(&img, &a));
    CHECK(link_elf_build(&img, &b));
    CHECK(a.len == b.len && memcmp(a.data, b.data, a.len) == 0);
    sbuf_free(&a);
    sbuf_free(&b);

    link_image_free(&img);
    link_elf_lib_free(&lib);
    diag_unbind(prev);
}

static void test_resolve_errors(void) {
    uint8_t buf[2048];
    const DSym syms[] = {{"puts", 1, 2, 1}, {"data_sym", 1, 1, 1}};
    size_t len = build_etdyn(buf, syms, 2);
    LinkElfLib lib;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);
    CHECK(link_elf_lib_load_mem("libfake.so", buf, len, &lib));

    LinkImage img;
    link_image_init(&img, 0x400000);
    make_used(&img, "missing");
    CHECK(!link_elf_imports_resolve(&img, &lib, 1));
    CHECK_STR(cap.last_code, "LK015");
    link_image_free(&img);

    link_image_init(&img, 0x400000);
    make_used(&img, "data_sym");
    CHECK(!link_elf_imports_resolve(&img, &lib, 1));
    CHECK_STR(cap.last_code, "LK017");
    link_image_free(&img);

    link_elf_lib_free(&lib);
    diag_unbind(prev);
}

static void test_dynamic_output32(void) {
    uint8_t buf[2048];
    const DSym syms[] = {{"puts", 1, 2, 1}};
    size_t len = build_etdyn32(buf, syms, 1);
    LinkElfLib lib;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);
    CHECK(link_elf_lib_load_mem("libfake.so", buf, len, &lib));
    CHECK(link_elf_lib_has(&lib, "puts", NULL));

    LinkImage img;
    link_image_init(&img, 0x08048000);
    img.bits = 32;
    make_used(&img, "puts");
    CHECK(link_elf_imports_resolve(&img, &lib, 1));
    CHECK_I64(img.n_imports, 1);
    CHECK_I64(img.n_needed, 1);
    int plt = sec_index(&img, ".plt");
    CHECK(plt >= 0);
    CHECK_I64(img.secs[plt].size, 6);
    CHECK_I64(img.imports[0].thunk_off, 0);
    CHECK_I64(img.imports[0].iat_off, 12);

    CHECK(link_elf_layout(&img, "puts", "/lib/ld-linux.so.2"));
    CHECK(link_elf_fixup(&img));
    CHECK_I64(cap.errors, 0);

    int got = sec_index(&img, ".got.plt");
    int dynsym = sec_index(&img, ".dynsym");
    int dynstr = sec_index(&img, ".dynstr");
    int rel = sec_index(&img, ".rel.plt");
    int dyn = sec_index(&img, ".dynamic");
    int interp = sec_index(&img, ".interp");
    CHECK(got >= 0 && dynsym >= 0 && dynstr >= 0 && rel >= 0 && dyn >= 0);
    CHECK(interp >= 0);
    CHECK(sec_index(&img, ".rela.plt") < 0);
    CHECK_I64(img.secs[got].size, 16);
    CHECK_I64(img.secs[dynsym].size, 32);
    CHECK_I64(img.secs[rel].size, 8);
    CHECK_I64(img.secs[dyn].size, 96);
    CHECK_STR((const char *)img.secs[dynstr].data + 1, "puts");

    const uint8_t *de = img.secs[dynsym].data + 16;
    CHECK_I64(link_rd32(de + 0), 1);
    CHECK_I64(link_rd32(de + 4), 0);
    CHECK_I64(link_rd32(de + 8), 0);
    CHECK_I64(de[12], 0x12);
    CHECK_I64(link_rd16(de + 14), 0);

    uint32_t slot = 0x08048000u + img.secs[got].rva + 12;
    const uint8_t *re = img.secs[rel].data;
    CHECK_I64(link_rd32(re + 0), slot);
    CHECK_I64(link_rd32(re + 4), (1u << 8) | 7);
    const uint8_t *pt = img.secs[plt].data;
    CHECK_I64(pt[0], 0xFF);
    CHECK_I64(pt[1], 0x25);
    CHECK_I64(link_rd32(pt + 2), slot);

    bool seen_needed = false, seen_syment = false, seen_pltrel = false,
         seen_jmprel = false, seen_now = false, seen_null = false;
    const uint8_t *dy = img.secs[dyn].data;
    for (size_t off = 0; off + 8 <= img.secs[dyn].size; off += 8) {
        uint32_t tag = link_rd32(dy + off);
        uint32_t val = link_rd32(dy + off + 4);
        if (tag == 0) {
            seen_null = true;
            break;
        }
        if (tag == 1) {
            seen_needed = true;
            CHECK_STR((const char *)img.secs[dynstr].data + val, "libfake.so");
        } else if (tag == 11) {
            seen_syment = true;
            CHECK_I64(val, 16);
        } else if (tag == 20) {
            seen_pltrel = true;
            CHECK_I64(val, 17);
        } else if (tag == 23) {
            seen_jmprel = true;
            CHECK_I64(val, 0x08048000u + img.secs[rel].rva);
        } else if (tag == 24) {
            seen_now = true;
        }
    }
    CHECK(seen_needed && seen_syment && seen_pltrel && seen_jmprel &&
          seen_now && seen_null);

    SBuf a, b;
    sbuf_init(&a);
    sbuf_init(&b);
    CHECK(link_elf_build(&img, &a));
    CHECK(link_elf_build(&img, &b));
    CHECK(a.len == b.len && memcmp(a.data, b.data, a.len) == 0);
    const uint8_t *e = (const uint8_t *)a.data;
    CHECK(e[4] == 1);
    CHECK_I64(link_rd16(e + 16), 2);
    CHECK_I64(link_rd16(e + 18), 3);
    sbuf_free(&a);
    sbuf_free(&b);

    link_image_free(&img);
    link_elf_lib_free(&lib);
    diag_unbind(prev);
}

/* ADR-0283 D3: an STT_OBJECT export referenced only through GOTPCREL becomes
 * a .got slot filled by R_X86_64_GLOB_DAT; the slot stays zero in the file. */
static void test_data_import_got(void) {
    uint8_t buf[2048];
    const DSym syms[] = {
        {"data_sym", 1, 1, 1}, {"tls_sym", 1, 6, 1}, {"puts", 1, 2, 1}};
    size_t len = build_etdyn(buf, syms, 3);
    LinkElfLib lib;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);
    CHECK(link_elf_lib_load_mem("libfake.so", buf, len, &lib));

    LinkImage img;
    link_image_init(&img, 0x400000);
    img.bits = 64;
    int text = link_section_find_or_add(&img, ".text", 6, 16, false);
    uint8_t code[16] = {0x48, 0x8b, 0x05, 0, 0, 0, 0, 0xC3};
    CHECK(link_section_append(&img, text, code, sizeof code, 16));
    CHECK(link_sym_add(&img, "_start", text, 0, 1, true) >= 0);
    make_used(&img, "data_sym");
    CHECK(link_reloc_add(&img, text, LINK_R_GOTPCREL, 3, -4, "data_sym", -1));

    CHECK(link_elf_imports_resolve(&img, &lib, 1));
    CHECK_I64(cap.errors, 0);
    CHECK_I64(img.n_imports, 1);
    CHECK(img.imports[0].data);
    CHECK(sec_index(&img, ".plt") < 0);
    CHECK(link_elf_layout(&img, "_start", "/lib64/ld-linux-x86-64.so.2"));
    CHECK(link_elf_fixup(&img));
    CHECK(link_elf_relocs_apply(&img));
    CHECK_I64(cap.errors, 0);

    int got = sec_index(&img, ".got");
    int rela = sec_index(&img, ".rela.dyn");
    int dynsym = sec_index(&img, ".dynsym");
    CHECK(got >= 0 && rela >= 0 && dynsym >= 0);
    CHECK_I64(img.n_got_entries, 1);
    uint32_t slot_off = img.got_entries[0].slot_off;
    CHECK(link_rd64(img.secs[got].data + slot_off) == 0);
    CHECK_I64(img.secs[rela].size, 24);
    const uint8_t *re = img.secs[rela].data;
    CHECK(link_rd64(re + 0) == 0x400000ull + img.secs[got].rva + slot_off);
    CHECK(link_rd64(re + 8) == (((uint64_t)1 << 32) | 6));
    CHECK(link_rd64(re + 16) == 0);
    int32_t disp = (int32_t)link_rd32(img.secs[text].data + 3);
    /* addend -4: RIP-relative field convention (P = address of the field). */
    int64_t want = (int64_t)(0x400000ull + img.secs[got].rva + slot_off) -
                   (int64_t)(0x400000ull + img.secs[text].rva + 3) - 4;
    CHECK_I64(disp, want);
    CHECK_I64(img.secs[dynsym].data[24 + 4], 0x11); /* STB_GLOBAL | STT_OBJECT */

    SBuf a, b;
    sbuf_init(&a);
    sbuf_init(&b);
    CHECK(link_elf_build(&img, &a));
    CHECK(link_elf_build(&img, &b));
    CHECK(a.len == b.len && memcmp(a.data, b.data, a.len) == 0);
    sbuf_free(&a);
    sbuf_free(&b);
    link_image_free(&img);

    /* Direct (non-GOT) reference to an imported data symbol -> LK017. */
    link_image_init(&img, 0x400000);
    img.bits = 64;
    text = link_section_find_or_add(&img, ".text", 6, 16, false);
    CHECK(link_section_append(&img, text, code, sizeof code, 16));
    CHECK(link_sym_add(&img, "_start", text, 0, 1, true) >= 0);
    make_used(&img, "data_sym");
    CHECK(link_reloc_add(&img, text, LINK_R_PC32, 3, -4, "data_sym", -1));
    CHECK(!link_elf_imports_resolve(&img, &lib, 1));
    CHECK_STR(cap.last_code, "LK017");
    link_image_free(&img);

    /* TLS import stays LK017. */
    link_image_init(&img, 0x400000);
    img.bits = 64;
    text = link_section_find_or_add(&img, ".text", 6, 16, false);
    CHECK(link_section_append(&img, text, code, sizeof code, 16));
    CHECK(link_sym_add(&img, "_start", text, 0, 1, true) >= 0);
    make_used(&img, "tls_sym");
    CHECK(link_reloc_add(&img, text, LINK_R_GOTPCREL, 3, -4, "tls_sym", -1));
    CHECK(!link_elf_imports_resolve(&img, &lib, 1));
    CHECK_STR(cap.last_code, "LK017");
    link_image_free(&img);

    /* ELF32 data import stays LK017. */
    link_image_init(&img, 0x08048000);
    img.bits = 32;
    text = link_section_find_or_add(&img, ".text", 6, 16, false);
    CHECK(link_section_append(&img, text, code, sizeof code, 16));
    CHECK(link_sym_add(&img, "_start", text, 0, 1, true) >= 0);
    make_used(&img, "data_sym");
    CHECK(link_reloc_add(&img, text, LINK_R_GOTPCREL, 3, -4, "data_sym", -1));
    CHECK(!link_elf_imports_resolve(&img, &lib, 1));
    CHECK_STR(cap.last_code, "LK017");
    link_image_free(&img);

    link_elf_lib_free(&lib);
    diag_unbind(prev);
}

static void run_tests(void) {
    test_lib_load();
    test_dynamic_output();
    test_resolve_errors();
    test_dynamic_output32();
    test_data_import_got();
}

TEST_MAIN()
