/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* .cfi_* 指令族单元测试（ADR-0282 D2/D3）。
 *
 * 覆盖：CIE/FDE 逐字节布局（x86-64 与 i386 两套 ABI）、多帧共用 CIE、
 * remember/restore 状态指令、.eh_frame 节属性与重定位，以及全部错误路径
 * （AS301：非 ELF 输出、帧外指令、未闭合帧、非法操作数、族外指令）。 */

#include "test_lang_asm_common.h"

/* 一条 x86-64 函数的标准 prologue：CFA = rsp+8、保存 rbp、再改用 rbp。 */
static const char *k_prologue64 = "bits 64\n"
                                  "section .text\n"
                                  "foo:\n"
                                  ".cfi_startproc\n"
                                  "push rbp\n"
                                  ".cfi_def_cfa_offset 16\n"
                                  ".cfi_offset rbp, -16\n"
                                  "mov rbp, rsp\n"
                                  ".cfi_def_cfa_register rbp\n"
                                  "pop rbp\n"
                                  "ret\n"
                                  ".cfi_endproc\n";

/* 同一段 prologue 的 i386 版本（数据对齐 -4、返回地址寄存器 8）。 */
static const char *k_prologue32 = "bits 32\n"
                                  "section .text\n"
                                  "foo:\n"
                                  ".cfi_startproc\n"
                                  "push ebp\n"
                                  ".cfi_def_cfa_offset 8\n"
                                  ".cfi_offset ebp, -8\n"
                                  "mov ebp, esp\n"
                                  ".cfi_def_cfa_register ebp\n"
                                  "pop ebp\n"
                                  "ret\n"
                                  ".cfi_endproc\n";

static LangAsmOptions elf_opt(LangAsmFormat fmt) {
    LangAsmOptions aopt;
    memset(&aopt, 0, sizeof aopt);
    aopt.format = fmt;
    aopt.nasm = 1;
    return aopt;
}

/* 断言节的完整字节。 */
static void check_section_bytes(const LangObjSection *s, const unsigned char *want, size_t n) {
    CHECK(s != NULL);
    if (!s) {
        return;
    }
    g_checks++;
    if (s->size != n || (n && memcmp(s->bytes.data, want, n) != 0)) {
        g_failures++;
        fprintf(stderr, "FAIL %s:%d: .eh_frame mismatch (got %zu bytes, want %zu)\n", __FILE__,
                __LINE__, (size_t)s->size, n);
        fprintf(stderr, "  got: ");
        for (size_t i = 0; i < s->bytes.len; i++) {
            fprintf(stderr, "%02x", (unsigned char)s->bytes.data[i]);
        }
        fprintf(stderr, "\n  want: ");
        for (size_t i = 0; i < n; i++) {
            fprintf(stderr, "%02x", want[i]);
        }
        fprintf(stderr, "\n");
    }
}

static void test_elf64_frame(void) {
    LangAsmOptions aopt = elf_opt(LANG_FMT_ELF64);
    LangObj obj;
    CHECK(asm_src_obj(k_prologue64, &aopt, &obj));
    LangObjSection *s = obj_find_sec(&obj, ".eh_frame");
    /* CIE（version 1、增广 "zR"、代码对齐 1、数据对齐 -8、RA=16、
     * 初始 CFI_def_cfa rsp+8 + offset RA）后跟一条 FDE（code size 6）。 */
    const unsigned char want[] = {
        0x14, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x7a, 0x52, 0x00,
        0x01, 0x78, 0x10, 0x01, 0x1b, 0x0c, 0x07, 0x08, 0x90, 0x01, 0x00, 0x00,
        0x14, 0x00, 0x00, 0x00, 0x1c, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x06, 0x00, 0x00, 0x00, 0x00, 0x0e, 0x10, 0x86, 0x02, 0x0d, 0x06, 0x00,
    };
    check_section_bytes(s, want, sizeof want);
    if (s) {
        CHECK(s->type == LANG_SEC_PROGBITS);
        CHECK(s->flags == 2); /* SHF_ALLOC */
        CHECK(s->align == 8);
        CHECK(s->n_relocs == 1);
        if (s->n_relocs == 1) {
            /* initial_location：.text 节符号 + 节内偏移 0 的 PC32。 */
            CHECK(s->relocs[0].offset == 0x20);
            CHECK(s->relocs[0].type == LANG_R_X86_64_PC32);
            CHECK(s->relocs[0].sym == 1);
            CHECK(s->relocs[0].addend == 0);
        }
    }
    lang_obj_free(&obj);
}

