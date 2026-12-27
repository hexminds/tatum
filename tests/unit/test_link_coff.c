/* tatum-link COFF AMD64 读取单元测试（TC-308）。 */

#include "test.h"

#include "diag.h"
#include "link_internal.h"
#include "objfmt/objfmt.h"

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

typedef struct {
    int errors;
    char last_code[8];
    char last_msg[256];
} Capture;

static void capture_sink(void *user, int level, const char *code, const char *file, int line,
                         int col, const char *message) {
    Capture *c = (Capture *)user;
    (void)file;
    (void)line;
    (void)col;
    if (level > 0) {
        c->errors++;
    }
    snprintf(c->last_code, sizeof c->last_code, "%s", code ? code : "");
    snprintf(c->last_msg, sizeof c->last_msg, "%s", message ? message : "");
}

/* 一个 .text 节、5 字节 call rel32、1 条 REL32 重定位到未定义符号 "Exit"。 */
static size_t build_obj(uint8_t *buf, size_t cap, uint16_t machine, uint16_t rtype) {
    memset(buf, 0, cap);
    put16(buf + 0, machine); /* Machine */
    put16(buf + 2, 1);       /* NumberOfSections */
    put32(buf + 8, 76);      /* PointerToSymbolTable */
    put32(buf + 12, 1);      /* NumberOfSymbols */
    put16(buf + 16, 0);      /* SizeOfOptionalHeader */

    uint8_t *sh = buf + 20;
    put_name8(sh + 0, ".text");
    put32(sh + 16, 5);           /* SizeOfRawData */
    put32(sh + 20, 60);          /* PointerToRawData */
    put32(sh + 24, 65);          /* PointerToRelocations */
    put16(sh + 32, 1);           /* NumberOfRelocations */
    put32(sh + 36, 0x60500020u); /* code|execute|read|align16 */

    buf[60] = 0xE8; /* call rel32 */
    put32(buf + 61, 0);

    put32(buf + 65, 1); /* VirtualAddress */
    put32(buf + 69, 0); /* SymbolTableIndex */
    put16(buf + 73, rtype);

    uint8_t *sym = buf + 76;
    put_name8(sym + 0, "Exit");
    put32(sym + 8, 0);  /* Value */
    put16(sym + 12, 0); /* SectionNumber = UNDEF */
    put16(sym + 14, 0); /* Type */
    sym[16] = 2;        /* IMAGE_SYM_CLASS_EXTERNAL */
    sym[17] = 0;        /* NumberOfAuxSymbols */

    put32(buf + 94, 4); /* 字符串表长度（含自身） */
    return 98;
}

static void test_read(void) {
    uint8_t buf[256];
    size_t len = build_obj(buf, sizeof buf, 0x8664, 0x0004);
    LinkImage img;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    link_image_init(&img, 0x140000000);
    CHECK(link_coff_load_mem("t.obj", buf, len, &img));
    CHECK_I64(img.n_inputs, 1);
    CHECK_I64(img.n_secs, 1);
    if (img.n_secs == 1) {
        CHECK_STR(img.secs[0].name, ".text");
        CHECK_I64(img.secs[0].size, 5);
        CHECK_I64(img.secs[0].n_relocs, 1);
        if (img.secs[0].n_relocs == 1) {
            CHECK_I64(img.secs[0].relocs[0].kind, LINK_R_REL32);
            CHECK_I64(img.secs[0].relocs[0].offset, 1);
            CHECK_I64(img.secs[0].relocs[0].addend, 0);
            CHECK_STR(img.secs[0].relocs[0].sym, "Exit");
        }
    }
    int si = link_sym_find(&img, "Exit");
    CHECK(si >= 0);
    if (si >= 0) {
        CHECK_I64(img.syms[si].sec, -1);
        CHECK(img.syms[si].used);
    }
    CHECK_I64(cap.errors, 0);

    /* i386 目标文件：接受并登记 32 位与 I386 REL32。 */
    uint8_t i386[256];
    size_t i386len = build_obj(i386, sizeof i386, 0x014C, 0x0014);
    LinkImage img32;
    link_image_init(&img32, 0x400000);
    CHECK(link_coff_load_mem("t32.obj", i386, i386len, &img32));
    CHECK_I64(img32.bits, 32);
    CHECK_I64(img32.n_secs, 1);
    if (img32.n_secs == 1) {
        CHECK_I64(img32.secs[0].n_relocs, 1);
        if (img32.secs[0].n_relocs == 1) {
            CHECK_I64(img32.secs[0].relocs[0].kind, LINK_R_REL32);
        }
    }
    CHECK_I64(cap.errors, 0);
    link_image_free(&img32);

    /* 32/64 位混链：LK023。 */
    LinkImage imgmix;
    link_image_init(&imgmix, 0x140000000);
    CHECK(link_coff_load_mem("t.obj", buf, len, &imgmix));
    CHECK(!link_coff_load_mem("t32.obj", i386, i386len, &imgmix));
    CHECK_I64(cap.errors, 1);
    CHECK_STR(cap.last_code, "LK023");
    link_image_free(&imgmix);

    /* 未知机器：LK003。 */
    build_obj(buf, sizeof buf, 0x1234, 0x0004);
    LinkImage img3;
    link_image_init(&img3, 0x140000000);
    CHECK(!link_coff_load_mem("t.obj", buf, len, &img3));
    CHECK_I64(cap.errors, 2);
    CHECK_STR(cap.last_code, "LK003");

    link_image_free(&img3);
    link_image_free(&img);
    diag_unbind(prev);
}

