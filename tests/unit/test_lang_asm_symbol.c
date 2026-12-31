/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* 汇编器符号与清单单元测试（由 test_lang_asm.c 拆分）。
 *
 * 覆盖标签/局部标签、符号表、清单输出、交叉引用（xref）、
 * 源位置标记、寄存器名解析与 reflect 元数据。 */

#include "test_lang_asm_common.h"

static void run_tests(void) {
    g_pool = lang_pool_new();
    diag_init(&g_diag, quiet_sink, NULL);
    diag_bind(&g_diag);

    /* ---------------- 标签与符号 ---------------- */

    /* 标签与引用 */
    {
        const unsigned char w[] = {1, 0};
        asm_ok("start: db 1\ndb start\n", w, sizeof w);
    }
    /* 前向引用 */
    {
        const unsigned char w[] = {1, 0};
        asm_ok("db tail\ntail: db 0\n", w, sizeof w);
    }
    /* 局部标签 */
    {
        const unsigned char w[] = {1, 0, 2, 2};
        asm_ok("a: .x: db 1\ndb .x\nb: .x: db 2\ndb .x\n", w, sizeof w);
    }
    /* 标签链定义在同一位置 */
    {
        const unsigned char w[] = {1, 0, 0, 0, 0};
        asm_ok("a: b: db 1\ndw a\ndw b\n", w, sizeof w);
    }
    /* 同名局部标签归属不同普通标签 */
    {
        const unsigned char w[] = {0, 0, 0, 0, 4};
        asm_ok("a: .x: db .x\nb: db 0, 0, 0\n.x: db .x\n", w, sizeof w);
    }
    /* 局部引用合并（ADR-0037）：`merge_local_refs` 把操作数里的 `.x` 拼成
     * 「归属基.x」并驻留池；没有 `.` 记号时直接沿用原切片（零分配）。
     * 两条路径都不改变字节，这里钉住合并路径的分支与数据两种用法。 */
    {
        const unsigned char w[] = {0xEB, 0x01, 0x90, 0xC3};
        asm_ok("l:\n    jmp .x\n    nop\n.x:\n    ret\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xE8, 0x01, 0x00, 0x00, 0x00, 0x90, 0xC3};
        asm_ok("l:\n    call .x\n    nop\n.x:\n    ret\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x3D, 0x0B, 0x00, 0x00, 0x00,
                                   0x0B, 0x00, 0x00, 0x00, 0x00};
        asm_ok("l:\n    cmp rax, .k\n    dd .k\n    db 0\n.k:\n", w, sizeof w);
    }
    /* 局部引用出现在第二条语句之后仍取最近的归属基 */
    {
        const unsigned char w[] = {0x04, 0x00, 0x00, 0x00};
        asm_ok("l:\n    dd .y - l\n.y:\n", w, sizeof w);
    }
    asm_fail("x: db 1\nx: db 2\n");      /* 重复定义 */
    asm_fail("db missing\n");            /* 未定义符号 */
    asm_fail(".x: db 1\n");              /* 局部标签无归属基 */
    asm_fail("a:\ndb .x\n");             /* 引用不存在的 a.x */
    asm_fail("a:\nb:\ndb .x\n");         /* .x 归属 b，b.x 未定义 */

    /* ---------------- 标签名不得是寄存器或宽度词（ADR-0015 / TC-015） ----------------
     * 判据不是「保留字清单」，而是「这个名字在操作数位置会不会被优先
     * 解释成别的东西」：被吃掉的标签永远引用不到（`ax:` 之后 `jmp ax`
     * 编成 FF E0），所以拒绝；助记符、伪指令、修饰词、前缀词只占语句
     * 位置，定义后仍能 `jmp` 引用，一律放行。 */

    /* 寄存器类 9 条：通用、段、向量、64 位与 x87 栈寄存器。 */
    asm_fail_msg("bits 16\nax: nop\n", "label name 'ax' is a register");
    asm_fail_msg("bits 16\nal: nop\n", "label name 'al' is a register");
    asm_fail_msg("bits 16\nes: nop\n", "label name 'es' is a register");
    asm_fail_msg("bits 16\ncs: nop\n", "label name 'cs' is a register");
    asm_fail_msg("bits 16\nss: nop\n", "label name 'ss' is a register");
    asm_fail_msg("bits 16\nds: nop\n", "label name 'ds' is a register");
    asm_fail_msg("bits 16\nxmm0: nop\n", "label name 'xmm0' is a register");
    asm_fail_msg("bits 16\nrax: nop\n", "label name 'rax' is a register");
    asm_fail_msg("bits 16\nst: nop\n", "label name 'st' is a register");
    /* st0..st7 自 ADR-0031 D4 起也是寄存器名（`fadd st0, st1`）。 */
    asm_fail_msg("bits 16\nst0: nop\n", "label name 'st0' is a register");
    asm_fail_msg("bits 16\nst7: nop\n", "label name 'st7' is a register");
    /* 判定不分大小写：符号本身区分大小写，但这张表按寄存器匹配。 */
    asm_fail_msg("bits 16\nAX: nop\n", "label name 'AX' is a register");
    /* 尺寸前缀词 5 条。 */
    asm_fail_msg("bits 16\nbyte: nop\n",
                 "label name 'byte' is a size specifier");
    asm_fail_msg("bits 16\nword: nop\n",
                 "label name 'word' is a size specifier");
    asm_fail_msg("bits 16\ndword: nop\n",
                 "label name 'dword' is a size specifier");
    asm_fail_msg("bits 16\nqword: nop\n",
                 "label name 'qword' is a size specifier");
    asm_fail_msg("bits 16\ntword: nop\n",
                 "label name 'tword' is a size specifier");
    /* 正例：语句级关键字当标签仍可定义、可引用（90 + EB FD）。 */
    asm_ok("bits 16\nstart: nop\n", (const unsigned char *)"\x90", 1);
    asm_ok("bits 16\nmov: nop\njmp mov\n",
           (const unsigned char *)"\x90\xEB\xFD", 3);
    asm_ok("bits 16\norg: nop\njmp org\n",
           (const unsigned char *)"\x90\xEB\xFD", 3);
    asm_ok("bits 16\nbits: nop\njmp bits\n",
           (const unsigned char *)"\x90\xEB\xFD", 3);
    asm_ok("bits 16\nfar: nop\njmp far\n",
           (const unsigned char *)"\x90\xEB\xFD", 3);
    asm_ok("bits 16\nshort: nop\njmp short\n",
           (const unsigned char *)"\x90\xEB\xFD", 3);
    asm_ok("bits 16\nrep: nop\njmp rep\n",
           (const unsigned char *)"\x90\xEB\xFD", 3);
    /* 整名匹配：近似名不是保留词。 */
    asm_ok("bits 16\n_cs: nop\njmp _cs\n",
           (const unsigned char *)"\x90\xEB\xFD", 3);
    asm_ok("bits 16\nst8: nop\njmp st8\n",
           (const unsigned char *)"\x90\xEB\xFD", 3);
    /* 局部标签豁免：`.ax` / `.loop` 是另一个记号，没被吃掉。 */
    asm_ok("bits 16\nbase: nop\n.ax: nop\njmp .ax\n",
           (const unsigned char *)"\x90\x90\xEB\xFD", 4);
    asm_ok("bits 16\nstart: nop\n.loop: jmp .loop\n",
           (const unsigned char *)"\x90\xEB\xFE", 3);
    /* 段前缀词与方括号内的段超越不受影响（ADR-0013 / ADR-0009）。 */
    asm_ok("bits 16\ncs xlatb\n", (const unsigned char *)"\x2E\xD7", 2);
    asm_ok("bits 16\nmov ax, cs:[si]\n",
           (const unsigned char *)"\x2E\x8B\x04", 3);


    /* ---------------- 清单输出（LangAsmOptions.listing / --list） ---------------- */

    /* bin + 16 位：段标记、4 位地址列、字节列与源码列；清单不改变输出字节 */
    {
        static const char src[] = "bits 16\n"
                                  "org 0x100\n"
                                  "start:\n"
                                  "    mov dx, msg\n"
                                  "    mov ah, 9\n"
                                  "    int 0x21\n"
                                  "msg: db \"hi$\", 0\n";
        static const unsigned char want[] = {0xBA, 0x07, 0x01, 0xB4, 0x09,
                                             0xCD, 0x21, 0x68, 0x69, 0x24,
                                             0x00};
        SBuf        lst, bin;
        bool        ok = asm_listing(src, LANG_FMT_BIN, &lst, &bin);
        const char *t = lst.data ? lst.data : "";
        const char *l;

        CHECK(ok);
        if (ok) {
            g_checks++;
            if (bin.len != sizeof want || memcmp(bin.data, want, bin.len) != 0) {
                g_failures++;
                fprintf(stderr,
                        "FAIL %s:%d: listing changed the output bytes\n",
                        __FILE__, __LINE__);
            }
        }
        CHECK_STR(list_line_copy(t, 0), "; tatum listing for <test>");
        CHECK_STR(list_line_copy(t, 1), "; format bin");
        /* bits 16 之前的语句还不知道 org，基址为 0 */
        l = list_nth_line(t, 2);
        CHECK(l && strncmp(l, "    1  0000", 11) == 0);
        CHECK(line_ends_with(l, "bits 16"));
        l = list_nth_line(t, 3);
        CHECK(l && strncmp(l, "    2  0100", 11) == 0);
        CHECK(line_ends_with(l, "org 0x100"));
        /* 进入 .text 时出现一次段标记，之后的语句共用 */
        CHECK_STR(list_line_copy(t, 4), "; section .text");
        /* 纯标签语句：地址照常，字节列为空 */
        l = list_nth_line(t, 5);
        CHECK(l && strncmp(l, "    3  0100", 11) == 0);
        CHECK(l && l[13] == ' ');
        CHECK(line_ends_with(l, "start:"));
        /* 指令行：字节列自地址列后两格起，源码列在行尾 */
        l = list_nth_line(t, 6);
        CHECK(l && strncmp(l, "    4  0100", 11) == 0);
        CHECK(l && strncmp(l + 13, "BA 07 01", 8) == 0);
        CHECK(line_ends_with(l, "mov dx, msg"));
        l = list_nth_line(t, 7);
        CHECK(l && strncmp(l + 13, "B4 09", 5) == 0);
        CHECK(line_ends_with(l, "mov ah, 9"));
        l = list_nth_line(t, 8);
        CHECK(l && strncmp(l + 13, "CD 21", 5) == 0);
        CHECK(line_ends_with(l, "int 0x21"));
        /* 数据行 + 标签前缀 */
        l = list_nth_line(t, 9);
        CHECK(l && strncmp(l, "    7  0107", 11) == 0);
        CHECK(l && strncmp(l + 13, "68 69 24 00", 11) == 0);
        CHECK(line_ends_with(l, "msg: db \"hi$\", 0"));
        /* 10 行：2 行表头 + 1 行段标记 + 7 条语句；之后是符号表与
         * 交叉引用两节（ADR-0028），`start` 与 `msg` 各定义一次、各被引用一次 */
        CHECK_STR(list_line_copy(t, 10), "");
        CHECK_STR(list_line_copy(t, 11), "; symbols (2)");
        l = list_nth_line(t, 12);
        CHECK(l && strncmp(l, "name ", 5) == 0);
        l = list_nth_line(t, 13);
        CHECK(l && strncmp(l, "start", 5) == 0 &&
              strstr(l, "0100") != NULL && strstr(l, ".text") != NULL);
        l = list_nth_line(t, 14);
        CHECK(l && strncmp(l, "msg", 3) == 0 && strstr(l, "0107") != NULL);
        CHECK_STR(list_line_copy(t, 15), "");
        CHECK_STR(list_line_copy(t, 16), "; xref (1)");
        l = list_nth_line(t, 17);
        CHECK(l && strncmp(l, "symbol", 6) == 0);
        /* 只有 msg 被引用（start 只被定义，不进 xref） */
        l = list_nth_line(t, 18);
        CHECK(l && strncmp(l, "msg", 3) == 0 &&
              line_ends_with(l, "4:13 A")); /* 4 行 13 列：`mov dx, msg` 的
                                           * `msg` 起始列（ADR-0062 D2） */
        /* 统计附录（ADR-0060）：按节头定位，不写死行号 */
        {
            int st = list_find_section(t, "; stats (");
            CHECK(st == 18 + 2); /* 空行 + 表头 */
            CHECK_STR(list_line_copy(t, 20), "; stats (1 section)");
            l = list_nth_line(t, 21);
            CHECK(l && strncmp(l, "name ", 5) == 0);
            /* .text：3 条指令共 3+2+2=7 字节，加 `msg: db "hi$", 0` 的 4 字节 */
            l = list_nth_line(t, 22);
            CHECK(l && strncmp(l, ".text", 5) == 0 &&
                  strstr(l, " 000B") != NULL);
            l = list_nth_line(t, 23);
            CHECK(l && strncmp(l, "; total", 7) == 0 &&
                  strstr(l, " 000B") != NULL);
            /* 总计 7 条语句（`bits 16`/`org` 尚未进段，只进总计），
             * 其中 3 条指令、1 条数据声明，其余是布局类 */
            CHECK(l && strstr(l, "      7      3      1") != NULL);
            CHECK(list_nth_line(t, 24) == NULL);
        }
        sbuf_free(&lst);
        sbuf_free(&bin);
    }

    /* [list -]/[list +]（ADR-0210 / TC-298）：只控制清单是否输出该行，
     * 目标字节不变；`[list -]` 行本身仍在，`[list +]` 行本身被隐藏。 */
    {
        static const char src[] = "bits 16\n"
                                  "db 1\n"
                                  "[list -]\n"
                                  "db 2\n"
                                  "[list +]\n"
                                  "db 3\n";
        static const unsigned char want[] = {0x01, 0x02, 0x03};
        SBuf        lst, bin;
        bool        ok = asm_listing_nasm(src, LANG_FMT_BIN, &lst, &bin);
        const char *t = lst.data ? lst.data : "";
        CHECK(ok);
        CHECK(bin.len == sizeof want);
        if (bin.len == sizeof want) {
            CHECK(memcmp(bin.data, want, sizeof want) == 0);
        }
        CHECK(strstr(t, "db 1") != NULL);
        CHECK(strstr(t, "[list -]") != NULL);
        CHECK(strstr(t, "db 2") == NULL);
        CHECK(strstr(t, "[list +]") == NULL);
        CHECK(strstr(t, "db 3") != NULL);
        sbuf_free(&lst);
        sbuf_free(&bin);
    }
    {
        LangAsmOptions aopt;
        SBuf           lst;
        memset(&aopt, 0, sizeof aopt);
        aopt.nasm = 1;
        /* NASM 只看首个参数记号的首字符：+/-、-x、++ 都按首字符生效。 */
        CHECK(asm_listing_nasm("bits 16\n[list +/-]\ndb 1\n", LANG_FMT_BIN,
                               &lst, NULL));
        sbuf_free(&lst);
        CHECK(asm_listing_nasm("bits 16\n[list -x]\ndb 1\n", LANG_FMT_BIN,
                               &lst, NULL));
        sbuf_free(&lst);
        CHECK(asm_listing_nasm("bits 16\n[list ++]\ndb 1\n", LANG_FMT_BIN,
                               &lst, NULL));
        sbuf_free(&lst);
        /* 缺参数与首字符非法都报 AS280，且不依赖 --list 是否给出。 */
        asm_fail_msg_opt("bits 16\n[list]\n", &aopt,
                         "requires '+' or '-'");
        asm_fail_msg_opt("bits 16\n[list foo]\n", &aopt,
                         "invalid parameter to [list] directive");
        asm_fail_msg_opt("bits 16\n[list x-]\n", &aopt,
                         "invalid parameter to [list] directive");
        /* 默认方言仍不认方括号伪指令。 */
        asm_fail_msg("bits 16\n[list -]\n",
                     "expected label, directive or instruction");
    }

    /* [warning ±class] / [warning error=class]（ADR-0211 / TC-299）：
     * 只覆盖收窄点越界策略；- 静默截断、+ 警告截断、error= 报错；
     * 未知类别与缺参数静默忽略。 */
    {
        static const unsigned char want2c[] = {0x2C};
        static const unsigned char want1[] = {0x01};
        LangAsmOptions aopt;
        memset(&aopt, 0, sizeof aopt);
        aopt.nasm = 1;
        asm_ok_opt("bits 16\n[warning -number-overflow]\ndb 300\n", &aopt,
                   want2c, sizeof want2c);
        asm_ok_opt("bits 16\n[warning +number-overflow]\ndb 300\n", &aopt,
                   want2c, sizeof want2c);
        asm_ok_opt("bits 16\n[warning -all]\ndb 300\n", &aopt, want2c,
                   sizeof want2c);
        asm_ok_opt("bits 16\n[warning +all]\ndb 300\n", &aopt, want2c,
                   sizeof want2c);
        asm_ok_opt("bits 16\n[warning foo]\ndb 1\n", &aopt, want1,
                   sizeof want1);
        asm_ok_opt("bits 16\n[warning]\ndb 1\n", &aopt, want1, sizeof want1);
        /* 默认档仍是错误；error= 覆盖为错误；后写的开关覆盖前写的。 */
        asm_fail_msg_opt("bits 16\ndb 300\n", &aopt, "out of range");
        asm_fail_msg_opt(
            "bits 16\n[warning error=number-overflow]\ndb 300\n", &aopt,
            "out of range");
        asm_fail_msg_opt("bits 16\n[warning error=all]\ndb 300\n", &aopt,
                         "out of range");
        asm_fail_msg_opt("bits 16\n[warning -number-overflow]\n"
                         "[warning error=all]\ndb 300\n",
                         &aopt, "out of range");
        /* 用 warn 档作基线，证明 error= 确实把警告升成错误，而不是默认档
         * 本来就报错；− 确实把 AS241 静音。 */
        aopt.number_overflow = 1;
        asm_fail_msg_opt(
            "bits 16\n[warning error=number-overflow]\ndb 300\n", &aopt,
            "out of range");
        asm_fail_msg_opt("bits 16\n[warning error=all]\ndb 300\n", &aopt,
                         "out of range");
        asm_ok_diag_opt("bits 16\n[warning +number-overflow]\ndb 300\n",
                        &aopt, "out of range", true);
        asm_ok_diag_opt("bits 16\n[warning -number-overflow]\ndb 300\n",
                        &aopt, "out of range", false);
        asm_ok_diag_opt("bits 16\n[warning -all]\ndb 300\n", &aopt,
                        "out of range", false);
        aopt.number_overflow = 0;
        /* 默认方言仍不认方括号伪指令。 */
        asm_fail_msg("bits 16\n[warning -all]\ndb 1\n",
                     "expected label, directive or instruction");
    }

    /* [map]（ADR-0212 / TC-300）：摘要/完整、stdout/文件、第一条生效。 */
    {
        static const char src[] = "bits 16\n"
                                  "[map all m.map]\n"
                                  "org 0x100\n"
                                  "section .text\n"
                                  "start: nop\n"
                                  "next: jmp start\n"
                                  "section .data\n"
                                  "msg: db \"hi\", 0\n";
        LangAsmOptions aopt;
        SBuf           mb, out;
        const char    *path = NULL;
        const char    *t;
        memset(&aopt, 0, sizeof aopt);
        aopt.nasm = 1;
        aopt.map = &mb;
        aopt.map_path_out = &path;
        aopt.output_name = "out.bin";
        sbuf_init(&mb);
        CHECK(asm_src_opt(src, &aopt, &out));
        t = mb.data ? mb.data : "";
        CHECK(path != NULL && strcmp(path, "m.map") == 0);
        CHECK(strstr(t, "tatum Map file") != NULL);
        CHECK(strstr(t, "Source file:  <test>") != NULL);
        CHECK(strstr(t, "Output file:  out.bin") != NULL);
        CHECK(strstr(t, "00000100") != NULL);
        CHECK(strstr(t, "Sections (summary)") != NULL);
        CHECK(strstr(t, "progbits") != NULL);
        CHECK(strstr(t, "---- Section .text") != NULL);
        CHECK(strstr(t, "Real              Virtual") != NULL);
        CHECK(strstr(t, "start") != NULL);
        CHECK(strstr(t, "msg") != NULL);
        sbuf_free(&mb);
        sbuf_free(&out);
    }
    {
        /* 摘要形式没有段详情/符号；无文件名回传 NULL（stdout）。 */
        static const char src[] = "bits 16\n[map m2.map]\nsection .text\n"
                                  "x: db 1\n";
        LangAsmOptions aopt;
        SBuf           mb, out;
        const char    *path = NULL;
        const char    *t;
        memset(&aopt, 0, sizeof aopt);
        aopt.nasm = 1;
        aopt.map = &mb;
        aopt.map_path_out = &path;
        aopt.output_name = "out.bin";
        sbuf_init(&mb);
        CHECK(asm_src_opt(src, &aopt, &out));
        t = mb.data ? mb.data : "";
        CHECK(path != NULL && strcmp(path, "m2.map") == 0);
        CHECK(strstr(t, "Sections (summary)") != NULL);
        CHECK(strstr(t, "Sections (detailed)") == NULL);
        CHECK(strstr(t, "---- Section") == NULL);
        sbuf_free(&mb);
        sbuf_free(&out);
    }
    {
        /* `[map]` 与 `[map all]` 都写 stdout；第一条生效。 */
        LangAsmOptions aopt;
        SBuf           mb, out;
        const char    *path = (const char *)1;
        memset(&aopt, 0, sizeof aopt);
        aopt.nasm = 1;
        aopt.map = &mb;
        aopt.map_path_out = &path;
        aopt.output_name = "out.bin";
        sbuf_init(&mb);
        CHECK(asm_src_opt("bits 16\n[map]\ndb 1\n", &aopt, &out));
        CHECK(path == NULL);
        sbuf_free(&mb);
        sbuf_free(&out);
        path = (const char *)1;
        sbuf_init(&mb);
        CHECK(asm_src_opt("bits 16\n[map first.map]\n[map second.map]\n"
                          "db 1\n",
                          &aopt, &out));
        CHECK(path != NULL && strcmp(path, "first.map") == 0);
        sbuf_free(&mb);
        sbuf_free(&out);
    }
    asm_fail_msg("bits 16\n[map]\ndb 1\n",
                 "expected label, directive or instruction");

    /* 64 位：地址列 8 位宽；超长字节按每行 8 个续行，续行只有字节列 */
    {
        static const char src[] =
            "mov rax, 1\n"
            "db 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12\n";
        SBuf        lst;
        bool        ok = asm_listing(src, LANG_FMT_BIN, &lst, NULL);
        const char *t = lst.data ? lst.data : "";
        const char *l;

        CHECK(ok);
        /* 第一条语句建默认段 .text，段标记出现在它之前 */
        CHECK_STR(list_line_copy(t, 2), "; section .text");
        l = list_nth_line(t, 3);
        CHECK(l && strncmp(l, "    1  00000000", 15) == 0);
        /* 非负 32 位常量走零扩展短形式（ADR-0032 D1），5 字节 */
        CHECK(l && strncmp(l + 17, "B8 01 00 00 00", 14) == 0);
        CHECK(line_ends_with(l, "mov rax, 1"));
        /* 第 2 条语句从 00000005 开始，12 字节拆成 8 + 4 两行 */
        l = list_nth_line(t, 4);
        CHECK(l && strncmp(l, "    2  00000005", 15) == 0);
        CHECK(l && strncmp(l + 17, "01 02 03 04 05 06 07 08", 23) == 0);
        /* 续行：行号列与地址列都是空格，字节从同一列开始，且行尾无空白 */
        l = list_nth_line(t, 5);
        CHECK(l && strncmp(l, "                 09 0A 0B 0C", 28) == 0);
        CHECK(l && l[28] == '\n');
        /* 无符号文件：只留两行计数，不放空表头（ADR-0028） */
        CHECK_STR(list_line_copy(t, 6), "");
        CHECK_STR(list_line_copy(t, 7), "; symbols (0)");
        CHECK_STR(list_line_copy(t, 8), "");
        CHECK_STR(list_line_copy(t, 9), "; xref (0)");
        {
            int st = list_find_section(t, "; stats (");
            CHECK(st == 11);
            CHECK_STR(list_line_copy(t, (size_t)st), "; stats (1 section)");
            /* .text = 5 字节指令 + 12 字节数据；insns 1、data 1 */
            l = list_nth_line(t, (size_t)st + 2);
            CHECK(l && strncmp(l, ".text", 5) == 0 &&
                  strstr(l, " 00000011      2      1      1") != NULL);
            l = list_nth_line(t, (size_t)st + 3);
            CHECK(l && strncmp(l, "; total", 7) == 0 &&
                  strstr(l, "      2      1      1") != NULL);
            CHECK(list_nth_line(t, (size_t)st + 4) == NULL);
        }
        sbuf_free(&lst);
    }

    /* elf64：地址是节内偏移，每个节切换都打段标记；nobits 的 res* 无字节 */
    {
        static const char src[] = "section .text\n"
                                  "    mov eax, 60\n"
                                  "section .data\n"
                                  "    db 1\n"
                                  "section .bss\n"
                                  "    resb 4\n";
        SBuf        lst;
        bool        ok = asm_listing(src, LANG_FMT_ELF64, &lst, NULL);
        const char *t = lst.data ? lst.data : "";
        const char *l = NULL;
        int         markers = 0;

        CHECK(ok);
        CHECK_STR(list_line_copy(t, 1), "; format elf64");
        for (const char *p = t; (p = strstr(p, "; section ")) != NULL; p++) {
            markers++;
        }
        CHECK_I64(markers, 3);
        l = list_nth_line(t, 2);
        CHECK_STR(list_line_copy(t, 2), "; section .text");
        l = list_nth_line(t, 3);
        CHECK(l && strncmp(l, "    1  00000000", 15) == 0);
        CHECK(line_ends_with(l, "section .text"));
        /* .data 的地址重新从 0 开始（节内偏移） */
        l = list_nth_line(t, 5);
        CHECK_STR(list_line_copy(t, 5), "; section .data");
        l = list_nth_line(t, 7);
        CHECK(l && strncmp(l, "    4  00000000", 15) == 0);
        CHECK(line_ends_with(l, "db 1"));
        /* nobits：resb 不写字节，字节列留空 */
        l = list_nth_line(t, 8);
        CHECK_STR(list_line_copy(t, 8), "; section .bss");
        l = list_nth_line(t, 10);
        CHECK(l && strncmp(l, "    6  00000000", 15) == 0);
        CHECK(l && l[17] == ' ');
        CHECK(line_ends_with(l, "resb 4  ; 占 4 字节"));
        /* 统计附录：nobits 段照列——`size` 有值、两条为 0（ADR-0060 D4） */
        {
            int st = list_find_section(t, "; stats (");
            CHECK(st > 0);
            CHECK_STR(list_line_copy(t, (size_t)st), "; stats (3 sections)");
            l = list_nth_line(t, (size_t)st + 2);
            CHECK(l && strncmp(l, ".text", 5) == 0 &&
                  strstr(l, " 00000005      2      1      0") != NULL);
            l = list_nth_line(t, (size_t)st + 3);
            CHECK(l && strncmp(l, ".data", 5) == 0 &&
                  strstr(l, " 00000001      2      0      1") != NULL);
            l = list_nth_line(t, (size_t)st + 4);
            CHECK(l && strncmp(l, ".bss", 4) == 0 &&
                  strstr(l, " 00000004      2      0      0") != NULL);
        }
        sbuf_free(&lst);
    }

    /* 空源码：只有两行表头，没有段标记也没有语句行 */
    {
        SBuf        lst;
        bool        ok = asm_listing("", LANG_FMT_BIN, &lst, NULL);
        const char *t = lst.data ? lst.data : "";
        const char *l;

        CHECK(ok);
        CHECK_STR(list_line_copy(t, 0), "; tatum listing for <test>");
        CHECK_STR(list_line_copy(t, 1), "; format bin");
        CHECK_STR(list_line_copy(t, 2), "");
        CHECK_STR(list_line_copy(t, 3), "; symbols (0)");
        CHECK_STR(list_line_copy(t, 4), "");
        CHECK_STR(list_line_copy(t, 5), "; xref (0)");
        {
            int st = list_find_section(t, "; stats (");
            CHECK(st == 7);
            /* 一个段都没有：仍然给出全 0 的总计行（有 `; stats (0 …)` 才
             * 能区分「没有段」与「这一段没输出」） */
            CHECK_STR(list_line_copy(t, 7), "; stats (0 sections)");
            l = list_nth_line(t, 8);
            CHECK(l && strncmp(l, "; total", 7) == 0 &&
                  strstr(l, "      0      0      0") != NULL);
            CHECK(list_nth_line(t, 9) == NULL);
        }
        sbuf_free(&lst);
    }

    /* 64 位 bin + 多段：align 的填充字节进字节列；段切换后地址按拼接偏移
     * 继续而不是归零（bin 没有节的概念） */
    {
        static const char src[] = "section .text\n"
                                  "    db 1\n"
                                  "    align 8\n"
                                  "    db 2\n"
                                  "section .data\n"
                                  "    db 3\n";
        SBuf        lst;
        bool        ok = asm_listing(src, LANG_FMT_BIN, &lst, NULL);
        const char *t = lst.data ? lst.data : "";
        const char *l;

        CHECK(ok);
        CHECK_STR(list_line_copy(t, 2), "; section .text");
        /* section 语句本身也占一行，地址是进入该段时的偏移 */
        l = list_nth_line(t, 3);
        CHECK(l && strncmp(l, "    1  00000000", 15) == 0);
        CHECK(line_ends_with(l, "section .text"));
        /* align 8 在偏移 1 处补齐 7 字节，填充值是 0 */
        l = list_nth_line(t, 5);
        CHECK(l && strncmp(l, "    3  00000001", 15) == 0);
        CHECK(l && strncmp(l + 17, "00 00 00 00 00 00 00", 20) == 0);
        CHECK(line_ends_with(l, "align 8"));
        l = list_nth_line(t, 6);
        CHECK(l && strncmp(l, "    4  00000008", 15) == 0);
        /* .data 在 bin 中接着 .text 排：地址 00000009，段标记重新出现 */
        CHECK_STR(list_line_copy(t, 7), "; section .data");
        l = list_nth_line(t, 9);
        CHECK(l && strncmp(l, "    6  00000009", 15) == 0);
        CHECK(l && strncmp(l + 17, "03", 2) == 0);
        /* 无符号文件：只留两行计数（ADR-0028） */
        CHECK_STR(list_line_copy(t, 10), "");
        CHECK_STR(list_line_copy(t, 11), "; symbols (0)");
        CHECK_STR(list_line_copy(t, 12), "");
        CHECK_STR(list_line_copy(t, 13), "; xref (0)");
        {
            int st = list_find_section(t, "; stats (");
            CHECK(st == 15);
            CHECK_STR(list_line_copy(t, 15), "; stats (2 sections)");
            /* .text 9 字节（1 + 7 填充 + 1）、4 条语句里 2 条数据声明；
             * `align` 归布局类——它写字节但不是指令（ADR-0060 D3） */
            l = list_nth_line(t, 17);
            CHECK(l && strncmp(l, ".text", 5) == 0 &&
                  strstr(l, " 00000009      4      0      2") != NULL);
            l = list_nth_line(t, 18);
            CHECK(l && strncmp(l, ".data", 5) == 0 &&
                  strstr(l, " 00000001      2      0      1") != NULL);
            l = list_nth_line(t, 19);
            CHECK(l && strncmp(l, "; total", 7) == 0 &&
                  strstr(l, " 0000000A      6      0      3") != NULL);
            CHECK(list_nth_line(t, 20) == NULL);
        }
        sbuf_free(&lst);
    }

    /* ---------------- 清单的符号表与交叉引用（ADR-0028 / TC-029） ----------------
     * 符号表按定义顺序、value 与语句行地址同算法；xref 只列有引用的符号、
     * 行号升序去重、按首次引用行排序；局部标签用完整名。 */
    {
        static const char src[] = "bits 16\n"
                                  "org 0x100\n"
                                  "main:\n"
                                  ".loop:\n"
                                  "    mov dx, msg\n"
                                  "    jmp .loop\n"
                                  "msg: db \"hi$\", 0\n";
        SBuf        lst;
        bool        ok = asm_listing(src, LANG_FMT_BIN, &lst, NULL);
        const char *t = lst.data ? lst.data : "";
        const char *l;

        CHECK(ok);
        /* 符号表：3 个定义，局部标签以完整名 main.loop 出现 */
        CHECK(strstr(t, "; symbols (3)") != NULL);
        l = strstr(t, "main.loop");
        CHECK(l != NULL && strstr(l, ".text") != NULL);
        /* xref：main.loop 与 msg 各一条；main 只被定义、不进 xref */
        l = strstr(t, "; xref (2)");
        CHECK(l != NULL);
        l = strstr(t, "msg");
        CHECK(l != NULL);
        sbuf_free(&lst);
    }

    /* ---------------- 源位置标记（ADR-0063 / TC-094） ----------------
     * 输入带 `%line` 时清单**三处坐标**（语句行、符号 `line`、xref `refs`）
     * 都切到源行，宏体语句行尾标出来源；标记本身不算语句，统计不变。
     * `.pp` 行序是 2/4/5/6/7/8/9 的上文，源行是 4/5/9/9/5。 */
    {
        SBuf lst;
        bool ok = asm_listing("%line 4 \"src.asm\"\n"
                              "bits 16\n"
                              "%line 5 \"src.asm\"\n"
                              "start:\n"
                              "%line 9 \"src.asm\" \"emit\"\n"
                              "    dw start\n"
                              "    dw start - start\n"
                              "%line 5 \"src.asm\"\n"
                              "    dw start\n",
                              LANG_FMT_BIN, &lst, NULL);
        const char *t = lst.data ? lst.data : "";
        const char *l;

        CHECK(ok);
        /* 表头补源文件（D7：有标记才补，无标记一字不动） */
        CHECK_STR(list_line_copy(t, 0),
                  "; tatum listing for <test> (source src.asm)");
        l = list_nth_line(t, 2);
        CHECK(l && strncmp(l, "    4  0000", 11) == 0);
        l = list_nth_line(t, 4);
        CHECK(l && strncmp(l, "    5  0000", 11) == 0);
        /* 宏体两行都取**调用点**源行 9（`__LINE__` 口径），行尾标出宏名 */
        l = list_nth_line(t, 5);
        CHECK(l && strncmp(l, "    9  0000", 11) == 0);
        CHECK(line_ends_with(l, "dw start  ; <- %emit"));
        l = list_nth_line(t, 6);
        CHECK(l && strncmp(l, "    9  0002", 11) == 0);
        CHECK(line_ends_with(l, "dw start - start  ; <- %emit"));
        /* 宏调用之后的语句回到自己的源行，且没有宏名标注 */
        l = list_nth_line(t, 7);
        CHECK(l && strncmp(l, "    5  0004", 11) == 0);
        CHECK(line_ends_with(l, "dw start"));
        CHECK(l && strstr(l, "<- %") == NULL);
        /* 符号表的 line 同步到源行 */
        {
            int sy = list_find_section(t, "; symbols (");
            CHECK(sy > 0);
            l = list_nth_line(t, (size_t)sy + 2);
            CHECK(l && strncmp(l, "start", 5) == 0 && line_ends_with(l, "5"));
        }
        /* xref：宏体内两处引用共用一个调用点 → 去重成一条 `9`（只到行，
         * 列在展开文本里没有源意义）；宏外的引用仍是 `行:列`（D6）。
         * 排序按**映射后的源位置**（ADR-0064 D6），所以行 5 在前。 */
        {
            int xr = list_find_section(t, "; xref (");
            CHECK(xr > 0);
            l = list_nth_line(t, (size_t)xr + 2);
            CHECK(l && strncmp(l, "start", 5) == 0 &&
                  line_ends_with(l, "5:8 A, 9 A"));
        }
        /* 标记不产生语句：`.text` 里 1 条标签 + 3 条数据，`bits 16` 进总计 */
        {
            int st = list_find_section(t, "; stats (");
            CHECK(st > 0);
            l = list_nth_line(t, (size_t)st + 2);
            CHECK(l && strncmp(l, ".text", 5) == 0 && strstr(l, " 0006") &&
                  strstr(l, "     4      0      3") != NULL);
            l = list_nth_line(t, (size_t)st + 3);
            CHECK(l && strncmp(l, "; total", 7) == 0 &&
                  strstr(l, "     5      0      3") != NULL);
        }
        sbuf_free(&lst);
    }

    /* ---------------- 展开链增强（ADR-0106 D1/D2/D4） ----------------
     * D1：`#at` 给每层宏的调用点，按宏帧顺序与链里的宏名一一配对
     * （链里的 `@n` 不消费 `#at`）；D2：`%rep` 的总轮数写成 `@<i>/<n>`，
     * 旧形态 `@<n>` 仍被接受；D4：nobits 段「有大小没字节」的行标出占用。 */
    {
        SBuf lst;
        bool ok = asm_listing("%line 5 \"s.asm\"\n"
                              "bits 16\n"
                              "%line 9 \"s.asm\" \"m\" \"outer\""
                              " \"#at\" \"s.asm\" \"9\""
                              " \"#at\" \"main.asm\" \"3\"\n"
                              "    dw 0\n",
                              LANG_FMT_BIN, &lst, NULL);
        const char *t = lst.data ? lst.data : "";

        CHECK(ok);
        CHECK(strstr(t, "dw 0  ; <- %m (s.asm:9) <- %outer (main.asm:3)") !=
              NULL);
        sbuf_free(&lst);
    }
    {
        SBuf lst;
        bool ok = asm_listing("%line 5 \"s.asm\"\n"
                              "bits 16\n"
                              "%line 9 \"s.asm\" \"@2/5\" \"m\""
                              " \"#at\" \"a.asm\" \"7\"\n"
                              "    dw 0\n"
                              "%line 9 \"s.asm\" \"m\" \"@2\"\n"
                              "    dw 0\n",
                              LANG_FMT_BIN, &lst, NULL);
        const char *t = lst.data ? lst.data : "";

        CHECK(ok);
        /* 轮次字段在链首，`#at` 只配给紧跟着的宏名 */
        CHECK(strstr(t, "dw 0  ; <- @2/5 <- %m (a.asm:7)") != NULL);
        /* 旧形态：没有总数、也没有 `#at` 时链保持原样 */
        CHECK(strstr(t, "dw 0  ; <- %m <- @2") != NULL);
        sbuf_free(&lst);
    }
    {
        SBuf lst;
        bool ok = asm_listing("section .data\n"
                              "    db 1\n"
                              "section .bss\n"
                              "    resb 16\n"
                              "    resd 2\n",
                              LANG_FMT_ELF64, &lst, NULL);
        const char *t = lst.data ? lst.data : "";

        CHECK(ok);
        CHECK(strstr(t, "resb 16  ; 占 16 字节") != NULL);
        CHECK(strstr(t, "resd 2  ; 占 8 字节") != NULL);
        /* 有字节的行由字节列说明长度，不再重复 */
        CHECK(strstr(t, "db 1  ; 占") == NULL);
        sbuf_free(&lst);
    }

    /* `%line` 的形态错误一律 AS240（一类六文案，逐条给不同的偏差点） */
    asm_fail_msg("%line 4\n"
                 "bits 16\n",
                 "malformed source marker: expected %line <line>");
    asm_fail_msg("%line 0 \"a.asm\"\n"
                 "bits 16\n",
                 "line numbers start at 1");
    asm_fail_msg("%line 0x10 \"a.asm\"\n"
                 "bits 16\n",
                 "line number must be decimal");
    asm_fail_msg("%line 4 5\n"
                 "bits 16\n",
                 "file name must be a quoted string");
    asm_fail_msg("%line 4 \"a.asm\" 7\n"
                 "bits 16\n",
                 "macro name must be a quoted string");
    asm_fail_msg("%line 4 \"a.asm\" \"m\" 9\n"
                 "bits 16\n",
                 "macro name must be a quoted string");
    /* ADR-0106 D1/D2：`#at` 三元组与 `@<i>/<n>` 的形态错误 */
    asm_fail_msg("%line 4 \"a.asm\" \"#at\"\n"
                 "bits 16\n",
                 "#at needs \"<file>\" \"<line>\"");
    asm_fail_msg("%line 4 \"a.asm\" \"#at\" \"a.asm\" \"x\"\n"
                 "bits 16\n",
                 "#at line must be decimal and positive");
    asm_fail_msg("%line 4 \"a.asm\" \"@2/\"\n"
                 "bits 16\n",
                 "iteration must be");

    /* ---------------- 展开链与 %rep 迭代序号（ADR-0064 / TC-095） ----------------
     * 链由内向外，`@n` 是 `%rep` 轮次；`in_macro` 与「链非空」是两件事
     * （顶层 `%rep` 的列号有效），xref 按映射后的源位置排队。 */
    {
        SBuf lst;
        bool ok = asm_listing("%line 1 \"s.asm\"\n"
                              "bits 16\n"
                              "%line 5 \"s.asm\"\n"
                              "start:\n"
                              "%line 9 \"s.asm\" \"m\" \"outer\"\n"
                              "    dw start\n"
                              "%line 5 \"s.asm\"\n"
                              "    dw start\n",
                              LANG_FMT_BIN, &lst, NULL);
        const char *t = lst.data ? lst.data : "";
        const char *l;

        CHECK(ok);
        /* 嵌套两层：行尾是完整链（由内向外） */
        l = list_nth_line(t, 5);
        CHECK(l && strncmp(l, "    9  0000", 11) == 0);
        CHECK(line_ends_with(l, "dw start  ; <- %m <- %outer"));
        /* xref 按**映射后的源位置**排：宏内的行 9 排在宏外的行 5 之后，
         * 且宏内那条不带列（ADR-0064 D6 / ADR-0063 D6） */
        {
            int xr = list_find_section(t, "; xref (");
            CHECK(xr > 0);
            l = list_nth_line(t, (size_t)xr + 2);
            CHECK(l && strncmp(l, "start", 5) == 0 &&
                  line_ends_with(l, "5:8 A, 9 A"));
        }
        sbuf_free(&lst);
    }
    {
        /* 顶层 %rep：链里只有 `@n`，**列号必须保留**（in_macro 为假） */
        SBuf lst;
        bool ok = asm_listing("%line 1 \"s.asm\"\n"
                              "bits 16\n"
                              "%line 2 \"s.asm\"\n"
                              "start:\n"
                              "%line 3 \"s.asm\" \"@2\"\n"
                              "    dw start\n",
                              LANG_FMT_BIN, &lst, NULL);
        const char *t = lst.data ? lst.data : "";
        const char *l;

        CHECK(ok);
        l = list_nth_line(t, 5);
        CHECK(l && line_ends_with(l, "dw start  ; <- @2"));
        {
            int xr = list_find_section(t, "; xref (");
            CHECK(xr > 0);
            l = list_nth_line(t, (size_t)xr + 2);
            /* 顶层 %rep 不是宏体：引用仍给 `行:列` */
            CHECK(l && line_ends_with(l, "3:8 A"));
        }
        sbuf_free(&lst);
    }
    {
        /* 链深上限 8：第 9 层起写 `...`（与 preproc 的 MARK_CHAIN_MAX 一致） */
        SBuf lst;
        bool ok = asm_listing("%line 5 \"s.asm\" \"a1\" \"a2\" \"a3\" \"a4\" "
                              "\"a5\" \"a6\" \"a7\" \"a8\" \"a9\"\n"
                              "    db 1\n",
                              LANG_FMT_BIN, &lst, NULL);
        const char *t = lst.data ? lst.data : "";
        const char *l = list_nth_line(t, 3); /* 表头两行 + `; section .text` */

        CHECK(ok);
        CHECK(l && line_ends_with(l, "db 1  ; <- %a1 <- %a2 <- %a3 <- %a4 <- "
                                     "%a5 <- %a6 <- %a7 <- %a8 <- ..."));
        sbuf_free(&lst);
    }

    /* `@` 字段的三种坏形态（ADR-0064 D4） */
    asm_fail_msg("%line 4 \"a.asm\" \"@0\"\n"
                 "bits 16\n",
                 "%rep iteration must be");
    asm_fail_msg("%line 4 \"a.asm\" \"@x\"\n"
                 "bits 16\n",
                 "%rep iteration must be");
    asm_fail_msg("%line 4 \"a.asm\" \"@\"\n"
                 "bits 16\n",
                 "%rep iteration must be");

    /* ---------------- 清单交叉引用的规模化（ADR-0034 / TC-035） ----------------
     * 三件事：①同一行引用多个符号时按「首次引用序」并列（不是名字序）；
     * ②同一符号同一行引用多次**按列各记一条**——ADR-0062 D3 把去重键从
     *   `(名字, 行)` 扩成 `(名字, 行, 列)`，同行两处是不同位置；
     * ③引用数跨过哈希表的初始 256 槽后，翻倍重挂链不丢项。
     * 两趟求值 + 松弛轮仍会重复命中同一处引用，所以「完全相同的
     * `(名字, 行, 列)` 只记一次」这条性质要在更下层成立。 */
    {
        static const char src[] = "bits 16\n"
                                  "A: db 1\n"
                                  "B: db 2\n"
                                  "C: db 3\n"
                                  "    dw A - B\n"
                                  "    dw A\n"
                                  "    dw C - C\n";
        SBuf        lst;
        bool        ok = asm_listing(src, LANG_FMT_BIN, &lst, NULL);
        const char *t = lst.data ? lst.data : "";
        const char *xref;
        const char *pa, *pb;

        CHECK(ok);
        xref = strstr(t, "; xref (3)");
        CHECK(xref != NULL);
        /* A 与 B 的最小引用行都是 5，按首次引用序：A 在前 */
        pa = xref ? strstr(xref, "A                 5:8 A, 6:8 A") : NULL;
        pb = xref ? strstr(xref, "B                 5:12 A") : NULL;
        CHECK(pa != NULL);
        CHECK(pb != NULL);
        CHECK(pa && pb && pa < pb);
        /* `dw C - C` 同一行引用 C 两次，两个列各记一条（ADR-0062 D3） */
        CHECK(xref && strstr(xref, "C                 7:8 A, 7:12 A\n")
              != NULL);
        sbuf_free(&lst);
    }

    /* ---------------- xref 的访问分类（ADR-0065 / TC-096） ----------------
     * 逐类钉住：`W` 只给「指令不读这个值」的目的，算术/逻辑/移位/位测
     * 的读改写是 `RW`，`cmp`/`test`/`push`/`bt` 只读，`lea` 的内存操作数
     * 与立即数、数据初值、跳转目标都是 `A`（取地址，不访存）。 */
    {
        static const char src[] = "bits 16\n"
                                  "msg: dw 0\n"
                                  "    mov ax, [msg]\n"
                                  "    mov [msg], ax\n"
                                  "    add word [msg], 1\n"
                                  "    cmp word [msg], 1\n"
                                  "    push word [msg]\n"
                                  "    lea bx, [msg]\n"
                                  "    jmp msg\n"
                                  "    xchg ax, [msg]\n"
                                  "    bts word [msg], 1\n"
                                  "    bt word [msg], 1\n"
                                  "    imul ax, [msg]\n"
                                  "    mov ax, msg\n"
                                  "    dw msg\n";
        SBuf        lst;
        bool        ok = asm_listing(src, LANG_FMT_BIN, &lst, NULL);
        const char *t = lst.data ? lst.data : "";

        CHECK(ok);
        CHECK(t && strstr(t, "3:14 R, 4:10 W, 5:15 RW, 6:15 R, 7:16 R, "
                             "8:14 A, 9:9 A, 10:15 RW, 11:15 RW, 12:14 R, "
                             "13:15 R, 14:13 A, 15:8 A") != NULL);
        sbuf_free(&lst);
    }
    {
        /* 向量与 x87：`/s` 存储形式是 W，`/r` 装载是 R；`fld`/`fistp` 与
         * `fadd`/`fild` 分别落在读与写两侧；64 位的 `[msg]` 走 RIP 相对
         * 回填路径（`RipFix` 要带着访问类走到求值时刻）。 */
        static const char src[] = "bits 64\n"
                                  "msg: dq 0\n"
                                  "    movaps xmm0, [msg]\n"
                                  "    movaps [msg], xmm0\n"
                                  "    punpcklbw xmm0, [msg]\n"
                                  "    pshufd xmm0, [msg], 1\n"
                                  "    shufps xmm0, [msg], 1\n"
                                  "    comiss xmm0, [msg]\n"
                                  "    vaddps ymm0, ymm1, [msg]\n"
                                  "    vmovaps [msg], ymm0\n"
                                  "    fld dword [msg]\n"
                                  "    fstp dword [msg]\n"
                                  "    fadd dword [msg]\n"
                                  "    fild word [msg]\n"
                                  "    fistp word [msg]\n"
                                  "    setz [msg]\n"
                                  "    pop qword [msg]\n"
                                  "    mov rax, msg\n"
                                  "    jmp msg\n";
        SBuf        lst;
        bool        ok = asm_listing(src, LANG_FMT_BIN, &lst, NULL);
        const char *t = lst.data ? lst.data : "";

        CHECK(ok);
        CHECK(t && strstr(t, "3:19 R, 4:13 W, 5:22 R, 6:19 R, 7:19 R, "
                             "8:19 R, 9:25 R, 10:14 W, 11:16 R, 12:17 W, "
                             "13:17 R, 14:16 R, 15:17 W, 16:11 W, 17:16 W, "
                             "18:14 A, 19:9 A") != NULL);
        sbuf_free(&lst);
    }
    {
        /* 宏体里的读与写映射到**同一个调用点行**（宏体内没有列）：
         * 两条都要留（ADR-0065 D5），`R` 在 `W` 之前。 */
        SBuf        lst;
        bool        ok = asm_listing("%line 1 \"s.asm\"\n"
                                     "bits 16\n"
                                     "%line 2 \"s.asm\"\n"
                                     "msg: dw 0\n"
                                     "%line 3 \"s.asm\" \"%w\"\n"
                                     "    mov ax, [msg]\n"
                                     "%line 3 \"s.asm\" \"%w\"\n"
                                     "    mov [msg], ax\n",
                                     LANG_FMT_BIN, &lst, NULL);
        const char *t = lst.data ? lst.data : "";

        CHECK(ok);
        CHECK(t && strstr(t, "msg               3 R, 3 W\n") != NULL);
        sbuf_free(&lst);
    }
    {
        /* 400 条引用：初始 256 槽至少翻一次倍，逐条回查不能丢 */
        static char big[16384];
        size_t      off = 0;
        off += (size_t)snprintf(big + off, sizeof big - off, "bits 16\n");
        for (int i = 0; i < 400; i++) {
            off += (size_t)snprintf(big + off, sizeof big - off, "L%d: nop\n",
                                    i);
            off += (size_t)snprintf(big + off, sizeof big - off, "    jmp L%d\n",
                                    i);
        }
        SBuf        lst;
        bool        ok = asm_listing(big, LANG_FMT_BIN, &lst, NULL);
        const char *t = lst.data ? lst.data : "";
        const char *xref;

        CHECK(ok);
        CHECK(strstr(t, "; symbols (400)") != NULL);
        xref = strstr(t, "; xref (400)");
        CHECK(xref != NULL);
        /* 首尾两项都在：重挂链没有漏掉早期项或最后一项 */
        CHECK(xref && strstr(xref, "L0 ") != NULL);
        CHECK(xref && strstr(xref, "L399") != NULL);
        sbuf_free(&lst);
    }

    /* ---------------- 寄存器表索引（ADR-0029 / TC-030） ----------------
     * reg_lookup 的二分依赖两条：REG_NAME_ORDER 是 REGS[] 的排列，且按
     * 名字升序。生成器写坏时这里先失败，而不是在汇编结果里静默错判。
     * regs.dat 的名字已校验为小写字母数字，故字节序即 reg_name_cmp 的
     * ASCII 折叠序。 */
    {
        static const size_t n = sizeof REGS / sizeof REGS[0];
        static const size_t m =
            sizeof REG_NAME_ORDER / sizeof REG_NAME_ORDER[0];
        bool seen[512] = {false};
        bool perm_ok = true, sorted_ok = true;

        CHECK(n == m);
        CHECK(n <= 512);
        for (size_t i = 0; i < m && i < 512; i++) {
            unsigned idx = REG_NAME_ORDER[i];
            if (idx >= n || seen[idx]) {
                perm_ok = false;
            } else {
                seen[idx] = true;
            }
            if (i > 0 &&
                strcmp(REGS[REG_NAME_ORDER[i - 1]].name,
                       REGS[REG_NAME_ORDER[i]].name) >= 0) {
                sorted_ok = false;
            }
        }
        CHECK(perm_ok);
        CHECK(sorted_ok);
    }

    /* 寄存器名大小写不敏感——二分版与线性版的行为等价证据 */
    {
        SBuf lo, up;
        CHECK(asm_src("bits 64\nmov rax, rbx\n", &lo));
        CHECK(asm_src("bits 64\nmov RAX, rBX\n", &up));
        CHECK(lo.len == up.len && memcmp(lo.data, up.data, lo.len) == 0);
        sbuf_free(&lo);
        sbuf_free(&up);
    }

    /* ---------------- 16/32 位寄存器可用性（TC-043 / ADR-0041） ---------------- */

    /* reg 字段里的扩展寄存器在 16/32 位模式不可编码。原先这条校验只在
     * `build_rex` 内、且只在 GPR 路径（`nops` 传 1）生效，SSE/MMX 形式的
     * reg 字段于是静默错码——产物是有效机器码，只是操作数变成了别的寄存器。 */
    asm_fail_msg("bits 32\npmovmskb r12d, xmm0\n",
                 "register 'r12d' is not available in 32-bit mode");
    asm_fail_msg("bits 32\npmovmskb r12d, mm0\n",
                 "register 'r12d' is not available in 32-bit mode");
    asm_fail_msg("bits 32\npextrw r12d, mm0, 1\n",
                 "register 'r12d' is not available in 32-bit mode");
    asm_fail_msg("bits 32\npextrw r12d, xmm0, 1\n",
                 "register 'r12d' is not available in 32-bit mode");
    asm_fail_msg("bits 32\nmovdqa xmm8, xmm0\n",
                 "register 'xmm8' is not available in 32-bit mode");
    asm_fail_msg("bits 16\nmovdqa xmm8, xmm0\n",
                 "register 'xmm8' is not available in 16-bit mode");
    asm_fail_msg("bits 16\nmovdqa xmm0, xmm8\n",
                 "register 'xmm8' is not available in 16-bit mode");

    /* 正例：低位编号寄存器照旧可编，字节与改动前一致（bits 64 的
     * `xmm8`/`r12d` 更是必须原样通过——那里整条校验短路）。 */
    asm_ok("bits 32\npmovmskb eax, xmm0\n",
           (const unsigned char *)"\x66\x0F\xD7\xC0", 4);
    asm_ok("bits 32\npextrw eax, mm0, 1\n",
           (const unsigned char *)"\x0F\xC5\xC0\x01", 4);
    asm_ok("bits 32\nmovdqa xmm0, xmm1\n",
           (const unsigned char *)"\x66\x0F\x6F\xC1", 4);
    asm_ok("bits 64\nmovdqa xmm8, xmm0\n",
           (const unsigned char *)"\x66\x44\x0F\x6F\xC0", 5);
    asm_ok("bits 64\npmovmskb r12d, xmm0\n",
           (const unsigned char *)"\x66\x44\x0F\xD7\xE0", 5);

    /* ---------------- 逐语句地址与字节收集（ADR-0052 D5） ---------------- */

    /* `tatum-dbg` 需要「这一行编出来是哪个地址、哪几个字节」，走的是汇编器
     * 内部已有的 LstRec，而不是解析清单文本。这里锁住三件事：行号原样透出、
     * 地址与 `-l` 清单同算法、字节指针与 flat binary 逐字节一致。 */
    {
        LangAsmOptions aopt;
        LangAsmSpans   spans;
        SBuf           bin;
        SBuf           plain;

        memset(&aopt, 0, sizeof aopt);
        memset(&spans, 0, sizeof spans);
        aopt.format = LANG_FMT_BIN;
        aopt.spans = &spans;

        CHECK(asm_src_opt("bits 16\norg 0x100\nmov ax, 0x1234\nint 0x21\n",
                          &aopt, &bin));
        CHECK(spans.n == 4);
        if (spans.n == 4) {
            /* 前导的 bits / org 不产出字节：sec = -1、len = 0、无字节指针 */
            CHECK(spans.v[0].line == 1);
            CHECK(spans.v[0].len == 0);
            CHECK(spans.v[0].bytes == NULL);
            CHECK(spans.v[1].line == 2);
            CHECK(spans.v[1].len == 0);

            CHECK(spans.v[2].line == 3);
            CHECK(spans.v[2].sec == 0);
            CHECK(spans.v[2].addr == 0x100);
            CHECK(spans.v[2].len == 3);
            CHECK(spans.v[2].bytes != NULL && spans.v[2].bytes[0] == 0xB8);
            CHECK(spans.v[3].addr == 0x103);
            CHECK(spans.v[3].len == 2);
            CHECK(spans.v[3].bytes != NULL && spans.v[3].bytes[0] == 0xCD);

            /* 字节指向产物节缓冲：与 flat binary 的切片逐字节相同 */
            if (bin.len >= 5 && spans.v[2].bytes && spans.v[3].bytes) {
                CHECK(memcmp(spans.v[2].bytes, bin.data, 3) == 0);
                CHECK(memcmp(spans.v[3].bytes, bin.data + 3, 2) == 0);
            }
        }

        /* 打开收集不得改变产物字节（默认 NULL 路径与收集路径同字节） */
        CHECK(asm_src("bits 16\norg 0x100\nmov ax, 0x1234\nint 0x21\n",
                      &plain));
        CHECK(bin.len == 5);
        CHECK(plain.len == bin.len);
        CHECK(memcmp(bin.data, plain.data, bin.len) == 0);

        lang_asm_spans_free(&spans);
        sbuf_free(&bin);
        sbuf_free(&plain);
    }

    /* ---------------- TC-122 / ADR-0086：-f bin 的无类型 global ---------- */
    {
        LangAsmOptions nopt;
        SBuf bin;
        memset(&nopt, 0, sizeof nopt);
        nopt.nasm = 1;

        CHECK(asm_src_opt("bits 16\nglobal foo\nfoo: db 1\n", &nopt, &bin));
        CHECK(bin.len == 1 && (unsigned char)bin.data[0] == 1);
        sbuf_free(&bin);

        CHECK(asm_src_opt("bits 16\nglobal foo, bar\nfoo: db 1\nbar: db 2\n",
                          &nopt, &bin));
        CHECK(bin.len == 2);
        CHECK((unsigned char)bin.data[0] == 1 &&
              (unsigned char)bin.data[1] == 2);
        sbuf_free(&bin);

        CHECK(asm_src_opt("bits 16\nglobal foo\ndb 1\n", &nopt, &bin));
        CHECK(bin.len == 1 && (unsigned char)bin.data[0] == 1);
        sbuf_free(&bin);

        CHECK(asm_src_opt("bits 16\nglobal\ndb 1\n", &nopt, &bin));
        CHECK(bin.len == 1 && (unsigned char)bin.data[0] == 1);
        sbuf_free(&bin);

        CHECK(asm_src_opt("bits 16\nextern foo\ndb 1\n", &nopt, &bin));
        CHECK(bin.len == 1 && (unsigned char)bin.data[0] == 1);
        sbuf_free(&bin);

        /* 带类型与特殊名字必须拒收；默认方言仍报 AS155。 */
        CHECK(!asm_src_opt("bits 16\nglobal foo:function\nfoo: db 1\n",
                           &nopt, &bin));
        sbuf_free(&bin);
        CHECK(!asm_src_opt("bits 16\nglobal foo:data\nfoo: db 1\n",
                           &nopt, &bin));
        sbuf_free(&bin);
        CHECK(!asm_src_opt("bits 16\nglobal ..foo\ndb 1\n", &nopt, &bin));
        sbuf_free(&bin);

        LangAsmOptions topt;
        memset(&topt, 0, sizeof topt);
        CHECK(!asm_src_opt("bits 16\nglobal foo\nfoo: db 1\n", &topt, &bin));
        sbuf_free(&bin);
    }

    /* ---------------- 原生 #macro 展开链清单（ADR-0242 D3 / TC-386） ----------------
     * 行号/文件仍是宏体语句自身坐标；链由内向外、每层 `#name (file:line)`，
     * 最多 8 层后写 ` <- ...`。 */
    {
        SBuf lst;
        bool ok = asm_listing("#macro emit(v) {\n"
                              "    db v\n"
                              "}\n"
                              "bits 64\n"
                              "section .text\n"
                              "emit(0x42)\n",
                              LANG_FMT_BIN, &lst, NULL);
        const char *t = lst.data ? lst.data : "";
        const char *l = list_nth_line(t, 5);

        CHECK(ok);
        CHECK(l && strncmp(l, "    2  00000000  42", 19) == 0);
        CHECK(line_ends_with(l, "db 0x42  ; <- #emit (<test>:6)"));
        sbuf_free(&lst);
    }
    {
        SBuf lst;
        bool ok = asm_listing("bits 64\n"
                              "#macro inner(v) {\n"
                              "    db v\n"
                              "}\n"
                              "#macro outer(x) {\n"
                              "    inner(x)\n"
                              "}\n"
                              "section .text\n"
                              "outer(0x42)\n",
                              LANG_FMT_BIN, &lst, NULL);
        const char *t = lst.data ? lst.data : "";

        CHECK(ok);
        CHECK(strstr(t, "db 0x42  ; <- #inner (<test>:6) <- #outer (<test>:9)") != NULL);
        sbuf_free(&lst);
    }
    {
        SBuf lst;
        bool ok = asm_listing("bits 64\n"
                              "#macro m1() {\n"
                              "    db 1\n"
                              "}\n"
                              "#macro m2() {\n"
                              "    m1()\n"
                              "}\n"
                              "#macro m3() {\n"
                              "    m2()\n"
                              "}\n"
                              "#macro m4() {\n"
                              "    m3()\n"
                              "}\n"
                              "#macro m5() {\n"
                              "    m4()\n"
                              "}\n"
                              "#macro m6() {\n"
                              "    m5()\n"
                              "}\n"
                              "#macro m7() {\n"
                              "    m6()\n"
                              "}\n"
                              "#macro m8() {\n"
                              "    m7()\n"
                              "}\n"
                              "#macro m9() {\n"
                              "    m8()\n"
                              "}\n"
                              "m9()\n",
                              LANG_FMT_BIN, &lst, NULL);
        const char *t = lst.data ? lst.data : "";

        CHECK(ok);
        CHECK(strstr(t, "db 1  ; <- #m1 (<test>:6)") != NULL);
        CHECK(strstr(t, "#m8 (<test>:27) <- ...") != NULL);
        CHECK(strstr(t, "#m9") == NULL);
        sbuf_free(&lst);
    }

    /* ---------------- TC-402 / ADR-0251: reflect metadata ---------------- */
    {
        LangAsmOptions aopt;
        LangObj obj;
        SBuf out;
        bool ok;

        /* ELF64: 24-byte record, two R_X86_64_64 relocations, deduplicated
         * string table, read-only alloc sections. */
        memset(&aopt, 0, sizeof aopt);
        aopt.format = LANG_FMT_ELF64;
        ok = asm_src_obj("bits 64\nsection .text\nglobal foo\nfoo:\n    nop\nfoo_end:\n"
                         "reflect foo, foo_end\n",
                         &aopt, &obj);
        CHECK(ok);
        if (ok) {
            LangObjSection *sym = obj_find_sec(&obj, ".tatum.symtab");
            LangObjSection *str = obj_find_sec(&obj, ".tatum.strtab");
            CHECK(sym != NULL && str != NULL);
            if (sym && str) {
                CHECK(sym->size == 24 && sym->bytes.len == 24);
                CHECK(sym->align == 8);
                CHECK(sym->type == LANG_SEC_PROGBITS);
                CHECK(sym->flags == ELF64_SHF_ALLOC);
                CHECK(str->size == 4 && str->bytes.len == 4);
                CHECK(str->align == 1);
                CHECK(memcmp(str->bytes.data, "foo\0", 4) == 0);
                CHECK(obj_rd32(sym->bytes.data + 16) == 0);
                CHECK(obj_rd32(sym->bytes.data + 20) == 0);
                CHECK(obj_rd64(sym->bytes.data + 0) == 0);
                CHECK(obj_rd64(sym->bytes.data + 8) == 0);
                CHECK(sym->n_relocs == 2);
                if (sym->n_relocs == 2) {
                    CHECK(sym->relocs[0].offset == 0);
                    CHECK(sym->relocs[0].type == LANG_R_X86_64_64);
                    CHECK(sym->relocs[0].addend == 0);
                    CHECK(sym->relocs[1].offset == 8);
                    CHECK(sym->relocs[1].type == LANG_R_X86_64_64);
                    CHECK(strcmp(obj.syms[sym->relocs[0].sym].name, "foo") == 0);
                    CHECK(strcmp(obj.syms[sym->relocs[1].sym].name, "foo_end") == 0);
                }
            }
            lang_obj_free(&obj);
        }

        /* String dedup within one object and per-record name offsets. */
        memset(&aopt, 0, sizeof aopt);
        aopt.format = LANG_FMT_ELF64;
        ok = asm_src_obj("bits 64\nsection .text\nalpha:\n    nop\nalpha_end:\nbeta:\n"
                         "    nop\nbeta_end:\nreflect alpha, alpha_end\n"
                         "reflect beta, beta_end\nreflect alpha, beta_end\n",
                         &aopt, &obj);
        CHECK(ok);
        if (ok) {
            LangObjSection *sym = obj_find_sec(&obj, ".tatum.symtab");
            LangObjSection *str = obj_find_sec(&obj, ".tatum.strtab");
            CHECK(sym != NULL && str != NULL);
            if (sym && str) {
                CHECK(sym->size == 72);
                CHECK(str->size == 11);
                CHECK(memcmp(str->bytes.data, "alpha\0beta\0", 11) == 0);
                CHECK(obj_rd32(sym->bytes.data + 16) == 0);
                CHECK(obj_rd32(sym->bytes.data + 24 + 16) == 6);
                CHECK(obj_rd32(sym->bytes.data + 48 + 16) == 0);
                CHECK(sym->n_relocs == 6);
                if (sym->n_relocs == 6) {
                    static const uint32_t roff[] = {0, 8, 24, 32, 48, 56};
                    for (size_t r = 0; r < 6; r++) {
                        CHECK(sym->relocs[r].offset == roff[r]);
                    }
                }
            }
            lang_obj_free(&obj);
        }

        /* Flat binary: start/end are resolved directly, no relocations. */
        memset(&aopt, 0, sizeof aopt);
        aopt.format = LANG_FMT_BIN;
        ok = asm_src_opt("bits 64\nsection .text\nfoo:\n    nop\nfoo_end:\n"
                         "reflect foo, foo_end\n",
                         &aopt, &out);
        CHECK(ok);
        {
            static const unsigned char want[] = {0x90, 0, 0, 0, 0, 0,   0,   0,   0, 1,
                                                 0,    0, 0, 0, 0, 0,   0,   0,   0, 0,
                                                 0,    0, 0, 0, 0, 'f', 'o', 'o', 0};
            CHECK(out.len == sizeof want);
            if (out.len == sizeof want) {
                CHECK(memcmp(out.data, want, sizeof want) == 0);
            }
        }
        sbuf_free(&out);

        /* reflect does not switch the current section: a later nop stays in
         * .text at offset 1, while the record keeps the [0,1) range. */
        ok = asm_src_opt("bits 64\nsection .text\nfoo:\n    nop\nfoo_end:\n"
                         "reflect foo, foo_end\n    nop\n",
                         &aopt, &out);
        CHECK(ok);
        {
            static const unsigned char want[] = {0x90, 0x90, 0, 0, 0, 0, 0,   0,   0,   0,
                                                 1,    0,    0, 0, 0, 0, 0,   0,   0,   0,
                                                 0,    0,    0, 0, 0, 0, 'f', 'o', 'o', 0};
            CHECK(out.len == sizeof want);
            if (out.len == sizeof want) {
                CHECK(memcmp(out.data, want, sizeof want) == 0);
            }
        }
        sbuf_free(&out);

        /* Empty range (start == end) is allowed. */
        ok = asm_src_opt("bits 64\nsection .text\nfoo:\nreflect foo, foo\n", &aopt, &out);
        CHECK(ok);
        CHECK(out.len == 28);
        if (out.len == 28) {
            bool zeros = true;
            for (size_t k = 0; k < 24; k++) {
                if (out.data[k] != 0) {
                    zeros = false;
                }
            }
            CHECK(zeros);
            CHECK(memcmp(out.data + 24, "foo\0", 4) == 0);
        }
        sbuf_free(&out);

        /* Local label operands resolve to the full name and record it. */
        memset(&aopt, 0, sizeof aopt);
        aopt.format = LANG_FMT_ELF64;
        ok = asm_src_obj("bits 64\nsection .text\nmain:\n    nop\n.l:\n    nop\n.m:\n"
                         "reflect .l, .m\n",
                         &aopt, &obj);
        CHECK(ok);
        if (ok) {
            LangObjSection *sym = obj_find_sec(&obj, ".tatum.symtab");
            LangObjSection *str = obj_find_sec(&obj, ".tatum.strtab");
            CHECK(sym != NULL && str != NULL);
            if (sym && str) {
                CHECK(str->size == 7);
                CHECK(memcmp(str->bytes.data, "main.l\0", 7) == 0);
                CHECK(sym->n_relocs == 2);
                if (sym->n_relocs == 2) {
                    CHECK(strcmp(obj.syms[sym->relocs[0].sym].name, "main.l") == 0);
                    CHECK(strcmp(obj.syms[sym->relocs[1].sym].name, "main.m") == 0);
                }
            }
            lang_obj_free(&obj);
        }

        /* win64 (COFF AMD64) carries the same record and 64-bit relocations. */
        memset(&aopt, 0, sizeof aopt);
        aopt.format = LANG_FMT_WIN64;
        ok = asm_src_obj("bits 64\nsection .text\nfoo:\n    nop\nfoo_end:\n"
                         "reflect foo, foo_end\n",
                         &aopt, &obj);
        CHECK(ok);
        if (ok) {
            LangObjSection *sym = obj_find_sec(&obj, ".tatum.symtab");
            LangObjSection *str = obj_find_sec(&obj, ".tatum.strtab");
            CHECK(sym != NULL && str != NULL);
            if (sym && str) {
                CHECK(sym->size == 24 && str->size == 4);
                CHECK(sym->n_relocs == 2);
                if (sym->n_relocs == 2) {
                    CHECK(sym->relocs[0].type == LANG_R_X86_64_64);
                    CHECK(sym->relocs[1].type == LANG_R_X86_64_64);
                }
            }
            lang_obj_free(&obj);
        }

        /* Negative paths: operand shape, undefined/extern operands,
         * cross-section pair, end < start, unsupported formats. */
        asm_fail_code_pos("bits 64\nsection .text\nfoo:\nreflect foo\n", "AS289", 4, 1,
                          "reflect requires two label operands");
        asm_fail_code_pos("bits 64\nsection .text\nfoo:\nreflect foo, 1 + 2\n", "AS289", 4, 1,
                          "reflect requires two label operands");
        asm_fail_code_pos("bits 64\nsection .text\nfoo:\nreflect foo, missing\n", "AS290", 4, 14,
                          "is not a label defined in this object");
        {
            LangAsmOptions eopt;
            memset(&eopt, 0, sizeof eopt);
            eopt.format = LANG_FMT_ELF64;
            asm_fail_code_pos_opt("bits 64\nextern ext\nsection .text\nfoo:\n"
                                  "reflect foo, ext\n",
                                  &eopt, "AS291", 5, 14, "is extern");
        }
        asm_fail_code_pos("bits 64\nsection .text\nfoo:\nsection .data\nbar:\n"
                          "section .text\nreflect foo, bar\n",
                          "AS292", 7, 14, "different sections");
        asm_fail_code_pos("bits 64\nsection .text\nfirst:\n    nop\nsecond:\n"
                          "reflect second, first\n",
                          "AS293", 6, 17, "precedes");
        {
            LangAsmOptions mopt;
            memset(&mopt, 0, sizeof mopt);
            mopt.format = LANG_FMT_MACHO64;
            asm_fail_code_pos_opt("bits 64\nsection .text\nfoo:\nreflect foo, foo\n", &mopt,
                                  "AS294", 4, 1, "macho64");
            memset(&mopt, 0, sizeof mopt);
            mopt.format = LANG_FMT_ELF32;
            asm_fail_code_pos_opt("bits 32\nsection .text\nfoo:\nreflect foo, foo\n", &mopt,
                                  "AS294", 4, 1, "elf32");
            memset(&mopt, 0, sizeof mopt);
            mopt.format = LANG_FMT_OMF;
            asm_fail_code_pos_opt("bits 16\nsection .text\nfoo:\nreflect foo, foo\n", &mopt,
                                  "AS294", 4, 1, "omf");
            /* NASM / MASM dialects keep the shared frontend unchanged. */
            memset(&mopt, 0, sizeof mopt);
            mopt.format = LANG_FMT_ELF64;
            mopt.nasm = 1;
            asm_fail_code_pos_opt("bits 64\nsection .text\nfoo:\nreflect foo, foo\n", &mopt,
                                  "AS121", 4, 1, "reflect");
        }
        asm_fail_code_pos("bits 64\nsection .text\nfoo:\ntimes 2 reflect foo, foo\n", "AS242", 4, 9,
                          "cannot repeat 'reflect'");
    }

    lang_pool_free(g_pool);
    g_pool = NULL;
}

TEST_MAIN()
