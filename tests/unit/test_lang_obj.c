/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* 目标对象中间表示与 bin/elf64 writer 单元测试。
 * 直接构建 IR 或经 lex -> parse -> exec -> assemble 全链路。 */

#include "test.h"

#include "diag.h"
#include "lang_asm.h"
#include "lang_ast.h"
#include "lang_exec.h"
#include "lang_ir.h"
#include "lang_lexer.h"
#include "lang_obj.h"
#include "lang_parser.h"
#include "strutil.h"

#include <string.h>

static Diag g_diag;

/* 文本驻留池：整份单测共用一个，晚于记号/AST/IR 释放（ADR-0037）。 */
static LangPool *g_pool;

static void quiet_sink(void *user, int level, const char *code, const char *file, int line, int col,
                       const char *message) {
    (void)code;
    (void)user;
    (void)level;
    (void)file;
    (void)line;
    (void)col;
    (void)message;
}

static void run_tests(void);

int main(void) {
    g_pool = lang_pool_new();
    memset(&g_diag, 0, sizeof g_diag);
    g_diag.sink = quiet_sink;
    diag_bind(&g_diag);
    run_tests();
    lang_pool_free(g_pool);
    g_pool = NULL;
    if (g_failures) {
        fprintf(stderr, "%d of %d checks failed\n", g_failures, g_checks);
        return 1;
    }
    printf("%d checks passed\n", g_checks);
    return 0;
}

static void test_bin_writer_concat(void) {
    LangObj obj;
    lang_obj_init(&obj);
    int s0 = lang_obj_add_section(&obj, ".text");
    int s1 = lang_obj_add_section(&obj, ".data");
    CHECK_I64(s0, 0);
    CHECK_I64(s1, 1);
    sbuf_putn(&obj.secs[s0].bytes, "\x90\x90", 2);
    sbuf_putn(&obj.secs[s1].bytes, "\x41\x42", 2);

    SBuf out;
    sbuf_init(&out);
    lang_obj_write_bin(&obj, &out);
    CHECK_I64(out.len, 4);
    CHECK(memcmp(out.data, "\x90\x90\x41\x42", 4) == 0);
    sbuf_free(&out);
    lang_obj_free(&obj);
}

static void test_bin_writer_empty(void) {
    LangObj obj;
    lang_obj_init(&obj);
    SBuf out;
    sbuf_init(&out);
    lang_obj_write_bin(&obj, &out);
    CHECK_I64(out.len, 0);
    sbuf_free(&out);
    lang_obj_free(&obj); /* 空对象释放不崩溃 */
    CHECK(1);
}

/* ADR-0082 D4：bin writer 的节间零填充、空节与 nobits 口径。 */
static void test_bin_writer_nasm_section_align(void) {
    LangObj obj;
    lang_obj_init(&obj);
    obj.bin_section_align = true;
    int s0 = lang_obj_add_section(&obj, ".text");
    int s1 = lang_obj_add_section(&obj, ".empty");
    int s2 = lang_obj_add_section(&obj, ".bss");
    int s3 = lang_obj_add_section(&obj, ".data");
    obj.secs[s0].align = 4;
    obj.secs[s0].size = 1;
    sbuf_putc(&obj.secs[s0].bytes, 0x11);
    obj.secs[s1].align = 4;
    obj.secs[s1].size = 0;
    obj.secs[s2].type = LANG_SEC_NOBITS;
    obj.secs[s2].align = 4;
    obj.secs[s2].size = 3;
    obj.secs[s3].align = 16;
    obj.secs[s3].size = 1;
    const unsigned char fill = 0xAA;
    sbuf_putc(&obj.secs[s3].bytes, (char)fill);

    SBuf out;
    sbuf_init(&out);
    lang_obj_write_bin(&obj, &out);
    CHECK_I64(out.len, 17);
    CHECK_I64((unsigned char)out.data[0], 0x11);
    for (size_t i = 1; i < 16; i++) {
        CHECK_I64((unsigned char)out.data[i], 0);
    }
    CHECK_I64((unsigned char)out.data[16], 0xAA);
    sbuf_free(&out);
    lang_obj_free(&obj);

    /* org 不写进文件，只作对齐基准：org 3 + 两个默认 align=4 的节 */
    lang_obj_init(&obj);
    obj.bin_section_align = true;
    obj.org_base = 3;
    s0 = lang_obj_add_section(&obj, ".text");
    s1 = lang_obj_add_section(&obj, ".data");
    obj.secs[s0].align = 4;
    obj.secs[s0].size = 1;
    sbuf_putc(&obj.secs[s0].bytes, 1);
    obj.secs[s1].align = 4;
    obj.secs[s1].size = 1;
    sbuf_putc(&obj.secs[s1].bytes, 2);
    sbuf_init(&out);
    lang_obj_write_bin(&obj, &out);
    CHECK_I64(out.len, 2);
    CHECK(memcmp(out.data, "\x01\x02", 2) == 0);
    sbuf_free(&out);
    lang_obj_free(&obj);
}

/* ---------- 全链路 harness：lex -> parse -> exec -> assemble ---------- */

/* 汇编源码为 LangObj；aopt 为 NULL 时默认 bin。 */
static bool asm_obj_lex_opt(const char *src, const LangLexOptions *lex_opt,
                            const LangAsmOptions *aopt, LangObj *obj) {
    LangTokVec tv;
    LangModule mod;
    LangIr ir;
    TatumOptions opt;
    bool ok;

    memset(&opt, 0, sizeof opt);
    lang_obj_init(obj);
    lang_tokvec_init(&tv);
    diag_reset();
    if (!lang_lex("<test>", src, lex_opt, g_pool, &tv)) {
        lang_tokvec_free(&tv);
        return false;
    }
    if (!lang_parse("<test>", &tv, &mod)) {
        lang_module_free(&mod);
        lang_tokvec_free(&tv);
        return false;
    }
    lang_tokvec_free(&tv);

    lang_ir_init(&ir);
    ok = lang_exec("<test>", &mod, &opt, g_pool, &ir);
    if (ok) {
        ok = lang_asm_assemble("<test>", &ir, aopt, g_pool, obj);
    }
    lang_ir_free(&ir);
    lang_module_free(&mod);
    return ok;
}

static bool asm_obj_opt(const char *src, const LangAsmOptions *aopt, LangObj *obj) {
    LangLexOptions lex_opt;
    lang_lex_options_init(&lex_opt);
    return asm_obj_lex_opt(src, &lex_opt, aopt, obj);
}

static bool asm_obj(const char *src, LangObj *obj) {
    LangAsmOptions aopt;
    memset(&aopt, 0, sizeof aopt);
    return asm_obj_opt(src, &aopt, obj);
}

static bool asm_obj_elf64(const char *src, LangObj *obj) {
    LangAsmOptions aopt;
    memset(&aopt, 0, sizeof aopt);
    aopt.format = LANG_FMT_ELF64;
    return asm_obj_opt(src, &aopt, obj);
}

static void elf64_ok(const char *src, LangObj *obj) {
    bool ok = asm_obj_elf64(src, obj);
    CHECK(ok);
    if (!ok) {
        fprintf(stderr, "  source:\n%s\n", src);
    }
}

static void elf64_fail(const char *src) {
    LangObj obj;
    bool ok = asm_obj_elf64(src, &obj);
    CHECK(!ok);
    if (ok) {
        fprintf(stderr, "  unexpected success:\n%s\n", src);
    }
    CHECK(diag_error_count() >= 1);
    lang_obj_free(&obj);
}

static bool asm_obj_win64(const char *src, LangObj *obj) {
    LangAsmOptions aopt;
    memset(&aopt, 0, sizeof aopt);
    aopt.format = LANG_FMT_WIN64;
    return asm_obj_opt(src, &aopt, obj);
}

static void win64_ok(const char *src, LangObj *obj) {
    bool ok = asm_obj_win64(src, obj);
    CHECK(ok);
    if (!ok) {
        fprintf(stderr, "  source:\n%s\n", src);
    }
}

static void win64_fail(const char *src) {
    LangObj obj;
    bool ok = asm_obj_win64(src, &obj);
    CHECK(!ok);
    if (ok) {
        fprintf(stderr, "  unexpected success:\n%s\n", src);
    }
    CHECK(diag_error_count() >= 1);
    lang_obj_free(&obj);
}

static bool asm_obj_macho64(const char *src, LangObj *obj) {
    LangAsmOptions aopt;
    memset(&aopt, 0, sizeof aopt);
    aopt.format = LANG_FMT_MACHO64;
    return asm_obj_opt(src, &aopt, obj);
}

static void macho64_ok(const char *src, LangObj *obj) {
    bool ok = asm_obj_macho64(src, obj);
    CHECK(ok);
    if (!ok) {
        fprintf(stderr, "  source:\n%s\n", src);
    }
}

static void macho64_fail(const char *src) {
    LangObj obj;
    bool ok = asm_obj_macho64(src, &obj);
    CHECK(!ok);
    if (ok) {
        fprintf(stderr, "  unexpected success:\n%s\n", src);
    }
    CHECK(diag_error_count() >= 1);
    lang_obj_free(&obj);
}

/* 按名查找符号；未找到返回 NULL。 */
static const LangObjSym *find_sym(const LangObj *obj, const char *name) {
    for (size_t i = 0; i < obj->n_syms; i++) {
        if (strcmp(obj->syms[i].name, name) == 0) {
            return &obj->syms[i];
        }
    }
    return NULL;
}

/* ---------- global/extern ---------- */

static void test_global_extern_basic(void) {
    LangObj obj;
    elf64_ok("global main\n"
             "extern ext\n"
             "section .text\n"
             "main: nop\n",
             &obj);
    const LangObjSym *m = find_sym(&obj, "main");
    CHECK(m != NULL);
    CHECK(m->global);
    CHECK(!m->section_sym);
    CHECK_I64(m->section, 0);
    CHECK_I64(m->offset, 0);
    const LangObjSym *e = find_sym(&obj, "ext");
    CHECK(e != NULL);
    CHECK(e->global);
    CHECK_I64(e->section, -1); /* SHN_UNDEF */
    lang_obj_free(&obj);
}

static void test_global_extern_errors(void) {
    /* bin 模式一律报错 */
    LangObj obj;
    bool ok = asm_obj("global x\nx: nop\n", &obj);
    CHECK(!ok);
    CHECK(diag_error_count() >= 1);
    lang_obj_free(&obj);
    ok = asm_obj("extern x\n", &obj);
    CHECK(!ok);
    lang_obj_free(&obj);

    /* global 未定义 */
    elf64_fail("global x\n");
    /* extern 与定义冲突 */
    elf64_fail("extern x\nx: nop\n");
    /* global 与 extern 冲突 */
    elf64_fail("global x\nextern x\n");
    /* 声明引用顺序无关：extern 可后置 */
    LangObj obj2;
    elf64_ok("dq 0\n"
             "extern ext\n",
             &obj2);
    lang_obj_free(&obj2);
    /* 重复声明幂等 */
    LangObj obj3;
    elf64_ok("global x\nglobal x\nextern e\nextern e\nx: nop\n", &obj3);
    CHECK_I64(obj3.n_syms, 4); /* NULL + 节符号 + x + e */
    lang_obj_free(&obj3);
    /* 局部标签归属 */
    LangObj obj4;
    elf64_ok("base:\n.l1: nop\nglobal .l1\n", &obj4);
    const LangObjSym *l = find_sym(&obj4, "base.l1");
    CHECK(l != NULL);
    CHECK(l->global);
    lang_obj_free(&obj4);
}

/* ---------- 节属性与 nobits ---------- */

static void test_section_attrs(void) {
    /* 默认属性（D5） */
    LangObj obj;
    elf64_ok("section .text\nnop\n"
             "section .data\ndb 1\n"
             "section .bss\nresb 8\n"
             "section .rodata\ndb 2\n",
             &obj);
    CHECK_I64(obj.n_secs, 4);
    CHECK(obj.secs[0].type == LANG_SEC_PROGBITS);
    CHECK_I64(obj.secs[0].flags, ELF64_SHF_ALLOC | ELF64_SHF_EXECINSTR);
    CHECK_I64(obj.secs[1].flags, ELF64_SHF_ALLOC | ELF64_SHF_WRITE);
    CHECK(obj.secs[2].type == LANG_SEC_NOBITS);
    CHECK_I64(obj.secs[2].flags, ELF64_SHF_ALLOC | ELF64_SHF_WRITE);
    CHECK_I64(obj.secs[2].size, 8);
    CHECK_I64(obj.secs[2].bytes.len, 0); /* nobits：resb 不写字节 */
    CHECK_I64(obj.secs[3].flags, ELF64_SHF_ALLOC);

    /* 显式属性独立覆盖默认 */
    LangObj obj2;
    elf64_ok("section .text(exec, write, align=16)\n"
             "section .bss(progbits)\nresb 4\n"
             "section .data(nobits, exec)\n",
             &obj2);
    CHECK_I64(obj2.secs[0].flags, ELF64_SHF_ALLOC | ELF64_SHF_EXECINSTR | ELF64_SHF_WRITE);
    CHECK_I64(obj2.secs[0].align, 16);
    CHECK(obj2.secs[1].type == LANG_SEC_PROGBITS);
    CHECK_I64(obj2.secs[1].bytes.len, 4); /* progbits：resb 写零 */
    CHECK_I64(obj2.secs[1].bytes.data[0], 0);
    CHECK(obj2.secs[2].type == LANG_SEC_NOBITS);
    CHECK_I64(obj2.secs[2].flags, ELF64_SHF_ALLOC | ELF64_SHF_WRITE | ELF64_SHF_EXECINSTR);

    /* 节内 align 计入 sh_addralign */
    LangObj obj3;
    elf64_ok("section .text\nalign 64\nnop\n", &obj3);
    CHECK_I64(obj3.secs[0].align, 64);

    /* 默认对齐随内容走（ADR-0031 D6）：.data 的 dq/dd、.text 的指令，
     * 以及只写 db 的自定义节。 */
    LangObj obj6;
    elf64_ok("section .data\ndq 0\nsection .rodata\ndd 0\n"
             "section .custom\ndb 1\n",
             &obj6);
    CHECK_I64(obj6.secs[0].align, 8);
    CHECK_I64(obj6.secs[1].align, 8);
    CHECK_I64(obj6.secs[2].align, 1); /* 自定义节名不给默认下限 */
    LangObj obj7;
    elf64_ok("section .data\nfloat 1.5\n", &obj7);
    CHECK_I64(obj7.secs[0].align, 8); /* 默认下限 8 高于 float 的 4 */
    lang_obj_free(&obj6);
    lang_obj_free(&obj7);

    /* 隐式默认节即 .text */
    LangObj obj4;
    elf64_ok("nop\n", &obj4);
    CHECK_I64(obj4.n_secs, 1);
    CHECK_STR(obj4.secs[0].name, ".text");
    CHECK_I64(obj4.secs[0].flags, ELF64_SHF_ALLOC | ELF64_SHF_EXECINSTR);

    /* 属性只在首次出现时声明；重开不带属性 = 纯切换 */
    LangObj obj5;
    elf64_ok("section .text\ndb 1\nsection .data\ndb 2\nsection .text\ndb 3\n", &obj5);
    CHECK_I64(obj5.n_secs, 2);
    CHECK_I64(obj5.secs[0].bytes.len, 2);
    lang_obj_free(&obj);
    lang_obj_free(&obj2);
    lang_obj_free(&obj3);
    lang_obj_free(&obj4);
    lang_obj_free(&obj5);
}

