/* 新语言执行器（lang_exec）单元测试。
 *
 * 经 lex -> parse -> exec -> IR 渲染走完整前端路径，覆盖作用域与重定义、
 * int64 表达式、#expr/#macro 展开、参数类别、#local 新鲜名、控制流、
 * 上限与错误诊断。普通汇编语句按记号序列渲染，记号之间为单个空格。 */

#include "test.h"

#include "diag.h"
#include "lang_ast.h"
#include "lang_exec.h"
#include "lang_ir.h"
#include "lang_lexer.h"
#include "lang_parser.h"
#include "strutil.h"

#include <string.h>

static Diag g_diag;

/* 文本驻留池：整份单测共用一个，晚于记号/AST/IR 释放（ADR-0037）。 */
static LangPool *g_pool;

static void quiet_sink(void *user, int level, const char *code,
                       const char *file, int line,
                       int col, const char *message) {
    (void)code;
    (void)user;
    (void)level;
    (void)file;
    (void)line;
    (void)col;
    (void)message;
}

/* 执行源码并渲染 IR；失败时 out 仍处于已初始化状态。 */
static bool exec_src(const char *src, const TatumOptions *opt, SBuf *out) {
    LangLexOptions lex_opt;
    LangTokVec     tv;
    LangModule     mod;
    LangIr         ir;
    bool           ok;

    sbuf_init(out);
    lang_lex_options_init(&lex_opt);
    lang_tokvec_init(&tv);
    diag_reset();
    if (!lang_lex("<test>", src, &lex_opt, g_pool, &tv)) {
        lang_tokvec_free(&tv);
        return false;
    }
    if (!lang_parse("<test>", &tv, &mod)) {
        lang_module_free(&mod);
        lang_tokvec_free(&tv);
        return false;
    }
    lang_tokvec_free(&tv);

    lang_ir_init(&ir);
    ok = lang_exec("<test>", &mod, opt, g_pool, &ir);
    if (ok) {
        lang_ir_render(&ir, out);
    }
    lang_ir_free(&ir);
    lang_module_free(&mod);
    return ok;
}

static void exec_ok_opt(const char *src, const TatumOptions *opt,
                        const char *want) {
    SBuf out;
    bool ok = exec_src(src, opt, &out);

    CHECK(ok);
    if (!ok) {
        fprintf(stderr, "  source:\n%s\n", src);
    }
    if (ok) {
        CHECK_STR(out.data ? out.data : "", want);
    }
    sbuf_free(&out);
}

static void exec_ok(const char *src, const char *want) {
    TatumOptions opt;

    memset(&opt, 0, sizeof opt);
    exec_ok_opt(src, &opt, want);
}

static void exec_fail_opt(const char *src, const TatumOptions *opt) {
    SBuf out;
    bool ok = exec_src(src, opt, &out);

    CHECK(!ok);
    if (ok) {
        fprintf(stderr, "  unexpected success:\n%s\n", src);
    }
    CHECK(diag_error_count() == 1);
    sbuf_free(&out);
}

static void exec_fail(const char *src) {
    TatumOptions opt;

    memset(&opt, 0, sizeof opt);
    exec_fail_opt(src, &opt);
}

/* 断言恰好 n 条执行期错误（多错误恢复：一条失败语句只报一条）。 */
static void exec_fail_n(const char *src, int n) {
    TatumOptions opt;
    SBuf         out;

    memset(&opt, 0, sizeof opt);
    CHECK(!exec_src(src, &opt, &out));
    CHECK(diag_error_count() == n);
    sbuf_free(&out);
}

/* 执行源码并保留 IR/AST 供 ADR-0242 展开链池断言使用（调用方释放）。 */
static bool exec_pool_ir(const char *src, LangModule *mod, LangIr *ir) {
    LangLexOptions lex_opt;
    LangTokVec     tv;
    TatumOptions   opt;

    memset(&opt, 0, sizeof opt);
    lang_lex_options_init(&lex_opt);
    lang_tokvec_init(&tv);
    diag_reset();
    if (!lang_lex("<test>", src, &lex_opt, g_pool, &tv)) {
        lang_tokvec_free(&tv);
        return false;
    }
    if (!lang_parse("<test>", &tv, mod)) {
        lang_tokvec_free(&tv);
        return false;
    }
    lang_tokvec_free(&tv);
    lang_ir_init(ir);
    return lang_exec("<test>", mod, &opt, g_pool, ir);
}

/* ADR-0242 D1 / TC-386: 原生 #macro 调用记录结构化展开链池，
 * 嵌套语句共享最内层节点并通过 parent 还原外层调用。 */
