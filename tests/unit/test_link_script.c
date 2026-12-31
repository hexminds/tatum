/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* tatum-link linker script and --keep-section unit tests (TC-463 / ADR-0279).
 *
 * All fixtures are built in memory; no external files or tools are needed. */

#include "test.h"

#include "alloc.h"
#include "diag.h"
#include "link_internal.h"
#include "strutil.h"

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

static int add_sec(LinkImage *img, const char *name, uint32_t flags, uint32_t align, bool bss,
                   const uint8_t *data, size_t len) {
    int s;
    if (img->script) {
        s = link_script_route(img, name, name);
        if (s < 0 || !link_script_claim(img, s, flags, align, bss)) {
            return -1;
        }
    } else {
        s = link_section_find_or_add(img, name, flags, align, bss);
    }
    if (s < 0 || !link_section_append(img, s, data, len, align)) {
        return -1;
    }
    return s;
}

/* Attach a parsed script and pre-create its output sections (same order as
 * link_main.c: link_script_load -> link_script_precreate -> routing). */
static bool attach_script(LinkImage *img, const char *text) {
    LinkScript *s = NULL;
    if (!link_script_parse_mem("test.ld", text, &s)) {
        return false;
    }
    link_script_attach(img, s);
    return link_script_precreate(img);
}

static void test_parse_and_expr(void) {
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    LinkScript *s = NULL;
    CHECK(link_script_parse_mem("ok.ld",
                                "/* leading comment */\n"
                                "ENTRY(_start)\n"
                                "SECTIONS {\n"
                                "  . = 0x1000;\n"
                                "  .text ALIGN(16) 0x1000 : { *(.text .text.*) }\n"
                                "  stack = ALIGN(32);\n"
                                "  .data AT(0x2000) : { *(.data*) }\n"
                                "}\n",
                                &s));
    CHECK_I64(cap.errors, 0);
    CHECK(s != NULL);
    if (s) {
        CHECK(strcmp(link_script_entry(s), "_start") == 0);
        CHECK_I64(link_script_outsec_count(s), 2);
        CHECK(strcmp(link_script_outsec_name(s, 0), ".text") == 0);
        CHECK(strcmp(link_script_outsec_name(s, 1), ".data") == 0);
        uint64_t v = 0;
        CHECK(link_script_eval(s, "1 + 2 * 3 << 2", 0, &v));
        CHECK_I64(v, 28);
        CHECK(link_script_eval(s, "ALIGN(16)", 0x1003, &v));
        CHECK_I64(v, 0x1010);
        CHECK(link_script_eval(s, "(0x10 - 0x20) & 0xFFFF", 0, &v));
        CHECK_I64(v, 0xFFF0);
        CHECK(!link_script_eval(s, "10 / 0", 0, &v));
        CHECK(strcmp(cap.last_code, "LK032") == 0);
        CHECK(!link_script_eval(s, "no_such_symbol + 1", 0, &v));
        CHECK(strcmp(cap.last_code, "LK032") == 0);
        link_script_free(s);
    }

    /* Syntax error -> LK031. */
    cap.errors = 0;
    cap.last_code[0] = '\0';
    CHECK(!link_script_parse_mem("bad.ld", "SECTIONS { .text : { *(.text) }", &s));
    CHECK(strcmp(cap.last_code, "LK031") == 0);
    /* Unterminated comment -> LK031. */
    cap.errors = 0;
    CHECK(!link_script_parse_mem("bad.ld", "/* oops", &s));
    CHECK(strcmp(cap.last_code, "LK031") == 0);
    /* Missing SECTIONS -> LK032. */
    cap.errors = 0;
    CHECK(!link_script_parse_mem("bad.ld", "ENTRY(_start)", &s));
    CHECK(strcmp(cap.last_code, "LK032") == 0);
    /* Duplicate ENTRY -> LK032. */
    cap.errors = 0;
    CHECK(!link_script_parse_mem("bad.ld", "ENTRY(a) ENTRY(b) SECTIONS { }", &s));
    CHECK(strcmp(cap.last_code, "LK032") == 0);
    /* Duplicate output section -> LK032. */
    cap.errors = 0;
    CHECK(!link_script_parse_mem("bad.ld", "SECTIONS { .text : { } .text : { } }", &s));
    CHECK(strcmp(cap.last_code, "LK032") == 0);
    /* Invalid ALIGN -> LK032. */
    cap.errors = 0;
    CHECK(!link_script_parse_mem("bad.ld", "SECTIONS { .text ALIGN(3) : { } }", &s));
    CHECK(strcmp(cap.last_code, "LK032") == 0);

    diag_unbind(prev);
}