static void test_section_attr_errors(void) {
    /* bin 模式报错 */
    LangObj obj;
    bool ok = asm_obj("section .text(exec)\nnop\n", &obj);
    CHECK(!ok);
    lang_obj_free(&obj);

    /* 重开已有节再写属性 */
    elf64_fail("section .text\nsection .text(exec)\n");
    /* 未知属性 */
    elf64_fail("section .text(frobnicate)\n");
    /* 重复属性 */
    elf64_fail("section .text(exec, exec)\n");
    /* progbits/nobits 互斥 */
    elf64_fail("section .text(progbits, nobits)\n");
    /* align 非 2 的幂 */
    elf64_fail("section .text(align=3)\n");
    elf64_fail("section .text(align=0)\n");
    /* 属性表未闭合 */
    elf64_fail("section .text(exec\n");
    /* 属性后有多余记号 */
    elf64_fail("section .text(exec) nop\n");
    /* D10：nobits 节内数据报错 */
    elf64_fail("section .bss\ndb 1\n");
    elf64_fail("section .bss\nnop\n");
}

/* ADR-0274 / TC-454：含内部点号的节名（tatum / masm / nasm）。 */
typedef enum { SEC_DIALECT_TATUM, SEC_DIALECT_NASM, SEC_DIALECT_MASM } SecDialect;

static bool asm_obj_dialect(const char *src, SecDialect d, LangAsmFormat fmt, LangObj *obj) {
    LangLexOptions lex_opt;
    LangAsmOptions aopt;

    lang_lex_options_init(&lex_opt);
    memset(&aopt, 0, sizeof aopt);
    aopt.format = fmt;
    if (d == SEC_DIALECT_NASM) {
        lex_opt.nasm = true;
        aopt.nasm = 1;
    } else if (d == SEC_DIALECT_MASM) {
        lex_opt.masm = true;
        aopt.asm86 = 1;
        aopt.masm = 1;
    }
    return asm_obj_lex_opt(src, &lex_opt, &aopt, obj);
}

static char g_last_diag_code[16];

static void code_capture_sink(void *user, int level, const char *code, const char *file, int line,
                              int col, const char *message) {
    (void)user;
    (void)level;
    (void)file;
    (void)line;
    (void)col;
    (void)message;
    if (code && *code) {
        snprintf(g_last_diag_code, sizeof g_last_diag_code, "%s", code);
    }
}

static void expect_section_name_error(const char *src, SecDialect d, LangAsmFormat fmt,
                                      const char *expected_code) {
    Diag capture;
    Diag *prev;
    LangObj obj;

    memset(&capture, 0, sizeof capture);
    diag_init(&capture, code_capture_sink, NULL);
    prev = diag_bind(&capture);
    g_last_diag_code[0] = '\0';
    bool ok = asm_obj_dialect(src, d, fmt, &obj);
    diag_bind(prev);
    CHECK(!ok);
    CHECK_STR(g_last_diag_code, expected_code);
    lang_obj_free(&obj);
}

static void test_section_dotted_names(void) {
    static const char *const src = "section .text.boot(exec, alloc, align=16)\n"
                                   "nop\n"
                                   "section .data.init(write, alloc)\n"
                                   "db 1\n"
                                   "section .bss.boot(nobits, write, alloc)\n"
                                   "resb 8\n"
                                   "section .rodata.str1.1\n"
                                   "db 2\n";

    /* tatum + elf64 */
    LangObj obj;
    CHECK(asm_obj_dialect(src, SEC_DIALECT_TATUM, LANG_FMT_ELF64, &obj));
    CHECK_I64(obj.n_secs, 4);
    if (obj.n_secs == 4) {
        CHECK_STR(obj.secs[0].name, ".text.boot");
        CHECK_I64(obj.secs[0].flags, ELF64_SHF_ALLOC | ELF64_SHF_EXECINSTR);
        CHECK_I64(obj.secs[0].align, 16);
        CHECK_I64(obj.secs[0].bytes.len, 1);
        CHECK_STR(obj.secs[1].name, ".data.init");
        CHECK_I64(obj.secs[1].flags, ELF64_SHF_ALLOC | ELF64_SHF_WRITE);
        CHECK(obj.secs[1].type == LANG_SEC_PROGBITS);
        CHECK_STR(obj.secs[2].name, ".bss.boot");
        CHECK(obj.secs[2].type == LANG_SEC_NOBITS);
        CHECK_I64(obj.secs[2].flags, ELF64_SHF_ALLOC | ELF64_SHF_WRITE);
        CHECK_I64(obj.secs[2].size, 8);
        CHECK_I64(obj.secs[2].bytes.len, 0);
        CHECK_STR(obj.secs[3].name, ".rodata.str1.1");
        CHECK_I64(obj.secs[3].flags, ELF64_SHF_ALLOC);
    }
    lang_obj_free(&obj);

    /* tatum + win64 */
    CHECK(asm_obj_dialect(src, SEC_DIALECT_TATUM, LANG_FMT_WIN64, &obj));
    CHECK_I64(obj.n_secs, 4);
    if (obj.n_secs == 4) {
        CHECK_STR(obj.secs[0].name, ".text.boot");
        CHECK_I64(obj.secs[0].align, 16);
        CHECK_I64(obj.secs[0].flags, ELF64_SHF_ALLOC | ELF64_SHF_EXECINSTR);
        CHECK_STR(obj.secs[1].name, ".data.init");
        CHECK_I64(obj.secs[1].flags, ELF64_SHF_ALLOC | ELF64_SHF_WRITE);
        CHECK_STR(obj.secs[2].name, ".bss.boot");
        CHECK(obj.secs[2].type == LANG_SEC_NOBITS);
        CHECK_I64(obj.secs[2].flags, ELF64_SHF_ALLOC | ELF64_SHF_WRITE);
        CHECK_STR(obj.secs[3].name, ".rodata.str1.1");
    }
    lang_obj_free(&obj);

    /* masm + win64 */
    CHECK(asm_obj_dialect(src, SEC_DIALECT_MASM, LANG_FMT_WIN64, &obj));
    CHECK_I64(obj.n_secs, 4);
    if (obj.n_secs == 4) {
        CHECK_STR(obj.secs[0].name, ".text.boot");
        CHECK_I64(obj.secs[0].align, 16);
        CHECK_STR(obj.secs[1].name, ".data.init");
        CHECK_STR(obj.secs[2].name, ".bss.boot");
        CHECK(obj.secs[2].type == LANG_SEC_NOBITS);
        CHECK_STR(obj.secs[3].name, ".rodata.str1.1");
    }
    lang_obj_free(&obj);

    /* nasm + elf64（既有行为不变） */
    CHECK(asm_obj_dialect("section .text.boot(exec, alloc, align=16)\nnop\n", SEC_DIALECT_NASM,
                          LANG_FMT_ELF64, &obj));
    CHECK_I64(obj.n_secs, 1);
    CHECK_STR(obj.secs[0].name, ".text.boot");
    CHECK_I64(obj.secs[0].align, 16);
    lang_obj_free(&obj);

    /* 无前导点 / 更多层级 / 点后数字段 */
    CHECK(asm_obj_dialect("section text.boot_2.entry.1(exec)\nnop\n", SEC_DIALECT_TATUM,
                          LANG_FMT_ELF64, &obj));
    CHECK_I64(obj.n_secs, 1);
    CHECK_STR(obj.secs[0].name, "text.boot_2.entry.1");
    lang_obj_free(&obj);
    CHECK(asm_obj_dialect("section .text.boot_2.entry.1(exec)\nnop\n", SEC_DIALECT_MASM,
                          LANG_FMT_WIN64, &obj));
    CHECK_I64(obj.n_secs, 1);
    CHECK_STR(obj.secs[0].name, ".text.boot_2.entry.1");
    lang_obj_free(&obj);

    /* COFF64 >8 字节节名：/offset 长名表 */
    CHECK(asm_obj_dialect("section .text.boot_entry(exec, alloc, align=16)\n"
                          "nop\n",
                          SEC_DIALECT_MASM, LANG_FMT_WIN64, &obj));
    CHECK_I64(obj.n_secs, 1);
    if (obj.n_secs == 1) {
        CHECK_STR(obj.secs[0].name, ".text.boot_entry");
        SBuf out;
        sbuf_init(&out);
        CHECK(lang_obj_write_win64(&obj, &out));
        if (out.len >= COFF_FILE_HEADER_LEN + COFF_SECTION_HDR_LEN) {
            const uint8_t *raw = (const uint8_t *)out.data;
            /* 长名：COFF 写 <Zeros=0><Offset=4>（objfmt_coff_name 同时
             * 兼容 GNU/NASM 的 "/<offset>" 记法）。 */
            size_t sh = COFF_FILE_HEADER_LEN;
            CHECK_I64(raw[sh], 0);
            CHECK_I64(raw[sh + 1], 0);
            CHECK_I64(raw[sh + 2], 0);
            CHECK_I64(raw[sh + 3], 0);
            uint32_t str_off = (uint32_t)raw[sh + 4] | ((uint32_t)raw[sh + 5] << 8) |
                               ((uint32_t)raw[sh + 6] << 16) | ((uint32_t)raw[sh + 7] << 24);
            CHECK_I64(str_off, 4);
            uint32_t sym_off = (uint32_t)raw[8] | ((uint32_t)raw[9] << 8) |
                               ((uint32_t)raw[10] << 16) | ((uint32_t)raw[11] << 24);
            uint32_t n_syms = (uint32_t)raw[12] | ((uint32_t)raw[13] << 8) |
                              ((uint32_t)raw[14] << 16) | ((uint32_t)raw[15] << 24);
            size_t strtab = sym_off + (size_t)n_syms * COFF_SYM_LEN;
            if (strtab + str_off < out.len) {
                CHECK(strcmp((const char *)raw + strtab + str_off, ".text.boot_entry") == 0);
            }
            uint32_t chars = (uint32_t)raw[sh + 36] | ((uint32_t)raw[sh + 37] << 8) |
                             ((uint32_t)raw[sh + 38] << 16) | ((uint32_t)raw[sh + 39] << 24);
            CHECK_I64(chars, COFF_SCN_ALIGN_16BYTES | COFF_SCN_CNT_CODE | COFF_SCN_MEM_EXECUTE |
                                 COFF_SCN_MEM_READ);
        }
        sbuf_free(&out);
    }
    lang_obj_free(&obj);

    /* 既有单点前缀 / 无点节名完全兼容 */
    CHECK(asm_obj_dialect("section .boot_text(exec)\nnop\nsection code\nnop\n", SEC_DIALECT_TATUM,
                          LANG_FMT_ELF64, &obj));
    CHECK_I64(obj.n_secs, 2);
    CHECK_STR(obj.secs[0].name, ".boot_text");
    CHECK_STR(obj.secs[1].name, "code");
    lang_obj_free(&obj);

    /* 非法形态 */
    expect_section_name_error("section .text..boot(exec)\n", SEC_DIALECT_TATUM, LANG_FMT_ELF64,
                              "AS295");
    expect_section_name_error("section .text.\n", SEC_DIALECT_TATUM, LANG_FMT_ELF64, "AS295");
    expect_section_name_error("section .text..boot(exec)\n", SEC_DIALECT_MASM, LANG_FMT_WIN64,
                              "AS295");
    expect_section_name_error("section .text.\n", SEC_DIALECT_MASM, LANG_FMT_WIN64, "AS295");
    expect_section_name_error("section .text..boot(exec)\n", SEC_DIALECT_NASM, LANG_FMT_ELF64,
                              "AS295");
    expect_section_name_error("section .text.\n", SEC_DIALECT_NASM, LANG_FMT_ELF64, "AS295");
    /* 缺名沿用 AS149；合法名之后的额外记号沿用 AS153 */
    expect_section_name_error("section .\n", SEC_DIALECT_TATUM, LANG_FMT_ELF64, "AS149");
    expect_section_name_error("section 123\n", SEC_DIALECT_TATUM, LANG_FMT_ELF64, "AS149");
    expect_section_name_error("section \".text.boot\"\n", SEC_DIALECT_TATUM, LANG_FMT_ELF64,
                              "AS149");
    expect_section_name_error("section .text.boot nop\n", SEC_DIALECT_TATUM, LANG_FMT_ELF64,
                              "AS153");
}

/* bin 模式下节属性（含 D5 默认）不生效：.bss 仍为 progbits，
 * resb/db 与旧行为一致地写出字节。 */
static void test_section_bin_mode_unchanged(void) {
    LangObj obj;
    bool ok = asm_obj("section .bss\nresb 4\n", &obj);
    CHECK(ok);
    CHECK_I64(obj.n_secs, 1);
    CHECK(obj.secs[0].type == LANG_SEC_PROGBITS);
    CHECK_I64(obj.secs[0].bytes.len, 4);
    CHECK_I64(obj.secs[0].bytes.data[0], 0);
    lang_obj_free(&obj);

    LangObj obj2;
    ok = asm_obj("section .bss\ndb 1\n", &obj2);
    CHECK(ok);
    CHECK_I64(obj2.secs[0].bytes.len, 1);
    CHECK_I64(obj2.secs[0].bytes.data[0], 1);
    lang_obj_free(&obj2);
}

/* ---------- ELF64 writer ---------- */