static void test_elf32_frame(void) {
    LangAsmOptions aopt = elf_opt(LANG_FMT_ELF32);
    LangObj obj;
    CHECK(asm_src_obj(k_prologue32, &aopt, &obj));
    LangObjSection *s = obj_find_sec(&obj, ".eh_frame");
    /* 同一 prologue 的 i386 口径：数据对齐 -4（0x7c）、RA=8、CFA=esp+4。 */
    const unsigned char want[] = {
        0x14, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x7a, 0x52, 0x00,
        0x01, 0x7c, 0x08, 0x01, 0x1b, 0x0c, 0x04, 0x04, 0x88, 0x01, 0x00, 0x00,
        0x14, 0x00, 0x00, 0x00, 0x1c, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x05, 0x00, 0x00, 0x00, 0x00, 0x0e, 0x08, 0x85, 0x02, 0x0d, 0x05, 0x00,
    };
    check_section_bytes(s, want, sizeof want);
    if (s) {
        CHECK(s->n_relocs == 1);
        if (s->n_relocs == 1) {
            CHECK(s->relocs[0].offset == 0x20);
            CHECK(s->relocs[0].type == LANG_R_X86_64_PC32);
            CHECK(s->relocs[0].addend == 0);
        }
    }
    lang_obj_free(&obj);
}

/* 两个帧共用一个 CIE：第二条 FDE 的 CIE 指针指向节首的 CIE。 */
static void test_two_frames_share_cie(void) {
    const char *src = "bits 64\n"
                      "section .text\n"
                      "foo:\n"
                      ".cfi_startproc\n"
                      "nop\n"
                      ".cfi_endproc\n"
                      "bar:\n"
                      ".cfi_startproc\n"
                      "ret\n"
                      ".cfi_endproc\n";
    LangAsmOptions aopt = elf_opt(LANG_FMT_ELF64);
    LangObj obj;
    CHECK(asm_src_obj(src, &aopt, &obj));
    LangObjSection *s = obj_find_sec(&obj, ".eh_frame");
    const unsigned char want[] = {
        0x14, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x7a, 0x52, 0x00, 0x01,
        0x78, 0x10, 0x01, 0x1b, 0x0c, 0x07, 0x08, 0x90, 0x01, 0x00, 0x00, 0x10, 0x00,
        0x00, 0x00, 0x1c, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x30, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    };
    check_section_bytes(s, want, sizeof want);
    if (s) {
        CHECK(s->n_relocs == 2);
        if (s->n_relocs == 2) {
            CHECK(s->relocs[0].offset == 0x20);
            CHECK(s->relocs[0].addend == 0);
            CHECK(s->relocs[1].offset == 0x34);
            CHECK(s->relocs[1].addend == 1);
        }
    }
    lang_obj_free(&obj);
}

/* remember/restore_state、register、restore 的指令字节。 */
static void test_state_and_register_rules(void) {
    const char *src = "bits 64\n"
                      "section .text\n"
                      "f:\n"
                      ".cfi_startproc\n"
                      ".cfi_remember_state\n"
                      ".cfi_restore_state\n"
                      ".cfi_register rbx, rax\n"
                      ".cfi_restore r12\n"
                      "mul rbx\n"
                      "ret\n"
                      ".cfi_endproc\n";
    LangAsmOptions aopt = elf_opt(LANG_FMT_ELF64);
    LangObj obj;
    CHECK(asm_src_obj(src, &aopt, &obj));
    LangObjSection *s = obj_find_sec(&obj, ".eh_frame");
    const unsigned char want[] = {
        0x14, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x7a, 0x52, 0x00,
        0x01, 0x78, 0x10, 0x01, 0x1b, 0x0c, 0x07, 0x08, 0x90, 0x01, 0x00, 0x00,
        0x14, 0x00, 0x00, 0x00, 0x1c, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x04, 0x00, 0x00, 0x00, 0x00, 0x0a, 0x0b, 0x09, 0x03, 0x00, 0xcc, 0x00,
    };
    check_section_bytes(s, want, sizeof want);
    lang_obj_free(&obj);
}

