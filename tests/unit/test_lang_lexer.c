/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "test.h"

#include "diag.h"
#include "lang_lexer.h"

#include <string.h>

/* 文本驻留池：整份单测共用一个，晚于所有记号释放（ADR-0037）。 */
static LangPool *g_pool;

static int lex(const char *src, LangTokVec *tv) {
    LangLexOptions opt;

    lang_lex_options_init(&opt);
    lang_tokvec_init(tv);
    return lang_lex("<test>", src, &opt, g_pool, tv) ? (int)tv->n : -1;
}

static int lex_with_prefix(const char *src, char prefix, LangTokVec *tv) {
    LangLexOptions opt;

    lang_lex_options_init(&opt);
    opt.meta_prefix = prefix;
    lang_tokvec_init(tv);
    return lang_lex("<test>", src, &opt, g_pool, tv) ? (int)tv->n : -1;
}

static int lex_asm86(const char *src, LangTokVec *tv) {
    LangLexOptions opt;

    lang_lex_options_init(&opt);
    opt.asm86 = true;
    lang_tokvec_init(tv);
    return lang_lex("<test>", src, &opt, g_pool, tv) ? (int)tv->n : -1;
}

static void check_fail_asm86(const char *src) {
    LangLexOptions opt;
    LangTokVec tv;

    lang_lex_options_init(&opt);
    opt.asm86 = true;
    lang_tokvec_init(&tv);
    diag_reset();
    CHECK(!lang_lex("<test>", src, &opt, g_pool, &tv));
    CHECK(diag_error_count() == 1);
    diag_reset();
    lang_tokvec_free(&tv);
}

static void check_tok(const LangTok *t, LangTokKind kind, const char *text) {
    CHECK(t->kind == kind);
    CHECK_STR(t->text, text);
}

/* 断言源码产生且只产生一个词法错误 */
static void check_fail(const char *src) {
    LangLexOptions opt;
    LangTokVec tv;

    lang_lex_options_init(&opt);
    lang_tokvec_init(&tv);
    diag_reset();
    CHECK(!lang_lex("<test>", src, &opt, g_pool, &tv));
    CHECK(diag_error_count() == 1);
    diag_reset();
    lang_tokvec_free(&tv);
}

/* 断言源码产生恰好 n 个词法错误（恢复后一行坏构造只报一次，但同一份源里
 * 两行各有一处坏构造就是两条——这不是次生诊断）。 */
static void check_fail_n(const char *src, int n) {
    LangLexOptions opt;
    LangTokVec tv;

    lang_lex_options_init(&opt);
    lang_tokvec_init(&tv);
    diag_reset();
    CHECK(!lang_lex("<test>", src, &opt, g_pool, &tv));
    CHECK(diag_error_count() == n);
    diag_reset();
    lang_tokvec_free(&tv);
}

/* 断言出错后仍产出记号：先报错、再接着扫出 n 个记号（含 EOF） */
static void check_recover(const char *src, int ntok) {
    LangLexOptions opt;
    LangTokVec tv;

    lang_lex_options_init(&opt);
    lang_tokvec_init(&tv);
    diag_reset();
    CHECK(!lang_lex("<test>", src, &opt, g_pool, &tv));
    CHECK(tv.n == (size_t)ntok);
    CHECK(tv.n > 0 && tv.v[tv.n - 1].kind == LANG_TOK_EOF);
    diag_reset();
    lang_tokvec_free(&tv);
}