static uint16_t rd_u16(const unsigned char *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd_u32(const unsigned char *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint64_t rd_u64(const unsigned char *p) {
    uint64_t v = 0;
    for (int i = 7; i >= 0; i--) {
        v = (v << 8) | p[i];
    }
    return v;
}

/* 从 ELF 映像读取第 i 个节头。 */
static Elf64Shdr read_shdr(const unsigned char *img, uint64_t shoff, int i) {
    Elf64Shdr h;
    const unsigned char *p = img + shoff + (uint64_t)i * 64;
    h.sh_name = rd_u32(p + 0);
    h.sh_type = rd_u32(p + 4);
    h.sh_flags = rd_u64(p + 8);
    h.sh_addr = rd_u64(p + 16);
    h.sh_offset = rd_u64(p + 24);
    h.sh_size = rd_u64(p + 32);
    h.sh_link = rd_u32(p + 40);
    h.sh_info = rd_u32(p + 44);
    h.sh_addralign = rd_u64(p + 48);
    h.sh_entsize = rd_u64(p + 56);
    return h;
}

static void test_elf64_writer_minimal(void) {
    LangObj obj;
    elf64_ok("nop\n", &obj); /* 单节 .text，1 字节 0x90，无符号无重定位 */
    SBuf out;
    sbuf_init(&out);
    lang_obj_write_elf64(&obj, &out);
    const unsigned char *p = (const unsigned char *)out.data;

    /* ehdr */
    CHECK_I64(out.len, 480); /* 64 + 1 + 24*2 + 7 + 33 + 5*64 对齐后 */
    CHECK(p[0] == 0x7F && p[1] == 'E' && p[2] == 'L' && p[3] == 'F');
    CHECK_I64(p[4], 2); /* ELFCLASS64 */
    CHECK_I64(p[5], 1); /* LSB */
    CHECK_I64(p[6], 1); /* EV_CURRENT */
    CHECK_I64(rd_u16(p + 16), ELF64_ET_REL);
    CHECK_I64(rd_u16(p + 18), ELF64_EM_X86_64);
    CHECK_I64(rd_u64(p + 24), 0);   /* e_entry */
    CHECK_I64(rd_u64(p + 32), 0);   /* e_phoff */
    CHECK_I64(rd_u64(p + 40), 160); /* e_shoff：64+1=65 → symtab@72+48=120
                                     * → strtab 7B → shstrtab 33B → 160 */
    CHECK_I64(rd_u16(p + 52), 64);  /* e_ehsize */
    CHECK_I64(rd_u16(p + 58), 64);  /* e_shentsize */
    CHECK_I64(rd_u16(p + 60), 5);   /* e_shnum */
    CHECK_I64(rd_u16(p + 62), 4);   /* e_shstrndx */

    Elf64Shdr h1 = read_shdr(p, 160, 1); /* .text */
    CHECK_I64(h1.sh_type, ELF64_SHT_PROGBITS);
    CHECK_I64(h1.sh_flags, ELF64_SHF_ALLOC | ELF64_SHF_EXECINSTR);
    CHECK_I64(h1.sh_offset, 64);
    CHECK_I64(h1.sh_size, 1);
    /* 默认对齐按节用途给下限（ADR-0031 D6）：`.text` 16 而非 1 */
    CHECK_I64(h1.sh_addralign, 16);
    CHECK_I64(p[64], 0x90);

    Elf64Shdr h2 = read_shdr(p, 160, 2); /* .symtab */
    CHECK_I64(h2.sh_type, ELF64_SHT_SYMTAB);
    CHECK_I64(h2.sh_offset, 72);
    CHECK_I64(h2.sh_size, 48); /* 2 项 */
    CHECK_I64(h2.sh_link, 3);  /* strtab */
    CHECK_I64(h2.sh_info, 2);  /* 无 GLOBAL：= n_syms */
    CHECK_I64(h2.sh_entsize, 24);
    /* 符号 [1] = .text 节符号 */
    const unsigned char *sym1 = p + 72 + 24;
    CHECK_I64(rd_u32(sym1), 1);     /* st_name：strtab 中 ".text" */
    CHECK_I64(sym1[4], 3);          /* STB_LOCAL|STT_SECTION */
    CHECK_I64(rd_u16(sym1 + 6), 1); /* st_shndx */
    CHECK_I64(rd_u64(sym1 + 8), 0); /* st_value */

    Elf64Shdr h4 = read_shdr(p, 160, 4); /* .shstrtab */
    CHECK_I64(h4.sh_type, ELF64_SHT_STRTAB);
    /* shstrtab 内容：\0.text\0.symtab\0.strtab\0.shstrtab\0 */
    const unsigned char *shstr = p + h4.sh_offset;
    CHECK_STR((const char *)shstr + 1, ".text");
    CHECK_STR((const char *)shstr + 7, ".symtab");
    CHECK_STR((const char *)shstr + 15, ".strtab");
    CHECK_STR((const char *)shstr + 23, ".shstrtab");
    /* 节头 sh_name 指向正确偏移 */
    CHECK_I64(h1.sh_name, 1);
    CHECK_I64(h2.sh_name, 7);
    CHECK_I64(read_shdr(p, 160, 3).sh_name, 15);
    CHECK_I64(h4.sh_name, 23);
    sbuf_free(&out);
    lang_obj_free(&obj);
}

static void test_elf64_writer_handbuilt_golden(void) {
    /* 手构 IR：一节 3 字节 + 一条 R_X86_64_64 重定位 + 用户符号，
     * 对最终字节做全量 golden（布局确定，可精确断言）。 */
    LangObj obj;
    lang_obj_init(&obj);
    int s0 = lang_obj_add_section(&obj, ".text");
    obj.secs[s0].size = 3;
    sbuf_putn(&obj.secs[s0].bytes, "\x00\x00\x00", 3);
    lang_obj_add_reloc(&obj, s0, 0, LANG_R_X86_64_64, 0, 2);
    lang_obj_add_sym(&obj, "", -1, 0, false, false);
    lang_obj_add_sym(&obj, ".text", 0, 0, false, true);
    lang_obj_add_sym(&obj, "foo", 0, 0, true, false); /* GLOBAL */

    SBuf out;
    sbuf_init(&out);
    lang_obj_write_elf64(&obj, &out);
    /* 布局：64 | .text 3B → 67 | pad → .rela.text@72(24B) → 96 |
     * .symtab@96(3×24=72B) → 168 | strtab 11B("\0.text\0foo\0") → 179 |
     * shstrtab 44B → 223 | shoff = align8(223) = 224 → 6×64 shdr →
     * 总长 224 + 384 = 608 */
    CHECK_I64(out.len, 608);
    const unsigned char *p = (const unsigned char *)out.data;
    CHECK_I64(rd_u64(p + 40), 224); /* e_shoff */
    CHECK_I64(rd_u16(p + 60), 6);   /* e_shnum */
    CHECK_I64(rd_u16(p + 62), 5);   /* e_shstrndx */

    Elf64Shdr hr = read_shdr(p, 224, 2); /* .rela.text */
    CHECK_I64(hr.sh_type, ELF64_SHT_RELA);
    CHECK_I64(hr.sh_offset, 72);
    CHECK_I64(hr.sh_size, 24);
    CHECK_I64(hr.sh_link, 3);     /* symtab */
    CHECK_I64(hr.sh_info, 1);     /* 目标节 .text */
    CHECK_I64(rd_u64(p + 72), 0); /* r_offset */
    CHECK_I64(rd_u64(p + 80), ((uint64_t)2 << 32) | LANG_R_X86_64_64);
    CHECK_I64((int64_t)rd_u64(p + 88), 0); /* r_addend */

    Elf64Shdr hs = read_shdr(p, 224, 3); /* .symtab */
    CHECK_I64(hs.sh_info, 2);            /* 首个 GLOBAL 下标（NULL=0、节符号=1、foo=2） */
    /* foo：strtab "\0.text\0foo\0" 中偏移 7，GLOBAL|NOTYPE，shndx=1 */
    const unsigned char *sym2 = p + hs.sh_offset + 2 * 24;
    CHECK_I64(rd_u32(sym2), 7);
    CHECK_I64(sym2[4], (ELF64_STB_GLOBAL << 4) | ELF64_STT_NOTYPE);
    CHECK_I64(rd_u16(sym2 + 6), 1);
    sbuf_free(&out);
    lang_obj_free(&obj);
}

/* ---------- 数据伪指令与 $ 的重定位 ---------- */

static void test_data_relocs(void) {
    LangObj obj;
    elf64_ok("extern ext\n"
             "section .text\n"
             "dq ext+8\n"
             "dd ext\n"
             "db ext\n",
             &obj);
    CHECK_I64(obj.secs[0].n_relocs, 3);
    const LangObjReloc *r0 = &obj.secs[0].relocs[0];
    CHECK_I64(r0->offset, 0);
    CHECK_I64(r0->type, LANG_R_X86_64_64);
    CHECK_I64(r0->addend, 8);
    CHECK((unsigned char)obj.secs[0].bytes.data[0] == 8);
    CHECK_I64(obj.syms[r0->sym].section, -1); /* extern */
    CHECK(obj.syms[r0->sym].global);

    const LangObjReloc *r1 = &obj.secs[0].relocs[1];
    CHECK_I64(r1->offset, 8);
    CHECK_I64(r1->type, LANG_R_X86_64_32);
    CHECK_I64(r1->addend, 0);
    CHECK_I64(obj.syms[r1->sym].section, -1);

    const LangObjReloc *r2 = &obj.secs[0].relocs[2];
    CHECK_I64(r2->offset, 12);
    CHECK_I64(r2->type, LANG_R_X86_64_8);
    CHECK_I64(r2->addend, 0);
    lang_obj_free(&obj);
}

static void test_dollar_reloc(void) {
    LangObj obj;
    elf64_ok("section .text\n"
             "db 0x90\n"
             "dq $\n",
             &obj);
    CHECK_I64(obj.secs[0].n_relocs, 1);
    const LangObjReloc *r = &obj.secs[0].relocs[0];
    CHECK_I64(r->offset, 1);
    CHECK_I64(r->type, LANG_R_X86_64_64);
    CHECK_I64(r->addend, 1); /* `$` 的偏移值 */
    CHECK(obj.syms[r->sym].section_sym);
    CHECK_I64(obj.syms[r->sym].section, 0);
    /* 字段字节 = 偏移值 1 */
    CHECK_I64((unsigned char)obj.secs[0].bytes.data[1], 1);
    lang_obj_free(&obj);
}

static void test_same_section_diff(void) {
    LangObj obj;
    elf64_ok("section .text\n"
             "a: nop\n"
             "b: nop\n"
             "dq b - a\n",
             &obj);
    CHECK_I64(obj.secs[0].n_relocs, 0);
    /* 字段 = 1（同节差消解为常量） */
    CHECK_I64((unsigned char)obj.secs[0].bytes.data[2], 1);
    lang_obj_free(&obj);

    /* `$` 与同节标签之差同样消解 */
    LangObj obj2;
    elf64_ok("section .text\na: nop\ndq $ - a\n", &obj2);
    CHECK_I64(obj2.secs[0].n_relocs, 0);
    CHECK_I64((unsigned char)obj2.secs[0].bytes.data[1], 1);
    lang_obj_free(&obj2);
}

static void test_data_reloc_errors(void) {
    /* 跨节差 */
    elf64_fail("section .text\na: nop\nsection .data\ndq a - here\nhere: nop\n");
    /* extern 参与差 */
    elf64_fail("extern e\ndq a - e\na: nop\n");
    /* sym1 + sym2 */
    elf64_fail("a: nop\nb: nop\ndq a + b\n");
    /* 含符号乘除 */
    elf64_fail("extern e\ndq e * 2\n");
    /* float/double 含符号引用 */
    elf64_fail("extern e\nfloat e\n");
    elf64_fail("a: nop\nfloat a\n");
    /* 常量 − sym 按设计表字面：加数 = 常量部分 */
    LangObj obj;
    elf64_ok("extern e\ndq 5 - e\n", &obj);
    CHECK_I64(obj.secs[0].n_relocs, 1);
    CHECK_I64(obj.secs[0].relocs[0].addend, 5);
    CHECK_I64(obj.secs[0].relocs[0].type, LANG_R_X86_64_64);
    lang_obj_free(&obj);
}

static void test_dollar_reloc_second_section(void) {
    /* `$` 的加数必须是节内偏移（设计 §4：file_off=0），
     * 不含前序节的输出偏移 */
    LangObj obj;
    elf64_ok("section .text\nnop\n"
             "section .data\ndb 0xAA\ndq $\n",
             &obj);
    CHECK_I64(obj.n_secs, 2);
    CHECK_I64(obj.secs[1].n_relocs, 1);
    const LangObjReloc *r = &obj.secs[1].relocs[0];
    CHECK_I64(r->offset, 1);
    CHECK_I64(r->addend, 1); /* 节内偏移，而非 .text(1B) + 1 = 2 */
    CHECK(obj.syms[r->sym].section_sym);
    CHECK_I64(obj.syms[r->sym].section, 1);
    lang_obj_free(&obj);
}

/* ---------- 内存操作数 ---------- */

static void test_mem_default_rel(void) {
    LangObj obj;
    elf64_ok("extern ext\n"
             "section .text\n"
             "mov rax, [ext]\n"
             "mov rax, [ext+8]\n"
             "mov rax, [abs ext]\n",
             &obj);
    /* mov rax,[ext]：48 8B 05 + disp32(0) */
    CHECK_I64(obj.secs[0].bytes.len, 22);
    const unsigned char *b = (const unsigned char *)obj.secs[0].bytes.data;
    CHECK(b[0] == 0x48 && b[1] == 0x8B && b[2] == 0x05);
    /* [ext+8]：disp 字段 = 8（小端首字节） */
    CHECK(b[7] == 0x48 && b[8] == 0x8B && b[9] == 0x05);
    CHECK(b[10] == 8);
    /* [abs ext]：48 8B 04 25 + disp32(0) */
    CHECK(b[14] == 0x48 && b[15] == 0x8B && b[16] == 0x04 && b[17] == 0x25);

    CHECK_I64(obj.secs[0].n_relocs, 3);
    const LangObjReloc *r0 = &obj.secs[0].relocs[0];
    CHECK_I64(r0->offset, 3);
    CHECK_I64(r0->type, LANG_R_X86_64_PC32);
    CHECK_I64(r0->addend, -4);
    const LangObjReloc *r1 = &obj.secs[0].relocs[1];
    CHECK_I64(r1->offset, 10);
    CHECK_I64(r1->type, LANG_R_X86_64_PC32);
    CHECK_I64(r1->addend, 4); /* 字段 8 − 4 */
    const LangObjReloc *r2 = &obj.secs[0].relocs[2];
    CHECK_I64(r2->offset, 18);
    CHECK_I64(r2->type, LANG_R_X86_64_32S);
    CHECK_I64(r2->addend, 0);
    lang_obj_free(&obj);
}

static void test_mem_local_and_rel(void) {
    /* 本地标签同样产生重定位（不消解） */
    LangObj obj;
    elf64_ok("section .text\na: nop\nmov rax, [a]\n", &obj);
    CHECK_I64(obj.secs[0].n_relocs, 1);
    CHECK_I64(obj.secs[0].relocs[0].type, LANG_R_X86_64_PC32);
    CHECK_I64(obj.secs[0].relocs[0].addend, -4);
    CHECK_I64(obj.secs[0].relocs[0].offset, 4);
    lang_obj_free(&obj);

    /* 显式 [rel ...] 在 elf64 等价；纯常量地址维持绝对 */
    LangObj obj2;
    elf64_ok("mov rax, [rel 0x1000]\n", &obj2);
    CHECK_I64(obj2.secs[0].n_relocs, 0);
    CHECK_I64(obj2.secs[0].bytes.len, 7); /* 48 8B 05 + disp */
    /* disp = 0x1000 − next(=7) = 0xFF9 */
    const unsigned char *b2 = (const unsigned char *)obj2.secs[0].bytes.data;
    CHECK(b2[3] == 0xF9 && b2[4] == 0x0F && b2[5] == 0x00 && b2[6] == 0x00);
    lang_obj_free(&obj2);

    /* bin 模式：默认绝对寻址不变（既有测试已覆盖；此处抽查 abs 无操作） */
    LangObj obj3;
    bool ok = asm_obj("a: nop\nmov rax, [abs a]\n", &obj3);
    CHECK(ok);
    /* mov rax,[abs a]：绝对 SIB disp32，a 的地址 = 0 */
    const unsigned char *b3 = (const unsigned char *)obj3.secs[0].bytes.data;
    CHECK(b3[2] == 0x8B && b3[3] == 0x04 && b3[4] == 0x25);
    lang_obj_free(&obj3);
}

static void test_mem_errors(void) {
    /* D8：基址/变址 + 符号位移 */
    elf64_fail("extern e\nmov rax, [rbx+e]\n");
    elf64_fail("extern e\nmov rax, [rax+rcx*4+e]\n");
    elf64_fail("a: nop\nmov rax, [rbx+a]\n");
    /* `$` 同理 */
    elf64_fail("mov rax, [rbx+$]\n");
    /* abs 语法错误 */
    elf64_fail("mov rax, [abs]\n");
    elf64_fail("mov rax, [abs rbx]\n");
}

/* lock/rep 前缀写在指令体外，重定位偏移必须包含前缀字节。 */
static void test_mem_prefix_reloc(void) {
    LangObj obj;
    elf64_ok("extern ext\n"
             "lock inc qword [abs ext]\n"
             "lock inc qword [ext]\n",
             &obj);
    CHECK_I64(obj.secs[0].n_relocs, 2);
    const unsigned char *b = (const unsigned char *)obj.secs[0].bytes.data;
    /* F0 48 FF 04 25 + disp32：disp 字段从节内偏移 5 开始 */
    CHECK(b[0] == 0xF0 && b[1] == 0x48 && b[2] == 0xFF && b[3] == 0x04 && b[4] == 0x25);
    CHECK_I64(obj.secs[0].relocs[0].offset, 5);
    CHECK_I64(obj.secs[0].relocs[0].type, LANG_R_X86_64_32S);
    /* 第二句：F0 48 FF 05 + disp32，disp 字段在 9+1+3 = 13 */
    CHECK(b[9] == 0xF0 && b[10] == 0x48 && b[11] == 0xFF && b[12] == 0x05);
    CHECK_I64(obj.secs[0].relocs[1].offset, 13);
    CHECK_I64(obj.secs[0].relocs[1].type, LANG_R_X86_64_PC32);
    CHECK_I64(obj.secs[0].relocs[1].addend, -4);
    lang_obj_free(&obj);
}

/* ---------- 指令立即数与分支 ---------- */

static void test_mov_imm_relocs(void) {
    LangObj obj;
    elf64_ok("extern ext\n"
             "section .text\n"
             "mov rax, ext\n"
             "mov eax, ext\n"
             "movabs r8, ext\n"
             "call ext\n",
             &obj);
    const unsigned char *b = (const unsigned char *)obj.secs[0].bytes.data;
    /* mov rax, ext：48 B8 + 8B */
    CHECK_I64(obj.secs[0].bytes.len, 10 + 5 + 10 + 5);
    CHECK(b[0] == 0x48 && b[1] == 0xB8);
    /* mov eax, ext：B8 + 4B */
    CHECK(b[10] == 0xB8);
    /* movabs r8, ext：49 B8 + 8B */
    CHECK(b[15] == 0x49 && b[16] == 0xB8);
    /* call ext：E8 + 4B */
    CHECK(b[25] == 0xE8);

    CHECK_I64(obj.secs[0].n_relocs, 4);
    CHECK_I64(obj.secs[0].relocs[0].type, LANG_R_X86_64_64);
    CHECK_I64(obj.secs[0].relocs[0].offset, 2);
    CHECK_I64(obj.secs[0].relocs[0].addend, 0);
    CHECK_I64(obj.secs[0].relocs[1].type, LANG_R_X86_64_32);
    CHECK_I64(obj.secs[0].relocs[1].offset, 11);
    CHECK_I64(obj.secs[0].relocs[2].type, LANG_R_X86_64_64);
    CHECK_I64(obj.secs[0].relocs[2].offset, 17); /* 49 B8 后 imm64 起于 17 */
    CHECK_I64(obj.secs[0].relocs[3].type, LANG_R_X86_64_PLT32);
    CHECK_I64(obj.secs[0].relocs[3].offset, 26);
    CHECK_I64(obj.secs[0].relocs[3].addend, -4);
    lang_obj_free(&obj);
}

/* TC-242 / ADR-0180 D2：elf64 的 mov r64, sym 走 REX2 时只换前缀，
 * 8 字节字段与 `R_X86_64_64` 重定位保持不变。 */
static void test_mov_rex2_relocs(void) {
    LangObj obj;
    elf64_ok("extern ext\n"
             "section .text\n"
             "{rex2} mov rax, ext\n"
             "mov r16, ext\n",
             &obj);
    const unsigned char *b = (const unsigned char *)obj.secs[0].bytes.data;
    /* 两条都是 D5 payload + B8 + 8 字节字段（11 字节）。 */
    CHECK_I64(obj.secs[0].bytes.len, 22);
    CHECK(b[0] == 0xD5 && b[1] == 0x08 && b[2] == 0xB8);
    CHECK(b[11] == 0xD5 && b[12] == 0x18 && b[13] == 0xB8);
    CHECK_I64(obj.secs[0].n_relocs, 2);
    CHECK_I64(obj.secs[0].relocs[0].type, LANG_R_X86_64_64);
    CHECK_I64(obj.secs[0].relocs[0].offset, 3);
    CHECK_I64(obj.secs[0].relocs[1].type, LANG_R_X86_64_64);
    CHECK_I64(obj.secs[0].relocs[1].offset, 14);
    lang_obj_free(&obj);

    /* 回归：不带 REX2 的 `mov rax, ext` 仍是 `48 B8`。 */
    elf64_ok("extern ext\n"
             "section .text\n"
             "mov rax, ext\n",
             &obj);
    b = (const unsigned char *)obj.secs[0].bytes.data;
    CHECK(obj.secs[0].bytes.len == 10 && b[0] == 0x48 && b[1] == 0xB8);
    lang_obj_free(&obj);
}

static void test_branch_relocs(void) {
    /* near 本地标签同样产生 PLT32（不消解） */
    LangObj obj;
    LangAsmOptions aopt;
    memset(&aopt, 0, sizeof aopt);
    aopt.format = LANG_FMT_ELF64;
    aopt.branch_relax = 1; /* 固定 near */
    bool ok = asm_obj_opt("section .text\na: jmp a\n", &aopt, &obj);
    CHECK(ok);
    CHECK_I64(obj.secs[0].n_relocs, 1);
    CHECK_I64(obj.secs[0].relocs[0].type, LANG_R_X86_64_PLT32);
    CHECK_I64(obj.secs[0].relocs[0].offset, 1);
    CHECK_I64(obj.secs[0].relocs[0].addend, -4);
    lang_obj_free(&obj);

    /* extern 目标自动固定 near（自动松弛下） */
    LangObj obj2;
    elf64_ok("extern ext\njmp ext\n", &obj2);
    CHECK_I64(obj2.secs[0].bytes.len, 5); /* E9 rel32，非 EB rel8 */
    CHECK_I64(obj2.secs[0].n_relocs, 1);
    CHECK_I64(obj2.secs[0].relocs[0].type, LANG_R_X86_64_PLT32);
    lang_obj_free(&obj2);

    /* 本地短分支：直接编码，无重定位 */
    LangObj obj3;
    elf64_ok("a: nop\njmp a\n", &obj3);
    CHECK_I64(obj3.secs[0].bytes.len, 3);
    CHECK_I64(obj3.secs[0].n_relocs, 0);
    lang_obj_free(&obj3);
}

static void test_imm_reloc_errors(void) {
    elf64_fail("extern e\nadd rax, e\n");
    elf64_fail("extern e\npush e\n");
    elf64_fail("extern e\ncmp rax, e\n");
    elf64_fail("extern e\nmov [qword 0], e\n");
    elf64_fail("extern e\nint e\n");                   /* imm8 */
    elf64_fail("extern e\nadd rax, byte e\n");         /* imm8 */
    elf64_fail("extern e\nmov rax, strict dword e\n"); /* strict + 符号 */
    /* 内存目的操作数不适用 mov r64 覆写，仍属 D7 报错 */
    elf64_fail("extern e\nmov qword [0], e\n");
    /* imm8 端口与 SSE imm8：符号引用一律拒绝 */
    elf64_fail("extern e\nin al, e\n");
    elf64_fail("extern e\npshufd xmm0, xmm1, e\n");
    /* 常量立即数不受影响 */
    LangObj obj;
    elf64_ok("add rax, 5\npush 7\n", &obj);
    CHECK_I64(obj.secs[0].n_relocs, 0);
    lang_obj_free(&obj);
}

static void test_section_symbol_name_collision(void) {
    /* 节名与用户符号同名：重定位必须指向标签，而非 SECTION 符号 */
    LangObj obj;
    elf64_ok("section foo\nfoo: nop\ndq foo\n", &obj);
    CHECK_I64(obj.secs[0].n_relocs, 1);
    const LangObjReloc *r = &obj.secs[0].relocs[0];
    CHECK(!obj.syms[r->sym].section_sym);
    CHECK_STR(obj.syms[r->sym].name, "foo");
    CHECK_I64(obj.syms[r->sym].section, 0); /* 用户符号：所在节 */
    CHECK_I64(obj.syms[r->sym].offset, 0);
    lang_obj_free(&obj);

    /* 节名与 extern 同名：重定位必须指向 extern（SHN_UNDEF） */
    LangObj obj2;
    elf64_ok("section bar\nextern bar\ndq bar\n", &obj2);
    CHECK_I64(obj2.secs[0].n_relocs, 1);
    const LangObjReloc *r2 = &obj2.secs[0].relocs[0];
    CHECK(!obj2.syms[r2->sym].section_sym);
    CHECK_STR(obj2.syms[r2->sym].name, "bar");
    CHECK_I64(obj2.syms[r2->sym].section, -1);
    lang_obj_free(&obj2);
}

static void test_mov_imm_resolved_const_range(void) {
    /* 同节差消解为常量后必须保持值域检查 */
    elf64_fail("section .text\na: nop\nmov eax, (a - a) + 0x100000000\n");
}

static void test_win64_writer_minimal(void) {
    LangObj obj;
    win64_ok("nop\n", &obj); /* 单节 .text，1 字节 */
    SBuf out;
    sbuf_init(&out);
    CHECK(lang_obj_write_win64(&obj, &out));
    const unsigned char *p = (const unsigned char *)out.data;

    /* 文件头：20 字节 */
    CHECK_I64(rd_u16(p + 0), COFF_MACHINE_AMD64);
    CHECK_I64(rd_u16(p + 2), 1);  /* NumberOfSections */
    CHECK_I64(rd_u32(p + 4), 0);  /* TimeDateStamp：可复现（ADR-0045 D5） */
    CHECK_I64(rd_u32(p + 8), 61); /* 符号表 = 20 + 40 + 1 字节数据 */
    CHECK_I64(rd_u32(p + 12), 2); /* ADR-0102 D2：.text + aux，无空首符号 */
    CHECK_I64(rd_u16(p + 16), 0); /* SizeOfOptionalHeader */
    CHECK_I64(rd_u16(p + 18), 0); /* Characteristics */

    /* 节头：40 字节 */
    CHECK(memcmp(p + 20, ".text\0\0\0", 8) == 0);
    CHECK_I64(rd_u32(p + 28), 0);  /* VirtualSize：对象文件恒 0 */
    CHECK_I64(rd_u32(p + 36), 1);  /* SizeOfRawData */
    CHECK_I64(rd_u32(p + 40), 60); /* PointerToRawData */
    CHECK_I64(rd_u32(p + 44), 0);  /* PointerToRelocations */
    CHECK_I64(rd_u16(p + 52), 0);  /* NumberOfRelocations */
    CHECK_I64(rd_u32(p + 56), COFF_SCN_CNT_CODE | COFF_SCN_MEM_EXECUTE | COFF_SCN_MEM_READ |
                                  COFF_SCN_ALIGN_16BYTES);
    CHECK_I64(p[60], 0x90);

    /* 符号表：.text STATIC + 1 个 aux 节定义（无空首符号） */
    const unsigned char *s1 = p + 61;
    CHECK(memcmp(s1, ".text\0\0\0", 8) == 0);
    CHECK_I64(rd_u32(s1 + 8), 0);  /* Value */
    CHECK_I64(rd_u16(s1 + 12), 1); /* SectionNumber */
    CHECK_I64(rd_u16(s1 + 14), 0); /* Type */
    CHECK_I64(s1[16], COFF_SYM_CLASS_STATIC);
    CHECK_I64(s1[17], 1); /* NumberOfAuxSymbols */
    const unsigned char *aux = s1 + COFF_SYM_LEN;
    CHECK_I64(rd_u32(aux), 1);     /* Length = 节字节数 */
    CHECK_I64(rd_u16(aux + 4), 0); /* RelocCount */

    /* 字符串表：只有 4 字节长度前缀 */
    CHECK_I64(rd_u32(p + 61 + 2 * COFF_SYM_LEN), 4);
    CHECK_I64(out.len, 61 + 2 * COFF_SYM_LEN + 4);

    sbuf_free(&out);
    lang_obj_free(&obj);
}

static void test_win64_full_chain(void) {
    /* 与 nasm -f win64 的三行基线同源：call g / mov eax,[abs g] / ret */
    LangObj obj;
    win64_ok("global f\n"
             "extern g\n"
             "section .text\n"
             "f:\n"
             "    call g\n"
             "    mov eax, [abs g]\n"
             "    ret\n",
             &obj);
    static const unsigned char want[] = {0xE8, 0, 0, 0, 0, 0x8B, 0x04, 0x25, 0, 0, 0, 0, 0xC3};
    CHECK_I64(obj.secs[0].bytes.len, (int64_t)sizeof want);
    CHECK(memcmp(obj.secs[0].bytes.data, want, sizeof want) == 0);
    CHECK_I64(obj.secs[0].n_relocs, 2);
    CHECK_I64(obj.secs[0].relocs[0].offset, 1);
    CHECK_I64(obj.secs[0].relocs[0].type, LANG_R_X86_64_PLT32);
    CHECK_I64(obj.secs[0].relocs[0].addend, -4);
    CHECK_I64(obj.secs[0].relocs[1].offset, 8);
    CHECK_I64(obj.secs[0].relocs[1].type, LANG_R_X86_64_32S);

    SBuf out;
    sbuf_init(&out);
    CHECK(lang_obj_write_win64(&obj, &out));
    const unsigned char *p = (const unsigned char *)out.data;

    const uint32_t symptr = rd_u32(p + 8);
    const uint32_t nsyms = rd_u32(p + 12);
    const uint32_t relptr = rd_u32(p + 44);
    CHECK_I64(rd_u16(p + 52), 2); /* NumberOfRelocations */
    CHECK_I64(nsyms, 4);          /* .text+aux + g + f（无空首符号） */

    /* 重定位 [0]：call g → REL32，符号名 g */
    CHECK_I64(rd_u32(p + relptr), 1);
    uint32_t gi = rd_u32(p + relptr + 4);
    CHECK(gi < nsyms);
    const unsigned char *gs = p + symptr + (size_t)gi * COFF_SYM_LEN;
    CHECK(gs[0] == 'g' && gs[1] == 0);
    CHECK_I64(rd_u16(p + relptr + 8), COFF_REL_AMD64_REL32);

    /* 重定位 [1]：mov eax,[abs g] → ADDR32，偏移 8 */
    CHECK_I64(rd_u32(p + relptr + 10), 8);
    CHECK_I64(rd_u32(p + relptr + 14), gi);
    CHECK_I64(rd_u16(p + relptr + 18), COFF_REL_AMD64_ADDR32);

    /* 外部符号 g：EXTERNAL + 节号 0；全局 f：EXTERNAL + 节号 1 */
    CHECK_I64(rd_u16(gs + 12), 0); /* SectionNumber = UNDEF */
    CHECK_I64(gs[16], COFF_SYM_CLASS_EXTERNAL);
    const unsigned char *fs = NULL;
    for (uint32_t i = 0; i < nsyms; i++) {
        const unsigned char *cand = p + symptr + (size_t)i * COFF_SYM_LEN;
        if (cand[0] == 'f' && cand[1] == 0) {
            fs = cand;
        }
    }
    CHECK(fs != NULL);
    if (fs) {
        CHECK_I64(rd_u16(fs + 12), 1); /* SectionNumber */
        CHECK_I64(fs[16], COFF_SYM_CLASS_EXTERNAL);
    }

    sbuf_free(&out);
    lang_obj_free(&obj);
}

static void test_win64_errors(void) {
    /* COFF AMD64 只有一种位宽（ADR-0045 D2） */
    win64_fail("bits 32\nnop\n");
    win64_fail("bits 16\nnop\n");
    /* 8/16 位重定位无对应类型（ADR-0045 D4）：报错点带源码位置 */
    win64_fail("extern e\nsection .text\ndw e\n");
    win64_fail("extern e\nsection .text\ndb e\n");
    /* 32/64 位照常产生重定位 */
    LangObj obj;
    win64_ok("extern e\ndq e\ndd e\n", &obj);
    CHECK_I64(obj.secs[0].n_relocs, 2);
    lang_obj_free(&obj);
}

/* ---------- macho64（ADR-0047） ---------- */

/* ADR-0271: segment fileoff is aligned up to the maximum section alignment,
 * and filesize is measured from that fileoff, so filesize <= vmsize always
 * holds and the virtual/file mapping stays consistent
 * (sec_off[i] - fileoff == sec_addr[i] when no ZEROFILL precedes it). */
static void macho_segment_invariants(const unsigned char *p, bool is64) {
    uint64_t vmsize, fileoff, filesize;
    uint32_t nsects;
    size_t sh_base, sh_len;
    if (is64) {
        vmsize = rd_u64(p + 64);
        fileoff = rd_u64(p + 72);
        filesize = rd_u64(p + 80);
        nsects = rd_u32(p + 96);
        sh_base = 104;
        sh_len = MACHO_SECTION_LEN;
    } else {
        vmsize = rd_u32(p + 56);
        fileoff = rd_u32(p + 60);
        filesize = rd_u32(p + 64);
        nsects = rd_u32(p + 76);
        sh_base = 84;
        sh_len = MACHO_SECTION_LEN_32;
    }
    CHECK(filesize <= vmsize);
    uint64_t max_align = 1;
    for (uint32_t i = 0; i < nsects; i++) {
        const unsigned char *sh = p + sh_base + (size_t)i * sh_len;
        uint64_t addr = is64 ? rd_u64(sh + 32) : rd_u32(sh + 32);
        uint32_t align = is64 ? rd_u32(sh + 52) : rd_u32(sh + 44);
        if (align < 31 && (1ULL << align) > max_align) {
            max_align = 1ULL << align;
        }
        uint32_t sflags = rd_u32(sh + (is64 ? 64 : 56));
        uint32_t off = is64 ? rd_u32(sh + 48) : rd_u32(sh + 40);
        if (i == 0 && (sflags & 0xFFu) != MACHO_S_ZEROFILL) {
            CHECK_I64(off - fileoff, addr);
        }
    }
    CHECK_I64(fileoff % max_align, 0);
}

static void test_macho64_writer_minimal(void) {
    LangObj obj;
    macho64_ok("nop\n", &obj); /* 单节 .text，1 字节 */
    SBuf out;
    sbuf_init(&out);
    CHECK(lang_obj_write_macho64(&obj, &out));
    const unsigned char *p = (const unsigned char *)out.data;

    /* 头：32 字节，ncmds = 1（无符号则不写 LC_SYMTAB） */
    CHECK_I64(rd_u32(p + 0), (uint32_t)MACHO_MAGIC_64);
    CHECK_I64(rd_u32(p + 4), MACHO_CPU_TYPE_X86_64);
    CHECK_I64(rd_u32(p + 8), MACHO_CPU_SUBTYPE_X86_64_ALL);
    CHECK_I64(rd_u32(p + 12), MACHO_FILETYPE_OBJECT);
    CHECK_I64(rd_u32(p + 16), 1);
    CHECK_I64(rd_u32(p + 20), MACHO_SEGMENT_CMD_LEN + MACHO_SECTION_LEN);
    CHECK_I64(rd_u32(p + 24), 0); /* flags */
    CHECK_I64(rd_u32(p + 28), 0); /* reserved */

    /* LC_SEGMENT_64：无名段，vmaddr 0 */
    CHECK_I64(rd_u32(p + 32), MACHO_LC_SEGMENT_64);
    CHECK_I64(rd_u32(p + 36), MACHO_SEGMENT_CMD_LEN + MACHO_SECTION_LEN);
    for (int k = 0; k < MACHO_NAME_MAX; k++) {
        CHECK_I64(p[40 + k], 0); /* segname 空 */
    }
    CHECK_I64(rd_u64(p + 56), 0);   /* vmaddr */
    CHECK_I64(rd_u64(p + 64), 1);   /* vmsize = 1 */
    CHECK_I64(rd_u64(p + 72), 192); /* fileoff = align_up(32 + 152, 16) */
    CHECK_I64(rd_u64(p + 80), 1);   /* filesize = 193 - 192 */
    macho_segment_invariants(p, true);
    CHECK_I64(rd_u32(p + 88), 7); /* maxprot */
    CHECK_I64(rd_u32(p + 92), 7); /* initprot */
    CHECK_I64(rd_u32(p + 96), 1); /* nsects */

    /* 节头 __text/__TEXT：.text 的默认对齐 16 → offset 上抬到 192 */
    const unsigned char *sh = p + 104;
    CHECK(memcmp(sh, "__text", 6) == 0);
    CHECK(memcmp(sh + 16, "__TEXT", 6) == 0);
    CHECK_I64(rd_u64(sh + 32), 0);   /* addr */
    CHECK_I64(rd_u64(sh + 40), 1);   /* size */
    CHECK_I64(rd_u32(sh + 48), 192); /* offset */
    CHECK_I64(rd_u32(sh + 52), 4);   /* align = log2(16) */
    CHECK_I64(rd_u32(sh + 56), 0);   /* reloff（无重定位） */
    CHECK_I64(rd_u32(sh + 60), 0);   /* nreloc */
    CHECK_I64(rd_u32(sh + 64),
              (uint32_t)(MACHO_S_ATTR_PURE_INSTRUCTIONS | MACHO_S_ATTR_SOME_INSTRUCTIONS));

    /* 对齐填充为 0，节字节在 192 */
    for (size_t k = 184; k < 192; k++) {
        CHECK_I64(p[k], 0);
    }
    CHECK_I64(p[192], 0x90);
    CHECK_I64(out.len, 193);

    sbuf_free(&out);
    lang_obj_free(&obj);
}

static void test_macho64_full_chain(void) {
    /* 与 tests/compare_nasm/macho_struct.py 第 1 个用例同源 */
    LangObj obj;
    macho64_ok("global f\n"
               "extern g\n"
               "section .text\n"
               "f:\n"
               "    call g\n"
               "    mov eax, [g]\n"
               "    ret\n"
               "section .data\n"
               "    dq g\n"
               "    dq 0x1122334455667788\n"
               "section .bss\n"
               "    resb 16\n",
               &obj);
    /* 内部重定位：call → PLT32、[g] → PC32、dq g → 64 */
    CHECK_I64(obj.secs[0].n_relocs, 2);
    CHECK_I64(obj.secs[0].relocs[0].offset, 1);
    CHECK_I64(obj.secs[0].relocs[0].type, LANG_R_X86_64_PLT32);
    CHECK_I64(obj.secs[0].relocs[1].offset, 7);
    CHECK_I64(obj.secs[0].relocs[1].type, LANG_R_X86_64_PC32);
    CHECK_I64(obj.secs[1].n_relocs, 1);
    CHECK_I64(obj.secs[1].relocs[0].type, LANG_R_X86_64_64);

    SBuf out;
    sbuf_init(&out);
    CHECK(lang_obj_write_macho64(&obj, &out));
    const unsigned char *p = (const unsigned char *)out.data;

    /* 三节：__text/__TEXT、__data/__DATA、__bss/__DATA */
    CHECK_I64(rd_u32(p + 16), 2);   /* ncmds */
    CHECK_I64(rd_u32(p + 20), 336); /* sizeofcmds = 72+80*3+24 */
    CHECK_I64(rd_u32(p + 96), 3);   /* nsects */
    const unsigned char *s0 = p + 104;
    const unsigned char *s1 = s0 + MACHO_SECTION_LEN;
    const unsigned char *s2 = s1 + MACHO_SECTION_LEN;
    CHECK(memcmp(s0, "__text", 6) == 0);
    CHECK(memcmp(s1, "__data", 6) == 0);
    CHECK(memcmp(s2, "__bss", 5) == 0);
    CHECK(memcmp(s2 + 16, "__DATA", 6) == 0);
    /* __bss 是 ZEROFILL：不占文件空间，offset 0 */
    CHECK_I64(rd_u32(s2 + 64) & 0xFF, MACHO_S_ZEROFILL);
    CHECK_I64(rd_u32(s2 + 48), 0);
    /* 有重定位的节打上 LOC/EXT_RELOC */
    CHECK_I64(rd_u32(s0 + 64) & MACHO_S_ATTR_LOC_RELOC, MACHO_S_ATTR_LOC_RELOC);
    CHECK_I64(rd_u32(s1 + 64) & MACHO_S_ATTR_EXT_RELOC, MACHO_S_ATTR_EXT_RELOC);
    /* 节地址按各自对齐上抬：__text 16 字节 → __data/__bss 落在 0x10/0x20 */
    CHECK_I64(rd_u64(s0 + 32), 0);
    CHECK_I64(rd_u64(s1 + 32), 0x10);
    CHECK_I64(rd_u64(s2 + 32), 0x20);
    CHECK_I64(rd_u64(p + 64), 0x30); /* 段 vmsize = 末节 addr + size */
    macho_segment_invariants(p, true);

    /* 重定位：call g → BRANCH/pcrel/len4/extern；[g] → SIGNED */
    const uint32_t reloff = rd_u32(s0 + 56);
    CHECK_I64(rd_u32(s0 + 60), 2);
    uint32_t off0 = rd_u32(p + reloff);
    uint32_t inf0 = rd_u32(p + reloff + 4);
    uint32_t off1 = rd_u32(p + reloff + 8);
    uint32_t inf1 = rd_u32(p + reloff + 12);
    CHECK_I64(off0, 1);
    CHECK_I64(off1, 7);             /* 按 addr 升序（ADR-0047 D4） */
    CHECK_I64((inf0 >> 24) & 1, 1); /* pcrel */
    CHECK_I64((inf0 >> 25) & 3, MACHO_RELOC_LEN_4);
    CHECK_I64((inf0 >> 27) & 1, 1); /* extern */
    CHECK_I64((inf0 >> 28) & 0xF, MACHO_X86_64_RELOC_BRANCH);
    CHECK_I64((inf1 >> 28) & 0xF, MACHO_X86_64_RELOC_SIGNED);
    const uint32_t dqrel = rd_u32(s1 + 56);
    uint32_t dinf = rd_u32(p + dqrel + 4);
    CHECK_I64((dinf >> 25) & 3, MACHO_RELOC_LEN_8);
    CHECK_I64((dinf >> 27) & 1, 1);
    CHECK_I64((dinf >> 28) & 0xF, MACHO_X86_64_RELOC_UNSIGNED);

    /* 符号表：本地定义 → 全局定义 → 未定义，n_type 0x0e/0x0f/0x01 */
    const unsigned char *st = p + 104 + 3 * MACHO_SECTION_LEN;
    CHECK_I64(rd_u32(st), MACHO_LC_SYMTAB);
    CHECK_I64(rd_u32(st + 4), MACHO_SYMTAB_CMD_LEN);
    uint32_t symoff = rd_u32(st + 8);
    uint32_t nsyms = rd_u32(st + 12);
    uint32_t stroff = rd_u32(st + 16);
    uint32_t strsize = rd_u32(st + 20);
    CHECK_I64(nsyms, 2);
    CHECK_I64(strsize, 5); /* "\0f\0g\0" */
    const unsigned char *n0 = p + symoff;
    const unsigned char *n1 = n0 + MACHO_NLIST_LEN;
    CHECK_I64(rd_u32(n0), 1); /* strx -> "f" */
    CHECK_I64(n0[4], MACHO_N_SECT | MACHO_N_EXT);
    CHECK_I64(n0[5], 1);      /* 节号 1 */
    CHECK_I64(rd_u32(n1), 3); /* strx -> "g" */
    CHECK_I64(n1[4], MACHO_N_UNDF | MACHO_N_EXT);
    CHECK_I64(n1[5], 0);
    CHECK(p[stroff] == 0 && p[stroff + 1] == 'f' && p[stroff + 3] == 'g');

    sbuf_free(&out);
    lang_obj_free(&obj);
}

static void test_macho64_sections_and_type(void) {
    /* 节名映射：已知名按惯例、未知名自动补 __ 前缀；exec 归到 __TEXT */
    LangObj obj;
    macho64_ok("global f\n"
               "type f function\n"
               "section .text\n"
               "f: ret\n"
               "section .rodata\n"
               "    dd 1\n"
               "section .mydata\n"
               "    dq 2\n",
               &obj);
    SBuf out;
    sbuf_init(&out);
    CHECK(lang_obj_write_macho64(&obj, &out));
    const unsigned char *p = (const unsigned char *)out.data;
    const unsigned char *s0 = p + 104;
    const unsigned char *s1 = s0 + MACHO_SECTION_LEN;
    const unsigned char *s2 = s1 + MACHO_SECTION_LEN;
    CHECK(memcmp(s0, "__text", 6) == 0 && memcmp(s0 + 16, "__TEXT", 6) == 0);
    CHECK(memcmp(s1, "__const", 7) == 0 && memcmp(s1 + 16, "__TEXT", 6) == 0);
    CHECK(memcmp(s2, "__mydata", 8) == 0);
    CHECK(memcmp(s2 + 16, "__DATA", 6) == 0);
    /* `type` 在 macho64 下不产生字节（ADR-0047 D3）：符号仍是 N_SECT|N_EXT */
    const unsigned char *st = p + 104 + 3 * MACHO_SECTION_LEN;
    const unsigned char *n0 = p + rd_u32(st + 8);
    CHECK_I64(n0[4], MACHO_N_SECT | MACHO_N_EXT);

    /* 与不写 `type` 的产物逐字节相同 */
    LangObj obj2;
    macho64_ok("global f\n"
               "section .text\n"
               "f: ret\n"
               "section .rodata\n"
               "    dd 1\n"
               "section .mydata\n"
               "    dq 2\n",
               &obj2);
    SBuf out2;
    sbuf_init(&out2);
    CHECK(lang_obj_write_macho64(&obj2, &out2));
    CHECK(out.len == out2.len);
    CHECK(memcmp(out.data, out2.data, out.len) == 0);

    sbuf_free(&out);
    sbuf_free(&out2);
    lang_obj_free(&obj);
    lang_obj_free(&obj2);
}

static void test_macho64_errors(void) {
    /* 只有一种位宽 */
    macho64_fail("bits 32\nnop\n");
    macho64_fail("bits 16\nnop\n");
    /* 8/16 位重定位无对应类型 */
    macho64_fail("extern e\nsection .data\ndw e\n");
    macho64_fail("extern e\nsection .data\ndb e\n");
    /* 32 位绝对地址不可链接（ADR-0047 D5）：数据与指令两条路径都拒 */
    macho64_fail("extern e\nsection .data\ndd e\n");
    macho64_fail("extern e\nsection .text\nmov eax, e\n");
    /* 64 位绝对与 rip 相对照常 */
    LangObj obj;
    macho64_ok("extern e\nsection .text\nmov rax, e\nmov ebx, [e]\n", &obj);
    CHECK_I64(obj.secs[0].n_relocs, 2);
    lang_obj_free(&obj);
}

static void test_macho64_pc32_addend_tail(void) {
    /* BUG-075: RIP-relative memory operand with trailing immediate bytes.
     * resolve_rip_fixes() stores addend = field - 4 - tail; Mach-O has no
     * addend field, so the writer must store field - tail in the section. */
    LangObj obj;
    macho64_ok("extern value\n"
               "section .text\n"
               "    add dword [rel value], 1\n"
               "    mov dword [rel value], 7\n"
               "    add dword [rel value], 100000\n"
               "    mov ebx, dword [rel value]\n",
               &obj);
    CHECK_I64(obj.secs[0].n_relocs, 4);
    CHECK_I64(obj.secs[0].relocs[0].type, LANG_R_X86_64_PC32);
    CHECK_I64(obj.secs[0].relocs[0].addend, -5);
    CHECK_I64(obj.secs[0].relocs[1].addend, -8);
    CHECK_I64(obj.secs[0].relocs[2].addend, -8);
    CHECK_I64(obj.secs[0].relocs[3].addend, -4);
    SBuf out;
    sbuf_init(&out);
    CHECK(lang_obj_write_macho64(&obj, &out));
    const unsigned char *p = (const unsigned char *)out.data;
    const unsigned char *s0 = p + 104;
    const unsigned char *body = p + rd_u32(s0 + 48);
    CHECK_I64((int32_t)rd_u32(body + obj.secs[0].relocs[0].offset), -1);
    CHECK_I64((int32_t)rd_u32(body + obj.secs[0].relocs[1].offset), -4);
    CHECK_I64((int32_t)rd_u32(body + obj.secs[0].relocs[2].offset), -4);
    CHECK_I64((int32_t)rd_u32(body + obj.secs[0].relocs[3].offset), 0);
    sbuf_free(&out);
    lang_obj_free(&obj);
}

/* ---------- 符号 type 指令（ADR-0046） ---------- */

static void test_symbol_type(void) {
    /* ELF64：三种 kind 落到 st_info 的 type 半字节 */
    LangObj obj;
    elf64_ok("global add\n"
             "global counter\n"
             "extern puts\n"
             "type add function\n"
             "type counter object\n"
             "type puts function\n"
             "section .text\n"
             "add:\n"
             "    ret\n"
             "    call puts\n"
             "section .data\n"
             "counter: dq 0\n",
             &obj);
    const LangObjSym *a = find_sym(&obj, "add");
    const LangObjSym *c = find_sym(&obj, "counter");
    const LangObjSym *p = find_sym(&obj, "puts");
    const LangObjSym *n = find_sym(&obj, "add.never"); /* 不存在 */
    CHECK(a != NULL && c != NULL && p != NULL && n == NULL);
    CHECK_I64(a->sym_type, LANG_SYM_FUNC);
    CHECK_I64(c->sym_type, LANG_SYM_OBJECT);
    CHECK_I64(p->sym_type, LANG_SYM_FUNC);
    CHECK_I64(p->section, -1); /* extern 也能带类型 */
    /* 未声明的符号仍是 NOTYPE（此处 .data 的节符号不受影响） */
    CHECK(find_sym(&obj, ".text")->sym_type == LANG_SYM_NOTYPE);

    /* 写出的 st_info：bind 在高半字节、type 在低半字节 */
    SBuf out;
    sbuf_init(&out);
    CHECK(lang_obj_write_elf64(&obj, &out));
    const unsigned char *b = (const unsigned char *)out.data;
    Elf64Ehdr eh;
    memcpy(&eh, b, sizeof eh);
    /* 直接用单元测试已读的字段：符号表偏移从节头取 */
    size_t sym_off = 0, sym_entsize = 0, sym_count = 0;
    for (int i = 0; i < eh.e_shnum; i++) {
        Elf64Shdr sh;
        memcpy(&sh, b + eh.e_shoff + (size_t)i * sizeof sh, sizeof sh);
        if (sh.sh_type == ELF64_SHT_SYMTAB) {
            sym_off = (size_t)sh.sh_offset;
            sym_entsize = sh.sh_entsize;
            sym_count = (size_t)(sh.sh_size / sh.sh_entsize);
        }
    }
    CHECK(sym_entsize == sizeof(Elf64Sym));
    int seen_func = 0, seen_object = 0;
    for (size_t i = 0; i < sym_count; i++) {
        Elf64Sym es;
        memcpy(&es, b + sym_off + i * sym_entsize, sizeof es);
        unsigned type = es.st_info & 0x0F;
        if (type == ELF64_STT_FUNC) {
            seen_func++;
        } else if (type == ELF64_STT_OBJECT) {
            seen_object++;
        }
    }
    CHECK_I64(seen_func, 2);   /* add + puts */
    CHECK_I64(seen_object, 1); /* counter */
    sbuf_free(&out);
    lang_obj_free(&obj);

    /* COFF：只有 function 写 Type=0x20，object 写 0（ADR-0046 D4） */
    LangObj wobj;
    win64_ok("global add\n"
             "global counter\n"
             "type add function\n"
             "type counter object\n"
             "section .text\n"
             "add: ret\n"
             "section .data\n"
             "counter: dq 0\n",
             &wobj);
    CHECK_I64(find_sym(&wobj, "add")->sym_type, LANG_SYM_FUNC);
    CHECK_I64(find_sym(&wobj, "counter")->sym_type, LANG_SYM_OBJECT);
    sbuf_init(&out);
    CHECK(lang_obj_write_win64(&wobj, &out));
    b = (const unsigned char *)out.data;
    CoffFileHeader ch;
    memcpy(&ch, b, sizeof ch);
    uint16_t type_add = 0, type_counter = 0;
    size_t at = ch.PointerToSymbolTable;
    for (uint32_t i = 0; i < ch.NumberOfSymbols; i++) {
        const unsigned char *rec = b + at + (size_t)i * COFF_SYM_LEN;
        unsigned naux = rec[17];
        if (memcmp(rec, "add\0\0\0\0\0", 8) == 0) {
            type_add = rd_u16(rec + 14);
        } else if (memcmp(rec, "counter\0", 8) == 0) {
            type_counter = rd_u16(rec + 14);
        }
        i += naux; /* 跳过 aux 节定义 */
    }
    CHECK_I64(type_add, COFF_SYM_DTYPE_FUNCTION);
    CHECK_I64(type_counter, 0);
    sbuf_free(&out);
    lang_obj_free(&wobj);

    /* 本地符号也能带类型，且 `.name` 归属生效（ADR-0046 D3） */
    LangObj lobj;
    elf64_ok("section .text\n"
             "outer:\n"
             "    ret\n"
             ".loop:\n"
             "    ret\n"
             "type outer function\n"
             "type .loop function\n",
             &lobj);
    const LangObjSym *ll = find_sym(&lobj, "outer.loop");
    CHECK(ll != NULL);
    if (ll) {
        CHECK_I64(ll->sym_type, LANG_SYM_FUNC);
        CHECK(!ll->global);
    }
    lang_obj_free(&lobj);

    /* 重复声明同值幂等 */
    LangObj iobj;
    elf64_ok("type f function\ntype f function\nsection .text\nf: ret\n", &iobj);
    CHECK_I64(find_sym(&iobj, "f")->sym_type, LANG_SYM_FUNC);
    lang_obj_free(&iobj);
}

static void test_symbol_type_errors(void) {
    /* kind 词不在词表里 */
    elf64_fail("type f thing\nsection .text\nf: ret\n");
    /* 符号既无定义也无 extern 声明 */
    elf64_fail("type nosuch function\nsection .text\nf: ret\n");
    /* 同一符号两种类型 */
    elf64_fail("type f function\ntype f object\nsection .text\nf: ret\n");
    /* 缺类型词 / 多给词 */
    elf64_fail("type f\nsection .text\nf: ret\n");
    elf64_fail("type f function extra\nsection .text\nf: ret\n");
    /* win64 下同样受约束 */
    win64_fail("type f thing\nsection .text\nf: ret\n");
    /* flat binary 下不允许（与 global/extern 同口径） */
    LangObj obj;
    bool ok = asm_obj("type f function\nsection .text\nf: ret\n", &obj);
    CHECK(!ok);
    lang_obj_free(&obj);
}

/* ---------- elf32 / win32 / macho32（ADR-0048） ---------- */

static bool asm_obj_elf32(const char *src, LangObj *obj) {
    LangAsmOptions aopt;
    memset(&aopt, 0, sizeof aopt);
    aopt.format = LANG_FMT_ELF32;
    return asm_obj_opt(src, &aopt, obj);
}

static void elf32_ok(const char *src, LangObj *obj) {
    bool ok = asm_obj_elf32(src, obj);
    CHECK(ok);
    if (!ok) {
        fprintf(stderr, "  source:\n%s\n", src);
    }
}

static void elf32_fail(const char *src) {
    LangObj obj;
    bool ok = asm_obj_elf32(src, &obj);
    CHECK(!ok);
    if (ok) {
        fprintf(stderr, "  unexpected success:\n%s\n", src);
    }
    CHECK(diag_error_count() >= 1);
    lang_obj_free(&obj);
}

static bool asm_obj_win32(const char *src, LangObj *obj) {
    LangAsmOptions aopt;
    memset(&aopt, 0, sizeof aopt);
    aopt.format = LANG_FMT_WIN32;
    return asm_obj_opt(src, &aopt, obj);
}

static void win32_ok(const char *src, LangObj *obj) {
    bool ok = asm_obj_win32(src, obj);
    CHECK(ok);
    if (!ok) {
        fprintf(stderr, "  source:\n%s\n", src);
    }
}

static void win32_fail(const char *src) {
    LangObj obj;
    bool ok = asm_obj_win32(src, &obj);
    CHECK(!ok);
    if (ok) {
        fprintf(stderr, "  unexpected success:\n%s\n", src);
    }
    CHECK(diag_error_count() >= 1);
    lang_obj_free(&obj);
}

static bool asm_obj_macho32(const char *src, LangObj *obj) {
    LangAsmOptions aopt;
    memset(&aopt, 0, sizeof aopt);
    aopt.format = LANG_FMT_MACHO32;
    return asm_obj_opt(src, &aopt, obj);
}

static void macho32_ok(const char *src, LangObj *obj) {
    bool ok = asm_obj_macho32(src, obj);
    CHECK(ok);
    if (!ok) {
        fprintf(stderr, "  source:\n%s\n", src);
    }
}

static void macho32_fail(const char *src) {
    LangObj obj;
    bool ok = asm_obj_macho32(src, &obj);
    CHECK(!ok);
    if (ok) {
        fprintf(stderr, "  unexpected success:\n%s\n", src);
    }
    CHECK(diag_error_count() >= 1);
    lang_obj_free(&obj);
}

/* ELF32 节头：按名查下标，-1 表示没有。 */
static int sh32_find(const unsigned char *p, const char *name) {
    uint32_t shoff = rd_u32(p + 32);
    uint32_t shnum = rd_u16(p + 48);
    uint32_t shstrndx = rd_u16(p + 50);
    uint32_t str_off = rd_u32(p + shoff + shstrndx * ELF32_SHDR_LEN + 16);
    for (uint32_t i = 0; i < shnum; i++) {
        uint32_t base = shoff + i * ELF32_SHDR_LEN;
        const char *nm = (const char *)p + str_off + rd_u32(p + base);
        if (strcmp(nm, name) == 0) {
            return (int)i;
        }
    }
    return -1;
}

/* 取第 i 个 ELF32 节头的第 field 个 4 字节字段（0 = name、4 = offset、
 * 5 = size、6 = link、7 = info、9 = entsize）。 */
static uint32_t sh32_field(const unsigned char *p, int i, int field) {
    uint32_t shoff = rd_u32(p + 32);
    return rd_u32(p + shoff + (uint32_t)i * ELF32_SHDR_LEN + field * 4);
}

static void test_elf32_writer_minimal(void) {
    LangObj obj;
    elf32_ok("nop\n", &obj); /* 单节 .text，1 字节 */
    SBuf out;
    sbuf_init(&out);
    CHECK(lang_obj_write_elf32(&obj, &out));
    const unsigned char *p = (const unsigned char *)out.data;

    /* 头：52 字节，ELFCLASS32 / EM_386 / ET_REL */
    CHECK_I64(p[0], 0x7F);
    CHECK(memcmp(p + 1, "ELF", 3) == 0);
    CHECK_I64(p[4], ELF32_ELFCLASS32);
    CHECK_I64(p[5], ELF64_ELFDATA2LSB);
    CHECK_I64(p[6], ELF64_EV_CURRENT);
    CHECK_I64(rd_u16(p + 16), ELF64_ET_REL);
    CHECK_I64(rd_u16(p + 18), ELF32_EM_386);
    CHECK_I64(rd_u32(p + 20), 1);  /* e_version */
    CHECK_I64(rd_u32(p + 24), 0);  /* e_entry */
    CHECK_I64(rd_u16(p + 40), 52); /* e_ehsize */
    CHECK_I64(rd_u16(p + 46), 40); /* e_shentsize */
    CHECK_I64(rd_u16(p + 48), 5);  /* NULL/.text/.symtab/.strtab/.shstrtab */
    CHECK_I64(rd_u16(p + 50), 4);  /* e_shstrndx */
    CHECK_I64(out.len, 340);

    /* .text：PROGBITS|ALLOC|EXECINSTR，offset 64（52 上抬到 16），size 1 */
    int t = sh32_find(p, ".text");
    CHECK_I64(t, 1);
    CHECK_I64(sh32_field(p, t, 1), ELF64_SHT_PROGBITS);
    CHECK_I64(sh32_field(p, t, 2), ELF64_SHF_ALLOC | ELF64_SHF_EXECINSTR);
    CHECK_I64(sh32_field(p, t, 4), 64);
    CHECK_I64(sh32_field(p, t, 5), 1);
    CHECK_I64(sh32_field(p, t, 8), 16);
    CHECK_I64(p[64], 0x90);

    /* .symtab：2 项 × 16 字节，link 指向 .strtab */
    int st = sh32_find(p, ".symtab");
    CHECK_I64(sh32_field(p, st, 1), ELF64_SHT_SYMTAB);
    CHECK_I64(sh32_field(p, st, 5), 2 * 16);
    CHECK_I64(sh32_field(p, st, 9), 16);
    CHECK_I64(sh32_field(p, st, 6), sh32_find(p, ".strtab"));

    sbuf_free(&out);
    lang_obj_free(&obj);
}

static void test_elf32_full_chain(void) {
    LangObj obj;
    elf32_ok("global f\n"
             "extern g\n"
             "section .text\n"
             "f:\n"
             "    call g\n"
             "    mov eax, [g]\n"
             "    ret\n"
             "section .data\n"
             "    dd g\n",
             &obj);
    /* bits 32 没有 RIP 相对：`[g]` 是绝对 disp32（ADR-0048 D3） */
    CHECK_I64(obj.secs[0].n_relocs, 2);
    CHECK_I64(obj.secs[0].relocs[0].type, LANG_R_X86_64_PLT32);
    CHECK_I64(obj.secs[0].relocs[1].type, LANG_R_X86_64_32);
    CHECK_I64(obj.secs[0].relocs[1].offset, 6);
    CHECK_I64(obj.secs[1].relocs[0].type, LANG_R_X86_64_32);

    SBuf out;
    sbuf_init(&out);
    CHECK(lang_obj_write_elf32(&obj, &out));
    const unsigned char *p = (const unsigned char *)out.data;

    /* .text 字节：call 的 REL 加数写回字段（-4） */
    int t = sh32_find(p, ".text");
    uint32_t text_off = sh32_field(p, t, 4);
    CHECK_I64(p[text_off], 0xE8);
    CHECK_I64(rd_u32(p + text_off + 1), 0xFFFFFFFCu);
    CHECK_I64(p[text_off + 5], 0xA1); /* mov eax,[disp32] 走 moffs */
    CHECK_I64(rd_u32(p + text_off + 6), 0);

    /* .rel.text：8 字节/项，r_info = sym << 8 | type */
    int rt = sh32_find(p, ".rel.text");
    CHECK(rt > 0);
    CHECK_I64(sh32_field(p, rt, 1), ELF32_SHT_REL);
    CHECK_I64(sh32_field(p, rt, 5), 2 * 8);
    CHECK_I64(sh32_field(p, rt, 6), sh32_find(p, ".symtab"));
    CHECK_I64(sh32_field(p, rt, 7), t); /* sh_info = 目标节下标 */
    CHECK_I64(sh32_field(p, rt, 9), 8);
    uint32_t ro = sh32_field(p, rt, 4);
    CHECK_I64(rd_u32(p + ro), 1); /* call 字段偏移 */
    CHECK_I64(rd_u32(p + ro + 4) & 0xFF, LANG_R_386_PC32);
    CHECK_I64(rd_u32(p + ro + 8), 6);
    CHECK_I64(rd_u32(p + ro + 12) & 0xFF, LANG_R_386_32);

    /* .rel.data 单独一节，sh_info 指向 .data */
    int rd = sh32_find(p, ".rel.data");
    CHECK(rd > 0);
    CHECK_I64(sh32_field(p, rd, 5), 8);
    CHECK_I64(sh32_field(p, rd, 7), sh32_find(p, ".data"));

    sbuf_free(&out);
    lang_obj_free(&obj);
}

static void test_win32_writer_minimal(void) {
    LangObj obj;
    win32_ok("nop\n", &obj);
    SBuf out;
    sbuf_init(&out);
    CHECK(lang_obj_write_win32(&obj, &out));
    const unsigned char *p = (const unsigned char *)out.data;

    CHECK_I64(rd_u16(p), COFF_MACHINE_I386); /* 0x014C */
    CHECK_I64(rd_u16(p + 2), 1);             /* NumberOfSections */
    CHECK_I64(rd_u32(p + 4), 0);             /* TimeDateStamp 恒 0 */
    CHECK_I64(rd_u32(p + 12), 2);            /* 节符号 + aux（无空首符号） */
    CHECK_I64(out.len, 101);

    /* 节头：Name / SizeOfRawData / PointerToRawData */
    const unsigned char *sh = p + COFF_FILE_HEADER_LEN;
    CHECK(memcmp(sh, ".text\0\0\0", 8) == 0);
    CHECK_I64(rd_u32(sh + 8), 0);  /* VirtualSize 恒 0 */
    CHECK_I64(rd_u32(sh + 16), 1); /* SizeOfRawData */
    CHECK_I64(rd_u32(sh + 20), 60);
    CHECK_I64(p[60], 0x90);

    sbuf_free(&out);
    lang_obj_free(&obj);
}

static void test_win32_relocs(void) {
    LangObj obj;
    win32_ok("extern g\n"
             "section .text\n"
             "    call g\n"
             "    mov eax, [g]\n",
             &obj);
    SBuf out;
    sbuf_init(&out);
    CHECK(lang_obj_write_win32(&obj, &out));
    const unsigned char *p = (const unsigned char *)out.data;

    /* 两条重定位：REL32(0x14) 与 DIR32(0x6) */
    const unsigned char *sh = p + COFF_FILE_HEADER_LEN;
    uint32_t relptr = rd_u32(sh + 24);
    CHECK_I64(rd_u16(sh + 32), 2);
    CHECK_I64(rd_u32(p + relptr), 1);
    CHECK_I64(rd_u16(p + relptr + 8), COFF_REL_I386_REL32);
    CHECK_I64(rd_u32(p + relptr + COFF_RELOC_LEN), 6);
    CHECK_I64(rd_u16(p + relptr + COFF_RELOC_LEN + 8), COFF_REL_I386_DIR32);

    /* 目标符号是 extern g */
    size_t symptr = rd_u32(p + 8);
    uint32_t nsyms = rd_u32(p + 12);
    CHECK(nsyms > 0);
    size_t i = 0;
    bool found = false;
    while (i < nsyms) {
        const unsigned char *rec = p + symptr + i * COFF_SYM_LEN;
        if (memcmp(rec, "g\0", 2) == 0) {
            found = true;
        }
        i += 1 + rec[17];
    }
    CHECK(found);

    sbuf_free(&out);
    lang_obj_free(&obj);
}

static void test_macho32_writer_minimal(void) {
    LangObj obj;
    macho32_ok("nop\n", &obj);
    SBuf out;
    sbuf_init(&out);
    CHECK(lang_obj_write_macho32(&obj, &out));
    const unsigned char *p = (const unsigned char *)out.data;

    /* 头 28 字节：magic / cputype 7 / sub 3 / filetype 1 */
    CHECK_I64(rd_u32(p + 0), (uint32_t)MACHO_MAGIC_32);
    CHECK_I64(rd_u32(p + 4), MACHO_CPU_TYPE_I386);
    CHECK_I64(rd_u32(p + 8), MACHO_CPU_SUBTYPE_I386_ALL);
    CHECK_I64(rd_u32(p + 12), MACHO_FILETYPE_OBJECT);
    CHECK_I64(rd_u32(p + 16), 1);   /* ncmds：无符号不写 LC_SYMTAB */
    CHECK_I64(rd_u32(p + 20), 124); /* sizeofcmds = 56 + 68 */
    CHECK_I64(out.len, 161);

    /* LC_SEGMENT：56 字节命令 + 1 个 68 字节节（字段比 64 位各窄一半） */
    CHECK_I64(rd_u32(p + 28), MACHO_LC_SEGMENT);
    CHECK_I64(rd_u32(p + 32), 124);
    CHECK_I64(rd_u32(p + 52), 0);   /* vmaddr */
    CHECK_I64(rd_u32(p + 56), 1);   /* vmsize */
    CHECK_I64(rd_u32(p + 60), 160); /* fileoff = align_up(28 + 124, 16) */
    CHECK_I64(rd_u32(p + 64), 1);   /* filesize = 161 - 160 */
    macho_segment_invariants(p, false);
    CHECK_I64(rd_u32(p + 68), 7); /* maxprot */
    CHECK_I64(rd_u32(p + 72), 7); /* initprot */
    CHECK_I64(rd_u32(p + 76), 1); /* nsects */
    CHECK_I64(rd_u32(p + 80), 0); /* flags */

    const unsigned char *s = p + 84;
    CHECK(memcmp(s, "__text", 6) == 0);
    CHECK(memcmp(s + 16, "__TEXT", 6) == 0);
    CHECK_I64(rd_u32(s + 32), 0);   /* addr */
    CHECK_I64(rd_u32(s + 36), 1);   /* size */
    CHECK_I64(rd_u32(s + 40), 160); /* offset */
    CHECK_I64(rd_u32(s + 44), 4);   /* align = log2(16) */
    CHECK_I64(rd_u32(s + 48), 0);   /* reloff */
    CHECK_I64(rd_u32(s + 52), 0);   /* nreloc */
    CHECK_I64(rd_u32(s + 56),
              (uint32_t)(MACHO_S_ATTR_PURE_INSTRUCTIONS | MACHO_S_ATTR_SOME_INSTRUCTIONS));
    CHECK_I64(p[160], 0x90);

    sbuf_free(&out);
    lang_obj_free(&obj);
}

static void test_macho32_full_chain(void) {
    LangObj obj;
    macho32_ok("global f\n"
               "extern g\n"
               "section .text\n"
               "f:\n"
               "    call g\n"
               "    ret\n"
               "section .data\n"
               "    dd g\n",
               &obj);
    CHECK_I64(obj.secs[0].relocs[0].type, LANG_R_X86_64_PLT32);
    CHECK_I64(obj.secs[1].relocs[0].type, LANG_R_X86_64_32); /* 32 位绝对合法 */

    SBuf out;
    sbuf_init(&out);
    CHECK(lang_obj_write_macho32(&obj, &out));
    const unsigned char *p = (const unsigned char *)out.data;

    CHECK_I64(rd_u32(p + 16), 2);   /* ncmds：段 + LC_SYMTAB */
    CHECK_I64(rd_u32(p + 20), 216); /* 56 + 68*2 + 24 */
    CHECK_I64(rd_u32(p + 76), 2);   /* nsects */
    macho_segment_invariants(p, false);

    const unsigned char *s0 = p + 84;
    const unsigned char *s1 = s0 + MACHO_SECTION_LEN_32;
    CHECK(memcmp(s0, "__text", 6) == 0);
    CHECK(memcmp(s1, "__data", 6) == 0);
    /* .data 的 addr 按对齐 8 上抬到 8（__text 6 字节，ADR-0047 D3 同口径） */
    CHECK_I64(rd_u32(s1 + 32), 8);

    /* 重定位：VANILLA(0) + pcrel/length 区分 pc 相对与绝对 */
    uint32_t reloff = rd_u32(s0 + 48);
    uint32_t nreloc = rd_u32(s0 + 52);
    CHECK_I64(nreloc, 1);
    uint32_t info = rd_u32(p + reloff + 4);
    CHECK_I64(info & 0xFFFFFF, 1);  /* 目标符号 g 的下标 */
    CHECK_I64((info >> 24) & 1, 1); /* pcrel */
    CHECK_I64((info >> 25) & 3, 2); /* length = 4 字节 */
    CHECK_I64((info >> 27) & 1, 1); /* extern */
    CHECK_I64((info >> 28) & 0xF, MACHO_GENERIC_RELOC_VANILLA);

    uint32_t dreloff = rd_u32(s1 + 48);
    uint32_t dinfo = rd_u32(p + dreloff + 4);
    CHECK_I64((dinfo >> 24) & 1, 0); /* 绝对：pcrel = 0 */
    CHECK_I64((dinfo >> 25) & 3, 2);

    /* nlist 12 字节：_start/本地在前、extern 在后 */
    const unsigned char *st = p + 84 + 2 * MACHO_SECTION_LEN_32;
    CHECK_I64(rd_u32(st), MACHO_LC_SYMTAB);
    uint32_t symoff = rd_u32(st + 8);
    uint32_t nsyms = rd_u32(st + 12);
    CHECK_I64(nsyms, 2);
    CHECK_I64(p[symoff + 4], MACHO_N_SECT | MACHO_N_EXT);                      /* f */
    CHECK_I64(p[symoff + MACHO_NLIST_LEN_32 + 4], MACHO_N_UNDF | MACHO_N_EXT); /* g */

    sbuf_free(&out);
    lang_obj_free(&obj);
}

static void test_obj32_errors(void) {
    /* bits 与格式强制绑定（ADR-0048 D2） */
    elf32_fail("bits 64\nsection .text\nret\n");
    elf32_fail("bits 16\nsection .text\nret\n");
    win32_fail("bits 64\nsection .text\nret\n");
    macho32_fail("bits 64\nsection .text\nret\n");

    /* 32 位格式没有 64 位重定位：`dq sym` 一律拒收（ADR-0048 D4） */
    elf32_fail("extern g\nsection .data\n    dq g\n");
    win32_fail("extern g\nsection .data\n    dq g\n");
    macho32_fail("extern g\nsection .data\n    dq g\n");

    /* COFF i386 没有 8/16 位重定位（ADR-0048 D5），elf32/macho32 支持 */
    win32_fail("extern g\nsection .text\n    dw g\n");
    win32_fail("extern g\nsection .text\n    db g\n");
    LangObj obj;
    elf32_ok("extern g\n"
             "section .text\n"
             "    dw g\n"
             "    db g\n",
             &obj);
    CHECK_I64(obj.secs[0].relocs[0].type, LANG_R_X86_64_16);
    CHECK_I64(obj.secs[0].relocs[1].type, LANG_R_X86_64_8);
    lang_obj_free(&obj);
    macho32_ok("extern g\n"
               "section .text\n"
               "    dw g\n"
               "    db g\n",
               &obj);
    lang_obj_free(&obj);

    /* 32 位绝对寻址在 macho32 下合法（与 macho64 相反，ADR-0048 D6） */
    macho32_ok("extern g\nsection .text\n    mov eax, [g]\n", &obj);
    lang_obj_free(&obj);
    macho64_fail("extern g\nsection .text\n    mov eax, [abs g]\n");
}

/* ---------- ADR-0278 D2：COFF COMDAT 节声明 ---------- */

/* 读 1 起始的第 n 个节符号的 aux 记录。 */
static const unsigned char *coff_sec_aux(const unsigned char *p, size_t n_secs, size_t sec_index) {
    const uint32_t symptr = rd_u32(p + 8);
    (void)n_secs;
    return p + symptr + (sec_index * 2) * COFF_SYM_LEN + COFF_SYM_LEN;
}

/* 符号名（COFF 短名规则：不足 8 字节直接内联）。 */
static bool coff_sym_name_is(const unsigned char *sym, const char *want) {
    size_t n = strlen(want);
    if (n > COFF_SYM_NAME_MAX) {
        return false;
    }
    return memcmp(sym, want, n) == 0 && sym[n] == 0;
}

static void test_coff_comdat_writer(void) {
    LangObj obj;
    SBuf out;

    /* nodup..largest 六个选择号按顺序映射 1..6，节头置 LNK_COMDAT。 */
    static const struct {
        const char *name;
        int sel;
    } sels[] = {
        {"nodup", 1}, {"any", 2}, {"same_size", 3}, {"exact", 4}, {"largest", 6},
    };
    for (size_t i = 0; i < sizeof sels / sizeof sels[0]; i++) {
        char src[160];
        snprintf(src, sizeof src, "global f\nsection .text(exec, comdat=%s, leader=f)\nf: ret\n",
                 sels[i].name);
        win64_ok(src, &obj);
        CHECK_I64(obj.n_secs, 1);
        CHECK_I64(obj.secs[0].comdat_sel, sels[i].sel);
        CHECK_I64(obj.secs[0].comdat_assoc, 0);
        sbuf_init(&out);
        CHECK(lang_obj_write_win64(&obj, &out));
        const unsigned char *p = (const unsigned char *)out.data;
        CHECK_I64(rd_u32(p + 56) & COFF_SCN_LNK_COMDAT, COFF_SCN_LNK_COMDAT);
        const unsigned char *aux = coff_sec_aux(p, obj.n_secs, 0);
        CHECK_I64(rd_u16(aux + 12), 0);  /* Number：仅 assoc 用 */
        CHECK_I64(aux[14], sels[i].sel); /* Selection */
        /* leader 是普通 EXTERNAL 符号（无合成符号、aux 数量不变）。 */
        CHECK_I64(rd_u32(p + 12), 3); /* .text+aux、f 共 3 条 */
        const unsigned char *fs = p + rd_u32(p + 8) + 2 * COFF_SYM_LEN;
        CHECK(coff_sym_name_is(fs, "f"));
        CHECK_I64(rd_u16(fs + 12), 1); /* SectionNumber */
        CHECK_I64(fs[16], COFF_SYM_CLASS_EXTERNAL);
        CHECK_I64(fs[17], 0);
        sbuf_free(&out);
        lang_obj_free(&obj);
    }

    /* assoc(5)：aux+12 写 1 起始的关联节号，aux+14 写 5；目标可在后声明。 */
    win64_ok("global f\n"
             "section .text(exec, comdat=nodup, leader=f)\n"
             "f: ret\n"
             "section .text.part(exec, comdat=assoc, assoc=.text)\n"
             "nop\n",
             &obj);
    CHECK_I64(obj.n_secs, 2);
    CHECK_I64(obj.secs[0].comdat_sel, 1);
    CHECK_I64(obj.secs[1].comdat_sel, 5);
    CHECK_I64(obj.secs[1].comdat_assoc, 1);
    sbuf_init(&out);
    CHECK(lang_obj_write_win64(&obj, &out));
    const unsigned char *p = (const unsigned char *)out.data;
    CHECK_I64(rd_u32(p + 20 + 40 + 36) & COFF_SCN_LNK_COMDAT, COFF_SCN_LNK_COMDAT);
    const unsigned char *aux = coff_sec_aux(p, obj.n_secs, 1);
    CHECK_I64(rd_u16(aux + 12), 1);
    CHECK_I64(aux[14], 5);
    sbuf_free(&out);
    lang_obj_free(&obj);

    /* win32 与 win64 共用写手：同样的 flag 与 aux 字节。 */
    {
        LangAsmOptions aopt;
        memset(&aopt, 0, sizeof aopt);
        aopt.format = LANG_FMT_WIN32;
        CHECK(asm_obj_opt("global f\nsection .text(exec, comdat=any, leader=f)\nf: ret\n", &aopt,
                          &obj));
        CHECK_I64(obj.secs[0].comdat_sel, 2);
        sbuf_init(&out);
        CHECK(lang_obj_write_win32(&obj, &out));
        p = (const unsigned char *)out.data;
        CHECK_I64(rd_u32(p + 56) & COFF_SCN_LNK_COMDAT, COFF_SCN_LNK_COMDAT);
        aux = coff_sec_aux(p, obj.n_secs, 0);
        CHECK_I64(aux[14], 2);
        sbuf_free(&out);
        lang_obj_free(&obj);
    }

    /* 未声明 comdat 的节：flag 与 aux 保持原样（既有字节不变）。 */
    win64_ok("nop\n", &obj);
    CHECK_I64(obj.secs[0].comdat_sel, 0);
    sbuf_init(&out);
    CHECK(lang_obj_write_win64(&obj, &out));
    p = (const unsigned char *)out.data;
    CHECK_I64(rd_u32(p + 56) & COFF_SCN_LNK_COMDAT, 0);
    aux = coff_sec_aux(p, obj.n_secs, 0);
    CHECK_I64(rd_u16(aux + 12), 0);
    CHECK_I64(aux[14], 0);
    sbuf_free(&out);
    lang_obj_free(&obj);
}

static void test_coff_comdat_errors(void) {
    /* 方言/格式门禁 → AS299（tatum + COFF 才接受）。 */
    expect_section_name_error("section .text(comdat=any, leader=f)\nnop\n", SEC_DIALECT_NASM,
                              LANG_FMT_WIN64, "AS299");
    expect_section_name_error("section .text(comdat=any, leader=f)\nnop\n", SEC_DIALECT_MASM,
                              LANG_FMT_WIN64, "AS299");
    expect_section_name_error("section .text(comdat=any, leader=f)\nnop\n", SEC_DIALECT_TATUM,
                              LANG_FMT_ELF64, "AS299");
    expect_section_name_error("section .text(comdat=any, leader=f)\nnop\n", SEC_DIALECT_TATUM,
                              LANG_FMT_MACHO64, "AS299");
    /* 非对象格式仍走既有的 AS150（节属性需要对象格式）。 */
    expect_section_name_error("section .text(comdat=any)\nnop\n", SEC_DIALECT_TATUM, LANG_FMT_BIN,
                              "AS150");

    /* 语义违规 → AS300。 */
    /* 未知选择值。 */
    expect_section_name_error("global f\nsection .text(comdat=nope, leader=f)\nf: ret\n",
                              SEC_DIALECT_TATUM, LANG_FMT_WIN64, "AS300");
    /* 缺 leader。 */
    expect_section_name_error("section .text(comdat=any)\nret\n", SEC_DIALECT_TATUM, LANG_FMT_WIN64,
                              "AS300");
    /* leader 未定义。 */
    expect_section_name_error("section .text(comdat=any, leader=nosuch)\nret\n", SEC_DIALECT_TATUM,
                              LANG_FMT_WIN64, "AS300");
    /* leader 不是 global：COFF 里只会写成 STATIC，链接器认不出 COMDAT key。 */
    expect_section_name_error("section .text(comdat=any, leader=f)\nf: ret\n", SEC_DIALECT_TATUM,
                              LANG_FMT_WIN64, "AS300");
    /* leader 定义在别的节。 */
    expect_section_name_error(
        "global g\nsection .data\ng: db 1\nsection .text(comdat=any, leader=g)\nret\n",
        SEC_DIALECT_TATUM, LANG_FMT_WIN64, "AS300");
    /* assoc 缺目标 / 与 leader 混用 / 目标不存在 / 自指 / 目标非 COMDAT。 */
    expect_section_name_error("section .text(comdat=assoc)\nnop\n", SEC_DIALECT_TATUM,
                              LANG_FMT_WIN64, "AS300");
    expect_section_name_error("global f\nsection .text(comdat=any, leader=f, assoc=.data)\nf: ret\n"
                              "section .data\ndb 1\n",
                              SEC_DIALECT_TATUM, LANG_FMT_WIN64, "AS300");
    expect_section_name_error("section .text(comdat=assoc, assoc=.nope)\nnop\n", SEC_DIALECT_TATUM,
                              LANG_FMT_WIN64, "AS300");
    expect_section_name_error("section .text(comdat=assoc, assoc=.text)\nnop\n", SEC_DIALECT_TATUM,
                              LANG_FMT_WIN64, "AS300");
    expect_section_name_error(
        "section .data\ndb 1\nsection .text(comdat=assoc, assoc=.data)\nnop\n", SEC_DIALECT_TATUM,
        LANG_FMT_WIN64, "AS300");
    /* 关联目标自身也是 associative：不允许链式关联。 */
    expect_section_name_error(
        "section .a(comdat=assoc, assoc=.b)\nnop\nsection .b(comdat=assoc, assoc=.a)\nnop\n",
        SEC_DIALECT_TATUM, LANG_FMT_WIN64, "AS300");
    /* 重复属性沿用 AS148。 */
    expect_section_name_error(
        "global f\nsection .text(comdat=any, comdat=nodup, leader=f)\nf: ret\n", SEC_DIALECT_TATUM,
        LANG_FMT_WIN64, "AS148");
}

/* TC-516 / BUG-089: MASM data directives in win64 COFF (.const/.data) must emit
 * ADDR64 relocations for QWORD <sym>, QWORD OFFSET <sym>, and dq <sym>. */
static void test_masm_win64_data_relocs(void) {
    static const char *const cases[] = {
        ".code\n"
        "matum_fn_a PROC\nret\nmatum_fn_a ENDP\n"
        "matum_fn_b PROC\nret\nmatum_fn_b ENDP\n"
        ".const\n"
        "PUBLIC __vtbl\n__vtbl:\n"
        "QWORD matum_fn_a\n"
        "QWORD matum_fn_b\n"
        "END\n",
        ".code\n"
        "matum_fn_a PROC\nret\nmatum_fn_a ENDP\n"
        "matum_fn_b PROC\nret\nmatum_fn_b ENDP\n"
        ".data\n"
        "PUBLIC __vtbl\n__vtbl:\n"
        "QWORD matum_fn_a\n"
        "QWORD matum_fn_b\n"
        "END\n",
        ".code\n"
        "matum_fn_a PROC\nret\nmatum_fn_a ENDP\n"
        "matum_fn_b PROC\nret\nmatum_fn_b ENDP\n"
        ".const\n"
        "PUBLIC __vtbl\n__vtbl:\n"
        "QWORD OFFSET matum_fn_a\n"
        "QWORD OFFSET matum_fn_b\n"
        "END\n",
        ".code\n"
        "matum_fn_a PROC\nret\nmatum_fn_a ENDP\n"
        "matum_fn_b PROC\nret\nmatum_fn_b ENDP\n"
        ".const\n"
        "PUBLIC __vtbl\n__vtbl:\n"
        "dq matum_fn_a\n"
        "dq matum_fn_b\n"
        "END\n",
    };
    static const char *const want_sec[] = {".rdata", ".data", ".rdata", ".rdata"};
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        LangObj obj;
        CHECK(asm_obj_dialect(cases[i], SEC_DIALECT_MASM, LANG_FMT_WIN64, &obj));
        if (obj.n_secs == 2) {
            CHECK_STR(obj.secs[1].name, want_sec[i]);
            CHECK_I64(obj.secs[1].bytes.len, 16);
            CHECK_I64(obj.secs[1].n_relocs, 2);
            if (obj.secs[1].n_relocs == 2) {
                CHECK_I64(obj.secs[1].relocs[0].offset, 0);
                CHECK_I64(obj.secs[1].relocs[0].type, LANG_R_X86_64_64);
                CHECK_STR(obj.syms[obj.secs[1].relocs[0].sym].name, "matum_fn_a");
                CHECK_I64(obj.secs[1].relocs[0].addend, 0);
                CHECK_I64(obj.secs[1].relocs[1].offset, 8);
                CHECK_I64(obj.secs[1].relocs[1].type, LANG_R_X86_64_64);
                CHECK_STR(obj.syms[obj.secs[1].relocs[1].sym].name, "matum_fn_b");
                CHECK_I64(obj.secs[1].relocs[1].addend, 0);
            }
            /* Verify serialized COFF section header has nrel=2 and type=0x0001. */
            SBuf out;
            sbuf_init(&out);
            CHECK(lang_obj_write_win64(&obj, &out));
            if (out.len >= 20 + 2 * 40) {
                const uint8_t *raw = (const uint8_t *)out.data;
                uint32_t rel_ptr = rd_u32(raw + 20 + 40 + 24);
                uint16_t n_rel = rd_u16(raw + 20 + 40 + 32);
                CHECK_I64(n_rel, 2);
                if (n_rel == 2 && rel_ptr + 20 <= out.len) {
                    CHECK_I64(rd_u16(raw + rel_ptr + 8), 0x0001);
                    CHECK_I64(rd_u16(raw + rel_ptr + 18), 0x0001);
                }
            }
            sbuf_free(&out);
        }
        lang_obj_free(&obj);
    }
}

static void run_tests(void) {
    test_bin_writer_concat();
    test_bin_writer_empty();
    test_bin_writer_nasm_section_align();
    test_global_extern_basic();
    test_global_extern_errors();
    test_section_attrs();
    test_section_attr_errors();
    test_section_dotted_names();
    test_section_bin_mode_unchanged();
    test_elf64_writer_minimal();
    test_win64_writer_minimal();
    test_win64_full_chain();
    test_elf64_writer_handbuilt_golden();
    test_data_relocs();
    test_dollar_reloc();
    test_same_section_diff();
    test_data_reloc_errors();
    test_dollar_reloc_second_section();
    test_mem_default_rel();
    test_mem_local_and_rel();
    test_mem_errors();
    test_mem_prefix_reloc();
    test_mov_imm_relocs();
    test_mov_rex2_relocs();
    test_branch_relocs();
    test_imm_reloc_errors();
    test_section_symbol_name_collision();
    test_mov_imm_resolved_const_range();
    test_win64_errors();
    test_macho64_writer_minimal();
    test_macho64_full_chain();
    test_macho64_sections_and_type();
    test_macho64_errors();
    test_macho64_pc32_addend_tail();
    test_elf32_writer_minimal();
    test_elf32_full_chain();
    test_win32_writer_minimal();
    test_win32_relocs();
    test_macho32_writer_minimal();
    test_macho32_full_chain();
    test_obj32_errors();
    test_symbol_type();
    test_symbol_type_errors();
    test_coff_comdat_writer();
    test_coff_comdat_errors();
    test_masm_win64_data_relocs();
}
