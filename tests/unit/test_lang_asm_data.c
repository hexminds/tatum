/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* 汇编器数据伪指令单元测试（由 test_lang_asm.c 拆分）。
 *
 * 覆盖数据定义伪指令、引号/转义、收窄、org/section/cpu、
 * 浮点与 incbin、汇编期设施与数据表达力。 */

#include "test_lang_asm_common.h"

static void run_tests(void) {
    g_pool = lang_pool_new();
    diag_init(&g_diag, quiet_sink, NULL);
    diag_bind(&g_diag);

    /* ---------------- TC-173：128 位能力掩码 ---------------- */
    {
        CpuFeat lo = cpu_feat_bit(0);
        CpuFeat hi = cpu_feat_bit(64);
        CpuFeat top = cpu_feat_bit(127);
        char buf[192];

        CHECK_I64(hi.w[0], 0);
        CHECK_I64(hi.w[1], 1);
        CHECK_I64(top.w[0], 0);
        CHECK_I64(top.w[1] >> 63, 1);
        CHECK(cpu_feat_is_zero(cpu_feat_zero()));
        CHECK(!cpu_feat_is_zero(lo));
        CHECK(!cpu_feat_is_zero(hi));
        CHECK(cpu_feat_contains(hi, hi));
        CHECK(!cpu_feat_contains(lo, hi));
        CHECK(cpu_feat_contains(lo, cpu_feat_zero()));
        CHECK(cpu_feat_eq(CPU_FEAT_I386, cpu_feat_bit(2)));
        CHECK(!cpu_feat_eq(lo, hi));
        CHECK_STR(cpu_feat_name(cpu_feat_zero(), buf, sizeof buf),
                  "an unsupported instruction set");
        CHECK_STR(cpu_feat_name(top, buf, sizeof buf), "an unsupported instruction set");
    }

    /* ---------------- 数据伪指令 ---------------- */

    asm_ok("", NULL, 0);
    {
        const unsigned char w[] = {1, 2, 0xFF};
        asm_ok("db 1, 2, 0xFF\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x34, 0x12};
        asm_ok("dw 0x1234\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xFF, 0xFF, 0xFF, 0xFF};
        asm_ok("dd -1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {8, 7, 6, 5, 4, 3, 2, 1};
        asm_ok("dq 0x0102030405060708\n", w, sizeof w);
    }
    /* 伪指令名大小写不敏感 */
    {
        const unsigned char w[] = {1, 0x34, 0x12};
        asm_ok("DB 1\nDw 0x1234\n", w, sizeof w);
    }
    /* 表达式操作数与括号分组 */
    {
        const unsigned char w[] = {7, 9};
        asm_ok("db 1 + 2 * 3, (1 + 2) * 3\n", w, sizeof w);
    }
    /* 值域边界 */
    {
        const unsigned char w[] = {255, 128};
        asm_ok("db 255, -128\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xFF, 0xFF, 0x00, 0x80};
        asm_ok("dw 65535, -32768\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
        asm_ok("dq 0xFFFFFFFFFFFFFFFF\n", w, sizeof w);
    }
    asm_fail("db 256\n");
    asm_fail("db -129\n");
    asm_fail("dw 65536\n");
    asm_fail("dw -32769\n");
    /* dd 的两端：无符号上界与有符号下界都收，越一格就拒 */
    {
        const unsigned char w[] = {0xFF, 0xFF, 0xFF, 0xFF};
        asm_ok("dd 4294967295\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x00, 0x00, 0x00, 0x80};
        asm_ok("dd -2147483648\n", w, sizeof w);
    }
    asm_fail("dd 4294967296\n");
    asm_fail("dd -2147483649\n");
    /* dq 不做值域检查：2^63 与全 1 都按 64 位位模式写出（字面量只要放得
     * 进 64 位；更宽的 `0x10000000000000000` 在词法阶段报 AS010） */
    {
        const unsigned char w[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80};
        asm_ok("dq 9223372036854775808\n", w, sizeof w);
    }
    /* 越界是**错误**不是警告：NASM 会 warning 后截断（`db 256` → `00`），
     * tatum 拒收。文案钉住「哪个伪指令装不下」，避免将来被当兼容性 bug
     * 「修」成截断（syntax §9.7、FR-72 同源）。 */
    asm_fail_msg("db 256\n", "value 256 out of range for db");
    asm_fail_msg("dw -32769\n", "value -32769 out of range for dw");
    asm_fail_msg("dd 4294967296\n", "value 4294967296 out of range for dd");
    /* 显式截断的正确写法（syntax §9.7 推荐）：取低位与 NASM 的静默截断
     * 结果相同，但意图写在源码里 */
    {
        const unsigned char w[] = {0x61, 0x62};
        asm_ok("db 0x6261 & 0xFF, 0x6261 >> 8\n", w, sizeof w);
    }
    /* `trunc(...)`（ADR-0061）：按元素宽度取低位、跳过 AS023。四种宽度都
     * 与算术写法**并列**断言——两者必须同字节，否则是实现的掩码算错了。 */
    {
        const unsigned char w[] = {0x61, 0x61};
        asm_ok("db trunc(0x6261)\ndb 0x6261 & 0xFF\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x61, 0x62, 0x61, 0x62};
        asm_ok("dw trunc(0x6261)\ndw 0x6261 & 0xFFFF\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x61, 0x62, 0x00, 0x00, 0x61, 0x62, 0x00, 0x00};
        asm_ok("dd trunc(0x6261)\ndd 0x6261 & 0xFFFFFFFF\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x61, 0x62, 0, 0, 0, 0, 0, 0, 0x61, 0x62, 0, 0, 0, 0, 0, 0};
        asm_ok("dq trunc(0x6261)\ndq 0x6261 & 0xFFFFFFFFFFFFFFFF\n", w, sizeof w);
    }
    /* 没有括号就是普通符号（与 `strict` 同构，允许同名标签/常量） */
    {
        const unsigned char w[] = {7};
        asm_ok("#const trunc = 7\ndb trunc\n", w, sizeof w);
    }
    /* 必须占满整个操作数：允许 `trunc(x) + 1` 就等于允许表达式级函数 */
    asm_fail_msg("db trunc(1) + 1\n", "must span the whole data operand");
    asm_fail_msg("db trunc()\n", "exactly one operand");
    asm_fail_msg("db trunc(1, 2)\n", "exactly one operand");
    asm_fail_msg("db trunc('ab')\n", "requires a numeric operand");
    /* 嵌套合法（同宽度截两次 = 一次），且不落进 AS013 */
    {
        const unsigned char w[] = {0x61};
        asm_ok("db trunc(trunc(0x6261))\n", w, sizeof w);
    }
    /* 混排：只有带 trunc 的那个操作数被截断 */
    {
        const unsigned char w[] = {0x01, 'a', 'b'};
        asm_ok("db trunc(1), 'ab'\n", w, sizeof w);
    }
    /* 负数与超宽常量都按低位取 */
    {
        const unsigned char w[] = {0xFF, 0x89, 0x89, 0x67};
        asm_ok("db trunc(-1)\ndb trunc(0x123456789)\n"
               "dw trunc(0x123456789)\n",
               w, sizeof w);
    }
    /* bin 模式下符号有确定值，照常截断；object 模式需要重定位的那条拒绝
     * （截断是编译期断言，链接器才知道最终值） */
    {
        const unsigned char w[] = {1, 0};
        asm_ok("s: db 1\ndb trunc(s)\n", w, sizeof w);
    }
    {
        LangAsmOptions aopt;
        memset(&aopt, 0, sizeof aopt);
        aopt.format = LANG_FMT_ELF64;
        asm_fail_msg_opt("section .data\ns: db 1\na: db trunc(s)\n", &aopt,
                         "requires a numeric operand");
    }
    /* TC-228 / ADR-0168：空 db 由 AS127 改为接受、产 0 字节。 */
    asm_ok("db\n", NULL, 0);
    asm_fail("db 1, , 2\n");

    /* ---------------- 引号与转义语义（ADR-0069） ---------------- */
    {
        /* 控制字符全集：\a \b \e \f \n \r \t \v。 */
        const unsigned char w[] = {0x07, 0x08, 0x1B, 0x0C, 0x0A, 0x0D, 0x09, 0x0B};
        asm_ok("db `\\a\\b\\e\\f\\n\\r\\t\\v`\n", w, sizeof w);
    }
    {
        /* 八进制最多 3 位且取低 8 位（\400 = 0）；\x 吃 1..2 位。 */
        const unsigned char w[] = {0x00, 0x41, 0x41, 0x04, 0x00};
        asm_ok("db `\\0\\101\\x41\\x4\\400`\n", w, sizeof w);
    }
    {
        /* \u/\U 把码点编成 UTF-8。 */
        const unsigned char w[] = {0xC3, 0xA9, 0xF0, 0x9F, 0x98, 0x80};
        asm_ok("db `\\u00e9\\U0001F600`\n", w, sizeof w);
    }
    {
        /* 五个单字符转义：\\ \' \" \` \?。 */
        const unsigned char w[] = {'\\', '\'', '"', '`', '?'};
        asm_ok("db `\\\\\\'\\\"\\`\\?`\n", w, sizeof w);
    }
    {
        /* 反引号可做字符常量。 */
        const unsigned char w[] = {0xB8, 0x0A, 0x00, 0x00, 0x00};
        asm_ok("mov eax, `\\n`\n", w, sizeof w);
    }
    {
        /* 单引号字符常量不解转义：'\n' 是 5C 6E -> 0x6E5C。 */
        const unsigned char w[] = {0xB8, 0x5C, 0x6E, 0x00, 0x00};
        asm_ok("mov eax, '\\n'\n", w, sizeof w);
    }
    /* 双引号在表达式位置仍拒收（ADR-0069 D3）。 */
    asm_fail_msg("mov eax, \"A\"\n", "use single quotes or backquotes");
    /* 严格侧偏离四条（D5）：NASM 静默通过，我们报错。 */
    asm_fail_msg("db `\\q`\n", "unknown escape sequence");
    asm_fail_msg("db `\\x`\n", "invalid \\x escape");
    asm_fail_msg("db `\\uD800`\n", "invalid \\u or \\U escape");
    asm_fail_msg("db `\\U00110000`\n", "invalid \\u or \\U escape");
    /* 空反引号串不产生字节。 */
    asm_ok("db ``\n", NULL, 0);

    /* ---------------- 收窄点两族（ADR-0068） ---------------- */

    /* 默认档（error）：A 族越界仍拒收，文案与 ADR-0031 D2 时一致 */
    asm_fail_msg("mov al, 300\n", "value 300 out of range for mov");
    {
        LangAsmOptions aopt;
        memset(&aopt, 0, sizeof aopt);
        aopt.number_overflow = 1;
        /* warn 档：A 族报 AS241 后按**字段宽度**截断，照常出产物——与
         * `trunc(...)` / `& 0xFF` 同字节，这就是「收窄」的定义。 */
        {
            const unsigned char w[] = {0x2C};
            asm_warn_ok("db 300\n", &aopt, w, sizeof w, 1);
        }
        {
            const unsigned char w[] = {0x45, 0x23};
            asm_warn_ok("dw 0x12345\n", &aopt, w, sizeof w, 1);
        }
        {
            const unsigned char w[] = {0xFF, 0xFF, 0xFF, 0xFF};
            asm_warn_ok("dd 0x1FFFFFFFF\n", &aopt, w, sizeof w, 1);
        }
        {
            const unsigned char w[] = {0xB0, 0x2C};
            asm_warn_ok("mov al, 300\n", &aopt, w, sizeof w, 1);
        }
        {
            const unsigned char w[] = {0xC6, 0x00, 0x2C};
            asm_warn_ok("mov byte [rax], 300\n", &aopt, w, sizeof w, 1);
        }
        /* 每处一条，不聚合（ADR-0068 D5） */
        {
            const unsigned char w[] = {0x2C, 0x2D};
            asm_warn_ok("db 300, 301\n", &aopt, w, sizeof w, 2);
        }
        /* `trunc` 是逐点显式声明，warn 档下依然静默（wrap 优先） */
        {
            const unsigned char w[] = {0x2C};
            asm_warn_ok("db trunc(300)\n", &aopt, w, sizeof w, 0);
        }
        /* 默认档合法的输入，warn 档产物逐字节相同（只影响越界路径） */
        {
            const unsigned char w[] = {1, 2, 0xFF};
            asm_warn_ok("db 1, 2, 0xFF\n", &aopt, w, sizeof w, 0);
        }
        /* B 族不受该选项影响：值域参与**形式选择**的位置照旧拒收 */
        asm_fail_msg_opt("shl rax, -1\n", &aopt, "shift count");
    }
    /* 字符串可出现在任何宽度（ADR-0031 D7）：整元素对齐，超出才补零 */
    {
        const unsigned char w[] = {'a', 'b'};
        asm_ok("dw \"ab\"\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {'a', 'b', 'c', 0};
        asm_ok("dw \"abc\"\n", w, sizeof w);
    }
    /* 汇编器不认函数调用（syntax §8.2 / §4.2）：宏层不展开 `#expr`，
     * `db twice(5)` 原样落到这里。断文案而不只断失败——这条 AS013 是
     * 「宏层没展开」在汇编器侧的唯一可观察点。 */
    asm_fail_msg("db foo(1)\n", "function calls are not supported in assembly operands");

    /* ---------------- org ---------------- */

    {
        const unsigned char w[] = {0x00, 0x01};
        asm_ok("org 0x100\nx: dw x\n", w, sizeof w);
    }
    /* org 只影响地址，不产生填充字节 */
    {
        const unsigned char w[] = {1, 2};
        asm_ok("org 0x1000\ndb 1, 2\n", w, sizeof w);
    }
    asm_fail("db 1\norg 0\n");    /* org 必须最先 */
    asm_fail("x:\norg 5\n");      /* 标签之后也不允许 */
    asm_fail("org 1\norg 2\n");   /* 重复 org */
    asm_fail("org x\nx: db 1\n"); /* org 表达式只含常量 */
    /* TC-228 / ADR-0168：空 org 是空宏调用，接受且 0 字节。 */
    asm_ok("org\n", NULL, 0);

    /* ---------------- section ---------------- */

    /* 段按首次出现顺序拼接；符号值含段偏移与 org 基址 */
    {
        const unsigned char w[] = {0xAA, 0xBB, 0x10, 0x00, 0x11, 0x00};
        asm_ok("org 0x10\n"
               "section .data\n"
               "d: db 0xAA\n"
               "section .text\n"
               "t: db 0xBB\n"
               "dw d\n"
               "dw t\n",
               w, sizeof w);
    }
    /* 默认段 .text 由第一条数据语句隐式创建 */
    {
        const unsigned char w[] = {1, 3, 2};
        asm_ok("db 1\nsection .data\ndb 2\nsection .text\ndb 3\n", w, sizeof w);
    }
    /* 段名可以是不带点形式 */
    {
        const unsigned char w[] = {2, 1};
        asm_ok("section extra\ndb 2\nsection .text\ndb 1\n", w, sizeof w);
    }
    asm_fail("section\n");
    asm_fail("section .text extra\n");

    /* ---------------- cpu ---------------- */

    /* cpu 不产生输出，可位于 org 之前 */
    {
        const unsigned char w[] = {0x00, 0x01};
        asm_ok("cpu haswell\norg 0x100\nx: dw x\n", w, sizeof w);
    }
    /* 型号隐含指令集：haswell（AVX2）包含 SSE4.1 */
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x0A, 0xC1, 0x03};
        asm_ok("cpu haswell\nroundss xmm0, xmm1, 3\n", w, sizeof w);
    }
    /* 指令集名可带点，大小写不敏感 */
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x0B, 0xC1, 0x00};
        asm_ok("cpu SSE4.1\nroundsd xmm0, xmm1, 0\n", w, sizeof w);
    }
    /* 带标点的型号名 */
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x0A, 0xC1, 0x01};
        asm_ok("cpu skylake-avx512\nroundss xmm0, xmm1, 1\n", w, sizeof w);
    }
    /* 从该指令起向后生效：之前的指令不受限制 */
    {
        const unsigned char w[] = {0xF2, 0x0F, 0x58, 0xC1, 0xF3, 0x0F, 0x58, 0xC1};
        asm_ok("addsd xmm0, xmm1\ncpu sse\naddss xmm0, xmm1\n", w, sizeof w);
    }
    /* cpu all 恢复不受限 */
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x0A, 0xC1, 0x00};
        asm_ok("cpu x86-64\ncpu all\nroundss xmm0, xmm1, 0\n", w, sizeof w);
    }
    /* 后续 cpu 覆盖此前设置 */
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x0B, 0xC1, 0x00};
        asm_ok("cpu sse2\ncpu sse4.1\nroundsd xmm0, xmm1, 0\n", w, sizeof w);
    }
    /* 能力检查对助记符大小写不敏感 */
    {
        const unsigned char w[] = {0x0F, 0x58, 0xC1};
        asm_ok("cpu sse2\nADDPS xmm0, xmm1\n", w, sizeof w);
    }
    /* 指令表覆盖掩码提取指令 */
    {
        const unsigned char w[] = {0x0F, 0x50, 0xC0};
        asm_ok("cpu sse\nmovmskps eax, xmm0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x50, 0xC0};
        asm_ok("cpu sse2\nmovmskpd eax, xmm0\n", w, sizeof w);
    }
    asm_fail("cpu\n");                               /* 缺少名字 */
    asm_fail("cpu bogus\n");                         /* 未知名字 */
    asm_fail("cpu x86-64\nroundss xmm0, xmm1, 0\n"); /* 基线无 SSE4.1 */
    asm_fail("cpu sse2\nroundsd xmm0, xmm1, 0\n");
    asm_fail("cpu sse\nmovsd xmm0, xmm1\n");        /* movsd 需要 SSE2 */
    asm_fail("cpu core2\nroundss xmm0, xmm1, 0\n"); /* core2 只有 SSSE3 */
    asm_fail("cpu sse4.1\nroundss xmm0, xmm1, 0\n"
             "cpu sse2\nroundsd xmm0, xmm1, 0\n");   /* 再次限制 */
    asm_fail("cpu x86-64\nROUNDSS xmm0, xmm1, 0\n"); /* 大写助记符 */
    asm_fail("cpu sse\nmovmskpd eax, xmm0\n");       /* movmskpd 需要 SSE2 */

    /* 16/32 位型号：无法执行 64 位输出，按方案甲拒绝 */
    asm_fail("cpu 8086\n");
    asm_fail("cpu 80286\n");
    asm_fail("cpu 386dx\n");
    asm_fail("cpu 80386\n"); /* 别名同样拒绝 */
    asm_fail("cpu pentium-mmx\n");
    asm_fail("cpu k6-2\n");

    /* 64 位型号按自身扩展能力门控 */
    asm_fail("cpu k8\nroundss xmm0, xmm1, 0\n");   /* K8 只有 SSE2 */
    asm_fail("cpu core\nroundss xmm0, xmm1, 0\n"); /* Core 只有 SSSE3 */
    {
        const unsigned char w[] = {0xF2, 0x0F, 0x58, 0xC1};
        asm_ok("cpu k8\naddsd xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0x0F, 0x58, 0xC1};
        asm_ok("cpu athlon64\naddsd xmm0, xmm1\n", w, sizeof w); /* 别名 */
    }
    {
        const unsigned char w[] = {0xF3, 0x0F, 0x58, 0xC1};
        asm_ok("cpu pentium4-em64t\naddss xmm0, xmm1\n", w, sizeof w);
    }

    /* ---------------- 浮点数据伪指令 ---------------- */

    {
        const unsigned char w[] = {0x00, 0x00, 0xC0, 0x3F};
        asm_ok("float 1.5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x00, 0x00, 0x00, 0xC0};
        asm_ok("float -2.0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x00, 0x00, 0x7A, 0x44};
        asm_ok("float 1e3\n", w, sizeof w);
    }
    /* 整数按位模式写入 */
    {
        const unsigned char w[] = {0x00, 0x00, 0x80, 0x3F};
        asm_ok("float 0x3f800000\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x18, 0x2D, 0x44, 0x54, 0xFB, 0x21, 0x09, 0x40};
        asm_ok("double 3.141592653589793\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x00, 0x00, 0x80, 0x3F, 0x00, 0x00, 0x00, 0x40};
        asm_ok("float 1.0, 2.0\n", w, sizeof w);
    }
    /* 浮点字面量只在 float/double 初始化（以及 ADR-0278 D1 之后的
     * dd/dq/dt/do，见下方）中合法 */
    asm_ok("dd 1.5\n", (const unsigned char[]){0x00, 0x00, 0xC0, 0x3F}, 4);
    asm_fail("db 1.5\n");
    asm_fail("mov eax, 1.5\n");
    asm_fail("float\n");
    asm_fail("double\n");
    asm_fail("float 1.0e999\n");

    /* ---------------- 汇编期设施与数据表达力 ---------------- */

    /* $：当前位置（org 基址 + 段输出偏移 + 段内偏移） */
    {
        const unsigned char w[] = {0, 1};
        asm_ok("db $, $\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x00, 0x01};
        asm_ok("org 0x100\nx: dw $\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {1, 0, 0};
        asm_ok("db 1\nhere: dw $ - here\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xAA, 0xBB, 0x02, 0x00};
        asm_ok("section .data\ndb 0xAA\n"
               "section .text\ndb 0xBB\ndw $\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x02, 0x00, 0x02};
        asm_ok("dw end\nend: db $\n", w, sizeof w);
    }

    /* align：按段内偏移对齐，默认填充 0x00 */
    {
        const unsigned char w[] = {1, 0, 0, 0};
        asm_ok("db 1\nalign 4\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {1, 0x90, 0x90, 0x90};
        asm_ok("db 1\nalign 4, 0x90\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {1, 0, 0, 0, 0, 0, 0, 0};
        asm_ok("dd 1\nalign 8\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {5};
        asm_ok("align 1\ndb 5\n", w, sizeof w);
    }
    /* 已对齐时不产生填充 */
    asm_ok("align 8\n", NULL, 0);
    {
        const unsigned char w[] = {0x90, 0, 0, 0};
        asm_ok("nop\nalign 4\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {1, 0x41, 0x41, 0x41};
        asm_ok("db 1\nalign 4, 'A'\n", w, sizeof w);
    }
    asm_fail("align\n");
    asm_fail("align 0\n");
    asm_fail("align 3\n");
    asm_fail("align -4\n");
    asm_fail("align x\n");
    asm_fail("align $\n");
    asm_fail("align 4, 256\n");
    asm_fail("align 4, 1, 2\n");

    /* NASM 方言标准宏（ADR-0080 D6/D7），逐字节判据同 nasm 3.02 */
    {
        LangAsmOptions aopt;
        memset(&aopt, 0, sizeof aopt);
        aopt.nasm = 1;
        const unsigned char w[] = {0xd8, 0xff, 0xff, 0xff, 0xd8, 0xff,
                                   0xff, 0xff, 0x04, 0x00, 0x00, 0x00};
        asm_ok_opt("bits 16\nstruc pt, -40\n .x resd 1\nendstruc\n"
                   "dd pt, pt.x, pt_size\n",
                   &aopt, w, sizeof w);
        asm_fail_msg_opt("bits 16\nstruc pt -40\n", &aopt, "optional ', <base>'");
        const unsigned char ab[] = {1, 0, 0, 0, 2};
        asm_ok_opt("bits 16\ndb 1\nalignb 4\ndb 2\n", &aopt, ab, sizeof ab);
        const unsigned char sa[] = {1};
        asm_ok_opt("bits 16\nsectalign 16\ndb 1\n", &aopt, sa, sizeof sa);
        asm_ok_opt("bits 16\nsectalign on\nsectalign off\ndb 1\n", &aopt, sa, sizeof sa);
        asm_fail_msg_opt("bits 16\nsectalign 3\n", &aopt, "not power of two");
    }

    /* NASM bin 多节按节对齐拼接（ADR-0082 / TC-118）。 */
    {
        LangAsmOptions aopt;
        memset(&aopt, 0, sizeof aopt);
        aopt.nasm = 1;
        const unsigned char base[] = {0x11, 0, 0, 0, 0xAA};
        asm_ok_opt("bits 32\nsection .text\ndb 0x11\n"
                   "section .data\ndb 0xAA\n",
                   &aopt, base, sizeof base);
        const unsigned char align16[] = {0x11, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xAA};
        asm_ok_opt("bits 32\nsection .text\ndb 0x11\n"
                   "section .data align=16\ndb 0xAA\n",
                   &aopt, align16, sizeof align16);
        asm_ok_opt("bits 32\nsection .data\ndb 0xAA\n"
                   "section .text\ndb 0x11\n",
                   &aopt, base, sizeof base);
        asm_ok_opt("bits 32\nsection .text\ndb 0x11\n"
                   "section .empty\nsection .data\ndb 0xAA\n",
                   &aopt, base, sizeof base);
        asm_ok_opt("bits 32\nsection .text\ndb 0x11\n"
                   "section .bss\nresb 3\n"
                   "section .data\ndb 0xAA\n",
                   &aopt, base, sizeof base);
        const unsigned char org3[] = {0x11, 0xAA};
        asm_ok_opt("bits 32\norg 3\nsection .text\ndb 0x11\n"
                   "section .data\ndb 0xAA\n",
                   &aopt, org3, sizeof org3);
        /* tatum 方言仍紧排，不受 NASM 节对齐影响。 */
        const unsigned char tight[] = {0x11, 0xAA};
        asm_ok("bits 32\nsection .text\ndb 0x11\n"
               "section .data\ndb 0xAA\n",
               tight, sizeof tight);
    }

    /* NASM `default rel|abs`（ADR-0083 / TC-119），逐字节判据同 nasm 3.02。 */
    {
        LangAsmOptions aopt;
        memset(&aopt, 0, sizeof aopt);
        aopt.nasm = 1;
        const unsigned char dr[] = {0x48, 0x8B, 0x05, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        asm_ok_opt("bits 64\ndefault rel\nmov rax, [x]\nx: dq 0\n", &aopt, dr, sizeof dr);
        const unsigned char da[] = {0x48, 0x8B, 0x04, 0x25, 0x08, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        asm_ok_opt("bits 64\ndefault rel\ndefault abs\nmov rax, [x]\nx: dq 0\n", &aopt, da,
                   sizeof da);
        asm_ok_opt("bits 64\ndefault rel\nmov rax, [abs x]\nx: dq 0\n", &aopt, da, sizeof da);
        asm_ok_opt("bits 64\ndefault abs\nmov rax, [rel x]\nx: dq 0\n", &aopt, dr, sizeof dr);
        const unsigned char d32[] = {0xA1, 0x05, 0, 0, 0, 0, 0, 0, 0};
        asm_ok_opt("bits 32\ndefault rel\nmov eax, [x]\nx: dd 0\n", &aopt, d32, sizeof d32);
        asm_fail_msg_opt("bits 64\ndefault weird\nmov rax, [x]\nx: dq 0\n", &aopt,
                         "invalid parameter");
        asm_fail_msg("default rel\n", "unsupported instruction 'default'");
    }

    /* NASM 方括号伪指令（ADR-0208 / TC-294），逐字节判据同 NASM 3.02。 */
    {
        LangAsmOptions aopt;
        memset(&aopt, 0, sizeof aopt);
        aopt.nasm = 1;
        asm_ok_opt("[bits 64]\nmov rax, rbx\n", &aopt, (const unsigned char *)"\x48\x89\xD8", 3);
        asm_ok_opt("[org 0x100]\ndb 1\n", &aopt, (const unsigned char *)"\x01", 1);
        asm_ok_opt("[section .text]\ndb 1\n", &aopt, (const unsigned char *)"\x01", 1);
        asm_ok_opt("[global f]\nf:\nret\n", &aopt, (const unsigned char *)"\xC3", 1);
        asm_ok_opt("[extern puts]\n", &aopt, NULL, 0);
        asm_ok_opt("[bits 16]\n[cpu 8086]\nmov ax, bx\n", &aopt, (const unsigned char *)"\x89\xD8",
                   2);
        const unsigned char bdr[] = {0x48, 0x8B, 0x05, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        asm_ok_opt("[default rel]\nbits 64\nmov rax, [x]\nx: dq 0\n", &aopt, bdr, sizeof bdr);
        /* 非法写法与 NASM 同判：缺失 ']' 由语句分组层报 PA011；
         * ']' 后残留与未识别名字由本层报 AS277。 */
        asm_fail_msg_opt("[bits 64\n", &aopt, "unterminated");
        asm_fail_msg_opt("[bits 64] db 1\n", &aopt, "garbage found after bracket directive");
        asm_fail_msg_opt("[db 1]\n", &aopt, "unrecognized bracket directive 'db'");
        /* 默认方言不认方括号伪指令，仍走 AS165。 */
        asm_fail_msg("[bits 64]\n", "expected label, directive or instruction");
    }

    /* NASM 的 [absolute] 绝对空间（ADR-0209 / TC-297），判据同 NASM 3.02：
     * 标签是绝对常量、res* / alignb 只推进偏移、进入具名节后恢复发字节。 */
    {
        LangAsmOptions aopt;
        memset(&aopt, 0, sizeof aopt);
        aopt.nasm = 1;
        const unsigned char lab[] = {0x00, 0x01, 0x00, 0x00, 0x04, 0x01, 0x00, 0x00};
        asm_ok_opt("[absolute 0x100]\nfoo: resb 4\nbar: resw 2\n"
                   "[section .text]\ndd foo, bar\n",
                   &aopt, lab, sizeof lab);
        asm_ok_opt("[absolute 0]\nresb 1\n", &aopt, NULL, 0);
        asm_ok_opt("[absolute 0x100]\nx: resb 4\ny equ $\n"
                   "[section .text]\ndd y\n",
                   &aopt, (const unsigned char *)"\x04\x01\x00\x00", 4);
        const unsigned char alb[] = {0x00, 0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00};
        asm_ok_opt("[absolute 0]\nx: resb 1\nalignb 8\ny: resb 1\n"
                   "[section .text]\ndd x, y\n",
                   &aopt, alb, sizeof alb);
        asm_ok_opt("[absolute 0]\n[absolute 4]\nx: resb 1\n"
                   "[section .text]\ndd x\n",
                   &aopt, (const unsigned char *)"\x04\x00\x00\x00", 4);
        asm_ok_opt("[absolute 0]\nalign 8\n", &aopt, NULL, 0);
        asm_ok_opt("absolute 0x100\nx: resb 4\n[section .text]\ndd x\n", &aopt,
                   (const unsigned char *)"\x00\x01\x00\x00", 4);
        /* 绝对空间状态不能泄漏到整趟之后的分支松弛：`jmp $` 在进入
         * 绝对空间之前，目标仍按节内位置求值（NASM 字节 EB FE）。 */
        asm_ok_opt("bits 64\njmp $\n[absolute 0x100]\n", &aopt, (const unsigned char *)"\xEB\xFE",
                   2);
        /* 绝对空间内不发射字节：数据/指令/需要填充的 align 都报 AS279。 */
        asm_fail_msg_opt("[absolute 0]\ndd 1\n", &aopt, "cannot emit bytes in absolute space");
        asm_fail_msg_opt("[absolute 0]\nnop\n", &aopt, "cannot emit bytes in absolute space");
        asm_fail_msg_opt("[absolute 0]\nx: resb 1\nalign 8\n", &aopt,
                         "cannot emit bytes in absolute space");
        /* 基址必须是布局期常量；struc 是另一套绝对偏移上下文，不能嵌套。 */
        asm_fail_msg_opt("[absolute]\n", &aopt, "requires a base expression");
        asm_fail_msg_opt("[absolute NOPE]\nx: resb 1\n", &aopt, "not defined yet");
        asm_fail_msg_opt("struc s\n[absolute 0]\nendstruc\n", &aopt, "inside a struc definition");
        /* 默认方言仍把语句首的 '[' 当非法语句。 */
        asm_fail_msg("[absolute 0]\n", "expected label, directive or instruction");
    }

    /* NASM 方括号内段超越（ADR-0084 / TC-120），逐字节判据同 nasm 3.02。 */
    {
        LangAsmOptions aopt;
        memset(&aopt, 0, sizeof aopt);
        aopt.nasm = 1;
        asm_ok_opt("bits 16\nmov ax, [es:di]\n", &aopt, (const unsigned char *)"\x26\x8B\x05", 3);
        asm_ok_opt("bits 16\nmov ax, [es:di+4]\n", &aopt, (const unsigned char *)"\x26\x8B\x45\x04",
                   4);
        asm_ok_opt("bits 16\nmov ax, [cs:bx]\n", &aopt, (const unsigned char *)"\x2E\x8B\x07", 3);
        asm_ok_opt("bits 32\nmov eax, [fs:eax]\n", &aopt, (const unsigned char *)"\x64\x8B\x00", 3);
        asm_ok_opt("bits 16\njmp far [es:bx+si+8]\n", &aopt,
                   (const unsigned char *)"\x26\xFF\x68\x08", 4);
        asm_ok_opt("bits 16\nles dx, [es:di+0x10]\n", &aopt,
                   (const unsigned char *)"\x26\xC4\x55\x10", 4);
        /* 长模式仍只认 fs/gs（ADR-0031 D5），不跟随 NASM 照发无效前缀。 */
        asm_ok_opt("bits 64\nmov rax, [fs:rbx]\n", &aopt, (const unsigned char *)"\x64\x48\x8B\x03",
                   4);
        /* 段寄存器必须写在方括号内首位：错位与冲突都拒收。 */
        asm_fail_msg_opt("bits 16\nmov ax, [bx+es:di]\n", &aopt,
                         "segment override must be written outside the brackets");
        asm_fail_msg_opt("bits 16\nmov ax, [es:ds:di]\n", &aopt,
                         "at most one segment override is allowed per instruction");
        asm_fail_msg_opt("bits 16\nmov ax, ds:[es:bx]\n", &aopt,
                         "at most one segment override is allowed per instruction");
        asm_fail_msg_opt("bits 64\nmov rax, [es:rbx]\n", &aopt, "has no effect in 64-bit mode");
        /* 默认方言不变：`[es:bx]` 仍报 AS029（见 16 位段超越用例）。 */
    }

    /* resb/resw/resd/resq：预留零字节，数量必须第一趟可确定 */
    {
        const unsigned char w[] = {0, 0, 0};
        asm_ok("resb 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {1, 0, 0, 0, 0};
        asm_ok("db 1\nresw 2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        asm_ok("resd 1\nresq 1\n", w, sizeof w);
    }
    asm_ok("resb 0\n", NULL, 0);
    {
        const unsigned char w[] = {0, 0};
        asm_ok("resb 1 + 1\n", w, sizeof w);
    }
    asm_fail("resb\n");
    asm_fail("resb -1\n");
    asm_fail("resb x\n");
    asm_fail("resb $\n");
    asm_fail("resb 1, 2\n");
    asm_fail("resq 0x2000000000000000\n");

    /* rest/reso/resy/resz（ADR-0198 D1）：10/16/32/64 字节元素。 */
    {
        unsigned char w[30] = {0};
        asm_ok("rest 3\n", w, sizeof w);
    }
    {
        unsigned char w[32] = {0};
        asm_ok("reso 2\n", w, sizeof w);
        asm_ok("resy 1\n", w, sizeof w);
    }
    {
        unsigned char w[64] = {0};
        asm_ok("resz 1\n", w, sizeof w);
    }
    {
        unsigned char w[30] = {0};
        asm_ok("rest 2 + 1\n", w, sizeof w);
    }
    asm_fail_msg("rest\n", "requires a count");

    /* dt/do/dy/dz（ADR-0198 D3/D4、ADR-0199）：字符串补零；整数拒绝；
     * dt/do 的 80/128 位浮点初值逐字节对齐 NASM 3.02；dy/dz 无浮点格式。 */
    {
        unsigned char w[10] = {0x61, 0x62, 0x63};
        asm_ok("dt 'abc'\n", w, sizeof w);
    }
    {
        unsigned char w[20] = {0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68,
                               0x69, 0x6A, 0x6B, 0x6C, 0x6D, 0x6E, 0x6F, 0x70};
        asm_ok("dt 'abcdefghijklmnop'\n", w, sizeof w);
    }
    {
        unsigned char w[16] = {0x61, 0x62, 0x63};
        asm_ok("do 'abc'\n", w, sizeof w);
    }
    {
        unsigned char w[32] = {0x61, 0x62, 0x63};
        asm_ok("dy 'abc'\n", w, sizeof w);
    }
    {
        unsigned char w[64] = {0x61, 0x62, 0x63};
        asm_ok("dz 'abc'\n", w, sizeof w);
    }
    asm_ok("dt\n", NULL, 0);
    asm_ok("do\n", NULL, 0);
    asm_ok("dy\n", NULL, 0);
    asm_ok("dz\n", NULL, 0);
    asm_fail_msg("dt 1\n", "integer supplied as 80-bit data");
    asm_fail_msg("do 1\n", "integer supplied as 128-bit data");
    asm_fail_msg("dy 1\n", "integer supplied as 256-bit data");
    asm_fail_msg("dz 1\n", "integer supplied as 512-bit data");

    /* 期望值来源：NASM 3.02（`nasm -f bin`，`bits 64`）逐字节对拍。 */
    {
        const unsigned char w[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
        asm_ok("dt 0.0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80};
        asm_ok("dt -0.0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0xff, 0x3f};
        asm_ok("dt 1.0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xcd, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xfb, 0x3f};
        asm_ok("dt 0.1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x3b, 0xdf, 0x4f, 0x8d, 0x97, 0x6e, 0x12, 0x83, 0xf5, 0x3f};
        asm_ok("dt 1.0e-3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xcd, 0xf6, 0x7e, 0x5c, 0xa9, 0xb2, 0x2c, 0xd7, 0xfe, 0x7f};
        asm_ok("dt 1e4932\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0xff, 0x7f};
        asm_ok("dt 1e4933\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xf0, 0x57, 0x93, 0xf2, 0xc8, 0x47, 0x12, 0x26, 0x00, 0x00};
        asm_ok("dt 1e-4932\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
        asm_ok("dt 1e-4950\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
        asm_ok("dt 1e-4951\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x9a, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99,
                                   0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0xfb, 0x3f};
        asm_ok("do 0.1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0x10, 0x58, 0x39, 0xb4, 0xc8, 0x76, 0xbe,
                                   0x9f, 0x1a, 0x2f, 0xdd, 0x24, 0x06, 0xf5, 0x3f};
        asm_ok("do 1.0e-3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xff, 0x7f};
        asm_ok("do 1e4933\n", w, sizeof w);
    }
    /* 十六进制浮点与下划线只在 NASM 词法下是浮点记号。 */
    {
        LangAsmOptions nopt;
        memset(&nopt, 0, sizeof nopt);
        nopt.nasm = 1;
        const unsigned char w[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xc0, 0x00, 0x40};
        asm_ok_opt("dt 0x1.8p+1\n", &nopt, w, sizeof w);
    }
    {
        LangAsmOptions nopt;
        memset(&nopt, 0, sizeof nopt);
        nopt.nasm = 1;
        const unsigned char w[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                   0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x00, 0x40};
        asm_ok_opt("do 0x1.8p+1\n", &nopt, w, sizeof w);
    }
    asm_fail_msg("dy 1.0\n", "no 256-bit floating-point format");
    asm_fail_msg("dz 1.0\n", "no 512-bit floating-point format");

    /* ---------------- ADR-0278 D1：tatum 浮点常量表达式 ---------------- */
    /* 期望值来源：IEEE-754 编码手工推导（1.5f=0x3FC00000、4.0f=0x40800000、
     * 4.0=0x4010000000000000、1/3 就近舍入 0x3EAAAAAB / 0x3FD5555555555555）。 */
    {
        const unsigned char w[] = {0x00, 0x00, 0xC0, 0x3F};
        asm_ok("dd 1.5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x00, 0x00, 0xC0, 0xBF};
        asm_ok("dd -1.5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xF8, 0x3F};
        asm_ok("dq 1.5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x00, 0x00, 0x80, 0x40};
        asm_ok("dd 1.5 + 2.5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x40};
        asm_ok("dq 1.5 + 2.5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xAB, 0xAA, 0xAA, 0x3E};
        asm_ok("dd 1.0 / 3.0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0xD5, 0x3F};
        asm_ok("dq 1.0 / 3.0\n", w, sizeof w);
    }
    /* 优先级、括号与整数提升：1 + 2 * 3.5 = 8.0，(1.5 + 0.5) / 2 = 1.0。 */
    {
        const unsigned char w[] = {0x00, 0x00, 0x00, 0x41};
        asm_ok("dd 1 + 2 * 3.5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x00, 0x00, 0x80, 0x3F};
        asm_ok("dd (1.5 + 0.5) / 2\n", w, sizeof w);
    }
    /* dt/do：binary64 精确加宽（3.0 = 0x4000:C000…、binary128 同理）。 */
    {
        const unsigned char w[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xC0, 0x00, 0x40};
        asm_ok("dt 1.5 * 2.0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                   0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x00, 0x40};
        asm_ok("do 1.5 * 2.0\n", w, sizeof w);
    }
    /* times 对同一表达式重复发射；#const 替换后按普通字面量走。 */
    {
        const unsigned char w[] = {0x00, 0x00, 0x00, 0x40, 0x00, 0x00, 0x00, 0x40};
        asm_ok("times 2 dd 1.0 + 1.0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x00, 0x00, 0xC0, 0x3F, 0x00, 0x00, 0x80, 0x3F};
        asm_ok("#const HALF = 0.75\ndd 2 * HALF\ndd HALF + 0.25\n", w, sizeof w);
    }
    /* 裸 dt/do 字面量仍走 ADR-0199 的精确十进制转换（不经 binary64）。 */
    {
        const unsigned char w[] = {0xCD, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xFB, 0x3F};
        asm_ok("dt 0.1\n", w, sizeof w);
    }
    /* ---- 失败路径 ---- */
    asm_fail_code_pos("dd 1.0 / 0.0\n", "AS296", 1, 8, "divides by zero");
    asm_fail_code_pos("dd 1.5 % 2\n", "AS297", 1, 8, "unsupported operator");
    asm_fail_code_pos("dd 1e308 * 2.0\n", "AS298", 1, 10, "not finite");
    /* binary64 装不下目标格式：1e39 在 binary32 里溢出。 */
    asm_fail_code_pos("dd 1e39 * 1.0\n", "AS298", 1, 9, "not representable");
    /* 浮点初值里的符号引用沿用 AS137。 */
    asm_fail_code_pos("dd 1.5 + sym\n", "AS137", 1, 8, "symbol reference");
    /* db/dw 仍不接受浮点（tatum 与 NASM 同口径）。 */
    asm_fail_msg("db 1.5\n", "floating-point literal");
    asm_fail_msg("dw 1.5\n", "floating-point literal");
    /* NASM/MASM 方言不获得浮点表达式支持。 */
    {
        LangAsmOptions nopt;
        memset(&nopt, 0, sizeof nopt);
        nopt.nasm = 1;
        asm_fail_msg_opt("dd 1.5 + 2.5\n", &nopt, "floating-point literal");
    }
    {
        LangAsmOptions mopt;
        memset(&mopt, 0, sizeof mopt);
        mopt.masm = 1;
        mopt.asm86 = 1;
        asm_fail_msg_opt("dd 1.5 + 2.5\n", &mopt, "floating-point");
    }

    /* 字符串与字符常量 */
    {
        const unsigned char w[] = {0x61, 0x62, 0x63};
        asm_ok("db \"abc\"\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x61, 0};
        asm_ok("db \"a\", 0\n", w, sizeof w);
    }
    asm_ok("db \"\"\n", NULL, 0);
    {
        const unsigned char w[] = {0x61, 0x5C, 0x6E, 0x62};
        asm_ok("db \"a\\nb\"\n", w, sizeof w);
    }
    {
        /* 反引号才处理转义（ADR-0069 D1）。 */
        const unsigned char w[] = {0x61, 0x0A, 0x62};
        asm_ok("db `a\\nb`\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x61, 0x5C, 0x74, 0x62};
        asm_ok("db \"a\\tb\"\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x61, 0x09, 0x62};
        asm_ok("db `a\\tb`\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x5C, 0x78, 0x34, 0x31, 0x5C, 0x78, 0x34, 0x32};
        asm_ok("db \"\\x41\\x42\"\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x41, 0x42};
        asm_ok("db `\\x41\\x42`\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x5C, 0x5C};
        asm_ok("db \"\\\\\"\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x5C};
        asm_ok("db `\\\\`\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x41};
        asm_ok("db 'A'\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x42};
        asm_ok("db 'A' + 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x41, 0x00};
        asm_ok("dw 'A'\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0A, 0, 0, 0, 0, 0, 0, 0};
        asm_ok("dq `\\n`\n", w, sizeof w);
    }
    {
        /* 单引号的 '\n' 是两个字节 5C 6E，按小端打包进 dq。 */
        const unsigned char w[] = {0x5C, 0x6E, 0, 0, 0, 0, 0, 0};
        asm_ok("dq '\\n'\n", w, sizeof w);
    }
    asm_fail("db `\\q`\n");
    asm_fail("db `\\x`\n");
    asm_fail("db \"abc\n");

    /* ---------------- TC-121 / ADR-0085：NASM incbin ----------------
     * 判据是与 NASM 3.02 逐字节相同；这里另外钉住方言隔离、-I 搜索与
     * 语法/文件负例。伴生文件写在 CWD（ctest 的工作目录可写），退出前删。 */
    {
        const char *payload = "tatum_incbin_payload.bin";
        FILE *f = fopen(payload, "wb");
        CHECK(f != NULL);
        if (f) {
            unsigned char bytes[16];
            for (int i = 0; i < 16; i++) {
                bytes[i] = (unsigned char)i;
            }
            CHECK(fwrite(bytes, 1, sizeof bytes, f) == sizeof bytes);
            fclose(f);

            LangAsmOptions nopt;
            SBuf bin;
            memset(&nopt, 0, sizeof nopt);
            nopt.nasm = 1;

            CHECK(asm_src_opt("bits 16\nincbin \"tatum_incbin_payload.bin\"\n", &nopt, &bin));
            CHECK(bin.len == 16);
            CHECK(memcmp(bin.data, bytes, 16) == 0);
            sbuf_free(&bin);

            CHECK(asm_src_opt("bits 16\nincbin \"tatum_incbin_payload.bin\", 1, 2\n", &nopt, &bin));
            CHECK(bin.len == 2);
            CHECK(bin.data[0] == 1 && bin.data[1] == 2);
            sbuf_free(&bin);

            CHECK(
                asm_src_opt("bits 16\nincbin \"tatum_incbin_payload.bin\", 15, 99\n", &nopt, &bin));
            CHECK(bin.len == 1 && bin.data[0] == 15);
            sbuf_free(&bin);

            CHECK(asm_src_opt("bits 16\nX equ 2\n"
                              "incbin \"tatum_incbin_payload.bin\", X, X+1\n",
                              &nopt, &bin));
            CHECK(bin.len == 3);
            CHECK(bin.data[0] == 2 && bin.data[1] == 3 && bin.data[2] == 4);
            sbuf_free(&bin);

            CHECK(asm_src_opt("bits 16\ntimes 2 incbin "
                              "\"tatum_incbin_payload.bin\", 1, 3\n",
                              &nopt, &bin));
            CHECK(bin.len == 6);
            CHECK(memcmp(bin.data, bytes + 1, 3) == 0);
            CHECK(memcmp(bin.data + 3, bytes + 1, 3) == 0);
            sbuf_free(&bin);

            /* -I 搜索：字面路径不存在时回退到 include 目录。 */
            const char *sub = "tatum_incbin_dir";
            const char *alt = "tatum_incbin_dir/alt.bin";
            {
                FILE *probe = fopen(alt, "rb");
                if (probe) {
                    fclose(probe);
                } else {
                    (void)TATUM_TEST_MKDIR(sub);
                }
            }
            FILE *g = fopen(alt, "wb");
            CHECK(g != NULL);
            if (g) {
                fputc(0xAA, g);
                fputc(0xBB, g);
                fclose(g);
                const char *dirs[1] = {sub};
                nopt.include_dirs = dirs;
                nopt.n_include_dirs = 1;
                CHECK(asm_src_opt("bits 16\nincbin \"alt.bin\"\n", &nopt, &bin));
                CHECK(bin.len == 2);
                CHECK((unsigned char)bin.data[0] == 0xAA && (unsigned char)bin.data[1] == 0xBB);
                sbuf_free(&bin);
                nopt.include_dirs = NULL;
                nopt.n_include_dirs = 0;
                remove(alt);
                (void)TATUM_TEST_RMDIR(sub);
            }

            /* ADR-0266: native tatum dialect supports incbin identically to NASM;
             * asm86/masm still reject it, and syntax/file negatives still fail. */
            LangAsmOptions topt;
            memset(&topt, 0, sizeof topt);
            CHECK(asm_src_opt("bits 16\nincbin \"tatum_incbin_payload.bin\", 1, 2\n", &topt, &bin));
            CHECK(bin.len == 2);
            if (bin.len == 2) {
                CHECK(bin.data[0] == 1 && bin.data[1] == 2);
            }
            sbuf_free(&bin);
            LangAsmOptions mopt;
            memset(&mopt, 0, sizeof mopt);
            mopt.masm = 1;
            mopt.asm86 = 1;
            CHECK(!asm_src_opt("bits 16\nincbin \"tatum_incbin_payload.bin\"\n", &mopt, &bin));
            sbuf_free(&bin);
            CHECK(!asm_src_opt("bits 16\nincbin\n", &nopt, &bin));
            sbuf_free(&bin);
            CHECK(!asm_src_opt("bits 16\nincbin 123\n", &nopt, &bin));
            sbuf_free(&bin);
            CHECK(!asm_src_opt("bits 16\nincbin \"tatum_incbin_payload.bin\", 1, 2, 3\n", &nopt,
                               &bin));
            sbuf_free(&bin);
            CHECK(!asm_src_opt("bits 16\nincbin \"tatum_missing.bin\"\n", &nopt, &bin));
            sbuf_free(&bin);
            CHECK(!asm_src_opt("bits 16\nincbin \"tatum_incbin_payload.bin\", -1\n", &nopt, &bin));
            sbuf_free(&bin);
            remove(payload);
        }
    }

    /* ---------------- TC-123 / ADR-0087：db/dw 的 8/16 位浮点 ------------ */
    {
        LangAsmOptions nopt;
        SBuf bin;
        memset(&nopt, 0, sizeof nopt);
        nopt.nasm = 1;

        CHECK(asm_src_opt("bits 16\ndb 1.5, -1.5, 0.5, 1.0, 2.0, 0.1\n", &nopt, &bin));
        CHECK(bin.len == 6);
        CHECK((unsigned char)bin.data[0] == 0x3c);
        CHECK((unsigned char)bin.data[1] == 0xbc);
        CHECK((unsigned char)bin.data[2] == 0x30);
        CHECK((unsigned char)bin.data[3] == 0x38);
        CHECK((unsigned char)bin.data[4] == 0x40);
        CHECK((unsigned char)bin.data[5] == 0x1d);
        sbuf_free(&bin);

        CHECK(asm_src_opt("bits 16\ndb 480.0, 1e38, -1e38\n", &nopt, &bin));
        CHECK(bin.len == 3);
        CHECK((unsigned char)bin.data[0] == 0x7f);
        CHECK((unsigned char)bin.data[1] == 0x78);
        CHECK((unsigned char)bin.data[2] == 0xf8);
        sbuf_free(&bin);

        CHECK(asm_src_opt("bits 16\ndb 0.001, 1e-4, 1e-8\n", &nopt, &bin));
        CHECK(bin.len == 3);
        CHECK((unsigned char)bin.data[0] == 0x01);
        CHECK((unsigned char)bin.data[1] == 0x00);
        CHECK((unsigned char)bin.data[2] == 0x00);
        sbuf_free(&bin);

        CHECK(asm_src_opt("bits 16\ndw 1.5, -1.5, 0.1, 3.140625\n", &nopt, &bin));
        CHECK(bin.len == 8);
        CHECK((unsigned char)bin.data[0] == 0x00 && (unsigned char)bin.data[1] == 0x3e);
        CHECK((unsigned char)bin.data[2] == 0x00 && (unsigned char)bin.data[3] == 0xbe);
        CHECK((unsigned char)bin.data[4] == 0x66 && (unsigned char)bin.data[5] == 0x2e);
        CHECK((unsigned char)bin.data[6] == 0x48 && (unsigned char)bin.data[7] == 0x42);
        sbuf_free(&bin);

        CHECK(asm_src_opt("bits 16\ndw 65504.0, 65520.0, 65521.0, 65536.0\n", &nopt, &bin));
        CHECK(bin.len == 8);
        CHECK((unsigned char)bin.data[0] == 0xff && (unsigned char)bin.data[1] == 0x7b);
        CHECK((unsigned char)bin.data[2] == 0xff && (unsigned char)bin.data[3] == 0x7b);
        CHECK((unsigned char)bin.data[4] == 0x00 && (unsigned char)bin.data[5] == 0x7c);
        CHECK((unsigned char)bin.data[6] == 0x00 && (unsigned char)bin.data[7] == 0x7c);
        sbuf_free(&bin);

        /* TC-124 / ADR-0088：round-half-even——两个中点值进位到偶数尾数，
         * 与 NASM 逐字节相同（旧 ties-down 为 0x3c03 / 0x3801）。 */
        CHECK(asm_src_opt("bits 16\ndw 1.00341796875, 0.500732421875\n", &nopt, &bin));
        CHECK(bin.len == 4);
        CHECK((unsigned char)bin.data[0] == 0x04 && (unsigned char)bin.data[1] == 0x3c);
        CHECK((unsigned char)bin.data[2] == 0x02 && (unsigned char)bin.data[3] == 0x38);
        sbuf_free(&bin);

        /* 上界 clamp：65519.5/65520.0 保 maxfinite，65520.5 才写 Inf。 */
        CHECK(asm_src_opt("bits 16\ndw 65519.5, 65520.0, 65520.5\n", &nopt, &bin));
        CHECK(bin.len == 6);
        CHECK((unsigned char)bin.data[0] == 0xff && (unsigned char)bin.data[1] == 0x7b);
        CHECK((unsigned char)bin.data[2] == 0xff && (unsigned char)bin.data[3] == 0x7b);
        CHECK((unsigned char)bin.data[4] == 0x00 && (unsigned char)bin.data[5] == 0x7c);
        sbuf_free(&bin);

        /* 默认方言的 AS011 口径不变。 */
        LangAsmOptions topt;
        memset(&topt, 0, sizeof topt);
        CHECK(!asm_src_opt("bits 16\ndb 1.5\n", &topt, &bin));
        sbuf_free(&bin);
        CHECK(!asm_src_opt("bits 16\ndw 1.5\n", &topt, &bin));
        sbuf_free(&bin);
    }

    lang_pool_free(g_pool);
    g_pool = NULL;
}

TEST_MAIN()
