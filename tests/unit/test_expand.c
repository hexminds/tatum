/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "test.h"

#include "preproc.h"

/* 通过指令行定义宏（等价于源文件中的 %define 行） */
static void def(PP *pp, const char *line) {
    TokVec tv;
    CHECK(lex_line("<test>", 1, line, '%', ';', &tv));
    CHECK(pp_directive(pp, "<test>", &tv));
    tv_free(&tv);
}

/* 展开一行并渲染，与期望比较 */
static void expand_to(PP *pp, const char *src, const char *want) {
    TokVec tv;
    CHECK(lex_line("<test>", 1, src, '%', ';', &tv));
    CHECK(pp_expand(pp, "<test>", &tv, 0));
    SBuf b;
    sbuf_init(&b);
    pp_render(&tv, '%', &b);
    CHECK_STR(b.data ? b.data : "", want);
    sbuf_free(&b);
    tv_free(&tv);
}

/* 原地替换模式：保留记号间原始空白 */
static void expand_to_preserve(PP *pp, const char *src, const char *want) {
    TokVec tv;
    CHECK(lex_line("<test>", 1, src, '%', ';', &tv));
    CHECK(pp_expand(pp, "<test>", &tv, 0));
    SBuf b;
    sbuf_init(&b);
    pp_render_preserve(&tv, '%', &b);
    CHECK_STR(b.data ? b.data : "", want);
    sbuf_free(&b);
    tv_free(&tv);
}

static void run_tests(void) {
    PP pp;
    pp_init(&pp, stdout);

    /* 无参宏：裸标识符调用形态 */
    def(&pp, "%define WIDTH 32");
    expand_to(&pp, "db WIDTH", "db 32");
    expand_to(&pp, "db width", "db width"); /* 大小写敏感 */

    /* 有参宏：%N 代入、紧邻括号要求 */
    def(&pp, "%define AREA(w,h) (%1) * (%2)");
    expand_to(&pp, "db AREA(2, 3)", "db (2) * (3)");
    expand_to(&pp, "db AREA (2, 3)", "db AREA (2, 3)"); /* 空格非调用 */

    /* %0 = 实参计数 */
    def(&pp, "%define count(a,b,c) %0");
    expand_to(&pp, "db count(x, y, z)", "db 3");

    /* 形参名引用：裸标识符按参数代入，仍可与 %N 混用 */
    def(&pp, "%define add(a,b) a + b");
    expand_to(&pp, "db add(1, 2)", "db 1 + 2");
    def(&pp, "%define mixed(p,q) p + q + %1");
    expand_to(&pp, "db mixed(3, 4)", "db 3 + 4 + 3");

    /* 形参名大小写敏感 */
    def(&pp, "%define casesens(P) P");
    expand_to(&pp, "db casesens(9)", "db 9");
    expand_to(&pp, "db casesens(p)", "db p");

    /* 字符串字面量内的形参名不替换 */
    def(&pp, "%define strpar(x) `x`");
    expand_to(&pp, "db strpar(v)", "db `x`");

    /* 参数为复杂表达式、花括号分组 */
    def(&pp, "%define twice(x) (%1) + (%1)");
    expand_to(&pp, "db twice(1 + 2)", "db (1 + 2) + (1 + 2)");
    expand_to(&pp, "db twice({1, 2})", "db (1, 2) + (1, 2)");

    /* m4 式实参预展开：实参中的宏先展开 */
    def(&pp, "%define V 9");
    expand_to(&pp, "db twice(V)", "db (9) + (9)");

    /* xdefine：定义时展开，之后与定义点状态无关 */
    def(&pp, "%define a 1");
    def(&pp, "%define lazy a + 1");
    def(&pp, "%xdefine eager a + 1");
    def(&pp, "%define a 2");
    expand_to(&pp, "db lazy", "db 2 + 1");
    expand_to(&pp, "db eager", "db 1 + 1");

    /* assign：定义时求值存数值 */
    def(&pp, "%assign TOTAL 1 + 2 * 3");
    expand_to(&pp, "db TOTAL", "db 7");

    /* i 变体：大小写不敏感 */
    def(&pp, "%idefine lower 5");
    expand_to(&pp, "db LOWER Lower lower", "db 5 5 5");
    def(&pp, "%iassign NUM 6 * 7");
    expand_to(&pp, "db num", "db 42");

    /* undef 后透传 */
    def(&pp, "%undef WIDTH");
    expand_to(&pp, "db WIDTH", "db WIDTH");

    /* %+ 拼接 */
    def(&pp, "%define cat(a,b) %1 %+ %2");
    expand_to(&pp, "db cat(12, 34)", "db 1234");
    def(&pp, "%define pre 0x");
    expand_to(&pp, "db pre %+ ff", "db 0xff"); /* 合并后重词法为数字 */

    /* 行内未知 %foo 透传（GAS 场景） */
    expand_to(&pp, "mov eax, %ebx", "mov eax, %ebx");

    /* %% 转义渲染为单个 % */
    expand_to(&pp, "mov eax, 100 %% eax", "mov eax, 100 % eax");

    /* 自递归保护：展开为自身时保持字面量并终止 */
    def(&pp, "%define selfref selfref");
    expand_to(&pp, "db selfref", "db selfref");

    /* 别名尾调用：f 别名为有参宏 g，f(1) 应展开为 g(1) 的结果 */
    def(&pp, "%define f g");
    def(&pp, "%define g(x) %1 + %1");
    expand_to(&pp, "db f(1)", "db 1 + 1");

    /* 无参宏空体 */
    def(&pp, "%define nothing");
    expand_to(&pp, "db nothing 1", "db 1");

    /* preserve：空宏删除后其前导空白并入下一个记号 */
    def(&pp, "%define EMPTYP");
    expand_to_preserve(&pp, "db EMPTYP 7", "db  7");
    expand_to_preserve(&pp, "    db EMPTYP 7", "    db  7");
    def(&pp, "%define WIDTHP 32");
    expand_to_preserve(&pp, "db WIDTHP", "db 32");
    expand_to_preserve(&pp, "db WIDTHP + 1", "db 32 + 1");
    /* 未展开修改的记号仍按原始空白数量输出 */
    expand_to_preserve(&pp, "db   1", "db   1");
    expand_to_preserve(&pp, "    db 1", "    db 1");
    /* preserve：制表符按原字节保留，不替换为空格 */
    expand_to_preserve(&pp, "\tdb\tWIDTHP", "\tdb\t32");
    expand_to_preserve(&pp, "\tdb\tEMPTYP\t7", "\tdb\t\t7");
    expand_to_preserve(&pp, "db\t\t1", "db\t\t1");

    /* drop：前后均有空白时保留前导空白、删除后继空白 */
    pp.empty_ws_drop = 1;
    expand_to_preserve(&pp, "db EMPTYP 7", "db 7");
    expand_to_preserve(&pp, "    db EMPTYP 7", "    db 7");
    expand_to_preserve(&pp, "\tdb\tEMPTYP\t7", "\tdb\t7");
    expand_to_preserve(&pp, "db  EMPTYP  7", "db  7");
    /* 仅后侧有空白（前侧无空白）时不受 drop 影响 */
    expand_to_preserve(&pp, "db,EMPTYP 7", "db, 7");
    pp.empty_ws_drop = 0;
    /* 恢复默认 keep：前导与后继空白都保留 */
    expand_to_preserve(&pp, "db EMPTYP 7", "db  7");

    pp_destroy(&pp);
}

TEST_MAIN()
