#include "test.h"

#include "lexer.h"

/* 对一行做词法分析，返回记号数（失败返回 -1） */
static int lex(const char *src, TokVec *tv) {
    return lex_line("<test>", 1, src, '%', tv) ? (int)tv->n : -1;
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
