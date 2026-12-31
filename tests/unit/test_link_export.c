/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* tatum-link export table and PE ASLR unit tests (TC-464 / ADR-0280).
 *
 * Fixtures are built in memory; the only file I/O is a temporary .def file
 * written into the current directory and removed right after parsing. */

#include "test.h"

#include "alloc.h"
#include "diag.h"
#include "link_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    int errors;
    char last_code[8];
} Capture;

static void capture_sink(void *user, int level, const char *code, const char *file, int line,
                         int col, const char *message) {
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

static int sec_idx(const LinkImage *img, const char *name) {
    for (size_t i = 0; i < img->n_secs; i++) {
        if (strcmp(img->secs[i].name, name) == 0) {
            return (int)i;
        }
    }
    return -1;
}

static bool write_tmp_def(const char *path, const char *text) {
    FILE *f = fopen(path, "wb");
    if (!f) {
        return false;
    }
    size_t n = strlen(text);
    bool ok = fwrite(text, 1, n, f) == n;
    if (fclose(f) != 0) {
        ok = false;
    }
    return ok;
}

/* Minimal PE32+ COFF-derived image: .text with three symbols. */
static void build_base(LinkImage *img) {
    link_image_init(img, 0x140000000ull);
    img->bits = 64;
    img->coff = true;
    int text = link_section_find_or_add(img, ".text", 0x60000020u, 16, false);
    uint8_t code[16] = {0xC3, 0x90, 0x90, 0x90, 0xC3, 0x90, 0x90, 0x90,
                        0xC3, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90};
    link_section_append(img, text, code, sizeof code, 16);
    link_sym_add(img, "alpha", text, 0, 1, true);
    link_sym_add(img, "gamma", text, 4, 1, true);
    link_sym_add(img, "local_fn", text, 8, 0, false);
}

static void test_def_and_ordinals(void) {
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    LinkImage img;
    build_base(&img);
    const char *path = "tatum_test_export.def";
    CHECK(write_tmp_def(path,
                        "; comment line\n"
                        "LIBRARY mydll\n"
                        "EXPORTS\n"
                        "  alpha\n"
                        "  beta=alpha @7\n"
                        "  gamma @12 DATA ; trailing comment\n"));
    CHECK(link_export_load_def(&img, path));
    remove(path);
    CHECK_I64(cap.errors, 0);
    CHECK_I64(img.n_exports, 3);
    if (img.n_exports == 3) {
        CHECK_STR(img.exports[0].name, "alpha");
        CHECK_STR(img.exports[0].internal, "alpha");
        CHECK_I64(img.exports[0].ordinal, 0);
        CHECK_STR(img.exports[1].name, "beta");
        CHECK_STR(img.exports[1].internal, "alpha");
        CHECK_I64(img.exports[1].ordinal, 7);
        CHECK_STR(img.exports[2].name, "gamma");
        CHECK_STR(img.exports[2].internal, "gamma");
        CHECK_I64(img.exports[2].ordinal, 12);
    }
    CHECK(link_export_finalize(&img));
    CHECK_I64(cap.errors, 0);
    /* Unassigned 'alpha' gets the lowest unused ordinal (1). */
    CHECK_I64(img.exports[0].ordinal, 1);
    CHECK_I64(img.exports[1].ordinal, 7);
    CHECK_I64(img.exports[2].ordinal, 12);

    link_image_free(&img);
    diag_unbind(prev);
}

static void test_export_errors(void) {
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    LinkImage img;
    build_base(&img);

    /* Duplicate export name -> LK034. */
    CHECK(link_export_add(&img, "alpha", "alpha", 0));
    CHECK(!link_export_add(&img, "alpha", "alpha", 0));
    CHECK_STR(cap.last_code, "LK034");

    /* Duplicate ordinal -> LK034. */
    CHECK(link_export_add(&img, "b1", "alpha", 9));
    cap.last_code[0] = '\0';
    CHECK(!link_export_add(&img, "b2", "gamma", 9));
    CHECK_STR(cap.last_code, "LK034");

    /* Invalid export name (empty / whitespace) -> LK034. */
    cap.last_code[0] = '\0';
    CHECK(!link_export_add(&img, "bad name", "alpha", 0));
    CHECK_STR(cap.last_code, "LK034");
    cap.last_code[0] = '\0';
    CHECK(!link_export_add(&img, "", "alpha", 0));
    CHECK_STR(cap.last_code, "LK034");

    /* Undefined internal symbol -> LK010 in finalize. */
    cap.last_code[0] = '\0';
    CHECK(link_export_add(&img, "ghost", "no_such_symbol", 0));
    CHECK(!link_export_finalize(&img));
    CHECK_STR(cap.last_code, "LK010");
    link_image_free(&img);

    /* Malformed .def lines -> LK034. */
    const char *path = "tatum_test_export_bad.def";
    static const char *const bads[] = {
        "EXPORTS\n  alpha @0\n",        /* ordinal 0 invalid */
        "EXPORTS\n  alpha @70000\n",    /* ordinal out of range */
        "EXPORTS\n  foo=other.dll.bar\n", /* forwarded export */
        "EXPORTS\n  alpha BOGUS\n",     /* unexpected token */
        "NONSENSE\n",                   /* no EXPORTS header */
        "EXPORTS\n  bad name\n",        /* two bare names in one line? (name+token) */
    };
    for (size_t k = 0; k < sizeof bads / sizeof bads[0]; k++) {
        LinkImage im2;
        build_base(&im2);
        cap.errors = 0;
        cap.last_code[0] = '\0';
        CHECK(write_tmp_def(path, bads[k]));
        bool ok = link_export_load_def(&im2, path);
        remove(path);
        CHECK(!ok);
        CHECK_STR(cap.last_code, "LK034");
        link_image_free(&im2);
    }

    link_image_free(&img);
    diag_unbind(prev);
}

static void test_edata_bytes(void) {
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    LinkImage img;
    build_base(&img);
    img.pe_shared = true;
    img.pe_reloc = true;
    img.pe_dll_name = str_dup("test.dll");
    int text = sec_idx(&img, ".text");
    CHECK(link_reloc_add(&img, text, LINK_R_ADDR64, 8, 0, "alpha", -1));
    CHECK(link_export_add(&img, "alpha", "alpha", 0));
    CHECK(link_export_add(&img, "beta", "alpha", 7));
    CHECK(link_export_add(&img, "gamma", "gamma", 12));

    CHECK(link_layout(&img, NULL));
    CHECK_I64(cap.errors, 0);

    int ed = sec_idx(&img, ".edata");
    CHECK(ed >= 0);
    if (ed < 0) {
        link_image_free(&img);
        diag_unbind(prev);
        return;
    }
    const LinkOutSection *s = &img.secs[ed];
    uint32_t rva = s->rva;
    /* 40 + 12 slots * 4 + 3 names * 4 + 3 names * 2 + "test.dll" + names */
    size_t exp_size = 40 + 12 * 4 + 3 * 4 + 3 * 2 + 9 + (6 + 5 + 6);
    CHECK_I64(s->size, exp_size);
    const uint8_t *p = s->data;
    CHECK_I64(link_rd32(p + 0), 0);  /* Characteristics */
    CHECK_I64(link_rd32(p + 4), 0);  /* TimeDateStamp */
    CHECK_I64(link_rd32(p + 12), rva + 40 + 48 + 12 + 6); /* Name -> dll string */
    CHECK_I64(link_rd32(p + 16), 1);  /* Base = lowest ordinal */
    CHECK_I64(link_rd32(p + 20), 12); /* NumberOfFunctions = max - base + 1 */
    CHECK_I64(link_rd32(p + 24), 3);  /* NumberOfNames */
    CHECK_I64(link_rd32(p + 28), rva + 40);
    CHECK_I64(link_rd32(p + 32), rva + 40 + 48);
    CHECK_I64(link_rd32(p + 36), rva + 40 + 48 + 12);
    /* EAT: ordinal 1 -> alpha (text+0), 7 -> beta=alpha, 12 -> gamma (text+4). */
    CHECK_I64(link_rd32(p + 40 + 0 * 4), 0x1000);
    CHECK_I64(link_rd32(p + 40 + 6 * 4), 0x1000);
    CHECK_I64(link_rd32(p + 40 + 11 * 4), 0x1004);
    CHECK_I64(link_rd32(p + 40 + 1 * 4), 0); /* gap slot */
    /* Names sorted ascending: alpha, beta, gamma. */
    uint32_t enpt = 40 + 48;
    uint32_t eordt = 40 + 48 + 12;
    uint32_t off0 = link_rd32(p + enpt + 0 * 4) - rva;
    uint32_t off1 = link_rd32(p + enpt + 1 * 4) - rva;
    uint32_t off2 = link_rd32(p + enpt + 2 * 4) - rva;
    CHECK(off0 < s->size && off1 < s->size && off2 < s->size);
    CHECK(strcmp((const char *)p + off0, "alpha") == 0);
    CHECK(strcmp((const char *)p + off1, "beta") == 0);
    CHECK(strcmp((const char *)p + off2, "gamma") == 0);
    CHECK_I64(link_rd16(p + eordt + 0 * 2), 0);  /* alpha -> ordinal 1 */
    CHECK_I64(link_rd16(p + eordt + 1 * 2), 6);  /* beta  -> ordinal 7 */
    CHECK_I64(link_rd16(p + eordt + 2 * 2), 11); /* gamma -> ordinal 12 */
    CHECK(strcmp((const char *)p + 40 + 48 + 12 + 6, "test.dll") == 0);

    /* PE header: DLL characteristics, export directory and relocation strip. */
    SBuf out;
    sbuf_init(&out);
    CHECK(link_pe_build(&img, 3, &out));
    const uint8_t *pe = (const uint8_t *)out.data;
    CHECK_I64(link_rd16(pe + 0x44 + 18), 0x2022); /* DLL | EXECUTABLE | LAA, no RELOCS_STRIPPED */
    const size_t opt = 0x58;
    CHECK_I64(link_rd32(pe + opt + 112), rva);          /* data dir 0 = export */
    CHECK_I64(link_rd32(pe + opt + 112 + 4), s->size);
    int rl = sec_idx(&img, ".reloc");
    CHECK(rl >= 0);
    if (rl >= 0) {
        CHECK_I64(link_rd32(pe + opt + 112 + 8 * 5), img.secs[rl].rva);
        CHECK_I64(link_rd32(pe + opt + 112 + 8 * 5 + 4), img.secs[rl].size);
    }
    sbuf_free(&out);
    link_image_free(&img);
    diag_unbind(prev);
}

static void test_reloc_bytes(void) {
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    LinkImage img;
    link_image_init(&img, 0x140000000ull);
    img.bits = 64;
    img.coff = true;
    img.pe_reloc = true;
    int text = link_section_find_or_add(&img, ".text", 0x60000020u, 16, false);
    uint8_t code[0x1010];
    memset(code, 0x90, sizeof code);
    CHECK(link_section_append(&img, text, code, sizeof code, 16));
    CHECK(link_sym_add(&img, "alpha", text, 0, 1, true) >= 0);
    CHECK(link_reloc_add(&img, text, LINK_R_ADDR64, 0, 0, "alpha", -1));
    CHECK(link_reloc_add(&img, text, LINK_R_ADDR64, 0x1004, 0, "alpha", -1));
    /* A PC-relative relocation must not produce a base relocation entry. */
    CHECK(link_reloc_add(&img, text, LINK_R_REL32, 8, 0, "alpha", -1));

    CHECK(link_layout(&img, "alpha"));
    CHECK_I64(cap.errors, 0);
    int rl = sec_idx(&img, ".reloc");
    CHECK(rl >= 0);
    if (rl >= 0) {
        const LinkOutSection *s = &img.secs[rl];
        CHECK_I64(s->size, 24);
        const uint8_t *p = s->data;
        /* Page 0x1000: one DIR64 entry at offset 0, padded to 12 bytes. */
        CHECK_I64(link_rd32(p + 0), 0x1000);
        CHECK_I64(link_rd32(p + 4), 12);
        CHECK_I64(link_rd16(p + 8), (10 << 12) | 0);
        CHECK_I64(link_rd16(p + 10), 0);
        /* Page 0x2000: DIR64 entry at offset 4. */
        CHECK_I64(link_rd32(p + 12), 0x2000);
        CHECK_I64(link_rd32(p + 16), 12);
        CHECK_I64(link_rd16(p + 20), (10 << 12) | 4);
        CHECK_I64(link_rd16(p + 22), 0);
    }

    SBuf out;
    sbuf_init(&out);
    CHECK(link_pe_build(&img, 3, &out));
    const uint8_t *pe = (const uint8_t *)out.data;
    CHECK_I64(link_rd16(pe + 0x44 + 18), 0x0022); /* RELOCS_STRIPPED cleared */
    sbuf_free(&out);

    /* Baseline: without --reloc the PE stays byte-identical (0x0023, no dir 5). */
    LinkImage plain;
    link_image_init(&plain, 0x140000000ull);
    plain.bits = 64;
    plain.coff = true;
    int pt = link_section_find_or_add(&plain, ".text", 0x60000020u, 16, false);
    uint8_t ret = 0xC3;
    CHECK(link_section_append(&plain, pt, &ret, 1, 16));
    CHECK(link_sym_add(&plain, "start", pt, 0, 1, true) >= 0);
    CHECK(link_layout(&plain, "start"));
    SBuf out2;
    sbuf_init(&out2);
    CHECK(link_pe_build(&plain, 3, &out2));
    const uint8_t *pe2 = (const uint8_t *)out2.data;
    CHECK_I64(link_rd16(pe2 + 0x44 + 18), 0x0023);
    CHECK_I64(link_rd32(pe2 + 0x58 + 112 + 8 * 5), 0);
    CHECK_I64(sec_idx(&plain, ".reloc"), -1);
    sbuf_free(&out2);
    link_image_free(&plain);
    link_image_free(&img);
    diag_unbind(prev);
}

static void test_exports_undefined_edata(void) {
    /* -shared with no exports still emits a valid (empty) export directory. */
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    LinkImage img;
    build_base(&img);
    img.pe_shared = true;
    img.pe_reloc = true;
    img.pe_dll_name = str_dup("empty.dll");
    CHECK(link_layout(&img, NULL));
    CHECK_I64(cap.errors, 0);
    int ed = sec_idx(&img, ".edata");
    CHECK(ed >= 0);
    if (ed >= 0) {
        const LinkOutSection *s = &img.secs[ed];
        const uint8_t *p = s->data;
        CHECK_I64(link_rd32(p + 16), 1); /* Base */
        CHECK_I64(link_rd32(p + 20), 0); /* NumberOfFunctions */
        CHECK_I64(link_rd32(p + 24), 0); /* NumberOfNames */
    }
    SBuf out;
    sbuf_init(&out);
    CHECK(link_pe_build(&img, 3, &out));
    const uint8_t *pe = (const uint8_t *)out.data;
    /* No absolute relocations: .reloc is empty, so RELOCS_STRIPPED stays set
     * (0x0001) and the DLL bit (0x2000) is added. */
    CHECK_I64(link_rd16(pe + 0x44 + 18), 0x2023);
    CHECK_I64(link_rd32(pe + 0x58 + 16), 0); /* AddressOfEntryPoint = 0 (no -e) */
    sbuf_free(&out);
    link_image_free(&img);
    diag_unbind(prev);
}

static void run_tests(void) {
    test_def_and_ordinals();
    test_export_errors();
    test_edata_bytes();
    test_reloc_bytes();
    test_exports_undefined_edata();
}

TEST_MAIN()
