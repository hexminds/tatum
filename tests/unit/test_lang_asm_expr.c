/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* 汇编器表达式求值单元测试（由 test_lang_asm.c 拆分）。
 *
 * 覆盖远指针符号求值、操作数宽度默认、FIXED n64 限定、
 * #assert 与内省内建函数。 */

#include "test_lang_asm_common.h"

static void run_tests(void) {
    g_pool = lang_pool_new();
    diag_init(&g_diag, quiet_sink, NULL);
    diag_bind(&g_diag);

    /* ---------------- 远指针的符号求值（ADR-0027 / TC-028） ----------------
     * 偏移侧接受含符号的常量表达式，求值为**绝对地址**（org 参与），与
     * moffs/[disp] 同口径、与 NASM 3.02 同字节；段侧仍必须是常量（标签值
     * 是地址、不是选择子，ADR-0027 D2 的刻意偏离）。偏移宽度只随模式
     * （2/4 字节）、与值无关 → 两趟定长，值域在发射期判（D4）。 */
    asm_ok("bits 16\norg 0x7C00\njmp 0x1000:target\ntarget:\nnop\n",
           (const unsigned char *)"\xEA\x05\x7C\x00\x10\x90", 6);
    asm_ok("bits 16\norg 0x7C00\ncall 0x1000:target\ntarget:\nnop\n",
           (const unsigned char *)"\x9A\x05\x7C\x00\x10\x90", 6);
    asm_ok("bits 16\norg 0x7C00\njmp 0x1000:target+4\ntarget:\nnop\n",
           (const unsigned char *)"\xEA\x09\x7C\x00\x10\x90", 6);
    /* 无 org：符号值就是节内偏移。 */
    asm_ok("bits 16\njmp 0x1000:target\ntarget:\nnop\n",
           (const unsigned char *)"\xEA\x05\x00\x00\x10\x90", 6);
    /* bits 32 的偏移 4 字节（ADR-0024 §8.2）。 */
    asm_ok("bits 32\norg 0x10000\njmp 0x1000:target\ntarget:\nnop\n",
           (const unsigned char *)"\xEA\x07\x00\x01\x00\x00\x10\x90", 8);
    /* 段侧写符号：标签值是地址，差一个 /16 折算，拒绝（NASM 会编出字节）。 */
    asm_fail_msg("bits 16\nfar_sym:\njmp far_sym:0x10\n",
                 "far pointer segment must be a constant");
    /* 符号越界在第二趟报（org 把 target 推到 16 位之外）。 */
    asm_fail_msg("bits 16\norg 0x10000\njmp 0x1000:target\ntarget:\nnop\n",
                 "far pointer offset out of 16-bit range");
    asm_fail_msg("bits 16\njmp 0x1000:nosuch\n", "undefined symbol");
    asm_fail_msg("bits 16\njmp far ax\n",
                 "'far' requires a memory operand");
    asm_fail_msg("bits 16\nles ax, byte [bx]\n", "operand size mismatch");

    /* ---------------- 宽度默认的见证套件（ADR-0054 D2） ----------------
     * 这些形状**不写宽度**、由行序与类型词替用户选。行序是 ADR-0002 的
     * 唯一真相（没有第二份优先级数据），所以只能用字节把它们钉住：
     * 谁要按 NASM / MASM 的字节去「修正」tatum，这里必须红。
     * 三格是三家各不相同的实例——`mov word [rax], es` 是 `66 8C 00`
     * （MASM / NASM 都给 `8C 00`）、`mov eax, ebx` 是 `89 D8`
     * （MASM 给 `8B C3`）、`mov dword [rax], es` 是**报错**
     * （MASM `A2022`、NASM `invalid operand sizes`，tatum 原先接受）。 */
    asm_ok("bits 64\npush [rax]\n", (const unsigned char *)"\xFF\x30", 2);
    asm_ok("bits 64\npop [rax]\n", (const unsigned char *)"\x8F\x00", 2);
    asm_ok("bits 64\ncall [rax]\n", (const unsigned char *)"\xFF\x10", 2);
    asm_ok("bits 64\nmov word [rax], es\n",
           (const unsigned char *)"\x66\x8C\x00", 3);
    asm_ok("bits 64\nmov eax, ebx\n", (const unsigned char *)"\x89\xD8", 2);
    asm_ok("bits 64\nvpmovsxbw xmm0, [rax]\n",
           (const unsigned char *)"\xC4\xE2\x79\x20\x00", 5);
    asm_fail_msg("bits 64\nmov dword [rax], es\n", "2-byte memory operand");
    /* 反例同样是见证：GPR 族裸内存是**真多解**（`FE 00` / `FF 00` /
     * `48 FF 00` 都合法），必须报错；只有 NASM 悄悄取了最窄的 `FE 00`。 */
    asm_fail_msg("bits 64\ninc [rax]\n", "operand size required");

    /* ---------------- FIXED 的 n64 模式限定（ADR-0014 / TC-014） ----------------
     * 段寄存器 push/pop 的单字节形式（06/07/0E/16/17/1E/1F）自 8086 起
     * 可用，但 64 位模式整族被取消（只剩 fs/gs 的 0F A0/0F A8）。n64 是
     * only64 的镜像：判据是 bits == 64，不是「列出 16 与 32」。 */

    /* 64 位：七条全部报错。 */
    asm_fail_msg("bits 64\npush es\n", "is not available in 64-bit mode");
    asm_fail_msg("bits 64\npop es\n", "is not available in 64-bit mode");
    asm_fail_msg("bits 64\npush cs\n", "is not available in 64-bit mode");
    asm_fail_msg("bits 64\npush ss\n", "is not available in 64-bit mode");
    asm_fail_msg("bits 64\npop ss\n", "is not available in 64-bit mode");
    asm_fail_msg("bits 64\npush ds\n", "is not available in 64-bit mode");
    asm_fail_msg("bits 64\npop ds\n", "is not available in 64-bit mode");
    /* 16 位：七个单字节操作码零变化（此前的行为必须锁住）。 */
    asm_ok("bits 16\npush es\n", (const unsigned char *)"\x06", 1);
    asm_ok("bits 16\npop es\n", (const unsigned char *)"\x07", 1);
    asm_ok("bits 16\npush cs\n", (const unsigned char *)"\x0E", 1);
    asm_ok("bits 16\npush ss\n", (const unsigned char *)"\x16", 1);
    asm_ok("bits 16\npop ss\n", (const unsigned char *)"\x17", 1);
    asm_ok("bits 16\npush ds\n", (const unsigned char *)"\x1E", 1);
    asm_ok("bits 16\npop ds\n", (const unsigned char *)"\x1F", 1);
    /* n64 只挡段寄存器的单字节形式，同族的 gpr/mem 形式不受影响。 */
    asm_ok("bits 64\npush rax\n", (const unsigned char *)"\x50", 1);
    asm_ok("bits 64\npop rbx\n", (const unsigned char *)"\x5B", 1);
    asm_ok("bits 64\npush [rax]\n", (const unsigned char *)"\xFF\x30", 2);
    /* fs/gs 在 TC-017 已登记为段寄存器（ADR-0017）：64 位模式下它们是
     * 仅存的两个段寄存器，走 0F A0-A1 / 0F A8-A9（16 位与 64 位同字节）。 */
    asm_ok("bits 64\npush fs\n", (const unsigned char *)"\x0F\xA0", 2);
    asm_ok("bits 64\npop fs\n", (const unsigned char *)"\x0F\xA1", 2);
    asm_ok("bits 64\npush gs\n", (const unsigned char *)"\x0F\xA8", 2);
    asm_ok("bits 64\npop gs\n", (const unsigned char *)"\x0F\xA9", 2);


    /* ---------------- TC-401 / ADR-0250 D2-D4: Tier B/C and #assert ---------------- */
    {
        /* Tier B numeric value in a data operand and in an assertion. */
        const unsigned char b64[] = {0x90, 0x40};
        asm_ok("bits 64\nnop\n#assert (__BITS__ == 64, \"bits\")\n"
               "db __BITS__\n",
               b64, sizeof b64);
        const unsigned char b16[] = {0x10};
        asm_ok("bits 16\n#assert (__BITS__ == 16, \"bits\")\n"
               "db __BITS__\n",
               b16, sizeof b16);

        /* cpu_has follows the current cpu directive; no directive allows all. */
        asm_ok("bits 64\n#assert (cpu_has(\"avx2\") == 1, \"default\")\n", NULL, 0);
        asm_ok("bits 16\ncpu 8086\n#assert (cpu_has(\"avx2\") == 0, \"no avx2\")\n"
               "#assert (cpu_has(\"i8086\") == 1, \"8086\")\n",
               NULL, 0);
        asm_ok("bits 16\ncpu 286\n#assert (cpu_has(\"i286\") == 1, \"286\")\n", NULL, 0);
        asm_fail_code_pos("bits 64\n#assert (cpu_has(\"not_a_feature\") == 1, \"x\")\n",
                          "EX028", 2, 10, "unknown ISA feature");

        /* __SECTION__ / section_of() string comparisons. */
        asm_ok("section .data\n#assert (__SECTION__ == \".data\", \"cur\")\n"
               "section .rodata\n"
               "#assert (__SECTION__ != \".data\" && __SECTION__ == \".rodata\", \"cur2\")\n",
               NULL, 0);

        /* sym_kind: label / undefined / extern / equ; section_of: label /
         * undefined / extern / equ. */
        asm_ok("section .text\nstart:\n nop\n"
               "#assert (sym_kind(start) == 1, \"label\")\n"
               "#assert (sym_kind(nope) == 0, \"undef\")\n"
               "#assert (section_of(start) == \".text\", \"sec\")\n"
               "#assert (section_of(nope) == \"\", \"undef sec\")\n",
               (const unsigned char *)"\x90", 1);
        {
            LangAsmOptions aopt;
            memset(&aopt, 0, sizeof aopt);
            aopt.format = LANG_FMT_ELF64;
            aopt.nasm = 1;
            SBuf out;
            bool ok = asm_src_opt("x equ 5\nextern ext\nsection .data\n"
                                  "lbl: dd 1\n"
                                  "#assert (sym_kind(x) == 2, \"equ\")\n"
                                  "#assert (sym_kind(ext) == 3, \"extern\")\n"
                                  "#assert (section_of(lbl) == \".data\", \"data\")\n"
                                  "#assert (section_of(x) == \"\", \"equ sec\")\n"
                                  "#assert (section_of(ext) == \"\", \"ext sec\")\n",
                                  &aopt, &out);
            CHECK(ok);
            sbuf_free(&out);
        }

        /* $/$$ use the position recorded for the assertion in pass 1;
         * forward labels participate in ranges. */
        asm_ok("section .text\nstart:\n nop\n"
               "#assert (start - $$ == 0, \"start\")\n"
               "#assert ($ - start == 1, \"dollar\")\n"
               "end:\n"
               "#assert (end - start == 1, \"range\")\n",
               (const unsigned char *)"\x90", 1);

        /* A failing assertion reports EX071 with its source position and
         * message; a missing message fails at parse time. */
        asm_fail_code_pos("section .text\nstart:\n nop\n"
                          "#assert (start == 1, \"boom\")\n",
                          "EX071", 4, 2, "assertion failed: boom");
        asm_fail_code_pos("#assert (1 == 1)\n", "PA024", 1, 16,
                          "expected ',' and a message string");

        /* Tier C and string values are rejected outside #assert (EX070). */
        asm_fail_code_pos("section .text\nstart:\n nop\ndb sym_kind(start)\n",
                          "EX070", 4, 4, "'sym_kind' is only allowed inside '#assert'");
        asm_fail_code_pos("section .text\nstart:\n nop\ndb section_of(start)\n",
                          "EX070", 4, 4, "'section_of' is string-valued");
        asm_fail_code_pos("section .text\n\ndb __SECTION__\n", "EX070", 3, 4,
                          "'__SECTION__' is string-valued");
        asm_fail_code_pos("section .text\n#assert (__SECTION__ == 1, \"x\")\n", "EX070", 2, 22,
                          "only be compared with another string");

        /* Tier B/C names in expansion-time conditionals report EX069. */
        asm_fail_code_pos("#if (__BITS__ == 64) {\n    db 1\n}\n", "EX069", 1, 6,
                          "builtin requires assembly context");
        asm_fail_code_pos("#if (cpu_has(\"avx2\") == 1) {\n    db 1\n}\n", "EX069", 1, 6,
                          "builtin requires assembly context");

        /* #assert works inside a macro body; failure keeps the call site. */
        asm_ok("#macro chk(n) {\n"
               "    #assert (n == 1, \"n1\")\n"
               "    db n\n"
               "}\n"
               "chk(1)\n",
               (const unsigned char *)"\x01", 1);
        asm_fail_msg("#macro chk(n) {\n"
                     "    #assert (n == 1, \"n1\")\n"
                     "}\n"
                     "chk(2)\n",
                     "assertion failed: n1");
    }

    /* ---------------- TC-407 / ADR-0255: seven new introspection builtins ---------------- */
    {
        LangAsmOptions aopt;
        SBuf out;
        bool ok;

        /* __CPU__: string-valued, defaults to "all" and follows `cpu`. */
        asm_ok("bits 64\n#assert (__CPU__ == \"all\", \"default\")\n", NULL, 0);
        asm_ok("bits 16\ncpu 8086\n#assert (__CPU__ == \"8086\", \"cpu\")\n", NULL, 0);
        asm_fail_code_pos("bits 64\n#assert (__CPU__ == 1, \"x\")\n", "EX070", 2, 18,
                          "only be compared with another string");

        /* __SECTION_FLAGS__: Tier B, ELF64 SHF vocabulary (text=6, data=3,
         * rodata=2, bss=3); default .text before any section directive. */
        memset(&aopt, 0, sizeof aopt);
        aopt.format = LANG_FMT_ELF64;
        aopt.nasm = 1;
        ok = asm_src_opt("section .text\n#assert (__SECTION_FLAGS__ == 6, \"text\")\n"
                         "section .data\n#assert (__SECTION_FLAGS__ == 3, \"data\")\n"
                         "section .rodata\n#assert (__SECTION_FLAGS__ == 2, \"rodata\")\n"
                         "section .bss\n#assert (__SECTION_FLAGS__ == 3, \"bss\")\n",
                         &aopt, &out);
        CHECK(ok);
        sbuf_free(&out);
        ok = asm_src_opt("bits 64\n#assert (__SECTION_FLAGS__ == 6, \"pre\")\n", &aopt, &out);
        CHECK(ok);
        sbuf_free(&out);
        /* Tier B numeric value is usable in a data operand (tatum bin: ALLOC). */
        asm_ok("db __SECTION_FLAGS__\n", (const unsigned char *)"\x02", 1);

        /* __SECTION_ALIGN__: Tier C, max(attr_align, max_align). */
        ok = asm_src_opt("section .text\n#assert (__SECTION_ALIGN__ == 16, \"text\")\n"
                         "section .data\n#assert (__SECTION_ALIGN__ == 8, \"data\")\n",
                         &aopt, &out);
        CHECK(ok);
        sbuf_free(&out);
        ok = asm_src_opt("bits 64\n#assert (__SECTION_ALIGN__ == 16, \"pre\")\n", &aopt, &out);
        CHECK(ok);
        sbuf_free(&out);

        /* sym_type / sym_bind / sym_vis / sym_global (Tier C). */
        ok = asm_src_opt("bits 64\n"
                         "global foo:function\n"
                         "global w:weak\n"
                         "global h:hidden\n"
                         "global p:protected\n"
                         "global i:internal\n"
                         "global bar:data\n"
                         "section .text\n"
                         "foo:\n nop\n"
                         "w:\n nop\n"
                         "h:\n nop\n"
                         "p:\n nop\n"
                         "i:\n nop\n"
                         "section .data\n"
                         "bar: dd 1\n"
                         "#assert (sym_type(foo) == 2, \"func\")\n"
                         "#assert (sym_type(bar) == 1, \"object\")\n"
                         "#assert (sym_bind(foo) == 1, \"global bind\")\n"
                         "#assert (sym_global(foo) == 1, \"global\")\n"
                         "#assert (sym_bind(w) == 2, \"weak\")\n"
                         "#assert (sym_vis(w) == 0, \"weak default vis\")\n"
                         "#assert (sym_vis(h) == 2, \"hidden\")\n"
                         "#assert (sym_vis(p) == 3, \"protected\")\n"
                         "#assert (sym_vis(i) == 1, \"internal\")\n"
                         "#assert (sym_vis(foo) == 0, \"default vis\")\n"
                         "#assert (sym_global(h) == 1, \"hidden global\")\n"
                         "#assert (sym_type(nope) == 0, \"undef type\")\n"
                         "#assert (sym_bind(nope) == 0, \"undef bind\")\n"
                         "#assert (sym_vis(nope) == 0, \"undef vis\")\n"
                         "#assert (sym_global(nope) == 0, \"undef global\")\n",
                         &aopt, &out);
        CHECK(ok);
        sbuf_free(&out);

        /* Local (non-exported) label: derived bind stays LOCAL. */
        ok = asm_src_opt("bits 64\nsection .text\nlocal_lbl:\n nop\n"
                         "#assert (sym_bind(local_lbl) == 0, \"local\")\n"
                         "#assert (sym_global(local_lbl) == 0, \"local global\")\n"
                         "#assert (sym_type(local_lbl) == 0, \"local notype\")\n"
                         "#assert (sym_vis(local_lbl) == 0, \"local vis\")\n",
                         &aopt, &out);
        CHECK(ok);
        sbuf_free(&out);

        /* equ has no symbol record; extern keeps its undefined record. */
        ok = asm_src_opt("bits 64\nx equ 5\nextern ext\nsection .data\n"
                         "#assert (sym_type(x) == 0, \"equ type\")\n"
                         "#assert (sym_bind(x) == 0, \"equ bind\")\n"
                         "#assert (sym_vis(x) == 0, \"equ vis\")\n"
                         "#assert (sym_global(x) == 0, \"equ global\")\n"
                         "#assert (sym_type(ext) == 0, \"extern type\")\n"
                         "#assert (sym_bind(ext) == 1, \"extern bind\")\n"
                         "#assert (sym_global(ext) == 1, \"extern global\")\n",
                         &aopt, &out);
        CHECK(ok);
        sbuf_free(&out);

        /* Wrong arity / argument type. */
        asm_fail_msg("bits 64\nsection .text\nstart:\n nop\n"
                     "#assert (sym_type(start, 1) == 2, \"x\")\n",
                     "sym_type() expects one identifier");
        asm_fail_msg("bits 64\nsection .text\nstart:\n nop\n"
                     "#assert (sym_type(\"s\") == 2, \"x\")\n",
                     "sym_type() expects one identifier");

        /* Tier C names rejected outside #assert (EX070). */
        asm_fail_code_pos("section .text\nstart:\n nop\ndb sym_type(start)\n", "EX070", 4, 4,
                          "'sym_type' is only allowed inside '#assert'");
        asm_fail_code_pos("section .text\nstart:\n nop\ndb sym_bind(start)\n", "EX070", 4, 4,
                          "'sym_bind' is only allowed inside '#assert'");
        asm_fail_code_pos("section .text\nstart:\n nop\ndb sym_vis(start)\n", "EX070", 4, 4,
                          "'sym_vis' is only allowed inside '#assert'");
        asm_fail_code_pos("section .text\nstart:\n nop\ndb sym_global(start)\n", "EX070", 4, 4,
                          "'sym_global' is only allowed inside '#assert'");
        asm_fail_code_pos("section .text\nstart:\n nop\ndb __SECTION_ALIGN__\n", "EX070", 4, 4,
                          "'__SECTION_ALIGN__' is only allowed inside '#assert'");
        asm_fail_code_pos("section .text\nstart:\n nop\ndb __CPU__\n", "EX070", 4, 4,
                          "'__CPU__' is string-valued and can only be compared inside '#assert'");
    }

    /* ---------------- TC-408 / ADR-0256: format/org/section-size/symbol ---------------- */
    {
        LangAsmOptions aopt;
        SBuf out;
        bool ok;

        /* __FORMAT__: Tier A string, defaults to "bin" and follows -f. */
        asm_ok("bits 64\n#assert (__FORMAT__ == \"bin\", \"fmt\")\n", NULL, 0);
        memset(&aopt, 0, sizeof aopt);
        aopt.format = LANG_FMT_ELF64;
        aopt.nasm = 1;
        ok = asm_src_opt("bits 64\n#assert (__FORMAT__ == \"elf64\", \"fmt\")\n", &aopt, &out);
        CHECK(ok);
        sbuf_free(&out);
        aopt.format = LANG_FMT_MACHO64;
        ok = asm_src_opt("bits 64\n#assert (__FORMAT__ == \"macho64\", \"fmt\")\n", &aopt, &out);
        CHECK(ok);
        sbuf_free(&out);
        aopt.format = LANG_FMT_OMF;
        ok = asm_src_opt("bits 16\n#assert (__FORMAT__ == \"omf\", \"fmt\")\n", &aopt, &out);
        CHECK(ok);
        sbuf_free(&out);
        asm_fail_code_pos("db __FORMAT__\n", "EX070", 1, 4,
                          "'__FORMAT__' is string-valued and can only be compared inside '#assert'");

        /* __SECTION_TYPE__: Tier B, 0 = PROGBITS, 1 = NOBITS. */
        memset(&aopt, 0, sizeof aopt);
        aopt.format = LANG_FMT_ELF64;
        aopt.nasm = 1;
        ok = asm_src_opt("section .text\n#assert (__SECTION_TYPE__ == 0, \"text\")\n"
                         "section .data\n#assert (__SECTION_TYPE__ == 0, \"data\")\n"
                         "section .bss\n#assert (__SECTION_TYPE__ == 1, \"bss\")\n",
                         &aopt, &out);
        CHECK(ok);
        sbuf_free(&out);
        ok = asm_src_opt("bits 64\n#assert (__SECTION_TYPE__ == 0, \"pre\")\n", &aopt, &out);
        CHECK(ok);
        sbuf_free(&out);
        /* Tier B numeric value in a data operand (default .text is PROGBITS). */
        asm_ok("db __SECTION_TYPE__\n", (const unsigned char *)"\x00", 1);

        /* __SECTION_BITS__: Tier B, fixed at section creation. */
        asm_ok("section .text\n#assert (__SECTION_BITS__ == 64, \"s64\")\n", NULL, 0);
        asm_ok("bits 16\nsection .text\n#assert (__SECTION_BITS__ == 16, \"s16\")\n", NULL, 0);
        memset(&aopt, 0, sizeof aopt);
        aopt.format = LANG_FMT_OMF;
        aopt.nasm = 1;
        ok = asm_src_opt("bits 32\nsection .text\n#assert (__SECTION_BITS__ == 32, \"s32\")\n",
                         &aopt, &out);
        CHECK(ok);
        sbuf_free(&out);

        /* __ORG__: Tier B, defaults to 0 and follows `org`. */
        asm_ok("bits 64\n#assert (__ORG__ == 0, \"org0\")\n", NULL, 0);
        asm_ok("org 0x7C00\n#assert (__ORG__ == 0x7C00, \"org\")\n", NULL, 0);

        /* __SECTION_SIZE__: Tier C, section size at the assertion site. */
        memset(&aopt, 0, sizeof aopt);
        aopt.format = LANG_FMT_ELF64;
        aopt.nasm = 1;
        ok = asm_src_opt("section .text\nnop\nnop\n"
                         "#assert (__SECTION_SIZE__ == 2, \"size\")\n",
                         &aopt, &out);
        CHECK(ok);
        sbuf_free(&out);
        ok = asm_src_opt("bits 64\n#assert (__SECTION_SIZE__ == 0, \"pre\")\n", &aopt, &out);
        CHECK(ok);
        sbuf_free(&out);
        asm_fail_code_pos("section .text\nnop\ndb __SECTION_SIZE__\n", "EX070", 3, 4,
                          "'__SECTION_SIZE__' is only allowed inside '#assert'");

        /* sym_offset: Tier C, section-relative label offset. */
        ok = asm_src_opt("section .text\nstart:\n nop\n nop\nend:\n"
                         "#assert (sym_offset(start) == 0, \"off0\")\n"
                         "#assert (sym_offset(end) == 2, \"off2\")\n"
                         "#assert (sym_offset(nope) == 0, \"undef off\")\n",
                         &aopt, &out);
        CHECK(ok);
        sbuf_free(&out);

        /* sym_common_size / sym_common_align: OMF `common` (ADR-0223). */
        aopt.format = LANG_FMT_OMF;
        ok = asm_src_opt("bits 16\ncommon buf 16:4\n"
                         "#assert (sym_common_size(buf) == 16, \"csize\")\n"
                         "#assert (sym_common_align(buf) == 4, \"calign\")\n"
                         "#assert (sym_offset(buf) == 0, \"coff\")\n"
                         "#assert (sym_common_size(nope) == 0, \"undef size\")\n"
                         "#assert (sym_common_align(nope) == 0, \"undef align\")\n",
                         &aopt, &out);
        CHECK(ok);
        sbuf_free(&out);

        /* sym_private_extern: Mach-O `global name:private_extern` (ADR-0093). */
        aopt.format = LANG_FMT_MACHO64;
        ok = asm_src_opt("bits 64\nglobal _helper:private_extern\nsection .text\n"
                         "_helper:\n nop\nplain:\n nop\n"
                         "#assert (sym_private_extern(_helper) == 1, \"pext\")\n"
                         "#assert (sym_private_extern(plain) == 0, \"plain\")\n"
                         "#assert (sym_private_extern(nope) == 0, \"undef\")\n",
                         &aopt, &out);
        CHECK(ok);
        sbuf_free(&out);

        /* Wrong arity / argument type. */
        asm_fail_msg("bits 64\nsection .text\nstart:\n nop\n"
                     "#assert (sym_offset(start, 1) == 0, \"x\")\n",
                     "sym_offset() expects one identifier");
        asm_fail_msg("bits 64\nsection .text\nstart:\n nop\n"
                     "#assert (sym_offset(\"s\") == 0, \"x\")\n",
                     "sym_offset() expects one identifier");

        /* Tier C names rejected outside #assert (EX070). */
        asm_fail_code_pos("section .text\nstart:\n nop\ndb sym_offset(start)\n", "EX070", 4, 4,
                          "'sym_offset' is only allowed inside '#assert'");
        asm_fail_code_pos("section .text\nstart:\n nop\ndb sym_common_size(start)\n", "EX070", 4,
                          4, "'sym_common_size' is only allowed inside '#assert'");
        asm_fail_code_pos("section .text\nstart:\n nop\ndb sym_common_align(start)\n", "EX070", 4,
                          4, "'sym_common_align' is only allowed inside '#assert'");
        asm_fail_code_pos("section .text\nstart:\n nop\ndb sym_private_extern(start)\n", "EX070",
                          4, 4, "'sym_private_extern' is only allowed inside '#assert'");
    }

    lang_pool_free(g_pool);
    g_pool = NULL;
}

TEST_MAIN()
