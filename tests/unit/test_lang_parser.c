/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "test.h"

#include "diag.h"
#include "lang_ast.h"
#include "lang_lexer.h"
#include "lang_parser.h"
#include "strutil.h"

static Diag g_diag;

/* Last error diagnostic captured for red-phase assertions (ADR-0243 D4). */
static char g_err_code[8];
static char g_err_msg[256];
static int g_err_line;
static int g_err_col;

static void quiet_sink(void *user, int level, const char *code,
                       const char *file, int line,
                       int col, const char *message) {
    (void)user;
    (void)file;
    if (level != DIAG_ERROR) {
        return;
    }
    snprintf(g_err_code, sizeof g_err_code, "%s", code ? code : "");
    snprintf(g_err_msg, sizeof g_err_msg, "%s", message ? message : "");
    g_err_line = line;
    g_err_col = col;
}

/* 文本驻留池：整份单测共用一个，晚于所有 AST 释放（ADR-0037）。 */
static LangPool *g_pool;

/* 词法成功后解析；解析失败时返回空模块并由 CHECK 报错。 */
static LangModule parse_ok(const char *src) {
    LangLexOptions opt;
    LangTokVec     tv;
    LangModule     m;

    lang_lex_options_init(&opt);
    lang_tokvec_init(&tv);
    CHECK(lang_lex("<test>", src, &opt, g_pool, &tv));
    diag_reset();
    CHECK(lang_parse("<test>", &tv, &m));
    lang_tokvec_free(&tv);
    return m;
}

/* 断言源码产生且只产生一个语法错误。 */
static void check_parse_fail(const char *src) {
    LangLexOptions opt;
    LangTokVec     tv;
    LangModule     m;

    lang_lex_options_init(&opt);
    lang_tokvec_init(&tv);
    CHECK(lang_lex("<test>", src, &opt, g_pool, &tv));
    diag_reset();
    CHECK(!lang_parse("<test>", &tv, &m));
    CHECK(diag_error_count() == 1);
    lang_module_free(&m);
    lang_tokvec_free(&tv);
    diag_reset();
}

/* Assert one parse error with exact code, message, and source position. */
static void check_parse_fail_code(const char *src, const char *code,
                                  int line, int col, const char *msg) {
    LangLexOptions opt;
    LangTokVec     tv;
    LangModule     m;

    memset(g_err_code, 0, sizeof g_err_code);
    memset(g_err_msg, 0, sizeof g_err_msg);
    g_err_line = 0;
    g_err_col = 0;
    lang_lex_options_init(&opt);
    lang_tokvec_init(&tv);
    CHECK(lang_lex("<test>", src, &opt, g_pool, &tv));
    diag_reset();
    CHECK(!lang_parse("<test>", &tv, &m));
    CHECK(diag_error_count() == 1);
    CHECK_STR(g_err_code, code);
    CHECK_I64(g_err_line, line);
    CHECK_I64(g_err_col, col);
    CHECK_STR(g_err_msg, msg);
    lang_module_free(&m);
    lang_tokvec_free(&tv);
    diag_reset();
}