/* P25-M3: a COFF symbol whose name exceeds 8 bytes uses the "/<strtab offset>"
 * form; both the symbol table entry and its REL32 relocation must resolve to the
 * full long name. The alternate <0,0,0,0><offset> form is checked too. */
static void test_long_symbols(void) {
    uint8_t buf[256];
    size_t len = build_obj(buf, sizeof buf, 0x8664, 0x0004); /* sym name "Exit", strtab at 94 */
    (void)len;

    const char *longname = "VeryLongExternalSymbolName";
    size_t nlen = strlen(longname);
    /* Overwrite the 8-byte short name with "/4" (string table offset 4). */
    memset(buf + 76, 0, 8);
    buf[76] = '/';
    buf[77] = '4';
    /* String table: length = 4 + name + NUL, then the name at offset 4. */
    put32(buf + 94, (uint32_t)(4 + nlen + 1));
    memcpy(buf + 98, longname, nlen);
    buf[98 + nlen] = 0;
    size_t longlen = 98 + nlen + 1;

    LinkImage img;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);
    link_image_init(&img, 0x140000000);

    CHECK(link_coff_load_mem("long.obj", buf, longlen, &img));
    CHECK_I64(cap.errors, 0);
    if (img.secs[0].n_relocs == 1) {
        CHECK_STR(img.secs[0].relocs[0].sym, longname);
    }
    int si = link_sym_find(&img, longname);
    CHECK(si >= 0);
    if (si >= 0) {
        CHECK_I64(img.syms[si].sec, -1);
    }
    /* The old short name must no longer resolve. */
    CHECK(link_sym_find(&img, "Exit") < 0);
    link_image_free(&img);

    /* Alternate long-name form: four zero bytes followed by a 32-bit offset. */
    uint8_t buf2[256];
    size_t l2 = build_obj(buf2, sizeof buf2, 0x8664, 0x0004);
    (void)l2;
    memset(buf2 + 76, 0, 8);
    put32(buf2 + 76 + 4, 4); /* offset 4 */
    put32(buf2 + 94, (uint32_t)(4 + nlen + 1));
    memcpy(buf2 + 98, longname, nlen);
    buf2[98 + nlen] = 0;
    LinkImage img2;
    link_image_init(&img2, 0x140000000);
    CHECK(link_coff_load_mem("long2.obj", buf2, longlen, &img2));
    CHECK_I64(cap.errors, 0);
    if (img2.secs[0].n_relocs == 1) {
        CHECK_STR(img2.secs[0].relocs[0].sym, longname);
    }
    link_image_free(&img2);
    diag_unbind(prev);
}

static size_t build_comdat_obj(uint8_t *buf, uint8_t selection, const char *symname) {
    /* 1 .text COMDAT section (4 bytes), 3 sym entries: sec + aux + global sym. */
    memset(buf, 0, 0x200);
    link_wr16(buf + 0, 0x8664); /* AMD64 */
    link_wr16(buf + 2, 1);      /* nsec */
    link_wr32(buf + 8, 0x50);   /* symoff */
    link_wr32(buf + 12, 3);     /* nsyms */
    memcpy(buf + 20, ".text\0\0\0", 8);
    link_wr32(buf + 20 + 16, 4);           /* SizeOfRawData */
    link_wr32(buf + 20 + 20, 0x40);        /* PointerToRawData */
    link_wr32(buf + 20 + 36, 0x60001020u); /* CODE | COMDAT | EXEC | READ */
    buf[0x40] = 0x90;
    buf[0x41] = 0x90;
    buf[0x42] = 0x90;
    buf[0x43] = 0xC3;
    /* sym 0: section symbol ".text" + 1 aux */
    memcpy(buf + 0x50, ".text\0\0\0", 8);
    link_wr16(buf + 0x50 + 12, 1);
    buf[0x50 + 16] = 3; /* STATIC */
    buf[0x50 + 17] = 1; /* naux */
    /* aux (sym 1 at 0x62): Selection at offset 14 */
    buf[0x62 + 14] = selection;
    /* sym 2 at 0x74: global COMDAT leader */
    memcpy(buf + 0x74, symname, strlen(symname));
    link_wr16(buf + 0x74 + 12, 1);
    buf[0x74 + 16] = 2; /* EXTERNAL */
    link_wr32(buf + 0x86, 4);
    return 0x8A;
}