static void run_expansion_pool_tests(void) {
    {
        LangModule mod;
        LangIr     ir;
        const char *src = "#macro inner(v) {\n" /* 1 */
                          "    db v\n"          /* 2 */
                          "}\n"                 /* 3 */
                          "#macro outer(x) {\n" /* 4 */
                          "    inner(x)\n"      /* 5 */
                          "}\n"                 /* 6 */
                          "outer(0x42)\n";      /* 7 */
        bool ok = exec_pool_ir(src, &mod, &ir);

        CHECK(ok);
        if (ok) {
            CHECK(ir.n == 1);
            CHECK(ir.exp_pool.n == 2);
            if (ir.n == 1 && ir.exp_pool.n == 2) {
                const LangIrStmt *s = &ir.v[0];
                CHECK(s->exp_id > 0 && (size_t)s->exp_id <= ir.exp_pool.n);
                if (s->exp_id > 0 && (size_t)s->exp_id <= ir.exp_pool.n) {
                    const LangExpNode *in = &ir.exp_pool.v[s->exp_id - 1];
                    CHECK(in->name && strcmp(in->name, "inner") == 0);
                    CHECK(in->call_file && strcmp(in->call_file, "<test>") == 0);
                    CHECK(in->call_line == 5 && in->call_col == 5);
                    CHECK(in->def_file && strcmp(in->def_file, "<test>") == 0);
                    CHECK(in->def_line == 1 && in->def_col == 2);
                    CHECK(in->parent > 0 && (size_t)in->parent <= ir.exp_pool.n);
                    if (in->parent > 0 && (size_t)in->parent <= ir.exp_pool.n) {
                        const LangExpNode *out = &ir.exp_pool.v[in->parent - 1];
                        CHECK(out->name && strcmp(out->name, "outer") == 0);
                        CHECK(out->call_line == 7 && out->call_col == 1);
                        CHECK(out->def_line == 4 && out->def_col == 2);
                        CHECK(out->parent == 0);
                    }
                }
            }
            lang_ir_free(&ir);
            lang_module_free(&mod);
        }
    }
    {
        LangModule mod;
        LangIr     ir;
        const char *src = "#macro emit(v) {\n" /* 1 */
                          "    db v\n"          /* 2 */
                          "}\n"                 /* 3 */
                          "emit(1)\n"           /* 4 */
                          "emit(2)\n";          /* 5 */
        bool ok = exec_pool_ir(src, &mod, &ir);

        CHECK(ok);
        if (ok) {
            CHECK(ir.n == 2);
            CHECK(ir.exp_pool.n == 2);
            if (ir.n == 2 && ir.exp_pool.n == 2) {
                int id0 = ir.v[0].exp_id;
                int id1 = ir.v[1].exp_id;
                CHECK(id0 > 0 && id1 > 0 && id0 != id1);
                if (id0 > 0 && id1 > 0 && (size_t)id0 <= ir.exp_pool.n &&
                    (size_t)id1 <= ir.exp_pool.n) {
                    CHECK(ir.exp_pool.v[id0 - 1].call_line == 4);
                    CHECK(ir.exp_pool.v[id1 - 1].call_line == 5);
                }
            }
            lang_ir_free(&ir);
            lang_module_free(&mod);
        }
    }
    {
        /* #expr 调用不产出 IR 语句，也不进展开链池。 */
        LangModule mod;
        LangIr     ir;
        const char *src = "#expr twice(v: value) = v * 2\n"
                          "#const x = twice(3)\n"
                          "db x\n";
        bool ok = exec_pool_ir(src, &mod, &ir);

        CHECK(ok);
        if (ok) {
            CHECK(ir.n == 1);
            CHECK(ir.exp_pool.n == 0);
            if (ir.n == 1) {
                CHECK(ir.v[0].exp_id == 0);
            }
            lang_ir_free(&ir);
            lang_module_free(&mod);
        }
    }
}