/* 把表达式渲染为规范文本，便于整体比较结构。 */
static void render_expr(const LangExpr *e, SBuf *b) {
    switch (e->kind) {
    case LANG_EXPR_NUMBER:
    case LANG_EXPR_FLOAT:
    case LANG_EXPR_STRING:
    case LANG_EXPR_IDENT:
        sbuf_puts(b, e->u.text);
        break;
    case LANG_EXPR_CURRENT:
        sbuf_puts(b, "$");
        break;
    case LANG_EXPR_SECBASE:
        sbuf_puts(b, "$$");
        break;
    case LANG_EXPR_WRT:
        sbuf_puts(b, "(wrt ");
        sbuf_puts(b, e->u.wrt.special);
        sbuf_putc(b, ' ');
        render_expr(e->u.wrt.expr, b);
        sbuf_putc(b, ')');
        break;
    case LANG_EXPR_MEMBER:
        render_expr(e->u.member.base, b);
        sbuf_putc(b, '.');
        sbuf_puts(b, e->u.member.field);
        break;
    case LANG_EXPR_CALL:
        if (e->u.call.ns) {
            sbuf_puts(b, e->u.call.ns);
            sbuf_puts(b, "::");
        }
        sbuf_puts(b, e->u.call.name);
        sbuf_putc(b, '(');
        for (size_t i = 0; i < e->u.call.n_args; i++) {
            if (i) {
                sbuf_putc(b, ',');
            }
            render_expr(e->u.call.args[i], b);
        }
        sbuf_putc(b, ')');
        break;
    case LANG_EXPR_SCOPE:
        if (e->u.scope.ns) {
            sbuf_puts(b, e->u.scope.ns);
            sbuf_puts(b, "::");
        }
        sbuf_puts(b, e->u.scope.name);
        break;
    case LANG_EXPR_UNARY:
        sbuf_putc(b, '(');
        sbuf_puts(b, e->u.unary.op);
        sbuf_putc(b, ' ');
        render_expr(e->u.unary.operand, b);
        sbuf_putc(b, ')');
        break;
    case LANG_EXPR_BINARY:
        sbuf_putc(b, '(');
        sbuf_puts(b, e->u.binary.op);
        sbuf_putc(b, ' ');
        render_expr(e->u.binary.lhs, b);
        sbuf_putc(b, ' ');
        render_expr(e->u.binary.rhs, b);
        sbuf_putc(b, ')');
        break;
    }
}

static void check_expr(const LangExpr *e, const char *want) {
    SBuf b;

    sbuf_init(&b);
    render_expr(e, &b);
    CHECK_STR(b.data ? b.data : "", want);
    sbuf_free(&b);
}

static void check_raw(const LangStmt *s, size_t n, const char *first,
                      const char *last) {
    CHECK(s->kind == LANG_STMT_RAW);
    CHECK(s->u.raw.n == n);
    if (s->u.raw.n == n && n > 0) {
        CHECK_STR(s->u.raw.v[0].text, first);
        CHECK_STR(s->u.raw.v[n - 1].text, last);
    }
}