/* .cfi_def_cfa 直接给出寄存器与非倍数偏移（此处 16 是 -8 的倍数）。 */
static void test_def_cfa(void) {
    const char *src = "bits 64\n"
                      "section .text\n"
                      "f:\n"
                      ".cfi_startproc\n"
                      ".cfi_def_cfa rax, 16\n"
                      "ret\n"
                      ".cfi_endproc\n";
    LangAsmOptions aopt = elf_opt(LANG_FMT_ELF64);
    LangObj obj;
    CHECK(asm_src_obj(src, &aopt, &obj));
    LangObjSection *s = obj_find_sec(&obj, ".eh_frame");
    CHECK(s != NULL);
    if (s && s->size >= 24) {
        const unsigned char *fde = (const unsigned char *)s->bytes.data + 24;
        /* 指令区从 FDE 的第 9 字节起：0x0c 0x00 0x10（def_cfa rax, 16）。 */
        CHECK(fde[17] == 0x0c && fde[18] == 0x00 && fde[19] == 0x10);
    }
    lang_obj_free(&obj);
}

static void test_errors(void) {
    LangAsmOptions aopt = elf_opt(LANG_FMT_ELF64);

    /* 帧外指令 */
    asm_fail_code_pos_opt("bits 64\nsection .text\nf:\n.cfi_endproc\n", &aopt, "AS301", 4, 2,
                          "outside a call frame");
    asm_fail_code_pos_opt("bits 64\nsection .text\nf:\n.cfi_def_cfa_offset 16\n", &aopt, "AS301", 4,
                          2, "outside a call frame");

    /* 未闭合帧：位置报 .cfi_startproc 处 */
    asm_fail_code_pos_opt("bits 64\nsection .text\nf:\n.cfi_startproc\nret\n", &aopt, "AS301", 4, 2,
                          "without a matching .cfi_endproc");

    /* 重复 startproc */
    asm_fail_code_pos_opt(
        "bits 64\nsection .text\nf:\n.cfi_startproc\n.cfi_startproc\nret\n.cfi_endproc\n", &aopt,
        "AS301", 5, 2, "inside an open frame");

    /* .cfi_offset 的偏移不是数据对齐因子的倍数 */
    asm_fail_code_pos_opt(
        "bits 64\nsection .text\nf:\n.cfi_startproc\n.cfi_offset rbp, -10\nret\n.cfi_endproc\n",
        &aopt, "AS301", 5, 13, "multiple of the data alignment");

    /* 寄存器操作数缺失 / 不是寄存器 */
    asm_fail_code_pos_opt(
        "bits 64\nsection .text\nf:\n.cfi_startproc\n.cfi_register rbx\nret\n.cfi_endproc\n", &aopt,
        "AS301", 5, 2, "two register operands");

    /* 族外指令（.cfi_lsda 未纳入本批） */
    asm_fail_code_pos_opt(
        "bits 64\nsection .text\nf:\n.cfi_startproc\n.cfi_lsda 1, 2\nret\n.cfi_endproc\n", &aopt,
        "AS301", 5, 2, "unsupported call frame directive");

    /* 非 ELF 对象输出 */
    LangAsmOptions bopt;
    memset(&bopt, 0, sizeof bopt);
    bopt.format = LANG_FMT_BIN;
    bopt.nasm = 1;
    asm_fail_code_pos_opt("bits 64\nf:\n.cfi_startproc\nret\n.cfi_endproc\n", &bopt, "AS301", 3, 2,
                          "requires ELF object output");

    /* 非 NASM 方言保持原有行为（`tatum` 方言把点号当头记号拒收，AS165） */
    LangAsmOptions topt;
    memset(&topt, 0, sizeof topt);
    topt.format = LANG_FMT_ELF64;
    asm_fail_code_pos_opt("bits 64\nsection .text\nf:\n.cfi_startproc\nret\n.cfi_endproc\n", &topt,
                          "AS165", 4, 1, "got '.'");
}

static void run_tests(void) {
    g_pool = lang_pool_new();
    diag_init(&g_diag, quiet_sink, NULL);
    diag_bind(&g_diag);

    test_elf64_frame();
    test_elf32_frame();
    test_two_frames_share_cie();
    test_state_and_register_rules();
    test_def_cfa();
    test_errors();

    lang_pool_free(g_pool);
    g_pool = NULL;
}

TEST_MAIN()
