/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "test.h"

#include "lexer.h"

#include <string.h>

/* 对一行做词法分析，返回记号数（失败返回 -1） */
static int lex(const char *src, TokVec *tv) {
    return lex_line("<test>", 1, src, '%', ';', tv) ? (int)tv->n : -1;
}

/* 自定义前缀与注释符的词法分析 */
static int lex_with(const char *src, char prefix, char comment, TokVec *tv) {
    return lex_line("<test>", 1, src, prefix, comment, tv) ? (int)tv->n : -1;
}

/* 默认注释表（四种注释表示方式）的整段词法分析 */
static int lex_def(const char *src, TokVec *tv) {
    TatumComment rules[TATUM_MAX_COMMENTS];
    size_t n = lexer_default_comments(rules);
    LexRules lr;
    lr.prefix = '%';
    lr.comments = rules;
    lr.n_comments = n;
    lr.keep_priority = false;
    lr.block_nesting = false;
    return lex_text(&lr, "<test>", 1, src, false, tv, NULL) ? (int)tv->n : -1;
}

/* 默认注释表 + 保留性优先的整段词法分析 */
static int lex_def_keep(const char *src, TokVec *tv) {
    TatumComment rules[TATUM_MAX_COMMENTS];
    size_t n = lexer_default_comments(rules);
    LexRules lr;
    lr.prefix = '%';
    lr.comments = rules;
    lr.n_comments = n;
    lr.keep_priority = true;
    lr.block_nesting = false;
    return lex_text(&lr, "<test>", 1, src, false, tv, NULL) ? (int)tv->n : -1;
}

/* 默认注释表 + 块注释嵌套的整段词法分析 */
static int lex_def_nest(const char *src, TokVec *tv) {
    TatumComment rules[TATUM_MAX_COMMENTS];
    size_t n = lexer_default_comments(rules);
    LexRules lr;
    lr.prefix = '%';
    lr.comments = rules;
    lr.n_comments = n;
    lr.keep_priority = false;
    lr.block_nesting = true;
    return lex_text(&lr, "<test>", 1, src, false, tv, NULL) ? (int)tv->n : -1;
}

static void check_tok(const Tok *t, TokKind kind, const char *text) {
    CHECK(t->kind == kind);
    CHECK_STR(t->text, text);
}

