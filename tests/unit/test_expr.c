/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "test.h"

#include "expr.h"
#include "lexer.h"

/* 求值整个字符串为表达式；成功时写 *out */
static bool eval(const char *src, int64_t *out) {
    TokVec tv;
    if (!lex_line("<test>", 1, src, '%', ';', &tv)) {
        return false;
    }
    bool ok = expr_eval(&tv, 0, tv.n, out, "<test>");
    tv_free(&tv);
    return ok;
}

static void good(const char *src, int64_t want) {
    int64_t v = 0;
    CHECK(eval(src, &v));
    CHECK_I64(v, want);
}

static void bad(const char *src) {
    int64_t v = 0;
    CHECK(!eval(src, &v));
}

static void run_tests(void) {
    /* 算术与优先级 */
    good("1 + 2 * 3", 7);
    good("(1 + 2) * 3", 9);
    good("10 - 4 - 3", 3);        /* 左结合 */
    good("2 * 3 % 2", 0);
    good("-5 + +3", -2);
    good("~0", -1);
    good("-(1 + 2)", -3);

    /* 各进制与分隔符 */
    good("0x10", 16);
    good("0b101", 5);
    good("0o17", 15);
    good("$ff", 255);
    good("1_000_000", 1000000);

    /* 除法/取模：C 截断语义 */
    good("10 / 3", 3);
    good("-10 / 3", -3);
    good("10 / -3", -3);
    good("10 % 3", 1);
    good("-10 % 3", -1);
    good("(0 - 9223372036854775807 - 1) / 1", INT64_MIN);

    /* 移位：算术右移 */
    good("1 << 62", (int64_t)1 << 62);
    good("-8 >> 1", -4);
    good("-1 >> 63", -1);
    good("8 >> 2", 2);
    good("1 << 0", 1);

    /* 位运算 */
    good("5 & 3", 1);
    good("5 | 3", 7);
    good("5 ^ 3", 6);
    good("0xff & 0x0f", 15);

    /* 比较与逻辑（返回 0/1，双侧求值） */
    good("3 < 5", 1);
    good("3 > 5", 0);
    good("5 <= 5", 1);
    good("6 >= 7", 0);
    good("4 == 4", 1);
    good("4 != 4", 0);
    good("1 && 2", 1);
    good("1 && 0", 0);
    good("0 || 5", 1);
    good("0 || 0", 0);
    good("!5", 0);
    good("!0", 1);

    /* 三目 */
    good("1 ? 10 : 20", 10);
    good("0 ? 10 : 20", 20);
    good("1 ? 2 ? 3 : 4 : 5", 3);

    /* 字符常量：小端打包 */
    good("'a'", 97);
    good("'ab'", 0x6261);
    good("'abcd'", 0x64636261);

    /* 回绕算术（无 UB） */
    good("9223372036854775807 + 1", INT64_MIN);
    good("0 - 1", -1);
    good("18446744073709551615", -1); /* uint64 最大值即 -1 */

    /* 错误路径 */
    bad("1 / 0");
    bad("1 % 0");
    bad("1 << 64");
    bad("1 >> -1");
    bad("(0 - 9223372036854775807 - 1) / -1"); /* INT64_MIN / -1 */
    bad("\"str\"");                            /* 双引号串非法 */
    bad("''");                                 /* 空字符常量 */
    bad("'abcdefghi'");                        /* 超过 8 字节 */
    bad("foo");                                /* 未定义标识符 */
    bad("18446744073709551616");               /* 溢出 uint64 */
    bad("0x");                                 /* 无数字 */
    bad("1 +");                                /* 截断表达式 */
    bad("(1 + 2");                             /* 缺右括号 */
    bad("1 2");                                /* 尾随记号 */
    bad("0b12");                               /* 非法二进制数字 */
}

TEST_MAIN()