static void test_layout_and_symbols(void) {
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    LinkImage img;
    link_image_init(&img, 0x400000);
    img.bits = 64;
    img.script_mode = true;
    CHECK(attach_script(&img,
                        "ENTRY(_start)\n"
                        "SECTIONS {\n"
                        "  . = 0x400000;\n"
                        "  .text 0x401000 : { *(.text) }\n"
                        "  stack_top = . + 0x100;\n"
                        "  .data AT(0x100000) : { *(.data) }\n"
                        "  .bss : { *(.bss) }\n"
                        "}\n"));
    const uint8_t code[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    CHECK(add_sec(&img, ".text", 6, 16, false, code, sizeof code) >= 0);
    CHECK(add_sec(&img, ".data", 3, 8, false, code, sizeof code) >= 0);
    CHECK(add_sec(&img, ".bss", 3, 16, true, NULL, 16) >= 0);
    CHECK(link_sym_add(&img, "_start", sec_idx(&img, ".text"), 0, 1, true) >= 0);
    CHECK(link_script_layout(&img, NULL));
    CHECK_I64(cap.errors, 0);
    CHECK_I64(link_sec_vma(&img, sec_idx(&img, ".text")), 0x401000);
    CHECK_I64(link_sec_lma(&img, sec_idx(&img, ".text")), 0x401000);
    CHECK_I64(link_sec_vma(&img, sec_idx(&img, ".data")), 0x401008);
    CHECK_I64(link_sec_lma(&img, sec_idx(&img, ".data")), 0x100000);
    CHECK_I64(link_sec_vma(&img, sec_idx(&img, ".bss")), 0x401010);
    CHECK_I64(img.entry_vma, 0x401000);
    int st = link_sym_find(&img, "stack_top");
    CHECK(st >= 0);
    if (st >= 0) {
        CHECK_I64(img.syms[st].off, 0x401108);
        CHECK_I64(img.syms[st].sec, -2);
    }
    link_image_free(&img);

    /* Misaligned explicit VMA -> LK033. */
    cap.errors = 0;
    link_image_init(&img, 0);
    img.bits = 64;
    img.script_mode = true;
    CHECK(attach_script(&img, "ENTRY(_start)\nSECTIONS { .text 0x1001 : { *(.text) } }\n"));
    CHECK(add_sec(&img, ".text", 6, 16, false, code, sizeof code) >= 0);
    CHECK(link_sym_add(&img, "_start", sec_idx(&img, ".text"), 0, 1, true) >= 0);
    CHECK(!link_script_layout(&img, NULL));
    CHECK(strcmp(cap.last_code, "LK033") == 0);
    link_image_free(&img);

    /* VMA overlap -> LK033. */
    cap.errors = 0;
    link_image_init(&img, 0);
    img.bits = 64;
    img.script_mode = true;
    CHECK(attach_script(&img, "ENTRY(_start)\nSECTIONS {\n"
                              "  .text 0x1000 : { *(.text) }\n"
                              "  .data 0x1000 : { *(.data) }\n}\n"));
    CHECK(add_sec(&img, ".text", 6, 16, false, code, sizeof code) >= 0);
    CHECK(add_sec(&img, ".data", 3, 8, false, code, sizeof code) >= 0);
    CHECK(link_sym_add(&img, "_start", sec_idx(&img, ".text"), 0, 1, true) >= 0);
    CHECK(!link_script_layout(&img, NULL));
    CHECK(strcmp(cap.last_code, "LK033") == 0);
    link_image_free(&img);

    /* 32-bit overflow -> LK008. */
    cap.errors = 0;
    link_image_init(&img, 0);
    img.bits = 32;
    img.script_mode = true;
    CHECK(attach_script(&img, "ENTRY(_start)\nSECTIONS { .text 0xFFFFFFFC : { *(.text) } }\n"));
    CHECK(add_sec(&img, ".text", 6, 4, false, code, sizeof code) >= 0);
    CHECK(link_sym_add(&img, "_start", sec_idx(&img, ".text"), 0, 1, true) >= 0);
    CHECK(!link_script_layout(&img, NULL));
    CHECK(strcmp(cap.last_code, "LK008") == 0);
    link_image_free(&img);

    /* Script assignment vs strong input symbol -> LK004. */
    cap.errors = 0;
    link_image_init(&img, 0);
    img.bits = 64;
    img.script_mode = true;
    CHECK(attach_script(&img, "ENTRY(_start)\nSECTIONS {\n"
                              "  .text 0x1000 : { *(.text) }\n"
                              "  _start = 0x2000;\n}\n"));
    CHECK(add_sec(&img, ".text", 6, 16, false, code, sizeof code) >= 0);
    CHECK(link_sym_add(&img, "_start", sec_idx(&img, ".text"), 0, 1, true) >= 0);
    CHECK(!link_script_layout(&img, NULL));
    CHECK(strcmp(cap.last_code, "LK004") == 0);
    link_image_free(&img);

    diag_unbind(prev);
}

static void test_keep_section(void) {
    char stem[64];
    CHECK(link_keep_stem(".drivers", stem, sizeof stem));
    CHECK(strcmp(stem, "drivers") == 0);
    CHECK(link_keep_stem(".init_array.001", stem, sizeof stem));
    CHECK(strcmp(stem, "init_array_001") == 0);

    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    LinkImage img;
    link_image_init(&img, 0);
    img.bits = 64;
    CHECK(link_keep_section_add(&img, ".drivers"));
    CHECK(link_keep_section_add(&img, ".drivers")); /* duplicate no-op */
    CHECK_I64(img.n_keep_section, 1);
    CHECK(!link_keep_section_add(&img, ""));
    CHECK(strcmp(cap.last_code, "LK009") == 0);
    CHECK(link_keep_boundary_name(&img, "__start_drivers"));
    CHECK(link_keep_boundary_name(&img, "__stop_drivers"));
    CHECK(!link_keep_boundary_name(&img, "__start_other"));

    int si = link_sym_add(&img, "__start_drivers", -1, 0, 1, false);
    CHECK(si >= 0);
    if (si >= 0) {
        CHECK(img.syms[si].synth);
    }
    /* Both boundaries are only synthesised when referenced (PROVIDE). */
    CHECK(link_sym_add(&img, "__stop_drivers", -1, 0, 1, false) >= 0);
    const uint8_t data[4] = {0xAA, 0xBB, 0xCC, 0xDD};
    CHECK(add_sec(&img, ".text", 6, 16, false, data, sizeof data) >= 0);
    CHECK(add_sec(&img, ".drivers", 2, 4, false, data, sizeof data) >= 0);
    cap.errors = 0;
    CHECK(link_bin_layout(&img, NULL));
    CHECK_I64(cap.errors, 0);
    si = link_sym_find(&img, "__start_drivers");
    CHECK(si >= 0);
    if (si >= 0) {
        CHECK_I64(img.syms[si].sec, -2);
        CHECK_I64(img.syms[si].off, link_sec_vma(&img, sec_idx(&img, ".drivers")));
    }
    int e = link_sym_find(&img, "__stop_drivers");
    CHECK(e >= 0);
    if (e >= 0) {
        CHECK_I64(img.syms[e].off, link_sec_vma(&img, sec_idx(&img, ".drivers")) + 4);
    }
    link_image_free(&img);

    /* Stem collision -> LK032. */
    cap.errors = 0;
    link_image_init(&img, 0);
    img.bits = 64;
    CHECK(link_keep_section_add(&img, ".drivers"));
    CHECK(link_keep_section_add(&img, "drivers"));
    CHECK(!link_bin_layout(&img, NULL));
    CHECK(strcmp(cap.last_code, "LK032") == 0);
    link_image_free(&img);

    diag_unbind(prev);
}

static void test_script_binary_build(void) {
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    LinkImage img;
    link_image_init(&img, 0);
    img.bits = 64;
    img.script_mode = true;
    CHECK(attach_script(&img, "ENTRY(_start)\nSECTIONS {\n"
                              "  . = 0x1000;\n"
                              "  .text : { *(.text) }\n"
                              "  .data AT(0x2000) : { *(.data) }\n"
                              "  .bss : { *(.bss) }\n}\n"));
    const uint8_t t[4] = {1, 2, 3, 4};
    const uint8_t a[3] = {9, 8, 7};
    CHECK(add_sec(&img, ".text", 6, 4, false, t, sizeof t) >= 0);
    CHECK(add_sec(&img, ".data", 3, 4, false, a, sizeof a) >= 0);
    CHECK(add_sec(&img, ".bss", 3, 4, true, NULL, 16) >= 0);
    CHECK(link_sym_add(&img, "_start", sec_idx(&img, ".text"), 0, 1, true) >= 0);

    SBuf out;
    sbuf_init(&out);
    CHECK(link_bin_layout(&img, NULL));
    CHECK(link_bin_build(&img, &out));
    CHECK_I64(out.len, 0x1000 + sizeof a);
    if (out.len == 0x1000 + sizeof a) {
        CHECK(memcmp(out.data, t, sizeof t) == 0);
        CHECK(memcmp(out.data + 0x1000, a, sizeof a) == 0);
    }
    sbuf_free(&out);
    link_image_free(&img);

    diag_unbind(prev);
}

static void run_tests(void) {
    test_parse_and_expr();
    test_layout_and_symbols();
    test_keep_section();
    test_script_binary_build();
}

TEST_MAIN()
