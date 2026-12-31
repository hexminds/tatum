/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* NASM 测试套件移植用例（宏 / 预处理器分类）
 *
 * 用例源自 NASM 测试套件（nasm/test/ 下的 .asm 文件，BSD-2-Clause），已按 tatum 的
 * 语义与语法改写，不是逐字复制：只验证预处理输出的文本行（保留 db、mov
 * 等普通行作为可观测结果），不涉及指令编码；NASM 专有语法不移植。
 *
 * 已评估但跳过（详见移植报告）：
 * - evalmacro.asm / gsmacro.asm：使用 NASM 的 "=参数默认值" 与贪婪参数
 *   "c+"，tatum 的 %macro 参数语法不支持。
 * - paste.asm / local.asm / ctxlocal.asm：依赖上下文局部宏 %$、%stacksize、
 *   %arg，tatum 无对应特性。
 * - selfref.asm：%?/%*? 在单行宏体内的 NASM 自引用规则，tatum 未定义。
 * - defalias.asm / ppindirect.asm / bracedquote.asm / weirdpaste.asm：
 *   %defalias、%[...]、\u{...} 转义、%++ 与浮点字面量均不受支持。
 * - join.asm / numtest.asm / directive.asm：%strcat(...) 函数式写法、
 *   %num/%abs/%isdirective/%cond/%iffile 均不受支持。
 * - changed.asm：%{1}x 参数拼接与无冒号标签写法，tatum 不支持。
 */
#include "test.h"

#include "diag.h"
#include "preproc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#  include <direct.h>
static int env_set(const char *name, const char *value) {
    return _putenv_s(name, value);
}
static int env_unset(const char *name) {
    return _putenv_s(name, "");
}
#else
#  include <unistd.h>
static int env_set(const char *name, const char *value) {
    return setenv(name, value, 1);
}
static int env_unset(const char *name) {
    return unsetenv(name);
}
#endif

#define OUT_MAX 16384

/* 捕获的诊断：计数与最后一条消息 */
typedef struct {
    int  errors;
    int  warnings;
    char last_msg[1024];
} Cap;

/* 一次完整运行的结果 */
typedef struct {
    bool ok;                  /* pp_process_stream 返回值 */
    Cap  cap;                 /* 诊断计数与最后消息 */
    char out[OUT_MAX];        /* 输出文件全部字节 */
} Run;

static void cap_sink(void *user, int level, const char *code,
                     const char *file, int line,
                     int col, const char *message) {
    Cap *c = (Cap *)user;
    (void)code;
    (void)file;
    (void)line;
    (void)col;
    if (level < 0) {
        return; /* note 附注（宏回溯链）：不计数、不改写 last_msg */
    }
    if (level > 0) {
        c->errors++;
    } else {
        c->warnings++;
    }
    snprintf(c->last_msg, sizeof c->last_msg, "%s", message);
}

/* 以 "in.s" 为输入名处理内存源码；src 必须自带行尾 '\n' */
static Run do_run(const char *src) {
    Run r;
    memset(&r, 0, sizeof r);
    FILE *in = tmpfile();
    FILE *out = tmpfile();
    if (!in || !out) {
        if (in) {
            fclose(in);
        }
        if (out) {
            fclose(out);
        }
        return r;
    }
    fputs(src, in);
    rewind(in);

    PP pp;
    pp_init(&pp, out);
    pp.prefix = '%';

    Diag d;
    diag_init(&d, cap_sink, &r.cap);
    Diag *prev = diag_bind(&d);
    r.ok = pp_process_stream(&pp, in, "in.s");
    diag_unbind(prev);

    fflush(out);
    rewind(out);
    size_t n = fread(r.out, 1, sizeof r.out - 1, out);
    r.out[n] = '\0';

    pp_destroy(&pp);
    fclose(in);
    fclose(out);
    return r;
}

/* 期望：返回 true、无任何诊断、输出精确匹配 */
static void run_ok(const char *src, const char *want) {
    Run r = do_run(src);
    CHECK(r.ok);
    CHECK_I64(r.cap.errors, 0);
    CHECK_I64(r.cap.warnings, 0);
    CHECK_STR(r.out, want);
}