static void test_comdat(void) {
    Diag d;
    Capture cap = {0};
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    uint8_t a[0x200], b[0x200], nodup[0x200];
    size_t alen = build_comdat_obj(a, 2 /* ANY */, "fn_com");
    size_t blen = build_comdat_obj(b, 2 /* ANY */, "fn_com");
    size_t nlen = build_comdat_obj(nodup, 1 /* NODUPLICATES */, "fn_com");

    LinkImage img;
    link_image_init(&img, 0x140000000);
    CHECK(link_coff_load_mem("a.obj", a, alen, &img));
    CHECK(link_coff_load_mem("b.obj", b, blen, &img));
    CHECK_I64(cap.errors, 0);
    /* Second COMDAT ANY copy dropped -> .text size stays 4, not 8/20. */
    CHECK_I64(img.secs[0].size, 4);
    CHECK(link_sym_find(&img, "fn_com") >= 0);

    /* NODUPLICATES (1) against existing symbol must fail with LK004. */
    CHECK(!link_coff_load_mem("n.obj", nodup, nlen, &img));
    CHECK_STR(cap.last_code, "LK004");

    link_image_free(&img);
    diag_unbind(prev);
}

/* TC-435 (BUG-065): a long-name entry must be NUL-terminated inside the declared
 * string-table size, not past its end. The NUL sits right after str_size here. */
static void test_bounded_string_table_name(void) {
    uint8_t buf[256];
    build_obj(buf, sizeof buf, 0x8664, 0x0004);

    /* Symbol name -> <Zeros=0, Offset=4>. Declared string table size is 6
     * bytes (offsets 0..5): offset 4 and 5 hold 'N','B' with NO NUL inside
     * [0,6); the NUL at table offset 6 is one byte past str_size. */
    memset(buf + 76, 0, 8);
    put32(buf + 80, 4); /* Name.Offset = 4 */
    put32(buf + 94, 6); /* declared strtab size = 6 */
    buf[98] = 'N';
    buf[99] = 'B';
    buf[100] = 0; /* outside declared strtab bounds */

    LinkImage img;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);
    link_image_init(&img, 0x140000000);

    CHECK(!link_coff_load_mem("unterminated.obj", buf, 101, &img));
    CHECK_I64(cap.errors, 1);
    CHECK_STR(cap.last_code, "LK002");

    link_image_free(&img);
    diag_unbind(prev);
}

static void test_objfmt_coff_name_boundaries(void) {
    char short_name[9];
    uint8_t strtab[32];
    memset(strtab, 0, sizeof strtab);
    put32(strtab, 16);
    memcpy(strtab + 4, "hello_long", 11); /* offsets 4..14 (NUL at 14) */

    /* 1. Full 8-byte non-NUL short name. */
    const uint8_t raw8[8] = {'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H'};
    const char *s = objfmt_coff_name(raw8, strtab, 16, short_name);
    CHECK(s != NULL);
    if (s) {
        CHECK_STR(s, "ABCDEFGH");
    }

    /* 2. <Zeros=0><Offset=4>. */
    uint8_t raw_zero[8] = {0};
    put32(raw_zero + 4, 4);
    s = objfmt_coff_name(raw_zero, strtab, 16, short_name);
    CHECK(s != NULL);
    if (s) {
        CHECK_STR(s, "hello_long");
    }

    /* 3. "/4" decimal offset. */
    const uint8_t raw_slash[8] = {'/', '4', 0, 0, 0, 0, 0, 0};
    s = objfmt_coff_name(raw_slash, strtab, 16, short_name);
    CHECK(s != NULL);
    if (s) {
        CHECK_STR(s, "hello_long");
    }

    /* 4. "/foo" and "/4foo" fall back to inline short names. */
    const uint8_t raw_sfoo[8] = {'/', 'f', 'o', 'o', 0, 0, 0, 0};
    s = objfmt_coff_name(raw_sfoo, strtab, 16, short_name);
    CHECK(s != NULL);
    if (s) {
        CHECK_STR(s, "/foo");
    }
    const uint8_t raw_s4foo[8] = {'/', '4', 'f', 'o', 'o', 0, 0, 0};
    s = objfmt_coff_name(raw_s4foo, strtab, 16, short_name);
    CHECK(s != NULL);
    if (s) {
        CHECK_STR(s, "/4foo");
    }

    /* 5. Invalid offsets (< 4, >= str_size), missing strtab, unterminated within str_size. */
    uint8_t raw_bad[8] = {0};
    put32(raw_bad + 4, 3);
    CHECK(objfmt_coff_name(raw_bad, strtab, 16, short_name) == NULL);
    put32(raw_bad + 4, 16);
    CHECK(objfmt_coff_name(raw_bad, strtab, 16, short_name) == NULL);
    CHECK(objfmt_coff_name(raw_zero, NULL, 16, short_name) == NULL);
    /* Unterminated within declared size 10 (NUL sits at 14). */
    CHECK(objfmt_coff_name(raw_zero, strtab, 10, short_name) == NULL);
    CHECK(objfmt_coff_name(raw_slash, strtab, 10, short_name) == NULL);
}

static void run_tests(void) {
    test_read();
    test_comdat();
    test_long_symbols();
    test_bounded_string_table_name();
    test_objfmt_coff_name_boundaries();
}

TEST_MAIN()