static void run_tests(void) {
    LangTokVec tv;

    g_pool = lang_pool_new();

    /* 空输入：只有 EOF */
    CHECK(lex("", &tv) == 1);
    check_tok(&tv.v[0], LANG_TOK_EOF, "");
    lang_tokvec_free(&tv);

    /* 标识符字符集：字母数字下划线，首字符不能是数字 */
    CHECK(lex("abc _x A1", &tv) == 4);
    check_tok(&tv.v[0], LANG_TOK_IDENT, "abc");
    check_tok(&tv.v[1], LANG_TOK_IDENT, "_x");
    check_tok(&tv.v[2], LANG_TOK_IDENT, "A1");
    check_tok(&tv.v[3], LANG_TOK_EOF, "");
    lang_tokvec_free(&tv);

    CHECK(lex("a-b", &tv) == 4);
    check_tok(&tv.v[0], LANG_TOK_IDENT, "a");
    check_tok(&tv.v[1], LANG_TOK_PUNCT, "-");
    check_tok(&tv.v[2], LANG_TOK_IDENT, "b");
    lang_tokvec_free(&tv);

    /* 数字字面量：十进制与 0x/0b/0o */
    CHECK(lex("123 0x1F 0b1010 0o17", &tv) == 5);
    check_tok(&tv.v[0], LANG_TOK_NUMBER, "123");
    check_tok(&tv.v[1], LANG_TOK_NUMBER, "0x1F");
    check_tok(&tv.v[2], LANG_TOK_NUMBER, "0b1010");
    check_tok(&tv.v[3], LANG_TOK_NUMBER, "0o17");
    lang_tokvec_free(&tv);

    check_fail("0x");
    check_fail("0x1G");
    check_fail("0b12");
    check_fail("0o8");
    check_fail("1_000");
    check_fail("123abc");

    /* 1toN 广播装饰符：整体并入单个数字记号（供 {1to16} 使用） */
    CHECK(lex("1to16 {1to8}", &tv) == 5);
    check_tok(&tv.v[0], LANG_TOK_NUMBER, "1to16");
    check_tok(&tv.v[1], LANG_TOK_PUNCT, "{");
    check_tok(&tv.v[2], LANG_TOK_NUMBER, "1to8");
    check_tok(&tv.v[3], LANG_TOK_PUNCT, "}");
    lang_tokvec_free(&tv);

    /* 广播段后可接小数段：1to16.5 是单个 FLOAT（与实现一致） */
    CHECK(lex("1to16.5", &tv) == 2);
    check_tok(&tv.v[0], LANG_TOK_FLOAT, "1to16.5");
    lang_tokvec_free(&tv);

    check_fail("1to");
    check_fail("1t2");
    check_fail("1to16x");

    /* 浮点形态：小数与指数（含符号） */
    CHECK(lex("1.5 1e3 2.5E-4", &tv) == 4);
    check_tok(&tv.v[0], LANG_TOK_FLOAT, "1.5");
    check_tok(&tv.v[1], LANG_TOK_FLOAT, "1e3");
    check_tok(&tv.v[2], LANG_TOK_FLOAT, "2.5E-4");
    lang_tokvec_free(&tv);

    check_fail("1.5e");
    check_fail("1e");
    check_fail("1e+");

    /* () 与 [] 共用一个深度计数器：不匹配的闭合括号互相抵消 */
    CHECK(lex("(]\n", &tv) == 4);
    check_tok(&tv.v[0], LANG_TOK_PUNCT, "(");
    check_tok(&tv.v[1], LANG_TOK_PUNCT, "]");
    check_tok(&tv.v[2], LANG_TOK_NEWLINE, "\n");
    lang_tokvec_free(&tv);

    /* 深度为 0 时的闭合括号：照常发记号，深度不为负 */
    CHECK(lex(")\n", &tv) == 3);
    check_tok(&tv.v[0], LANG_TOK_PUNCT, ")");
    check_tok(&tv.v[1], LANG_TOK_NEWLINE, "\n");
    lang_tokvec_free(&tv);

    /* 孤立 CR 也按一个换行处理 */
    CHECK(lex("a\rb", &tv) == 4);
    check_tok(&tv.v[1], LANG_TOK_NEWLINE, "\n");
    CHECK(tv.v[2].line == 2);
    lang_tokvec_free(&tv);

    /* 块注释以 * 结尾但未闭合 */
    check_fail("/*/");
    check_fail("/*x*");

    /* 两个连续元前缀是两条 META 记号 */
    CHECK(lex("##", &tv) == 3);
    check_tok(&tv.v[0], LANG_TOK_META, "#");
    check_tok(&tv.v[1], LANG_TOK_META, "#");
    lang_tokvec_free(&tv);

    /* 数字后接双点：拆分为数字与区间运算符 */
    CHECK(lex("1..5", &tv) == 4);
    check_tok(&tv.v[0], LANG_TOK_NUMBER, "1");
    check_tok(&tv.v[1], LANG_TOK_PUNCT, "..");
    check_tok(&tv.v[2], LANG_TOK_NUMBER, "5");
    lang_tokvec_free(&tv);

    /* `$`：当前位置记号（不再作为数字前缀） */
    CHECK(lex("$", &tv) == 2);
    check_tok(&tv.v[0], LANG_TOK_PUNCT, "$");
    lang_tokvec_free(&tv);
    CHECK(lex("$ + 1", &tv) == 4);
    check_tok(&tv.v[0], LANG_TOK_PUNCT, "$");
    check_tok(&tv.v[1], LANG_TOK_PUNCT, "+");
    check_tok(&tv.v[2], LANG_TOK_NUMBER, "1");
    lang_tokvec_free(&tv);

    /* ASM86 方言（ADR-0162）：`;` 注释、H/Q/B/D/T/O 数字后缀、
     * `$TITLE(...)` 吞行、单引号多字符串（含 `;`）。
     * `12Q` = 10、`10110110B` = 0xB6（解码在 test_lang_asm 覆盖）。 */
    CHECK(lex_asm86("PORT_A EQU 60H\n", &tv) == 5);
    check_tok(&tv.v[0], LANG_TOK_IDENT, "PORT_A");
    check_tok(&tv.v[1], LANG_TOK_IDENT, "EQU");
    check_tok(&tv.v[2], LANG_TOK_NUMBER, "60H");
    check_tok(&tv.v[3], LANG_TOK_NEWLINE, "\n");
    lang_tokvec_free(&tv);

    CHECK(lex_asm86("12Q 10110110B 0FFH 10D\n", &tv) == 6);
    check_tok(&tv.v[0], LANG_TOK_NUMBER, "12Q");
    check_tok(&tv.v[1], LANG_TOK_NUMBER, "10110110B");
    check_tok(&tv.v[2], LANG_TOK_NUMBER, "0FFH");
    check_tok(&tv.v[3], LANG_TOK_NUMBER, "10D");
    lang_tokvec_free(&tv);

    /* 字符串里的 `;` 不是注释 */
    CHECK(lex_asm86("DB 'asdfghjkl;' ; tail\n", &tv) == 4);
    check_tok(&tv.v[0], LANG_TOK_IDENT, "DB");
    check_tok(&tv.v[1], LANG_TOK_STRING, "'asdfghjkl;'");
    check_tok(&tv.v[2], LANG_TOK_NEWLINE, "\n");
    lang_tokvec_free(&tv);

    /* `$TITLE(...)` 整行吞掉，不产生记号 */
    CHECK(lex_asm86("$TITLE(ROM BIOS FOR IBM PERSONAL COMPUTER)\nMOV AX,BX\n",
                    &tv) == 7);
    check_tok(&tv.v[0], LANG_TOK_NEWLINE, "\n");
    CHECK(tv.v[1].line == 2);
    check_tok(&tv.v[1], LANG_TOK_IDENT, "MOV");
    lang_tokvec_free(&tv);

    /* 非 `$TITLE` 的 `$` 仍是当前位置记号 */
    CHECK(lex_asm86("$ + 1\n", &tv) == 5);
    check_tok(&tv.v[0], LANG_TOK_PUNCT, "$");
    lang_tokvec_free(&tv);

    check_fail_asm86("60X");
    check_fail_asm86("129Q");
    check_fail_asm86("1012B");
    check_fail_asm86("0FF");

    /* 字符串：单双引号、反斜杠转义、原文保留 */
    CHECK(lex("\"abc\" 'x'", &tv) == 3);
    check_tok(&tv.v[0], LANG_TOK_STRING, "\"abc\"");
    check_tok(&tv.v[1], LANG_TOK_STRING, "'x'");
    lang_tokvec_free(&tv);

    /* 双引号不处理转义（ADR-0069）：「\"」不是逃逸，串在第二个引号处结束，
     * 剩下的 b 与尾部孤立引号构成一次词法错误——与 NASM 一致。 */
    check_fail("\"a\\\"b\"");

    CHECK(lex("\"a\\nb\"", &tv) == 2);
    check_tok(&tv.v[0], LANG_TOK_STRING, "\"a\\nb\"");
    lang_tokvec_free(&tv);

    /* 反引号串：反斜杠吃掉下一个字符，所以 \` 不结束串。 */
    CHECK(lex("`a\\`b`", &tv) == 2);
    check_tok(&tv.v[0], LANG_TOK_STRING, "`a\\`b`");
    lang_tokvec_free(&tv);

    CHECK(lex("`a\\nb`", &tv) == 2);
    check_tok(&tv.v[0], LANG_TOK_STRING, "`a\\nb`");
    lang_tokvec_free(&tv);

    check_fail("\"abc");
    /* 两处未结束字符串分处两行：各报一次；这是两处笔误，不是次生诊断 */
    check_fail_n("'ab\ncd'", 2);
    /* 尾部反斜杠转义：恢复要真的推到行尾，否则会再报一条 unexpected '\' */
    check_fail("\"a\\");

    /* 恢复（ADR-0039 D2）：报错后仍把整份源扫完、产出记号 */
    check_recover("db \"abc", 3);     /* IDENT + STRING("") + EOF */
    check_recover("db 0x1G\n", 4);    /* IDENT + NUMBER(0) + NEWLINE + EOF */

    /* 注释：行注释到行尾；块注释可跨行且不产生语句边界 */
    CHECK(lex("db 1 // note", &tv) == 3);
    check_tok(&tv.v[0], LANG_TOK_IDENT, "db");
    check_tok(&tv.v[1], LANG_TOK_NUMBER, "1");
    check_tok(&tv.v[2], LANG_TOK_EOF, "");
    lang_tokvec_free(&tv);

    CHECK(lex("a /* x */ b", &tv) == 3);
    check_tok(&tv.v[0], LANG_TOK_IDENT, "a");
    check_tok(&tv.v[1], LANG_TOK_IDENT, "b");
    lang_tokvec_free(&tv);

    CHECK(lex("a /* x\n y */ b", &tv) == 3);
    check_tok(&tv.v[0], LANG_TOK_IDENT, "a");
    check_tok(&tv.v[1], LANG_TOK_IDENT, "b");
    CHECK(tv.v[1].line == 2);
    lang_tokvec_free(&tv);

    check_fail("a /* x");

    /* 语句边界：换行与分号 */
    CHECK(lex("a\nb; c\n", &tv) == 7);
    check_tok(&tv.v[0], LANG_TOK_IDENT, "a");
    check_tok(&tv.v[1], LANG_TOK_NEWLINE, "\n");
    check_tok(&tv.v[2], LANG_TOK_IDENT, "b");
    check_tok(&tv.v[3], LANG_TOK_SEMI, ";");
    check_tok(&tv.v[4], LANG_TOK_IDENT, "c");
    check_tok(&tv.v[5], LANG_TOK_NEWLINE, "\n");
    check_tok(&tv.v[6], LANG_TOK_EOF, "");
    lang_tokvec_free(&tv);

    /* () 与 [] 内部换行不结束语句 */
    CHECK(lex("f(1,\n2)\n", &tv) == 8);
    check_tok(&tv.v[1], LANG_TOK_PUNCT, "(");
    check_tok(&tv.v[5], LANG_TOK_PUNCT, ")");
    check_tok(&tv.v[6], LANG_TOK_NEWLINE, "\n");
    lang_tokvec_free(&tv);

    CHECK(lex("[a,\nb] x", &tv) == 7);
    check_tok(&tv.v[4], LANG_TOK_PUNCT, "]");
    check_tok(&tv.v[5], LANG_TOK_IDENT, "x");
    lang_tokvec_free(&tv);

    /* {} 内部换行仍然结束语句 */
    CHECK(lex("{ a\nb }", &tv) == 6);
    check_tok(&tv.v[0], LANG_TOK_PUNCT, "{");
    check_tok(&tv.v[2], LANG_TOK_NEWLINE, "\n");
    check_tok(&tv.v[3], LANG_TOK_IDENT, "b");
    lang_tokvec_free(&tv);

    /* 运算符最长匹配 */
    CHECK(lex(".. << >> <= >= == != && ||", &tv) == 10);
    check_tok(&tv.v[0], LANG_TOK_PUNCT, "..");
    check_tok(&tv.v[1], LANG_TOK_PUNCT, "<<");
    check_tok(&tv.v[2], LANG_TOK_PUNCT, ">>");
    check_tok(&tv.v[3], LANG_TOK_PUNCT, "<=");
    check_tok(&tv.v[4], LANG_TOK_PUNCT, ">=");
    check_tok(&tv.v[5], LANG_TOK_PUNCT, "==");
    check_tok(&tv.v[6], LANG_TOK_PUNCT, "!=");
    check_tok(&tv.v[7], LANG_TOK_PUNCT, "&&");
    check_tok(&tv.v[8], LANG_TOK_PUNCT, "||");
    lang_tokvec_free(&tv);

    /* 变参后缀 ... 优先于区间运算符 .. */
    CHECK(lex("a... b", &tv) == 4);
    check_tok(&tv.v[0], LANG_TOK_IDENT, "a");
    check_tok(&tv.v[1], LANG_TOK_PUNCT, "...");
    check_tok(&tv.v[2], LANG_TOK_IDENT, "b");
    lang_tokvec_free(&tv);

    CHECK(lex("0..8", &tv) == 4);
    check_tok(&tv.v[1], LANG_TOK_PUNCT, "..");
    lang_tokvec_free(&tv);

    /* 元语句前缀 */
    CHECK(lex("#const x = 1", &tv) == 6);
    check_tok(&tv.v[0], LANG_TOK_META, "#");
    check_tok(&tv.v[1], LANG_TOK_IDENT, "const");
    check_tok(&tv.v[3], LANG_TOK_PUNCT, "=");
    lang_tokvec_free(&tv);

    CHECK(lex_with_prefix("@macro m() {}", '@', &tv) == 8);
    check_tok(&tv.v[0], LANG_TOK_META, "@");
    check_tok(&tv.v[1], LANG_TOK_IDENT, "macro");
    lang_tokvec_free(&tv);

    /* 前缀之外的 # 是非法字符 */
    {
        LangLexOptions opt;
        lang_lex_options_init(&opt);
        opt.meta_prefix = '@';
        lang_tokvec_init(&tv);
        diag_reset();
        CHECK(!lang_lex("<test>", "#x", &opt, g_pool, &tv));
        CHECK(diag_error_count() == 1);
        diag_reset();
        lang_tokvec_free(&tv);
    }

    /* meta_prefix 为 0 时使用默认 '#' */
    {
        LangLexOptions opt;
        lang_lex_options_init(&opt);
        opt.meta_prefix = 0;
        lang_tokvec_init(&tv);
        CHECK(lang_lex("<test>", "#x", &opt, g_pool, &tv));
        check_tok(&tv.v[0], LANG_TOK_META, "#");
        lang_tokvec_free(&tv);
    }

    /* meta_enabled 为 0 时 '#' 不触发元语句（ADR-0260 D2） */
    {
        LangLexOptions opt;
        lang_lex_options_init(&opt);
        opt.meta_enabled = false;
        lang_tokvec_init(&tv);
        diag_reset();
        CHECK(!lang_lex("<test>", "#x", &opt, g_pool, &tv));
        CHECK(diag_error_count() == 1);
        diag_reset();
        lang_tokvec_free(&tv);
    }

    /* 源位置 */
    CHECK(lex("ab\n  cd", &tv) == 4);
    check_tok(&tv.v[2], LANG_TOK_IDENT, "cd");
    CHECK(tv.v[2].line == 2);
    CHECK(tv.v[2].col == 3);
    lang_tokvec_free(&tv);

    /* CRLF 按一个换行处理 */
    CHECK(lex("a\r\nb", &tv) == 4);
    check_tok(&tv.v[1], LANG_TOK_NEWLINE, "\n");
    CHECK(tv.v[2].line == 2);
    CHECK(tv.v[2].col == 1);
    lang_tokvec_free(&tv);

    /* 块注释内部换行计入行号 */
    CHECK(lex("/*\n\n*/ x", &tv) == 2);
    check_tok(&tv.v[0], LANG_TOK_IDENT, "x");
    CHECK(tv.v[0].line == 3);
    CHECK(tv.v[0].col == 4);
    lang_tokvec_free(&tv);

    /* UTF-8 BOM 被跳过 */
    CHECK(lex("\xEF\xBB\xBF" "abc", &tv) == 2);
    check_tok(&tv.v[0], LANG_TOK_IDENT, "abc");
    CHECK(tv.v[0].col == 1);
    lang_tokvec_free(&tv);

    /* 非法字符 */
    check_fail("@");
    check_fail("\\");
    /* 恢复（ADR-0039 D2）：跳过一个字符继续，两处坏字符报两条。
     * 注意不能用 `#` 当第二个坏字符——它是默认的伪指令前缀，合法。 */
    check_fail_n("@ \\", 2);
    check_recover("a @ b", 3); /* IDENT + IDENT + EOF */

    /* ADR-0241 D3.1: `::` is a single SCOPE token; single `:` stays PUNCT */
    CHECK(lex("os::VAL", &tv) == 4);
    check_tok(&tv.v[0], LANG_TOK_IDENT, "os");
    check_tok(&tv.v[1], LANG_TOK_SCOPE, "::");
    check_tok(&tv.v[2], LANG_TOK_IDENT, "VAL");
    lang_tokvec_free(&tv);

    CHECK(lex("a : b ::c", &tv) == 6);
    check_tok(&tv.v[1], LANG_TOK_PUNCT, ":");
    check_tok(&tv.v[3], LANG_TOK_SCOPE, "::");
    check_tok(&tv.v[4], LANG_TOK_IDENT, "c");
    lang_tokvec_free(&tv);

    CHECK(lex(":::", &tv) == 3);
    check_tok(&tv.v[0], LANG_TOK_SCOPE, "::");
    check_tok(&tv.v[1], LANG_TOK_PUNCT, ":");
    lang_tokvec_free(&tv);

    lang_pool_free(g_pool);
    g_pool = NULL;
}

TEST_MAIN()