static void run_tests(void) {
    LangModule m;

    g_pool = lang_pool_new();

    diag_init(&g_diag, quiet_sink, NULL);
    diag_bind(&g_diag);

    /* 空输入与只有分隔符的输入不产生语句 */
    m = parse_ok("");
    CHECK(m.n == 0);
    lang_module_free(&m);

    m = parse_ok("\n\n;;\n");
    CHECK(m.n == 0);
    lang_module_free(&m);

    /* 普通语句：RAW 记号序列，以换行 / ';' 结束 */
    m = parse_ok("mov rax, 1\ndb 2; nop\n");
    CHECK(m.n == 3);
    check_raw(m.v[0], 4, "mov", "1");
    check_raw(m.v[1], 2, "db", "2");
    check_raw(m.v[2], 1, "nop", "nop");
    lang_module_free(&m);

    /* 分组内的 ';' 不结束普通语句（交给调用点按 stmt 实参校验） */
    m = parse_ok("emit(mov rax; mov rbx)\n");
    CHECK(m.n == 1);
    check_raw(m.v[0], 8, "emit", ")");
    lang_module_free(&m);

    /* 源位置来自语句首记号 */
    m = parse_ok("nop\n  hlt\n");
    CHECK(m.v[1]->line == 2);
    CHECK(m.v[1]->col == 3);
    lang_module_free(&m);

    /* #const 与 #var；赋值语句以 IDENT '=' 识别，'==' 仍是普通语句 */
    m = parse_ok("#const x = 1\n#var n = 0\nn = n + 1\nn == 1\n");
    CHECK(m.n == 4);
    CHECK(m.v[0]->kind == LANG_STMT_CONST);
    CHECK_STR(m.v[0]->u.binding.name, "x");
    check_expr(m.v[0]->u.binding.value, "1");
    CHECK(m.v[1]->kind == LANG_STMT_VAR);
    CHECK_STR(m.v[1]->u.binding.name, "n");
    CHECK(m.v[2]->kind == LANG_STMT_ASSIGN);
    CHECK_STR(m.v[2]->u.binding.name, "n");
    check_expr(m.v[2]->u.binding.value, "(+ n 1)");
    check_raw(m.v[3], 3, "n", "1");
    lang_module_free(&m);

    /* 表达式优先级与结合性 */
    m = parse_ok("#const x = 1 + 2 * 3\n");
    check_expr(m.v[0]->u.binding.value, "(+ 1 (* 2 3))");
    lang_module_free(&m);

    m = parse_ok("#const x = 1 - 2 - 3\n");
    check_expr(m.v[0]->u.binding.value, "(- (- 1 2) 3)");
    lang_module_free(&m);

    m = parse_ok("#const x = (1 + 2) * 3\n");
    check_expr(m.v[0]->u.binding.value, "(* (+ 1 2) 3)");
    lang_module_free(&m);

    m = parse_ok("#const x = 1 | 2 ^ 3 & 4\n");
    check_expr(m.v[0]->u.binding.value, "(| 1 (^ 2 (& 3 4)))");
    lang_module_free(&m);

    m = parse_ok("#const x = a == b || c != d\n");
    check_expr(m.v[0]->u.binding.value, "(|| (== a b) (!= c d))");
    lang_module_free(&m);

    m = parse_ok("#const x = 1 << 2 + 3\n");
    check_expr(m.v[0]->u.binding.value, "(<< 1 (+ 2 3))");
    lang_module_free(&m);

    m = parse_ok("#const x = a < b && c >= d\n");
    check_expr(m.v[0]->u.binding.value, "(&& (< a b) (>= c d))");
    lang_module_free(&m);

    m = parse_ok("#const x = -a * !b\n");
    check_expr(m.v[0]->u.binding.value, "(* (- a) (! b))");
    lang_module_free(&m);

    m = parse_ok("#const x = ~a + +b\n");
    check_expr(m.v[0]->u.binding.value, "(+ (~ a) (+ b))");
    lang_module_free(&m);

    /* 调用：零参必须写 ()，普通标识符不是调用 */
    m = parse_ok("#const a = f\n#const b = f()\n#const c = f(1, g(2), \"s\")\n");
    CHECK(m.v[0]->u.binding.value->kind == LANG_EXPR_IDENT);
    check_expr(m.v[0]->u.binding.value, "f");
    CHECK(m.v[1]->u.binding.value->kind == LANG_EXPR_CALL);
    CHECK(m.v[1]->u.binding.value->u.call.n_args == 0);
    check_expr(m.v[2]->u.binding.value, "f(1,g(2),\"s\")");
    lang_module_free(&m);

    m = parse_ok("#const x = align_up(v, 8) * 2\n");
    check_expr(m.v[0]->u.binding.value, "(* align_up(v,8) 2)");
    lang_module_free(&m);

    /* #local */
    m = parse_ok("#local a, b\n");
    CHECK(m.v[0]->kind == LANG_STMT_LOCAL);
    CHECK(m.v[0]->u.local.n_names == 2);
    CHECK_STR(m.v[0]->u.local.names[0], "a");
    CHECK_STR(m.v[0]->u.local.names[1], "b");
    lang_module_free(&m);

    /* #expr：参数类别、默认值与零参 */
    m = parse_ok("#expr f() = 1\n");
    CHECK(m.v[0]->kind == LANG_STMT_EXPR_DEF);
    CHECK_STR(m.v[0]->u.expr_def.name, "f");
    CHECK(m.v[0]->u.expr_def.n_params == 0);
    check_expr(m.v[0]->u.expr_def.value, "1");
    lang_module_free(&m);

    m = parse_ok("#expr align_up(v: value, a: value) = ((v) + (a) - 1)\n");
    CHECK(m.v[0]->u.expr_def.n_params == 2);
    CHECK_STR(m.v[0]->u.expr_def.params[0].name, "v");
    CHECK(m.v[0]->u.expr_def.params[0].cls == LANG_PARAM_VALUE);
    CHECK(m.v[0]->u.expr_def.params[1].cls == LANG_PARAM_VALUE);
    check_expr(m.v[0]->u.expr_def.value, "(- (+ v a) 1)");
    lang_module_free(&m);

    /* #macro：参数默认值必须位于尾部、变参必须最后 */
    m = parse_ok("#macro m(a, b: ident, c: value = 1 + 2, rest...) {\n"
                 "    mov a, b\n"
                 "#local tmp\n"
                 "}\n");
    CHECK(m.v[0]->kind == LANG_STMT_MACRO_DEF);
    CHECK_STR(m.v[0]->u.macro_def.name, "m");
    CHECK(m.v[0]->u.macro_def.n_params == 4);
    CHECK_STR(m.v[0]->u.macro_def.params[0].name, "a");
    CHECK(m.v[0]->u.macro_def.params[0].cls == LANG_PARAM_TOKENS);
    CHECK(m.v[0]->u.macro_def.params[0].n_defaults == 0);
    CHECK(m.v[0]->u.macro_def.params[1].cls == LANG_PARAM_IDENT);
    CHECK(m.v[0]->u.macro_def.params[2].cls == LANG_PARAM_VALUE);
    CHECK(m.v[0]->u.macro_def.params[2].n_defaults == 3);
    CHECK_STR(m.v[0]->u.macro_def.params[2].defaults[0].text, "1");
    CHECK(m.v[0]->u.macro_def.params[3].variadic);
    CHECK(m.v[0]->u.macro_def.body.n == 2);
    check_raw(m.v[0]->u.macro_def.body.v[0], 4, "mov", "b");
    CHECK(m.v[0]->u.macro_def.body.v[1]->kind == LANG_STMT_LOCAL);
    lang_module_free(&m);

    m = parse_ok("#macro empty() {}\n");
    CHECK(m.v[0]->u.macro_def.n_params == 0);
    CHECK(m.v[0]->u.macro_def.body.n == 0);
    lang_module_free(&m);

    /* #if / #elseif / #else：#elseif 是 else 体中的嵌套 IF */
    m = parse_ok("#if (a) {\n"
                 "    nop\n"
                 "} #elseif (b) {\n"
                 "    hlt\n"
                 "} #else {\n"
                 "    ret\n"
                 "}\n");
    CHECK(m.n == 1);
    CHECK(m.v[0]->kind == LANG_STMT_IF);
    check_expr(m.v[0]->u.if_stmt.cond, "a");
    CHECK(m.v[0]->u.if_stmt.then_body.n == 1);
    CHECK(m.v[0]->u.if_stmt.else_body.n == 1);
    CHECK(m.v[0]->u.if_stmt.else_body.v[0]->kind == LANG_STMT_IF);
    check_expr(m.v[0]->u.if_stmt.else_body.v[0]->u.if_stmt.cond, "b");
    check_raw(m.v[0]->u.if_stmt.else_body.v[0]->u.if_stmt.then_body.v[0], 1,
              "hlt", "hlt");
    check_raw(m.v[0]->u.if_stmt.else_body.v[0]->u.if_stmt.else_body.v[0], 1,
              "ret", "ret");
    lang_module_free(&m);

    /* 头部与 '{' 之间、'}' 与 #elseif/#else 之间允许换行 */
    m = parse_ok("#if (a)\n{\n    nop\n}\n#else\n{\n    hlt\n}\n");
    CHECK(m.v[0]->u.if_stmt.then_body.n == 1);
    CHECK(m.v[0]->u.if_stmt.else_body.n == 1);
    lang_module_free(&m);

    /* #while / #repeat */
    m = parse_ok("#while (n < 8) {\n    n = n + 1\n}\n#repeat (3) {\n    nop\n}\n");
    CHECK(m.v[0]->kind == LANG_STMT_WHILE);
    check_expr(m.v[0]->u.while_stmt.cond, "(< n 8)");
    CHECK(m.v[0]->u.while_stmt.body.n == 1);
    CHECK(m.v[0]->u.while_stmt.body.v[0]->kind == LANG_STMT_ASSIGN);
    CHECK(m.v[1]->kind == LANG_STMT_REPEAT);
    check_expr(m.v[1]->u.repeat_stmt.count, "3");
    CHECK(m.v[1]->u.repeat_stmt.body.n == 1);
    lang_module_free(&m);

    /* #for：列表、范围（含 step）与表达式序列 */
    m = parse_ok("#for (i in [a, b, c]) {\n    db i\n}\n"
                 "#for (j in 0..8 step 2) {\n    db j\n}\n"
                 "#for (k in xs) {\n    db k\n}\n");
    CHECK(m.v[0]->kind == LANG_STMT_FOR);
    CHECK_STR(m.v[0]->u.for_stmt.var, "i");
    CHECK(m.v[0]->u.for_stmt.seq.kind == LANG_SEQ_LIST);
    CHECK(m.v[0]->u.for_stmt.seq.n_elems == 3);
    CHECK_STR(m.v[0]->u.for_stmt.seq.elems[1].v[0].text, "b");
    CHECK(m.v[0]->u.for_stmt.body.n == 1);
    CHECK(m.v[1]->u.for_stmt.seq.kind == LANG_SEQ_RANGE);
    check_expr(m.v[1]->u.for_stmt.seq.start, "0");
    check_expr(m.v[1]->u.for_stmt.seq.stop, "8");
    check_expr(m.v[1]->u.for_stmt.seq.step, "2");
    CHECK(m.v[2]->u.for_stmt.seq.kind == LANG_SEQ_SOURCE);
    check_expr(m.v[2]->u.for_stmt.seq.source, "xs");
    lang_module_free(&m);

    m = parse_ok("#for (i in []) {\n}\n#for (j in 8..0) {\n}\n");
    CHECK(m.v[0]->u.for_stmt.seq.kind == LANG_SEQ_LIST);
    CHECK(m.v[0]->u.for_stmt.seq.n_elems == 0);
    CHECK(m.v[1]->u.for_stmt.seq.step == NULL);
    lang_module_free(&m);

    /* 跳转语句；#return 不带值 */
    m = parse_ok("#while (1) {\n#break\n#continue\n}\n#macro m() {\n#return\n}\n");
    CHECK(m.v[0]->u.while_stmt.body.v[0]->kind == LANG_STMT_BREAK);
    CHECK(m.v[0]->u.while_stmt.body.v[1]->kind == LANG_STMT_CONTINUE);
    CHECK(m.v[1]->u.macro_def.body.v[0]->kind == LANG_STMT_RETURN);
    lang_module_free(&m);

    /* 语法错误 */
    check_parse_fail("#bogus x\n");
    check_parse_fail("#const x 1\n");
    check_parse_fail("#const x = \n");
    check_parse_fail("#return 1\n");
    check_parse_fail("#local\n");
    check_parse_fail("#local a b\n");
    check_parse_fail("#expr f = 1\n");
    check_parse_fail("#macro m(a = 1, b) {\n}\n");
    check_parse_fail("#macro m(a..., b) {\n}\n");
    check_parse_fail("#macro m(a...: value) {\n}\n");
    check_parse_fail("#macro m(a... = 1) {\n}\n");
    check_parse_fail("#if a {\n}\n");
    check_parse_fail("#if (a) {\n    nop\n");
    check_parse_fail("#else {\n}\n");
    check_parse_fail("#for (i 0..8) {\n}\n");
    check_parse_fail("#for (i in 0..) {\n}\n");
    check_parse_fail("#for (i in 0..8 step) {\n}\n");
    check_parse_fail("#for (i in [a,]) {\n}\n");
    check_parse_fail("{ nop\n");
    check_parse_fail("}\n");
    check_parse_fail("#const x = f(1,)\n");

    /* 恢复（ADR-0039 D3）：多条失败语句各报一条，好语句仍进 AST。
     * 三条失败语句分处三行，中间夹两条合法 db；失败语句整条丢弃，
     * 所以 AST 里只剩那两条 db——结构自洽是「层间不级联」的前提。 */
    {
        LangLexOptions opt;
        LangTokVec     tv;
        LangModule     mod;

        lang_lex_options_init(&opt);
        lang_tokvec_init(&tv);
        CHECK(lang_lex("<test>", "#bogus 1\ndb 1\n#const = 5\ndb 2\n#expr\n",
                       &opt, g_pool, &tv));
        diag_reset();
        CHECK(!lang_parse("<test>", &tv, &mod));
        CHECK(diag_error_count() == 3);
        CHECK(mod.n == 2);
        lang_module_free(&mod);
        lang_tokvec_free(&tv);
        diag_reset();
    }

    /* 同步必须前进：坏语句的残余记号被跳过，下一条好语句照常进 AST */
    {
        LangLexOptions opt;
        LangTokVec     tv;
        LangModule     mod2;

        lang_lex_options_init(&opt);
        lang_tokvec_init(&tv);
        CHECK(lang_lex("<test>", "#const = 5 6 7\ndb 1\n", &opt, g_pool, &tv));
        diag_reset();
        CHECK(!lang_parse("<test>", &tv, &mod2));
        CHECK(diag_error_count() == 1);
        CHECK(mod2.n == 1);
        lang_module_free(&mod2);
        lang_tokvec_free(&tv);
        diag_reset();
    }

    /* #include directive (ADR-0241 D1 / TC-384) */
    {
        LangModule inc_mod = parse_ok("#include \"defs.asm\"\n");
        CHECK(inc_mod.n == 1);
        CHECK(inc_mod.v[0]->kind == LANG_STMT_INCLUDE);
        CHECK(strcmp(inc_mod.v[0]->u.include.path, "\"defs.asm\"") == 0);
        lang_module_free(&inc_mod);
    }
    check_parse_fail("#include\n");
    check_parse_fail("#include defs.asm\n");
    check_parse_fail("#include 'defs.asm'\n");
    check_parse_fail("#include `defs.asm`\n");
    check_parse_fail("#include \"defs.asm\" extra\n");

    /* #import directive (ADR-0241 D3.1 / TC-385) */
    {
        LangModule imp = parse_ok("#import \"os.asm\"\n");
        CHECK(imp.n == 1);
        CHECK(imp.v[0]->kind == LANG_STMT_IMPORT);
        CHECK_STR(imp.v[0]->u.import.path, "\"os.asm\"");
        CHECK(imp.v[0]->u.import.alias == NULL);
        lang_module_free(&imp);

        LangModule imp_alias = parse_ok("#import \"os.asm\" as os\n");
        CHECK(imp_alias.n == 1);
        CHECK(imp_alias.v[0]->kind == LANG_STMT_IMPORT);
        CHECK_STR(imp_alias.v[0]->u.import.path, "\"os.asm\"");
        CHECK_STR(imp_alias.v[0]->u.import.alias, "os");
        lang_module_free(&imp_alias);
    }
    check_parse_fail("#import\n");
    check_parse_fail("#import os.asm\n");
    check_parse_fail("#import 'os.asm'\n");
    check_parse_fail("#import `os.asm`\n");
    check_parse_fail("#import \"os.asm\" as\n");
    check_parse_fail("#import \"os.asm\" as 1\n");
    check_parse_fail("#import \"os.asm\" as os extra\n");
    check_parse_fail("#import \"os.asm\" extra\n");

    /* Qualified expressions: alias::NAME and alias::f(...) (ADR-0241 D3.3) */
    {
        LangModule q = parse_ok("#const x = os::VAL + 1\n");
        CHECK(q.n == 1);
        CHECK(q.v[0]->kind == LANG_STMT_CONST);
        check_expr(q.v[0]->u.binding.value, "(+ os::VAL 1)");
        lang_module_free(&q);

        LangModule qc = parse_ok("#const x = os::add(1, 2)\n");
        CHECK(qc.n == 1);
        check_expr(qc.v[0]->u.binding.value, "os::add(1,2)");
        lang_module_free(&qc);
    }
    check_parse_fail("#const x = os::\n");
    check_parse_fail("#const x = ::VAL\n");

    /* Operand parameter categories (ADR-0243 D1 / TC-387). */
    m = parse_ok("#macro ops(r: reg, m: mem, i: imm) {\n"
                 "    mov r, m\n"
                 "    db i\n"
                 "}\n");
    CHECK(m.n == 1);
    if (m.n == 1 && m.v[0]->kind == LANG_STMT_MACRO_DEF) {
        CHECK(m.v[0]->u.macro_def.n_params == 3);
        CHECK(m.v[0]->u.macro_def.params[0].cls == LANG_PARAM_REG);
        CHECK(m.v[0]->u.macro_def.params[1].cls == LANG_PARAM_MEM);
        CHECK(m.v[0]->u.macro_def.params[2].cls == LANG_PARAM_IMM);
        CHECK(m.v[0]->u.macro_def.params[0].n_defaults == 0);
    }
    lang_module_free(&m);

    m = parse_ok("#macro ops2(r: reg = rax, m: mem = [rbp], i: imm = 0) {}\n");
    CHECK(m.n == 1);
    if (m.n == 1 && m.v[0]->kind == LANG_STMT_MACRO_DEF) {
        CHECK(m.v[0]->u.macro_def.n_params == 3);
        CHECK(m.v[0]->u.macro_def.params[0].n_defaults == 1);
        CHECK_STR(m.v[0]->u.macro_def.params[0].defaults[0].text, "rax");
        CHECK(m.v[0]->u.macro_def.params[1].n_defaults == 3);
        CHECK_STR(m.v[0]->u.macro_def.params[1].defaults[0].text, "[");
        CHECK_STR(m.v[0]->u.macro_def.params[1].defaults[1].text, "rbp");
        CHECK_STR(m.v[0]->u.macro_def.params[1].defaults[2].text, "]");
        CHECK(m.v[0]->u.macro_def.params[2].n_defaults == 1);
        CHECK_STR(m.v[0]->u.macro_def.params[2].defaults[0].text, "0");
    }
    lang_module_free(&m);

    /* PA026: operand classes are macro-only and rejected on #expr definitions. */
    check_parse_fail_code("#expr bad(v: reg) = v\n", "PA026", 1, 14,
                          "operand parameter class 'reg' is only allowed on #macro");
    check_parse_fail_code("#expr bad(v: mem) = v\n", "PA026", 1, 14,
                          "operand parameter class 'mem' is only allowed on #macro");
    check_parse_fail_code("#expr bad(v: imm) = v\n", "PA026", 1, 14,
                          "operand parameter class 'imm' is only allowed on #macro");

    /* Predicate calls capture raw operand tokens (ADR-0243 D3). */
    m = parse_ok("#const a = is_reg(rax)\n"
                 "#const b = is_mem([rbp - 8])\n"
                 "#const c = is_imm(sym + (1 << 2))\n"
                 "#const d = is_reg()\n");
    CHECK(m.n == 4);
    if (m.n == 4) {
        const LangExpr *e0 = m.v[0]->u.binding.value;
        const LangExpr *e1 = m.v[1]->u.binding.value;
        const LangExpr *e2 = m.v[2]->u.binding.value;
        const LangExpr *e3 = m.v[3]->u.binding.value;

        CHECK(e0->kind == LANG_EXPR_CALL);
        CHECK_STR(e0->u.call.name, "is_reg");
        CHECK(e0->u.call.ns == NULL);
        CHECK(e0->u.call.n_args == 0);
        CHECK(e0->u.call.n_raw == 1);
        if (e0->u.call.n_raw == 1) {
            CHECK_STR(e0->u.call.raw[0].text, "rax");
        }

        CHECK(e1->kind == LANG_EXPR_CALL);
        CHECK_STR(e1->u.call.name, "is_mem");
        CHECK(e1->u.call.n_args == 0);
        CHECK(e1->u.call.n_raw == 5);
        if (e1->u.call.n_raw == 5) {
            CHECK_STR(e1->u.call.raw[0].text, "[");
            CHECK_STR(e1->u.call.raw[1].text, "rbp");
            CHECK_STR(e1->u.call.raw[2].text, "-");
            CHECK_STR(e1->u.call.raw[3].text, "8");
            CHECK_STR(e1->u.call.raw[4].text, "]");
        }

        CHECK(e2->kind == LANG_EXPR_CALL);
        CHECK_STR(e2->u.call.name, "is_imm");
        CHECK(e2->u.call.n_args == 0);
        CHECK(e2->u.call.n_raw == 7);
        if (e2->u.call.n_raw == 7) {
            CHECK_STR(e2->u.call.raw[0].text, "sym");
            CHECK_STR(e2->u.call.raw[1].text, "+");
            CHECK_STR(e2->u.call.raw[2].text, "(");
            CHECK_STR(e2->u.call.raw[3].text, "1");
            CHECK_STR(e2->u.call.raw[4].text, "<<");
            CHECK_STR(e2->u.call.raw[5].text, "2");
            CHECK_STR(e2->u.call.raw[6].text, ")");
        }

        CHECK(e3->kind == LANG_EXPR_CALL);
        CHECK_STR(e3->u.call.name, "is_reg");
        CHECK(e3->u.call.n_args == 0);
        CHECK(e3->u.call.n_raw == 0);
    }
    lang_module_free(&m);

    /* TC-400 / ADR-0250 D1: Tier A names are recognized at parse time.
     * Raw-operand builtins capture the token slice like ADR-0243 predicates;
     * has_isa keeps its string argument as a normal expression argument. */
    m = parse_ok("#const a = op_size(rax)\n"
                 "#const b = reg_class(xmm0)\n"
                 "#const c = reg_id(rax)\n"
                 "#const d = is_label(foo)\n"
                 "#const e = has_isa(\"avx2\")\n"
                 "#const f = __FILE__\n");
    CHECK(m.n == 6);
    if (m.n == 6) {
        const LangExpr *e0 = m.v[0]->u.binding.value;
        const LangExpr *e1 = m.v[1]->u.binding.value;
        const LangExpr *e2 = m.v[2]->u.binding.value;
        const LangExpr *e3 = m.v[3]->u.binding.value;
        const LangExpr *e4 = m.v[4]->u.binding.value;
        const LangExpr *e5 = m.v[5]->u.binding.value;

        CHECK(e0->kind == LANG_EXPR_CALL);
        CHECK_STR(e0->u.call.name, "op_size");
        CHECK(e0->u.call.n_args == 0 && e0->u.call.n_raw == 1);
        if (e0->u.call.n_raw == 1) {
            CHECK_STR(e0->u.call.raw[0].text, "rax");
        }

        CHECK(e1->kind == LANG_EXPR_CALL);
        CHECK_STR(e1->u.call.name, "reg_class");
        CHECK(e1->u.call.n_args == 0 && e1->u.call.n_raw == 1);

        CHECK(e2->kind == LANG_EXPR_CALL);
        CHECK_STR(e2->u.call.name, "reg_id");
        CHECK(e2->u.call.n_args == 0 && e2->u.call.n_raw == 1);

        CHECK(e3->kind == LANG_EXPR_CALL);
        CHECK_STR(e3->u.call.name, "is_label");
        CHECK(e3->u.call.n_args == 0 && e3->u.call.n_raw == 1);

        CHECK(e4->kind == LANG_EXPR_CALL);
        CHECK_STR(e4->u.call.name, "has_isa");
        CHECK(e4->u.call.n_args == 1);
        if (e4->u.call.n_args == 1) {
            CHECK(e4->u.call.args[0]->kind == LANG_EXPR_STRING);
            CHECK_STR(e4->u.call.args[0]->u.text, "\"avx2\"");
        }

        /* @-prefixed constants are identifiers at parse time; the executor
         * assigns their values in ADR-0250 Tier A. */
        CHECK(e5->kind == LANG_EXPR_IDENT);
        CHECK_STR(e5->u.text, "__FILE__");
    }
    lang_module_free(&m);

    lang_pool_free(g_pool);
    g_pool = NULL;
}

TEST_MAIN()