/* 期望：返回 false、输出精确匹配、最后一条诊断匹配、错误数精确 */
static void run_err(const char *src, const char *want, const char *want_msg,
                    int want_errors) {
    Run r = do_run(src);
    CHECK(!r.ok);
    CHECK_I64(r.cap.errors, want_errors);
    CHECK_STR(r.out, want);
    CHECK_STR(r.cap.last_msg, want_msg);
}

/* 测试辅助：写入临时文件（位于测试运行目录） */
static int write_file(const char *path, const char *content) {
    FILE *f = fopen(path, "w");
    if (!f) {
        return 0;
    }
    fputs(content, f);
    fclose(f);
    return 1;
}

static void run_tests(void) {
    /* ================================================================
     * 1. 多行宏定义与调用
     * ================================================================ */

    /* 来源：nasm/test/imacro.asm（改写）
     * 隐藏特性：%imacro 声明后调用名大小写不敏感，%1 代入后逗号紧邻。 */
    run_ok("%imacro Zero 1\n"
           "xor %1,%1\n"
           "%endmacro\n"
           "Zero eax\n"
           "zero ebx\n",
           "xor eax,eax\n"
           "xor ebx,ebx\n");

    /* 来源：nasm/test/tmap.asm（改写）
     * 隐藏特性：%macro 体内可用实参拼出 %define 的宏名；后续引用按
     * 新定义的单行宏展开（_dc_x）。 */
    run_ok("%macro cextern 1\n"
           "%define %1 _%1\n"
           "%endmacro\n"
           "cextern dc_x\n"
           "[global dc_x]\n"
           "dc_x dd 1\n",
           "[global _dc_x]\n"
           "_dc_x dd 1\n");

    /* 来源：nasm/test/ifdef.asm（改写）
     * 隐藏特性：函数式单行宏可在行首标签位置展开（FOO(this): → this:）；
     * %ifndef 对已定义的单行宏为假，故条件体内的改写不生效。 */
    run_ok("%define FOO(x) x\n"
           "%ifndef FOO\n"
           "%define FOO(x) _ %+ x\n"
           "%endif\n"
           "FOO(this):\n"
           "jmp this\n",
           "this:\n"
           "jmp this\n");

    /* ================================================================
     * 2. 参数、默认值与实参个数
     * ================================================================ */

    /* 来源：nasm/test/macro-defaults.asm（改写）
     * 隐藏特性：%0 是顶层逗号分隔的实参个数；空格分隔的多个记号仍算
     * 一个实参；缺省位置按默认值补齐（1-2 a）。
     * `%0` 的口径按 nasm 3.02 实测（ADR-0076 D3）：补齐到
     * `min + 默认值个数`，所以 `mmac_one one` 的 `%0` 是 **2** 而不是 1
     * （`nasm -E` 出 `db 2,one,a`）。旧断言 `db 1,one,a` 是补齐前的口径。 */
    run_ok("%macro mmac_one 1-2 a\n"
           "db %0,%1,%2\n"
           "%endmacro\n"
           "mmac_one one\n"
           "mmac_one one two\n",
           "db 2,one,a\n"
           "db 2,one two,a\n");

    /* 来源：nasm/test/macro-defaults.asm（改写）
     * 隐藏特性：默认值按"已就位实参"代入，因此可引用更早的 %1。 */
    run_ok("%macro mmac_ref 1-2 %1\n"
           "db %1,%2\n"
           "%endmacro\n"
           "mmac_ref q,r\n"
           "mmac_ref z\n",
           "db q,r\n"
           "db z,z\n");

    /* 来源：nasm/test/macro-defaults.asm（改写）
     * 隐藏特性：默认值个数超过 最多-最少 时报错，且失败的宏定义不
     * 建立宏，调用行按普通文本透传。 */
    run_err("%macro mmac_var 1-2 a,b\n"
            "db %0,%1,%2\n"
            "%endmacro\n"
            "mmac_var one\n",
            "mmac_var one\n",
            "too many default values in %macro 'mmac_var' (at most 1)", 1);

    /* 来源：nasm/test/emptyarg.asm（改写）
     * 隐藏特性：展开为空的宏作为唯一实参时仍计为 1 个实参，%1 代入
     * 为空（行尾留下逗号）。 */
    run_ok("%define EMPTY\n"
           "%macro bar 1\n"
           "db %0,%1\n"
           "%endmacro\n"
           "bar EMPTY\n"
           "bar \"bar\"\n",
           "db 1,\n"
           "db 1,\"bar\"\n");

    /* 来源：nasm/test/emptyarg.asm（改写）
     * 隐藏特性：固定参数宏调用缺少实参时报错，宏体不执行、无输出。 */
    run_err("%macro bar 1\n"
            "db %0\n"
            "%endmacro\n"
            "bar\n",
            "",
            "macro 'bar' expects 1 argument(s), got 0", 1);

    /* 来源：nasm/test/emptyarg.asm（改写）
     * 隐藏特性：%rep %0 按实参个数迭代，%rotate 1 逐个左移实参；
     * 0 个实参时循环体不执行。 */
    run_ok("%define EMPTY\n"
           "%macro vararg 0-2\n"
           "%rep %0\n"
           "db %0,%1\n"
           "%rotate 1\n"
           "%endrep\n"
           "%endmacro\n"
           "vararg\n"
           "vararg 10\n"
           "vararg 11,EMPTY\n",
           "db 1,10\n"
           "db 2,11\n"
           "db 2,\n");

    /* 来源：nasm/test/emptyarg.asm（改写）
     * 隐藏特性：1-5 def2,...,def5 逐个补齐缺省位；给出的实参优先。
     * `%0` 按 ADR-0076 D3 取补齐后的个数：两者都是
     * `min(1) + 4 个默认值` = 5（nasm 3.02 实测）。 */
    run_ok("%macro defargs 1-5 def2,def3,def4,def5\n"
           "db %0,%1,%2,%3,%4,%5\n"
           "%endmacro\n"
           "defargs one\n"
           "defargs one,two\n",
           "db 5,one,def2,def3,def4,def5\n"
           "db 5,one,two,def3,def4,def5\n");

    /* 来源：nasm/test/macro-defaults.asm（改写）
     * 隐藏特性：默认值参与 %rotate；0 个实参时 `%1`/`%2` 均为默认值。
     * `%0` 按 ADR-0076 D3 恒为 `0 + 2 个默认值` = 2（nasm 3.02 的
     * `nasm -E` 出 `db 2,x,y`），不再随传入个数变化。 */
    run_ok("%macro e 0-2 x,y\n"
           "db %0,%1,%2\n"
           "%endmacro\n"
           "e\n"
           "e 1\n"
           "e 1,2\n",
           "db 2,x,y\n"
           "db 2,1,y\n"
           "db 2,1,2\n");

    /* 来源：nasm/test/emptyarg.asm（改写）
     * 隐藏特性：%rep %0 + %rotate 1 遍历全部实参；1-3 范围宏在 0 个
     * 实参时报参数个数错误。 */
    run_ok("%macro m 1-3\n"
           "%rep %0\n"
           "db %1\n"
           "%rotate 1\n"
           "%endrep\n"
           "%endmacro\n"
           "m 10,20,30\n",
           "db 10\n"
           "db 20\n"
           "db 30\n");
    run_err("%macro m 1-3\n"
            "%endmacro\n"
            "m\n",
            "",
            "macro 'm' expects between 1 and 3 argument(s), got 0", 1);

    /* 来源：nasm/test/strlen.asm（改写）
     * 隐藏特性：%strlen 的第二个操作数引用越界参数时，按参数越界报
     * 错；宏体后续行仍继续执行。 */
    run_err("%macro strlen_test 1\n"
            "%strlen len %2\n"
            "db len\n"
            "%endmacro\n"
            "strlen_test not_a_string\n",
            "db len\n",
            "parameter %2 out of range in macro 'strlen_test' (1 parameter(s))",
            1);

    /* ================================================================
     * 3. 条件指令
     * ================================================================ */

    /* 来源：nasm/test/ifmacro.asm、nasm/test/br2222615.asm（改写）
     * 隐藏特性：%ifmacro/%ifnmacro 只在多行宏命名空间查询，单行宏
     * （LF）不算定义；%elifmacro 可串联分支。 */
    run_ok("%macro dummy 2\n"
           "%endmacro\n"
           "%define LF 10\n"
           "%ifmacro dummy\n"
           "db 1\n"
           "%endif\n"
           "%ifmacro LF\n"
           "db 0\n"
           "%endif\n"
           "%ifnmacro LF\n"
           "db 2\n"
           "%endif\n"
           "%ifnmacro nothere\n"
           "db 3\n"
           "%else\n"
           "db 0\n"
           "%endif\n"
           "%ifmacro nothere\n"
           "db 0\n"
           "%elifmacro dummy\n"
           "db 4\n"
           "%endif\n",
           "db 1\n"
           "db 2\n"
           "db 3\n"
           "db 4\n");

    /* 来源：nasm/test/ifmacro.asm（改写）
     * 隐藏特性：tatum 的 %ifmacro 只接受单个宏名（NASM 的
     * "名字 参数个数" 签名形式不受支持），多余记号只报该参数错误且
     * 不压入条件帧。 */
    run_err("%macro dummy 2\n"
            "%endmacro\n"
            "%ifmacro dummy 2\n",
            "",
            "%ifmacro expects exactly one macro name", 1);

    /* 来源：nasm/test/ifelse.asm（改写）
     * 隐藏特性：%elif 分支按书写顺序求值，首个为真者生效；假分支内
     * 的嵌套 %if 不被求值。 */
    run_ok("%if 0\n"
           "db 1\n"
           "%elif 0\n"
           "db 2\n"
           "%elif 1\n"
           "db 3\n"
           "%else\n"
           "db 4\n"
           "%endif\n"
           "%if 0\n"
           "%if 1\n"
           "db 5\n"
           "%endif\n"
           "%endif\n",
           "db 3\n");

    /* 来源：nasm/test/iftoken.asm（改写）
     * 隐藏特性：%iftoken/%ifempty 先把参数宏展开再判断记号个数/是否为
     * 空；空参数、仅注释、单行宏展开结果与多记号序列的边界如下。 */
    run_ok("%define ZMACRO\n"
           "%define NMACRO 1\n"
           "%define TMACRO 1 2\n"
           "%iftoken\n"
           "db \"blank token\"\n"
           "%else\n"
           "db \"blank ntoken\"\n"
           "%endif\n"
           "%ifempty\n"
           "db \"blank empty\"\n"
           "%else\n"
           "db \"blank nempty\"\n"
           "%endif\n"
           "%iftoken ZMACRO\n"
           "db \"Z token\"\n"
           "%else\n"
           "db \"Z ntoken\"\n"
           "%endif\n"
           "%ifempty ZMACRO\n"
           "db \"Z empty\"\n"
           "%else\n"
           "db \"Z nempty\"\n"
           "%endif\n"
           "%iftoken NMACRO\n"
           "db \"N token\"\n"
           "%else\n"
           "db \"N ntoken\"\n"
           "%endif\n"
           "%ifempty NMACRO\n"
           "db \"N empty\"\n"
           "%else\n"
           "db \"N nempty\"\n"
           "%endif\n"
           "%iftoken TMACRO\n"
           "db \"T token\"\n"
           "%else\n"
           "db \"T ntoken\"\n"
           "%endif\n"
           "%ifempty TMACRO\n"
           "db \"T empty\"\n"
           "%else\n"
           "db \"T nempty\"\n"
           "%endif\n"
           "%iftoken +1\n"
           "db \"plus1 token\"\n"
           "%else\n"
           "db \"plus1 ntoken\"\n"
           "%endif\n"
           "%iftoken 1,2\n"
           "db \"comma token\"\n"
           "%else\n"
           "db \"comma ntoken\"\n"
           "%endif\n"
           "%ifempty 1,2\n"
           "db \"comma empty\"\n"
           "%else\n"
           "db \"comma nempty\"\n"
           "%endif\n"
           "%iftoken foo bar\n"
           "db \"two token\"\n"
           "%else\n"
           "db \"two ntoken\"\n"
           "%endif\n"
           "%iftoken +foo\n"
           "db \"plusfoo token\"\n"
           "%else\n"
           "db \"plusfoo ntoken\"\n"
           "%endif\n"
           "%iftoken %\n"
           "db \"pct token\"\n"
           "%else\n"
           "db \"pct ntoken\"\n"
           "%endif\n"
           "%iftoken <<\n"
           "db \"shift token\"\n"
           "%else\n"
           "db \"shift ntoken\"\n"
           "%endif\n"
           "%iftoken ; comment only\n"
           "db \"comment token\"\n"
           "%else\n"
           "db \"comment ntoken\"\n"
           "%endif\n"
           "%ifempty ; comment only\n"
           "db \"comment empty\"\n"
           "%else\n"
           "db \"comment nempty\"\n"
           "%endif\n",
           "db \"blank ntoken\"\n"
           "db \"blank empty\"\n"
           "db \"Z ntoken\"\n"
           "db \"Z empty\"\n"
           "db \"N token\"\n"
           "db \"N nempty\"\n"
           "db \"T ntoken\"\n"
           "db \"T nempty\"\n"
           "db \"plus1 ntoken\"\n"
           "db \"comma ntoken\"\n"
           "db \"comma nempty\"\n"
           "db \"two ntoken\"\n"
           "db \"plusfoo ntoken\"\n"
           "db \"pct token\"\n"
           "db \"shift token\"\n"
           "db \"comment ntoken\"\n"
           "db \"comment empty\"\n");

    /* 来源：nasm/test/ifenv.asm（改写）
     * 隐藏特性：%ifenv 要求变量存在且值非空；%ifnenv 覆盖不存在与
     * 空值两种情况。 */
    CHECK(env_set("TATUM_NASM_MACRO_ENV", "1") == 0);
    CHECK(env_set("TATUM_NASM_MACRO_EMPTY", "") == 0);
    run_ok("%ifenv TATUM_NASM_MACRO_ENV\n"
           "db \"env set\"\n"
           "%else\n"
           "db \"env unset\"\n"
           "%endif\n"
           "%ifnenv TATUM_NASM_MACRO_EMPTY\n"
           "db \"empty unset\"\n"
           "%else\n"
           "db \"empty set\"\n"
           "%endif\n"
           "%ifenv TATUM_NASM_MACRO_EMPTY\n"
           "db \"empty set2\"\n"
           "%else\n"
           "db \"empty unset2\"\n"
           "%endif\n",
           "db \"env set\"\n"
           "db \"empty unset\"\n"
           "db \"empty unset2\"\n");
    (void)env_unset("TATUM_NASM_MACRO_ENV");
    (void)env_unset("TATUM_NASM_MACRO_EMPTY");

    /* 来源：nasm/test/elif.asm（改写，仅保留 %if/%else 分支）
     * 隐藏特性：宏体内 %ifidn 对已代入的实参做记号比较；%else 中的
     * %error 只在命中时计为错误。 */
    run_ok("%macro DosPrintMsg 1\n"
           "%ifidn %1, predefined_str\n"
           "db 1\n"
           "%else\n"
           "db 2\n"
           "%endif\n"
           "%endmacro\n"
           "%define predefined_str \"hello\"\n"
           "DosPrintMsg predefined_str\n"
           "DosPrintMsg other\n",
           "db 1\n"
           "db 2\n");

    /* 来源：nasm/test/elif.asm（改写）
     * 隐藏特性：%ifidn 的两个参数均先宏展开，再按顶层逗号切分。 */
    run_ok("%macro same 2\n"
           "%ifidn %1, %2\n"
           "db 1\n"
           "%else\n"
           "db 0\n"
           "%endif\n"
           "%endmacro\n"
           "same foo, foo\n"
           "same foo, bar\n",
           "db 1\n"
           "db 0\n");

    /* 来源：nasm/test/elif.asm（改写）
     * 隐藏特性：宏体 %else 分支中的 %error 计为错误且该行无输出。 */
    run_err("%macro bad 1\n"
            "%if %1 == 0\n"
            "db 0\n"
            "%else\n"
            "%error Invalid return value\n"
            "%endif\n"
            "%endmacro\n"
            "bad 1\n",
            "",
            "Invalid return value", 1);

    /* 来源：nasm/test/elif.asm（改写）
     * 隐藏特性：%if 分支为假进入非活动区后，条件指令本身仍需代入宏
     * 参数；%elif 的表达式按本次调用的实参求值。 */
    run_ok("%macro pick 1\n"
           "%if 0\n"
           "%elif %1\n"
           "db 1\n"
           "%endif\n"
           "%endmacro\n"
           "pick 1\n",
           "db 1\n");

    /* 来源：nasm/test/elif.asm（改写）
     * 隐藏特性：非活动区中的 %elifidn 同样先代入 %1 再比较；否则会
     * 静默漏判分支（曾经的实际缺陷）。 */
    run_ok("%macro pick_name 1\n"
           "%if 0\n"
           "%elifidn %1, foo\n"
           "db 1\n"
           "%else\n"
           "db 0\n"
           "%endif\n"
           "%endmacro\n"
           "pick_name foo\n"
           "pick_name bar\n",
           "db 1\n"
           "db 0\n");

    /* ================================================================
     * 4. 记号拼接 %+
     * ================================================================ */

    /* 来源：nasm/test/xpaste.asm（改写）
     * 隐藏特性：单行宏体内 %+ 拼接后重新词法分析并再次展开；
     * %iassign/%idefine 使 OWORD_size 大小写不敏感地命中 16。 */
    run_ok("%idefine _x_ oword\n"
           "%define sizeof(_x_) _x_%+_size\n"
           "%define ptr eax+sizeof(oword)\n"
           "%iassign OWORD_size 16\n"
           "movdqa [ptr], xmm1\n",
           "movdqa [eax+16], xmm1\n");

    /* 来源：nasm/test/paste.asm、nasm/test/xpaste.asm（改写）
     * 隐藏特性：%+ 拼接出的新标识符会再次展开；多行宏体内 %N %+ %N
     * 同样成立；行首/行尾无操作数的 %+ 静默丢弃。 */
    run_ok("%define a_b 7\n"
           "%define join2(x,y) x%+y\n"
           "%macro j 2\n"
           "db %1 %+ %2\n"
           "%endmacro\n"
           "db join2(a,_b)\n"
           "db a %+ _b\n"
           "db %+, 5\n"
           "db 5 %+\n"
           "j a,_b\n",
           "db 7\n"
           "db 7\n"
           "db, 5\n"
           "db 5\n"
           "db 7\n");

    /* ================================================================
     * 5. 循环与提前退出
     * ================================================================ */

    /* 来源：nasm/test/exitrep.asm（改写）
     * 隐藏特性：%exitrep 结束当前迭代并跳过本迭代剩余正文与后续迭代。 */
    run_ok("%rep 4\n"
           "db 1\n"
           "%if 1\n"
           "%exitrep\n"
           "%endif\n"
           "db 0\n"
           "%endrep\n"
           "db 2\n",
           "db 1\n"
           "db 2\n");

    /* 来源：nasm/test/br3041451.asm（改写）
     * 隐藏特性：%rep 的 1000000 次上限本身合法；%exitrep 可在首次迭代
     * 立即退出而不触发上限错误。 */
    run_ok("%rep 1000000\n"
           "db 1\n"
           "%exitrep\n"
           "%endrep\n"
           "db 2\n",
           "db 1\n"
           "db 2\n");

    /* ================================================================
     * 6. 定义时机、文件包含
     * ================================================================ */

    /* 来源：nasm/test/xdefine.asm（改写）
     * 隐藏特性：%xdefine 在定义点立即展开并存储文本（0x21），之后
     * %undef 再以 %define 改成 0x22 不影响已存储的 ctr。 */
    run_ok("%define n 0x21\n"
           "%xdefine ctr n\n"
           "%undef n\n"
           "%define n 0x22\n"
           "db ctr, n\n",
           "db 0x21, 0x22\n");

    /* 来源：nasm/test/inc1.asm、nasm/test/inc2.asm（改写）
     * 隐藏特性：%include 可嵌套，被包含文件中的 %include 按某所在
     * 目录解析，输出顺序与展开位置一致。 */
    CHECK(write_file("nasm_macro_inc_a.inc",
                     "db outer\n"
                     "%include \"nasm_macro_inc_b.inc\"\n"
                     "db outer_end\n"));
    CHECK(write_file("nasm_macro_inc_b.inc", "db inner\n"));
    run_ok("%include \"nasm_macro_inc_a.inc\"\n"
           "db after\n",
           "db outer\n"
           "db inner\n"
           "db outer_end\n"
           "db after\n");
    remove("nasm_macro_inc_a.inc");
    remove("nasm_macro_inc_b.inc");
}

TEST_MAIN()