static void run_tests(void) {
    TatumOptions opt;

    g_pool = lang_pool_new();
    diag_init(&g_diag, quiet_sink, NULL);
    diag_bind(&g_diag);

    /* ---------------- 空输入与普通语句 ---------------- */

    exec_ok("", "");
    exec_ok("mov rax, rbx\n", "mov rax , rbx\n");

    /* 普通语句只做记号替换，不解析表达式 */
    exec_ok("#const a = 5\ndb a + 1\n", "db 5 + 1\n");

    /* ---------------- int64 表达式 ---------------- */

    exec_ok("#const a = 2 + 3 * 4\ndb a\n", "db 14\n");
    exec_ok("#const a = ~0x0F & 0xFF\ndb a\n", "db 240\n");
    exec_ok("#const a = -8 >> 1\ndb a\n", "db -4\n");
    exec_ok("#const a = 0xFFFFFFFFFFFFFFFF + 1\ndb a\n", "db 0\n");
    exec_ok("#const a = 7 / 2\ndb a\n", "db 3\n");
    exec_ok("#const a = -7 % 2\ndb a\n", "db -1\n");
    exec_ok("#const a = 1 < 2 == 1\ndb a\n", "db 1\n");
    exec_ok("#const a = !0\ndb a\n", "db 1\n");

    /* 逻辑运算短路：右操作数含除零也不会求值 */
    exec_ok("#const a = 0 && (1 / 0)\n"
            "#const b = 1 || (1 / 0)\n"
            "#const c = a + b\n"
            "db c\n",
            "db 1\n");

    /* ---------------- 作用域、#var 与赋值 ---------------- */

    exec_ok("#var n = 0\n"
            "#while (n < 3) {\n"
            "    db n\n"
            "    n = n + 1\n"
            "}\n",
            "db 0\n"
            "db 1\n"
            "db 2\n");

    exec_ok("#repeat (3) {\n"
            "    db 7\n"
            "}\n",
            "db 7\n"
            "db 7\n"
            "db 7\n");

    /* 内层块可遮蔽外层同名，块结束后恢复外层绑定 */
    exec_ok("#const a = 1\n"
            "#if (1) {\n"
            "    #const a = 2\n"
            "    db a\n"
            "}\n"
            "db a\n",
            "db 2\n"
            "db 1\n");

    /* 每个块每次执行拥有新作用域，循环体内重复定义不冲突 */
    exec_ok("#repeat (2) {\n"
            "    #const t = 1\n"
            "    db t\n"
            "}\n",
            "db 1\n"
            "db 1\n");

    /* ---------------- 大作用域的查找索引（ADR-0035 / TC-036） ----------------
     * 第 17 个绑定起改用开放寻址索引，32 槽按装载因子 0.7 翻倍。三件事必须
     * 与线性扫时逐字相同：跨表查找、同层重定义检测、内层遮蔽与回退。 */
    {
        static char src[4096];
        static char want[2048];
        size_t      so = 0, wo = 0;

        /* 40 个常量：建表（17）→ 翻倍（24 → 64 槽）→ 继续追加 */
        for (int i = 0; i < 40; i++) {
            so += (size_t)snprintf(src + so, sizeof src - so,
                                   "#const K%d = %d\n", i, i * 2);
        }
        for (int i = 0; i < 40; i++) {
            so += (size_t)snprintf(src + so, sizeof src - so, "db K%d\n", i);
            wo += (size_t)snprintf(want + wo, sizeof want - wo, "db %d\n",
                                   i * 2);
        }
        exec_ok(src, want);
    }
    {
        /* 大作用域里内层遮蔽：块内 K0 覆盖全局，出块后回退 */
        static char src[4096];
        size_t      so = 0;

        for (int i = 0; i < 20; i++) {
            so += (size_t)snprintf(src + so, sizeof src - so,
                                   "#const K%d = %d\n", i, i);
        }
        so += (size_t)snprintf(src + so, sizeof src - so,
                               "#if (1) {\n"
                               "    #const K0 = 99\n"
                               "    db K0\n"
                               "}\n"
                               "db K0\n");
        exec_ok(src, "db 99\ndb 0\n");
    }
    {
        /* 大作用域里的重定义仍要报错（索引不能把重复当新项吞掉） */
        static char src[4096];
        size_t      so = 0;

        for (int i = 0; i < 20; i++) {
            so += (size_t)snprintf(src + so, sizeof src - so,
                                   "#const K%d = %d\n", i, i);
        }
        so += (size_t)snprintf(src + so, sizeof src - so,
                               "#const K5 = 100\n");
        exec_fail(src);
    }

    /* ---------------- 控制流 ---------------- */

    exec_ok("#const v = 2\n"
            "#if (v == 1) {\n"
            "    db 1\n"
            "} #elseif (v == 2) {\n"
            "    db 2\n"
            "} #else {\n"
            "    db 3\n"
            "}\n",
            "db 2\n");

    exec_ok("#var i = 0\n"
            "#while (i < 6) {\n"
            "    i = i + 1\n"
            "    #if (i == 2) {\n"
            "        #continue\n"
            "    }\n"
            "    #if (i == 5) {\n"
            "        #break\n"
            "    }\n"
            "    db i\n"
            "}\n",
            "db 1\n"
            "db 3\n"
            "db 4\n");

    exec_ok("#for (i in 0..8 step 3) {\n"
            "    db i\n"
            "}\n",
            "db 0\n"
            "db 3\n"
            "db 6\n");

    exec_ok("#for (x in [a, b]) {\n"
            "    db x\n"
            "}\n",
            "db a\n"
            "db b\n");

    exec_ok("#macro gen(xs...) {\n"
            "    #for (x in xs) {\n"
            "        db x\n"
            "    }\n"
            "}\n"
            "gen(1, 2, 3)\n",
            "db 1\n"
            "db 2\n"
            "db 3\n");

    /* #return 跳出嵌套循环，立即结束宏并跳过其余语句 */
    exec_ok("#macro m() {\n"
            "    #repeat (2) {\n"
            "        #repeat (2) {\n"
            "            db 9\n"
            "            #return\n"
            "        }\n"
            "    }\n"
            "    db 8\n"
            "}\n"
            "m()\n"
            "db 0\n",
            "db 9\n"
            "db 0\n");

    /* ---------------- #expr ---------------- */

    exec_ok("#expr twice(v: value) = v * 2\n"
            "#const x = twice(5) + 1\n"
            "db x\n",
            "db 11\n");

    exec_ok("#expr add(a: value, b: value = 10) = a + b\n"
            "#const x = add(5)\n"
            "db x\n",
            "db 15\n");

    exec_ok("#expr answer() = 42\n"
            "#const x = answer()\n"
            "db x\n",
            "db 42\n");

    /* 后定义的 #expr 覆盖先前的定义 */
    exec_ok("#expr f() = 1\n"
            "#expr f() = 2\n"
            "#const x = f()\n"
            "db x\n",
            "db 2\n");

    exec_ok("#const flag = defined(foo)\n"
            "#var n = 0\n"
            "#const f2 = defined(n)\n"
            "#macro m() {\n"
            "}\n"
            "#const f3 = is_macro(m)\n"
            "#const f4 = defined(m)\n"
            "db flag\n"
            "db f2\n"
            "db f3\n"
            "db f4\n",
            "db 0\n"
            "db 1\n"
            "db 1\n"
            "db 0\n");

    /* #expr 不参与普通语句的求值，标识符按未绑定保持字面 */
    exec_ok("#expr twice(v: value) = v * 2\n"
            "db twice(5)\n",
            "db twice ( 5 )\n");

    /* ---------------- #macro 与参数类别 ---------------- */

    exec_ok("#macro emit2(a, b) {\n"
            "    db a, b\n"
            "}\n"
            "emit2(1, 2)\n",
            "db 1 , 2\n");

    exec_ok("#macro counter(name: ident, init: value) {\n"
            "    name: .word init\n"
            "}\n"
            "counter(my_ctr, 7)\n",
            "my_ctr : . word 7\n");

    exec_ok("#macro emit(s: stmt) {\n"
            "    s\n"
            "}\n"
            "emit(mov rax, 1)\n",
            "mov rax , 1\n");

    exec_ok("#macro dbg(xs...) {\n"
            "    db xs\n"
            "}\n"
            "dbg(1, 2, 3)\n",
            "db 1 , 2 , 3\n");

    /* 后定义的 #macro 覆盖先前的定义 */
    exec_ok("#macro m() {\n"
            "    db 1\n"
            "}\n"
            "#macro m() {\n"
            "    db 2\n"
            "}\n"
            "m()\n",
            "db 2\n");

    /* 未定义的名字加括号不是宏调用，按普通语句输出 */
    exec_ok("nope(1)\n", "nope ( 1 )\n");

    /* ---------------- 卫生与遮蔽 ---------------- */

    /* 宏帧的父作用域是全局作用域，看不到调用点所在块的局部绑定 */
    exec_ok("#const n = 1\n"
            "#macro show() {\n"
            "    db n\n"
            "}\n"
            "#if (1) {\n"
            "    #const n = 2\n"
            "    show()\n"
            "}\n",
            "db 1\n");

    /* 形参遮蔽全局同名绑定 */
    exec_ok("#const n = 1\n"
            "#macro m(n) {\n"
            "    db n\n"
            "}\n"
            "m(5)\n",
            "db 5\n");

    /* ---------------- #local ---------------- */

    /* 每个声明点在每次展开时获得独立新鲜名 */
    exec_ok("#macro ret_zero() {\n"
            "    #local done\n"
            "    cmp rax, 0\n"
            "    jne done\n"
            "    xor rax, rax\n"
            "done:\n"
            "}\n"
            "ret_zero()\n"
            "ret_zero()\n",
            "cmp rax , 0\n"
            "jne ..@1.done\n"
            "xor rax , rax\n"
            "..@1.done :\n"
            "cmp rax , 0\n"
            "jne ..@2.done\n"
            "xor rax , rax\n"
            "..@2.done :\n");

    /* 同一展开内循环多轮执行，新鲜名保持不变 */
    exec_ok("#macro m() {\n"
            "    #repeat (2) {\n"
            "        #local t\n"
            "        db t\n"
            "    }\n"
            "}\n"
            "m()\n",
            "db ..@1.t\n"
            "db ..@1.t\n");

    /* ---------------- 错误路径 ---------------- */

    exec_fail("#const a = 1\n#const a = 2\n");
    exec_fail("#if (1) {\n    #const a = 1\n    #const a = 2\n}\n");
    exec_fail("#const a = 1\na = 2\n");
    exec_fail("a = 2\n");
    exec_fail("#break\n");
    exec_fail("#continue\n");
    exec_fail("#return\n");
    exec_fail("#local t\n");

    exec_fail("#macro outer() {\n"
              "    #macro inner() {\n"
              "    }\n"
              "}\n"
              "outer()\n");

    exec_fail("#macro m(a) {\n"
              "    #local a\n"
              "    db a\n"
              "}\n");
    exec_fail("#macro m() {\n"
              "    #local a\n"
              "    #local a\n"
              "}\n");
    exec_fail("#macro m() {\n"
              "    db t\n"
              "    #local t\n"
              "}\n");
    exec_fail("#macro m() {\n"
              "    #if (1) {\n"
              "        #local t\n"
              "        db t\n"
              "    }\n"
              "    db t\n"
              "}\n");

    exec_fail("#macro m(a, b) {\n"
              "    db a\n"
              "}\n"
              "m(1)\n");
    exec_fail("#macro m(a, b) {\n"
              "    db a\n"
              "}\n"
              "m(1, 2, 3)\n");
    exec_fail("#macro m(a, xs...) {\n"
              "    db a\n"
              "}\n"
              "m()\n");

    exec_fail("#macro emit(s: stmt) {\n"
              "    s\n"
              "}\n"
              "emit(mov rax; mov rbx)\n");
    exec_fail("#macro counter(name: ident) {\n"
              "    db name\n"
              "}\n"
              "counter([rbp - 8])\n");

    exec_fail("#const x = nope(1)\n");
    exec_fail("#expr f(a: value) = a\n#const x = f()\n");
    exec_fail("#expr f(xs...) = 1\n#const x = f(1)\n");

    exec_fail("#const x = 1 / 0\n");
    exec_fail("#const x = 0x8000000000000000 / -1\n");
    exec_fail("#const x = 1 << 64\n");
    exec_fail("#const x = 0x10000000000000000\n");
    exec_fail("#const x = \"abc\"\n");

    exec_fail("#repeat (-1) {\n    db 0\n}\n");
    exec_fail("#for (i in 0..4 step 0) {\n    db i\n}\n");

    /* 上限：max_rep 同时约束 repeat 与 while */
    memset(&opt, 0, sizeof opt);
    opt.max_rep = 3;
    exec_fail_opt("#repeat (4) {\n    db 0\n}\n", &opt);
    exec_fail_opt("#var n = 0\n#while (1) {\n    n = n + 1\n}\n", &opt);

    /* 上限：max_depth 约束递归展开 */
    memset(&opt, 0, sizeof opt);
    opt.max_depth = 2;
    exec_fail_opt("#macro r() {\n    r()\n}\nr()\n", &opt);

    /* 恢复（ADR-0039 D4）：三处宏元数错误各报一条；紧跟其后的第四条失败
     * 语句也被执行到（否则只有三条）——证明失败没有中断列表遍历 */
    exec_fail_n("#macro m(a) {\n    db a\n}\n"
                "m(1, 2)\nm(3, 4)\nm(5, 6)\nx = 1\n", 4);

    /* #include error paths (ADR-0241 D1 / TC-384) */
    exec_fail("#include \"\"\n");
    exec_fail("#include \"definitely_missing_tc384.tasm\"\n");

    /* ADR-0242 D1 / TC-386 expansion-chain pool */
    run_expansion_pool_tests();

    diag_reset();
    lang_pool_free(g_pool);
    g_pool = NULL;
}

TEST_MAIN()