static void run_tests(void) {
    TokVec tv;

    /* 标识符与行首空白 */
    CHECK(lex("    db foo", &tv) == 2);
    check_tok(&tv.v[0], TK_IDENT, "db");
    CHECK(tv.v[0].sp_before == 1);
    CHECK(tv.v[0].col == 5);
    check_tok(&tv.v[1], TK_IDENT, "foo");
    CHECK(tv.v[1].sp_before == 1);
    tv_free(&tv);

    /* 指令候选 MREF */
    CHECK(lex("%define", &tv) == 1);
    check_tok(&tv.v[0], TK_MREF, "define");
    CHECK(tv.v[0].sp_before == 0);
    tv_free(&tv);

    /* %N 形参记号 */
    CHECK(lex("%12", &tv) == 1);
    check_tok(&tv.v[0], TK_MREF, "12");
    tv_free(&tv);

    /* %? 调用名 / %?? 声明名 / %00 局部标签前缀 */
    CHECK(lex("%? %?? %00", &tv) == 3);
    check_tok(&tv.v[0], TK_MREF, "?");
    check_tok(&tv.v[1], TK_MREF, "??");
    check_tok(&tv.v[2], TK_MREF, "00");
    tv_free(&tv);

    /* %% 转义保留原文 */
    CHECK(lex("a %% b", &tv) == 3);
    check_tok(&tv.v[1], TK_LITPCT, "%%");
    tv_free(&tv);

    /* 孤立 % 为字面量（取模场景） */
    CHECK(lex("10 % 3", &tv) == 3);
    check_tok(&tv.v[1], TK_LITPCT, "%");
    tv_free(&tv);

    /* %+ 拼接记号 */
    CHECK(lex("a%+b", &tv) == 3);
    check_tok(&tv.v[0], TK_IDENT, "a");
    check_tok(&tv.v[1], TK_CONCAT, "%+");
    check_tok(&tv.v[2], TK_IDENT, "b");
    CHECK(tv.v[1].sp_before == 0);
    tv_free(&tv);

    /* 注释到行尾 */
    CHECK(lex("db 1 ; note %define", &tv) == 3);
    check_tok(&tv.v[2], TK_COMMENT, "; note %define");
    tv_free(&tv);

    /* 自定义注释符：'#' 到行尾；默认 ';' 变成普通标点 */
    CHECK(lex_with("db 1 # note", '%', '#', &tv) == 3);
    check_tok(&tv.v[2], TK_COMMENT, "# note");
    tv_free(&tv);
    CHECK(lex_with("db 1 ; note", '%', '#', &tv) == 4);
    check_tok(&tv.v[2], TK_PUNCT, ";");
    check_tok(&tv.v[3], TK_IDENT, "note");
    tv_free(&tv);

    /* 四种注释表示方式：';' 保留行、';;' 丢弃行、"/ *" 保留块、"/ **" 丢弃块 */
    CHECK(lex_def("db 1 ; note", &tv) == 3);
    check_tok(&tv.v[2], TK_COMMENT, "; note");
    CHECK(tv.v[2].keep == 1);
    tv_free(&tv);
    CHECK(lex_def("db 1 ;; note", &tv) == 3);
    check_tok(&tv.v[2], TK_COMMENT, ";; note");
    CHECK(tv.v[2].keep == 0);
    tv_free(&tv);
    CHECK(lex_def("db 1 /* note */ db 2", &tv) == 5);
    check_tok(&tv.v[0], TK_IDENT, "db");
    check_tok(&tv.v[2], TK_BCOMMENT, "/* note */");
    CHECK(tv.v[2].keep == 1);
    check_tok(&tv.v[3], TK_IDENT, "db");
    tv_free(&tv);
    CHECK(lex_def("db 1 /** note **/ db 2", &tv) == 5);
    check_tok(&tv.v[2], TK_BCOMMENT, "/** note **/");
    CHECK(tv.v[2].keep == 0);
    tv_free(&tv);

    /* 保留性优先：冲突时 ';;' 按 ';' 解析、"/ **" 按 "/ *" 解析 */
    CHECK(lex_def_keep("db 1 ;; note", &tv) == 3);
    check_tok(&tv.v[2], TK_COMMENT, ";; note");
    CHECK(tv.v[2].keep == 1);
    tv_free(&tv);
    CHECK(lex_def_keep("db 1 /** note **/ db 2", &tv) == 5);
    check_tok(&tv.v[2], TK_BCOMMENT, "/** note **/");
    CHECK(tv.v[2].keep == 1);
    tv_free(&tv);

    /* 块注释跨行：文本保留内部换行，行号随换行递增 */
    CHECK(lex_def("db 1 /* a\nb */ db 2", &tv) == 5);
    check_tok(&tv.v[2], TK_BCOMMENT, "/* a\nb */");
    CHECK(tv.v[2].line == 1);
    check_tok(&tv.v[3], TK_IDENT, "db");
    CHECK(tv.v[3].line == 2);
    tv_free(&tv);

    /* 嵌套关闭（默认）：首个结束符终止块注释，其后按普通记号解析 */
    CHECK(lex_def("a /* x /* y */ z */ b", &tv) == 6);
    check_tok(&tv.v[1], TK_BCOMMENT, "/* x /* y */");
    check_tok(&tv.v[2], TK_IDENT, "z");
    check_tok(&tv.v[3], TK_PUNCT, "*");
    check_tok(&tv.v[4], TK_PUNCT, "/");
    check_tok(&tv.v[5], TK_IDENT, "b");
    tv_free(&tv);

    /* 嵌套开启：内层起始/结束符成对匹配，整段为一个块注释 */
    CHECK(lex_def_nest("a /* x /* y */ z */ b", &tv) == 3);
    check_tok(&tv.v[1], TK_BCOMMENT, "/* x /* y */ z */");
    CHECK(tv.v[1].keep == 1);
    check_tok(&tv.v[2], TK_IDENT, "b");
    tv_free(&tv);

    /* 嵌套开启：内层可换用其他块注释规则（斜杠双星号、**\/ 丢弃规则） */
    CHECK(lex_def_nest("a /* x /** y **/ z */ b", &tv) == 3);
    check_tok(&tv.v[1], TK_BCOMMENT, "/* x /** y **/ z */");
    tv_free(&tv);

    /* 嵌套开启且跨行：内层与外层跨行配对，后续记号行号正确 */
    CHECK(lex_def_nest("a /* x\n/* y */ z */ b", &tv) == 3);
    check_tok(&tv.v[1], TK_BCOMMENT, "/* x\n/* y */ z */");
    CHECK(tv.v[1].line == 1);
    check_tok(&tv.v[2], TK_IDENT, "b");
    CHECK(tv.v[2].line == 2);
    tv_free(&tv);

    /* 嵌套开启时未闭合（外层缺结束符）仍报错误 */
    CHECK(lex_def_nest("a /* x /* y */ z", &tv) == -1);
    tv_free(&tv);

    /* 字符串内的斜杠星不开启注释 */
    CHECK(lex_def("db \"/*\", 'x'", &tv) == 4);
    check_tok(&tv.v[1], TK_STRING, "\"/*\"");
    check_tok(&tv.v[2], TK_PUNCT, ",");
    tv_free(&tv);

    /* 未闭合块注释：非 quiet 报错；quiet 不报错但返回未闭合 */
    {
        TatumComment rules[TATUM_MAX_COMMENTS];
        size_t n = lexer_default_comments(rules);
        LexRules lr;
        lr.prefix = '%';
        lr.comments = rules;
        lr.n_comments = n;
        lr.keep_priority = false;
        lr.block_nesting = false;
        TokVec bv;
        bool open = false;
        CHECK(!lex_text(&lr, "<test>", 1, "db 1 /* x", false, &bv, &open));
        CHECK(open);
        tv_free(&bv);
        CHECK(!lex_text(&lr, "<test>", 1, "db 1 /* x", true, &bv, &open));
        CHECK(open);
        CHECK(bv.n == 3 && bv.v[2].kind == TK_BCOMMENT);
        tv_free(&bv);
    }

    /* 最长匹配：行注释 "//" 与块注释（斜杠星）共存 */
    {
        TatumComment rules[2];
        memset(rules, 0, sizeof rules);
        rules[0].is_block = 0;
        rules[0].keep = 0;
        strcpy(rules[0].start, "//");
        rules[1].is_block = 1;
        rules[1].keep = 1;
        strcpy(rules[1].start, "/*");
        strcpy(rules[1].end, "*/");
        LexRules lr;
        lr.prefix = '%';
        lr.comments = rules;
        lr.n_comments = 2;
        lr.keep_priority = false;
        lr.block_nesting = false;
        CHECK(lex_text(&lr, "<test>", 1,
                       "a // x\nb /* y */ c", false, &tv, NULL));
        CHECK(tv.n == 5);
        CHECK(tv.v[1].kind == TK_COMMENT && tv.v[1].keep == 0);
        CHECK(tv.v[3].kind == TK_BCOMMENT && tv.v[3].keep == 1);
        CHECK(tv.v[3].line == 2);
        tv_free(&tv);
    }

    /* 注释剥离辅助函数 */
    CHECK(lex_def("a /** x **/ b", &tv) == 3);
    tv_strip_comments(&tv);
    CHECK(tv.n == 2);
    check_tok(&tv.v[0], TK_IDENT, "a");
    check_tok(&tv.v[1], TK_IDENT, "b");
    CHECK(tv.v[1].sp_before == 1); /* 注释被当作空白，防止 a、b 粘连 */
    CHECK(tv_first_significant(&tv) == 0);
    CHECK(!tv_has_discarded_comment(&tv));
    tv_free(&tv);

    CHECK(lex_def("/** x **/ a", &tv) == 2);
    CHECK(tv_first_significant(&tv) == 1);
    CHECK(tv_has_discarded_comment(&tv));
    tv_free(&tv);

    /* 数字字面量各种进制 */
    CHECK(lex("0x1F 0b101 0o17 $ff 1_000", &tv) == 5);
    check_tok(&tv.v[0], TK_NUMBER, "0x1F");
    check_tok(&tv.v[1], TK_NUMBER, "0b101");
    check_tok(&tv.v[2], TK_NUMBER, "0o17");
    check_tok(&tv.v[3], TK_NUMBER, "$ff");
    check_tok(&tv.v[4], TK_NUMBER, "1_000");
    tv_free(&tv);

    /* $ 后非十六进制数字时是标识符 */
    CHECK(lex("$xyz", &tv) == 1);
    check_tok(&tv.v[0], TK_IDENT, "$xyz");
    tv_free(&tv);

    /* 字符串：单/双引号无转义处理，反引号支持转义对 */
    CHECK(lex("'ab' \"cd\" `e\\`f`", &tv) == 3);
    check_tok(&tv.v[0], TK_STRING, "'ab'");
    check_tok(&tv.v[1], TK_STRING, "\"cd\"");
    check_tok(&tv.v[2], TK_STRING, "`e\\`f`");
    tv_free(&tv);

    /* 未闭合字符串报错 */
    CHECK(lex("'abc", &tv) == -1);

    /* 两字符运算符合并 */
    CHECK(lex("a<<b >> <= >= == != && || ++ --", &tv) == 12);
    check_tok(&tv.v[1], TK_PUNCT, "<<");
    check_tok(&tv.v[3], TK_PUNCT, ">>");
    check_tok(&tv.v[4], TK_PUNCT, "<=");
    check_tok(&tv.v[5], TK_PUNCT, ">=");
    check_tok(&tv.v[6], TK_PUNCT, "==");
    check_tok(&tv.v[7], TK_PUNCT, "!=");
    check_tok(&tv.v[8], TK_PUNCT, "&&");
    check_tok(&tv.v[9], TK_PUNCT, "||");
    check_tok(&tv.v[10], TK_PUNCT, "++");
    check_tok(&tv.v[11], TK_PUNCT, "--");
    tv_free(&tv);

    /* 标识符字符集：. @ # $ 可作开头；? ~ 仅作内部字符 */
    CHECK(lex(".loop @y #w $xyz foo?1 bar~2", &tv) == 6);
    check_tok(&tv.v[0], TK_IDENT, ".loop");
    check_tok(&tv.v[1], TK_IDENT, "@y");
    check_tok(&tv.v[2], TK_IDENT, "#w");
    check_tok(&tv.v[3], TK_IDENT, "$xyz");
    check_tok(&tv.v[4], TK_IDENT, "foo?1");
    check_tok(&tv.v[5], TK_IDENT, "bar~2");
    tv_free(&tv);

    /* ? ~ 在开头是运算符（三目/取反场景） */
    CHECK(lex("~5", &tv) == 2);
    check_tok(&tv.v[0], TK_PUNCT, "~");
    check_tok(&tv.v[1], TK_NUMBER, "5");
    tv_free(&tv);

    /* 空行 */
    CHECK(lex("", &tv) == 0);
    CHECK(lex("   \t ", &tv) == 0);

    /* tv_clone / tv_remove / tv_insert */
    CHECK(lex("a b c d", &tv) == 4);
    TokVec cp;
    tv_clone(&cp, &tv);
    CHECK(cp.n == 4);
    check_tok(&cp.v[2], TK_IDENT, "c");
    tv_remove(&tv, 1, 2); /* 移除 b c */
    CHECK(tv.n == 2);
    check_tok(&tv.v[1], TK_IDENT, "d");
    tv_insert(&tv, 1, &cp); /* 在 1 处插入 a b c d */
    CHECK(tv.n == 6);
    CHECK(cp.n == 0 && cp.v == NULL);
    check_tok(&tv.v[0], TK_IDENT, "a");
    check_tok(&tv.v[1], TK_IDENT, "a");
    check_tok(&tv.v[4], TK_IDENT, "d");
    check_tok(&tv.v[5], TK_IDENT, "d");
    tv_free(&tv);
    tv_free(&cp);
}

TEST_MAIN()
