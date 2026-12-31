/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* 逐指令单元测试：通过内存源驱动 pp_process_stream，覆盖每条预处理指令。
 * 每个 CHECK 之前的注释说明该用例针对的隐藏特性（易被忽略的语义细节）。 */
#include "test.h"

#include "diag.h"
#include "preproc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#  include <direct.h>
#  define MKDIR(path) _mkdir(path)
#  define RMDIR(path) _rmdir(path)
static int env_set(const char *name, const char *value) {
    return _putenv_s(name, value);
}
static int env_unset(const char *name) {
    return _putenv_s(name, "");
}
#else
#  include <sys/stat.h>
#  include <sys/types.h>
#  include <unistd.h>
#  define MKDIR(path) mkdir((path), 0777)
#  define RMDIR(path) rmdir(path)
static int env_set(const char *name, const char *value) {
    return setenv(name, value, 1);
}
static int env_unset(const char *name) {
    return unsetenv(name);
}
#endif

#define OUT_MAX 16384

/* 捕获的诊断：计数与最后一条消息；附注（note）按顺序累积 */
typedef struct {
    int  errors;
    int  warnings;
    int  notes;              /* 附注数量（不计入错误/警告） */
    char last_msg[1024];
    char notes_text[4096];   /* 全部附注，"file:line: msg\n" 逐条追加 */
} Cap;

/* 一次完整运行的结果 */
typedef struct {
    bool ok;                  /* pp_process_stream 返回值 */
    Cap  cap;                 /* 诊断计数与最后消息 */
    int  ndeps;               /* PP 记录的依赖数量（%depend/%include） */
    char out[OUT_MAX];        /* 输出文件全部字节 */
} Run;

static void cap_sink(void *user, int level, const char *code,
                     const char *file, int line,
                     int col, const char *message) {
    (void)code;
    Cap *c = (Cap *)user;
    (void)col;
    if (level < 0) {
        /* note 附注：不计数、不改写 last_msg，按顺序累积供回溯链断言 */
        c->notes++;
        size_t used = strlen(c->notes_text);
        snprintf(c->notes_text + used, sizeof c->notes_text - used,
                 "%s:%d: %s\n", file ? file : "", line, message);
        return;
    }
    if (level > 0) {
        c->errors++;
    } else {
        c->warnings++;
    }
    snprintf(c->last_msg, sizeof c->last_msg, "%s", message);
}

/* 以 "in.s" 为输入名处理内存源码；src 必须自带行尾 '\n' */
static Run do_run_ex(const char *src, char prefix, const char *const *dirs,
                     int ndirs, int masm) {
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
    pp.prefix = prefix;
    if (masm) {
        pp_set_masm(&pp, 1);
    }
    if (dirs && ndirs > 0) {
        pp_set_include_dirs(&pp, dirs, ndirs);
    }

    Diag d;
    diag_init(&d, cap_sink, &r.cap);
    Diag *prev = diag_bind(&d);
    r.ok = pp_process_stream(&pp, in, "in.s");
    diag_unbind(prev);
    r.ndeps = (int)pp.n_deps;

    fflush(out);
    rewind(out);
    size_t n = fread(r.out, 1, sizeof r.out - 1, out);
    r.out[n] = '\0';

    pp_destroy(&pp);
    fclose(in);
    fclose(out);
    return r;
}

static Run do_run(const char *src, char prefix, const char *const *dirs,
                  int ndirs) {
    return do_run_ex(src, prefix, dirs, ndirs, 0);
}

/* 期望：返回 true、无任何诊断、输出精确匹配 */
static void run_ok(const char *src, const char *want) {
    Run r = do_run(src, '%', NULL, 0);
    CHECK(r.ok);
    CHECK_I64(r.cap.errors, 0);
    CHECK_I64(r.cap.warnings, 0);
    if (strcmp(r.out, want) != 0) {
        fprintf(stderr, "  source:\n%s", src);
    }
    CHECK_STR(r.out, want);
}

/* 期望：返回 false、输出精确匹配、最后一条诊断匹配、错误数精确 */
static void run_err(const char *src, const char *want, const char *want_msg,
                    int want_errors) {
    Run r = do_run(src, '%', NULL, 0);
    CHECK(!r.ok);
    CHECK_I64(r.cap.errors, want_errors);
    CHECK_STR(r.out, want);
    CHECK_STR(r.cap.last_msg, want_msg);
}

/* 期望：返回 true、零错误、至少一条警告、输出精确匹配、最后一条警告匹配 */
static void run_warn(const char *src, const char *want, const char *want_msg) {
    Run r = do_run(src, '%', NULL, 0);
    CHECK(r.ok);
    CHECK_I64(r.cap.errors, 0);
    CHECK(r.cap.warnings > 0);
    CHECK_STR(r.out, want);
    CHECK_STR(r.cap.last_msg, want_msg);
}

/* 期望：返回 false、错误数精确、输出精确匹配、最后一条错误匹配、
 * 附注链（宏回溯，含位置）精确匹配 */
static void run_err_bt(const char *src, const char *want, const char *want_msg,
                       int want_errors, const char *want_notes) {
    Run r = do_run(src, '%', NULL, 0);
    CHECK(!r.ok);
    CHECK_I64(r.cap.errors, want_errors);
    CHECK_STR(r.out, want);
    CHECK_STR(r.cap.last_msg, want_msg);
    CHECK_STR(r.cap.notes_text, want_notes);
}

/* 带包含目录的 run_ok */
static void run_ok_dirs(const char *src, const char *const *dirs, int ndirs,
                        const char *want) {
    Run r = do_run(src, '%', dirs, ndirs);
    CHECK(r.ok);
    CHECK_I64(r.cap.errors, 0);
    CHECK_STR(r.out, want);
}

/* 自定义指令前缀 */
static void run_prefix(const char *src, char prefix, const char *want) {
    Run r = do_run(src, prefix, NULL, 0);
    CHECK(r.ok);
    CHECK_I64(r.cap.errors, 0);
    CHECK_STR(r.out, want);
}

/* ================================================================
 * MASM 方言（ADR-0231 D3，TC-328）：pp.masm = 1
 * ================================================================ */

/* 期望：返回 true、无诊断、输出精确匹配 */
static void run_masm_ok(const char *src, const char *want) {
    Run r = do_run_ex(src, '%', NULL, 0, 1);
    CHECK(r.ok);
    CHECK_I64(r.cap.errors, 0);
    CHECK_I64(r.cap.warnings, 0);
    if (strcmp(r.out, want) != 0) {
        fprintf(stderr, "  source:\n%s", src);
    }
    CHECK_STR(r.out, want);
}

/* 期望：返回 false、错误数精确、最后一条诊断匹配 */
static void run_masm_err(const char *src, const char *want_msg,
                         int want_errors) {
    Run r = do_run_ex(src, '%', NULL, 0, 1);
    CHECK(!r.ok);
    CHECK_I64(r.cap.errors, want_errors);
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
     * 1. 单行宏：%define / %idefine / %xdefine / %ixdefine
     * ================================================================ */

    /* 隐藏特性：裸标识符即调用形态；宏名大小写敏感（与指令名不敏感不同）。 */
    run_ok("%define WIDTH 32\n"
           "db WIDTH\n"
           "db width\n",
           "db 32\n"
           "db width\n");

    /* 隐藏特性：%N 与形参名等价混用；%0 是实参个数；
     * 函数式宏要求宏名后紧邻无空格的 '('。 */
    run_ok("%define AREA(w,h) (%1) * (%2)\n"
           "%define count(a,b,c) %0\n"
           "%define mixed(p,q) p + q + %1\n"
           "db AREA(2, 3)\n"
           "db count(x, y, z)\n"
           "db mixed(3, 4)\n",
           "db (2) * (3)\n"
           "db 3\n"
           "db 3 + 4 + 3\n");

    /* 隐藏特性：与 '('% 之间有空格则不构成调用，按字面量透传。 */
    run_ok("%define AREA(w,h) (%1) * (%2)\n"
           "db AREA (2, 3)\n",
           "db AREA (2, 3)\n");

    /* 隐藏特性：形参名大小写敏感；字符串字面量内的同名文本不参与替换。 */
    run_ok("%define casesens(P) P\n"
           "%define strpar(x) `x`\n"
           "db casesens(9)\n"
           "db casesens(p)\n"
           "db strpar(v)\n",
           "db 9\n"
           "db p\n"
           "db `x`\n");

    /* 隐藏特性：形参名在定义时即完成识别，优先于同名全局宏。 */
    run_ok("%define p 9\n"
           "%define m(p) p\n"
           "db m(1)\n",
           "db 1\n");

    /* 隐藏特性：实参为复杂表达式时按原文代入；花括号分组自身被剥离。 */
    run_ok("%define twice(x) (%1) + (%1)\n"
           "db twice(1 + 2)\n"
           "db twice({1, 2})\n",
           "db (1 + 2) + (1 + 2)\n"
           "db (1, 2) + (1, 2)\n");

    /* 隐藏特性：实参先各自独立展开（m4 式预展开）再代入宏体。 */
    run_ok("%define V 9\n"
           "%define twice(x) (%1) + (%1)\n"
           "db twice(V)\n",
           "db (9) + (9)\n");

    /* 隐藏特性：空宏体合法，展开为空（调用点其余记号保持原间距）。 */
    run_ok("%define nothing\n"
           "db nothing 1\n",
           "db 1\n");

    /* 隐藏特性：%define NAME()（空参数列表）是零参函数式宏，必须写 NAME()；
     * 单独的 NAME 与非紧邻 '(' 都不展开。 */
    run_ok("%define f() 1\n"
           "db f()\n"
           "db f\n"
           "db f ( )\n",
           "db 1\n"
           "db f\n"
           "db f ( )\n");

    /* 隐藏特性：别名尾调用——f 定义为无参宏 g 时 f(1) 转发为 g(1)。 */
    run_ok("%define f g\n"
           "%define g(x) %1 + %1\n"
           "db f(1)\n",
           "db 1 + 1\n");

    /* 隐藏特性：同一形参名重复声明在定义时报错，且不建立宏。 */
    run_err("%define m(a,a) a\n"
            "db 1\n",
            "db 1\n",
            "duplicate parameter name 'a' in macro 'm'", 1);

    /* 隐藏特性：%N 超出形参个数在定义时（而非调用时）报错。 */
    run_err("%define m(a,b) %3\n"
            "db 1\n",
            "db 1\n",
            "parameter %3 out of range in macro 'm' (2 parameter(s))", 1);

    /* 隐藏特性：%define 缺少宏名时报错。 */
    run_err("%define\n"
            "db 1\n",
            "db 1\n",
            "%define requires a macro name", 1);

    /* 隐藏特性：单行宏重定义静默替换，后定义生效（NASM 一致，ADR-0040 D2）。 */
    run_ok("%define X 1\n"
           "%define X 2\n"
           "db X\n",
           "db 2\n");

    /* 隐藏特性：%idefine 定义大小写不敏感的单行宏。 */
    run_ok("%idefine LOWER 5\n"
           "db LOWER Lower lower\n",
           "db 5 5 5\n");

    /* 隐藏特性：%xdefine 在定义点展开，之后重定义依赖宏不影响已存内容。 */
    run_ok("%define a 1\n"
           "%define lazy a + 1\n"
           "%xdefine eager a + 1\n"
           "%undef a\n"
           "%define a 2\n"
           "db lazy\n"
           "db eager\n",
           "db 2 + 1\n"
           "db 1 + 1\n");

    /* 隐藏特性：%ixdefine 是大小写不敏感的"定义时展开"变体。 */
    run_ok("%idefine b 3\n"
           "%ixdefine EAGER b\n"
           "%undef b\n"
           "%idefine b 4\n"
           "db EAGER eager\n",
           "db 3 3\n");

    /* ADR-0051：%assign 只存数值；纯字符常量折成 25185 并在定义点告警，
     * 提醒想要字符串宏的人改用 %define。 */
    run_warn("%assign TOTAL 1 + 2 * 3\n"
             "%assign CH 'ab'\n"
             "db TOTAL, CH\n",
             "db 7, 25185\n",
             "character constant 'ab' folded into 25185 in '%assign CH'; "
             "use %define for a string macro");

    /* 参与运算的写法是求值意图，不告警。 */
    run_ok("%assign CH 'ab' + 1\n"
           "db CH\n",
           "db 25186\n");

    /* 转义只属于反引号（ADR-0069 D1）：`\n` 折成 10。 */
    run_ok("%assign NL `\\n`\n"
           "db NL\n",
           "db 10\n");
    /* 单引号不处理转义：'\n' 是两个字节 5C 6E = 28252，折成数值会丢字节，
     * 因此 PP027 照报，但文案要指路到反引号（D6）。 */
    run_warn("%assign BS '\\n'\n"
             "db BS\n",
             "db 28252\n",
             "character constant '\\n' folded into 28252 in '%assign BS'; "
             "single quotes do not process escapes, so the backslash is a "
             "literal byte -- use a backquoted constant for the escape");
    run_ok("%assign Q `\\x41`\n"
           "db Q\n",
           "db 65\n");
    /* 单字节字符常量不报 PP027：折成 65 没丢信息，`%define K 'A'` 之后
     * `db K` 还是 41，那条「改用字符串宏」的建议在这里是错的。 */
    run_ok("%assign K 'A'\n"
           "db K\n",
           "db 65\n");
    /* 单引号里的反斜杠是普通字节：'\q' 折成 0x715C = 29020，不报解码错误；
     * 但它同样是 2 字节常量，PP027 按 D6 的文案指路反引号。 */
    run_warn("%assign LIT '\\q'\n"
             "db LIT\n",
             "db 29020\n",
             "character constant '\\q' folded into 29020 in '%assign LIT'; "
             "single quotes do not process escapes, so the backslash is a "
             "literal byte -- use a backquoted constant for the escape");
    /* 非法转义在解码点报 EX055（三处共用一码：未闭合 / 未知 / \x 非十六进制） */
    run_err("%assign Z `\\q`\n"
            "db Z\n",
            "db Z\n",
            "unknown escape sequence '\\q' in character constant", 1);
    run_err("%assign Z `\\xZZ`\n"
            "db Z\n",
            "db Z\n",
            "invalid \\x escape in character constant", 1);

    /* 隐藏特性：%iassign 大小写不敏感。 */
    run_ok("%iassign NUM 6 * 7\n"
           "db num\n",
           "db 42\n");

    /* `%assign` 的语义就是可重复赋值（`%rep` 里的计数器），重定义不告警
     * （ADR-0031 D8）：静默替换，值取最后一次。 */
    run_ok("%assign N 1\n"
           "%assign N 2\n"
           "db N\n",
           "db 2\n");
    run_ok("%assign i 0\n"
           "%rep 3\n"
           "%assign i i + 1\n"
           "db i\n"
           "%endrep\n",
           "db 1\ndb 2\ndb 3\n");

    /* 隐藏特性：%undef 分别删除单行与多行两个命名空间；
     * 删除后多行宏调用退化为普通标识符行。 */
    run_ok("%define temp 1\n"
           "%macro same 0\n"
           "db 2\n"
           "%endmacro\n"
           "%undef temp\n"
           "%undef same\n"
           "db temp\n"
           "same\n",
           "db temp\n"
           "same\n");

    /* 隐藏特性：%undef 目标在两个命名空间都不存在时静默通过（ADR-0040 D3）。 */
    run_ok("%undef nope\n"
           "db 1\n",
           "db 1\n");

    /* 隐藏特性：%unmacro 只删除多行宏，单行同名宏继续可用。 */
    run_ok("%define m 1\n"
           "%macro m 0\n"
           "db 2\n"
           "%endmacro\n"
           "%unmacro m\n"
           "db m\n"
           "m\n",
           "db 1\n"
           "1\n");

    /* ================================================================
     * 1b. 单行宏机制补齐（TC-111）：%[...]、%? 族、`%,`、%clear、
     *     %defalias 家族、%idefstr/%ideftok、`=`/`<>` 比较。
     *     每条判据都是 nasm 3.02 逐字节对拍的结果，不是「看起来合理」。
     * ================================================================ */

    /* `%[...]`：括号内**完整展开**后取文本当宏名；名字不是宏时结果即内容，
     * 是宏就再展开一层。故 `%[foo_%[name]]`（name→bar、bar 未定义）是
     * foo_bar，而一旦 bar 也成了宏就变成 foo_7——后者 nasm 也出未定义符号。 */
    run_ok("%define name bar\n"
           "%define foo_bar 22\n"
           "db %[foo_%[name]]\n"
           "%define n bar\n"
           "%define bar 7\n"
           "db %[n], %[bar]\n",
           "db 22\n"
           "db 7, 7\n");

    /* `%[...]` 未闭合报 PP076。 */
    run_err("%define n 1\n"
            "db %[n\n",
            "",
            "unterminated %[...] macro reference", 1);

    /* `%?`/`%??` 取「调用拼写 / 声明拼写」，`%*?`/`%*??` 同义（NASM 2.15.04
     * 起把 * 形态并入这两者）；i 变体下调用拼写随实参写法变，声明拼写不变。 */
    /* `??)` 是 C trigraph（→ `]`），GCC 严格 C11 下会替换，MSVC 不会。
     * `\?\?)` 用转义打断问号序列（翻译阶段 1 不触发 trigraph，值仍是 `??`），
     * 保证两平台喂给预处理器的都是 `%??`。 */
    run_ok("%define nm(x) %str(%?)\n"
           "%idefine Nm2(x) %str(%\?\?)\n"
           "%idefine Star(x) %str(%*?)\n"
           "%idefine StarD(x) %str(%*\?\?)\n"
           "db nm(1), Nm2(2), star(3), STARD(4)\n",
           "db `nm`, `Nm2`, `star`, `StarD`\n");

    /* `%,`：紧随的形参展开非空时补逗号。`f()` 对有形参的单行宏是**一个空
     * 实参**（不是 0 个），此时 `%,a` 不产逗号。 */
    run_ok("%define f(a,b) a%,b\n"
           "db f(1,2)\n"
           "%define h(a) 1%,a\n"
           "db h()\n",
           "db 1,2\n"
           "db 1\n");

    /* `%define f()` 是零参函数式宏，`f()` 才是 0 个实参（与上一条相反）。 */
    run_ok("%define z() 7\n"
           "db z()\n",
           "db 7\n");

    /* `%clear` 只清单行宏（含别名）；`%clear defalias` 只清别名。 */
    run_ok("%define a 1\n"
           "%clear\n"
           "%define a 2\n"
           "db a\n"
           "%define real2 9\n"
           "%defalias al2 real2\n"
           "%clear defalias\n"
           "%define al2 8\n"
           "db al2\n",
           "db 2\n"
           "db 8\n");

    /* `%defalias` 不复制宏体：按 target 的**当前**定义展开，target 被重定义
     * 后别名跟着变；`%ifdefalias` 只认别名（普通宏不算），`%undefalias`
     * 只删别名。 */
    run_ok("%define real 9\n"
           "%defalias al real\n"
           "db al\n"
           "%undef real\n"
           "%define real 5\n"
           "db al\n"
           "%idefine IReal 4\n"
           "%idefalias IAl IReal\n"
           "db IAL\n"
           "%ifdefalias al\n"
           "db 3\n"
           "%endif\n"
           "%undefalias al\n"
           "%ifndefalias al\n"
           "db 4\n"
           "%endif\n",
           "db 9\n"
           "db 5\n"
           "db 4\n"
           "db 3\n"
           "db 4\n");

    /* `%aliases off` 后别名按未定义处理，原样留在输出里。 */
    run_ok("%define real 9\n"
           "%defalias al real\n"
           "%aliases off\n"
           "db al\n",
           "db al\n");

    /* `%defalias` 缺 target 报 PP008。 */
    run_err("%defalias al\n",
            "",
            "%defalias requires an alias name and a target name", 1);

    /* `%idefstr` / `%ideftok` 是大小写不敏感变体（与 %idefine 同族）。 */
    run_ok("%idefstr S hello\n"
           "db s, 0\n"
           "%ideftok T \"5,6\"\n"
           "db t\n",
           "db `hello`, 0\n"
           "db 5,6\n");

    /* 单 `=` 与 `<>` 分别是「等于 / 不等于」（NASM 语义，`==`/`!=` 的同义写法）；
     * 预处理表达式与 lang 表达式两条路径都要认。 */
    run_ok("%assign v 3=1+2\n"
           "db v\n"
           "%if 4 <> 4\n"
           "db 0x11\n"
           "%else\n"
           "db 0x22\n"
           "%endif\n",
           "db 1\n"
           "db 0x22\n");

    /* ================================================================
     * 2. 字符串指令：%defstr / %deftok / %strcat / %strlen / %substr
     * ================================================================ */

    /* 隐藏特性：%defstr 先展开记号再字符串化；空记号序列得到空字符串。 */
    run_ok("%define VER 3\n"
           "%defstr S VER\n"
           "%defstr M hello world\n"
           "%define X foo\n"
           "%defstr C X + 1\n"
           "db S\n"
           "db M\n"
           "db C\n",
           "db `3`\n"
           "db `hello world`\n"
           "db `foo + 1`\n");

    /* 隐藏特性：%defstr 在定义时截断注释及其后内容。 */
    run_ok("%defstr A a b ; comment\n"
           "%defstr B\n"
           "db A\n"
           "db B\n",
           "db `a b`\n"
           "db ``\n");

    /* 隐藏特性：%deftok 先解码字符串再重新词法切分为宏体（惰性展开）；
     * 空字符串得到空宏体。 */
    run_ok("%deftok T `mov eax, 1`\n"
           "%deftok E \"\"\n"
           "db T\n"
           "db E 0\n",
           "db mov eax, 1\n"
           "db 0\n");

    /* 隐藏特性：%strcat 各实参先展开、须恰好一个字符串常量，解码后拼接。 */
    run_ok("%strcat A \"foo\", \"bar\"\n"
           "%define X \"x\"\n"
           "%strcat B \"\", X, \"y\"\n"
           "db A\n"
           "db B\n",
           "db `foobar`\n"
           "db `xy`\n");

    /* 隐藏特性：%strcat 的参数不是字符串常量时报错（含实参序号）。 */
    run_err("%strcat C 1, \"b\"\n"
            "db 1\n",
            "db 1\n",
            "%strcat argument 1 is not a string constant", 1);

    /* 隐藏特性：%strlen 按解码后的字节数计（`a\nb` 中的转义算一个换行字节）。 */
    run_ok("%strlen L1 \"hello\"\n"
           "%strlen L2 `a\\nb`\n"
           "%strlen L3 \"\"\n"
           "db L1, L2, L3\n",
           "db 5, 3, 0\n");

    /* 单/双引号不处理转义（ADR-0069）：同样五个字符写成 'a\nb' 是 4 字节；
     * 反引号里的 \u00e9 编成 UTF-8 的两个字节。 */
    run_ok("%strlen S1 'a\\nb'\n"
           "%strlen S2 \"a\\nb\"\n"
           "%strlen S3 `\\u00e9`\n"
           "%strlen S4 `\\x41`\n"
           "db S1, S2, S3, S4\n",
           "db 4, 4, 2, 1\n");

    /* 字符串实参里的非法转义报 PP075，且不派生第二条诊断：%strlen 解码失败
     * 后直接中止，不再拿长度去算。 */
    run_err("%strlen BAD `\\q`\n"
            "db BAD\n",
            "db BAD\n",
            "unknown escape sequence '\\q' in string argument", 1);

    /* %substr：1 基、缺省长度 1、负长度到「末尾往前 |n|-1」、超长截断到末尾、
     * 长度 0 合法、逗号可选。判据是 nasm 3.02 逐字节实测（TC-111），
     * 与旧实现的三处差异：缺省长度（曾取「到末尾」）、负 start（曾从末尾计）、
     * 长度 0 之外的全 0/负值不再报错。 */
    run_ok("%substr P1 \"abcdef\", 2\n"
           "%substr P2 \"abcdef\", 2, 3\n"
           "%substr P5 \"abcdef\", 1, 99\n"
           "%substr P6 \"abcdef\", 6, 0\n"
           "%substr P7 \"abcdef\", 2, -2\n"
           "%substr P8 \"abcdef\" 2,3\n"
           "db P1, P2, P5, P6, P7, P8\n",
           "db `b`, `bcd`, `abcdef`, ``, `bcde`, `bcd`\n");

    /* %substr 起始下标 ≤ 0 按 1 处理（NASM 静默同义，tatum 给告警）。 */
    run_warn("%substr S \"abcdef\", 0, 2\n"
             "db S\n",
             "db `ab`\n",
             "%substr start index 0 is treated as 1");

    /* %substr 起始下标越过串尾 → 空串（NASM 不报错，tatum 给告警）。 */
    run_warn("%substr S \"abcdef\", 9\n"
             "db S\n",
             "db ``\n",
             "%substr start index 9 is past the end of the string (6 byte(s))");

    /* %substr 负长度越过串首 → 空串（同样只告警）。 */
    run_warn("%substr S \"abc\", 2, -9\n"
             "db S\n",
             "db ``\n",
             "negative length in %substr leaves an empty result");

    /* 隐藏特性：%str 内部先展开；括号按嵌套深度配对；逗号保留；
     * 空参数为空串；内层字符串化产生的反引号会被再次转义；
     * 字符串化时反斜杠同样被转义。 */
    run_ok("%define X foo\n"
           "%define Y bar\n"
           "db %str(X)\n"
           "db %str( X + Y )\n"
           "db %str(1, 2)\n"
           "db %str()\n"
           "db %str(%str(a))\n"
           "db %str(a(b))\n"
           "db %str(\"a\\b\")\n"
           "db %str(X) %str(Y)\n",
           "db `foo`\n"
           "db `foo + bar`\n"
           "db `1, 2`\n"
           "db ``\n"
           "db `\\`a\\``\n"
           "db `a(b)`\n"
           "db `\"a\\\\b\"`\n"
           "db `foo` `bar`\n");

    /* 隐藏特性：%str 与 '(' 之间有空格时不构成运算符，%str 原样透传，
     * 括号内内容仍照常展开。 */
    run_ok("%define X foo\n"
           "db %str (X)\n",
           "db %str (foo)\n");

    /* 隐藏特性：%str 内部空白归一化为单个空格并去掉首尾空白；
     * 裸 % 与 %% 分别渲染为运算符与单个 %。 */
    run_ok("db %str(  a   b  )\n"
           "db %str(a %% b)\n"
           "db %str(a % b)\n",
           "db `a b`\n"
           "db `a % b`\n"
           "db `a % b`\n");

    /* 隐藏特性：%str 不能出现在行首，按未知指令报错。 */
    run_err("%str(a)\n"
            "db 1\n",
            "db 1\n",
            "unknown directive '%str'", 1);

    /* 隐藏特性：%str 括号未闭合时报专门的未闭合错误。 */
    run_err("db %str(a\n"
            "db 1\n",
            "db 1\n",
            "unterminated %str argument list", 1);

    /* ================================================================
     * 3. %+ 记号拼接
     * ================================================================ */

    /* 隐藏特性：行首 %+ 静默丢弃（无左操作数），但该行已被标记修改，
     * 因此仍输出一个空行；行尾 %+ 丢弃后正常输出其余内容。 */
    run_ok("%+\n"
           "db 1 %+\n"
           "db 2\n",
           "\n"
           "db 1\n"
           "db 2\n");

    /* 隐藏特性：拼接结果重新词法分析并再次展开（0x + ff 变成十六进制数）。 */
    run_ok("%define PRE 0x\n"
           "db PRE %+ ff\n",
           "db 0xff\n");

    /* 隐藏特性：%name 参与拼接时还原前缀（%e %+ ax 得 %eax）。 */
    run_ok("db %e %+ ax\n",
           "db %eax\n");

    /* 隐藏特性：参数代入后仍是 %name 形态，拼接后可形成新的指令记号。 */
    run_ok("%define cat(a,b) %1 %+ %2\n"
           "db cat(%e, ax)\n",
           "db %eax\n");

    /* ================================================================
     * 4. 多行宏：%macro / %imacro / %rmacro / %irmacro / %endmacro
     * ================================================================ */

    /* 隐藏特性：宏定义行与 %endmacro 行都不产生输出；调用行由宏体逐行替换。 */
    run_ok("%macro emit 1\n"
           "db %1\n"
           "%endmacro\n"
           "emit 7\n",
           "db 7\n");

    /* 隐藏特性：行首标签后的宏调用——标签按调用点单独成行输出。 */
    run_ok("%macro m 1\n"
           "db %1\n"
           "%endmacro\n"
           "label: m 3\n",
           "label:\n"
           "db 3\n");

    /* 隐藏特性：行首标签链后的宏调用——每个标签单独成行输出。 */
    run_ok("%macro m 1\n"
           "db %1\n"
           "%endmacro\n"
           "first: second: m 3\n",
           "first:\n"
           "second:\n"
           "db 3\n");

    /* 标签链后不是多行宏时，整行按普通行输出。 */
    run_ok("%macro m 1\n"
           "db %1\n"
           "%endmacro\n"
           "first: second: nop\n",
           "first: second: nop\n");

    /* 隐藏特性：%imacro 定义大小写不敏感的多行宏。 */
    run_ok("%imacro Shout 1\n"
           "db %1\n"
           "%endmacro\n"
           "shout 7\n",
           "db 7\n");

    /* 隐藏特性：%rmacro 允许直接递归，受统一展开深度上限约束。 */
    run_ok("%rmacro nest 1\n"
           "db %1\n"
           "%if %1 < 3\n"
           "nest (%1 + 1)\n"
           "%endif\n"
           "%endmacro\n"
           "nest 1\n",
           "db 1\n"
           "db (1 + 1)\n"
           "db ((1 + 1) + 1)\n");

    /* 隐藏特性：%irmacro 同时具备大小写不敏感与可递归。 */
    run_ok("%irmacro loop 1\n"
           "db %1\n"
           "%if %1 < 2\n"
           "LOOP (%1 + 1)\n"
           "%endif\n"
           "%endmacro\n"
           "loop 1\n",
           "db 1\n"
           "db (1 + 1)\n");

    /* 隐藏特性：普通 %macro 直接调用自身报递归错误，并提示改用 %rmacro。 */
    run_err("%macro bad 0\n"
            "bad\n"
            "%endmacro\n"
            "bad\n",
            "",
            "recursive invocation of macro 'bad' (declare with %rmacro)", 1);

    /* 隐藏特性：孤立的 %endmacro 报错（不产生输出）。 */
    run_err("%endmacro\n"
            "db 1\n",
            "db 1\n",
            "%endmacro without matching %macro", 1);

    /* 隐藏特性：范围形式 MIN-MAX 与默认值按位置对应（第 k 个缺省取列表第
     * k-min 项）；%0 是**补齐后**的个数（`min + 默认值个数`，ADR-0076 D3 —
     * nasm 3.02 的 `nasm -E` 对 `opt 1` 出 `db 3, 1, 30, 40`）。 */
    run_ok("%macro opt 1-3 30,40\n"
           "db %0, %1, %2, %3\n"
           "%endmacro\n"
           "opt 1\n"
           "opt 1, 2\n"
           "opt 1, 2, 3\n",
           "db 3, 1, 30, 40\n"
           "db 3, 1, 2, 40\n"
           "db 3, 1, 2, 3\n");

    /* 隐藏特性：默认值中的 %N 按已就位实参解析（可引用更早的参数）。 */
    run_ok("%macro two 0-2 a, %1\n"
           "db %0, %1, %2\n"
           "%endmacro\n"
           "two 5\n",
           "db 2, 5, 5\n");

    /* 隐藏特性：实参个数不在声明范围内时报错（范围形式给出区间）。 */
    run_err("%macro opt 1-3\n"
            "db %1\n"
            "%endmacro\n"
            "opt\n",
            "",
            "macro 'opt' expects between 1 and 3 argument(s), got 0", 1);

    /* 隐藏特性：精确个数形式的参数个数错误消息不同。 */
    run_err("%macro one 1\n"
            "db %1\n"
            "%endmacro\n"
            "one\n",
            "",
            "macro 'one' expects 1 argument(s), got 0", 1);

    /* 隐藏特性：重定义多行宏只警告并替换。 */
    run_warn("%macro m 0\n"
             "db 1\n"
             "%endmacro\n"
             "%macro m 0\n"
             "db 2\n"
             "%endmacro\n"
             "m\n",
             "db 2\n",
             "macro 'm' redefined");

    /* 隐藏特性：参数个数后可跟 .nolist 清单修饰，解析时忽略（ADR-0040 D1）。 */
    run_ok("%macro m 1.nolist\n"
           "db %1\n"
           "%endmacro\n"
           "m 7\n",
           "db 7\n");

    /* 隐藏特性：%imacro 同样接受 .nolist，且与助记符一样大小写不敏感。 */
    run_ok("%imacro M 1.NOLIST\n"
           "db %1\n"
           "%endmacro\n"
           "m 8\n",
           "db 8\n");

    /* 隐藏特性：区间形式的 .nolist 夹在区间与默认值之间（NASM 语法）。 */
    run_ok("%macro m 1-2.nolist 5\n"
           "db %1, %2\n"
           "%endmacro\n"
           "m 3\n",
           "db 3, 5\n");

    /* 负例：位置正确的 .nolist 只摘一个，多写的落入严格校验。 */
    run_err("%macro m 1.nolist.nolist\n"
            "db %1\n"
            "%endmacro\n",
            "",
            "unexpected token after parameter count in %macro", 1);

    /* 负例：.nolist 拼错不当作修饰，仍按参数个数后的多余记号报错。 */
    run_err("%macro m 1.nolsti\n"
            "db %1\n"
            "%endmacro\n",
            "",
            "unexpected token after parameter count in %macro", 1);

    /* 隐藏特性：%macro 定义体内可嵌套 %macro（按词法块同名/异名配对）。 */
    run_ok("%macro outer 0\n"
           "%macro inner 0\n"
           "db 1\n"
           "%endmacro\n"
           "inner\n"
           "%endmacro\n"
           "outer\n",
           "db 1\n");

    /* 隐藏特性：%rotate 把实参列表左移，移位量按补齐后的列表长度取模；
     * %rep 循环体不建立新宏上下文，可在循环中遍历实参。 */
    run_ok("%macro pair 2\n"
           "%rep 2\n"
           "db %1\n"
           "%rotate 1\n"
           "%endrep\n"
           "%endmacro\n"
           "pair 10, 20\n",
           "db 10\n"
           "db 20\n");

    /* 隐藏特性：负的 rotate 等价右移（-1 于长度 3 即左移 2）。 */
    run_ok("%macro r 3\n"
           "db %1 %2 %3\n"
           "%rotate -1\n"
           "db %1 %2 %3\n"
           "%endmacro\n"
           "r 1, 2, 3\n",
           "db 1 2 3\n"
           "db 3 1 2\n");

    /* 隐藏特性：%rotate 在宏外报错。 */
    run_err("%rotate 1\n"
            "db 1\n",
            "db 1\n",
            "%rotate outside of a macro", 1);

    /* 隐藏特性：%local 只影响其后的宏体行（声明前的同名标识符不替换）；
     * 局部名与 %% 共用 ..@<序号>.<名> 命名空间。 */
    run_ok("%macro m 0\n"
           "db x\n"
           "%local x\n"
           "db x\n"
           "%endmacro\n"
           "m\n",
           "db x\n"
           "db ..@1.x\n");

    /* 隐藏特性：%local 在宏外报错。 */
    run_err("%local x\n"
            "db 1\n",
            "db 1\n",
            "%local outside of a macro", 1);

    /* 隐藏特性：同一调用中重复 %local 报错。 */
    run_err("%macro m 0\n"
            "%local x, x\n"
            "%endmacro\n"
            "m\n",
            "",
            "local name 'x' already declared", 1);

    /* 隐藏特性：%%name 展开为 ..@<序号>.<name>；不同调用序号不同。 */
    run_ok("%macro spin 1\n"
           "%%top:\n"
           "dec %1\n"
           "jnz %%top\n"
           "%endmacro\n"
           "spin 3\n"
           "spin 5\n",
           "..@1.top:\n"
           "dec 3\n"
           "jnz ..@1.top\n"
           "..@2.top:\n"
           "dec 5\n"
           "jnz ..@2.top\n");

    /* 隐藏特性：%? 是调用拼写、%?? 是声明拼写；对大小写不敏感宏两者可不同。 */
    run_ok("%imacro Show 0\n"
           "db %?, %??\n"
           "%endmacro\n"
           "Show\n"
           "show\n",
           "db Show, Show\n"
           "db show, Show\n");

    /* 隐藏特性：%00 是 %% 局部标签前缀（含尾点），与 %%name 同序号。 */
    run_ok("%macro pair 0\n"
           "%%here:\n"
           "db %00 %+ lo\n"
           "%endmacro\n"
           "pair\n",
           "..@1.here:\n"
           "db ..@1.lo\n");

    /* 隐藏特性：%?/%??/%00 只在多行宏体内展开；位于文件顶层按行内 %name 透传。 */
    run_ok("db %?, %??, %00\n",
           "db %?, %??, %00\n");

    /* 隐藏特性：%exitmacro 只结束最内层宏，内层退出不影响外层继续执行。 */
    run_ok("%macro inner 0\n"
           "%exitmacro\n"
           "db dead\n"
           "%endmacro\n"
           "%macro outer 0\n"
           "inner\n"
           "db alive\n"
           "%endmacro\n"
           "outer\n",
           "db alive\n");

    /* 隐藏特性：%exitmacro 会跳过该宏内尚未执行完的 %rep 迭代及循环后语句。 */
    run_ok("%macro once 0\n"
           "%rep 5\n"
           "db 1\n"
           "%exitmacro\n"
           "%endrep\n"
           "db 0\n"
           "%endmacro\n"
           "once\n",
           "db 1\n");

    /* 隐藏特性：%exitmacro 停在未闭合 %if 中时，条件帧被静默丢弃，不报未闭合。 */
    run_ok("%macro early 0\n"
           "%if 1\n"
           "%exitmacro\n"
           "%endmacro\n"
           "early\n",
           "");

    /* 隐藏特性：%exitmacro 在宏外报错。 */
    run_err("%exitmacro\n"
            "db 1\n",
            "db 1\n",
            "%exitmacro outside of a macro", 1);

    /* ================================================================
     * 5. 循环：%rep / %endrep / %exitrep
     * ================================================================ */

    /* 隐藏特性：%rep 正文按词法块捕获，执行 expr 次（指令行自身无输出）。 */
    run_ok("%rep 3\n"
           "db 1\n"
           "%endrep\n",
           "db 1\n"
           "db 1\n"
           "db 1\n");

    /* 隐藏特性：0 次迭代仍完整捕获正文（正文内容不执行）。 */
    run_ok("%rep 0\n"
           "db 1\n"
           "%endrep\n"
           "db 2\n",
           "db 2\n");

    /* 隐藏特性：%rep 可嵌套，内层 %endrep 只结束最内层。 */
    run_ok("%rep 2\n"
           "%rep 2\n"
           "db 1\n"
           "%endrep\n"
           "%endrep\n",
           "db 1\n"
           "db 1\n"
           "db 1\n"
           "db 1\n");

    /* 隐藏特性：单次迭代上限 PP_MAX_REP(1000000)，超过在循环前报错。 */
    run_err("%rep 1000001\n"
            "db 1\n"
            "%endrep\n"
            "db 2\n",
            "db 2\n",
            "%rep iteration count 1000001 exceeds limit 1000000", 1);

    /* 隐藏特性：负迭代次数报错，正文不执行。 */
    run_err("%rep -1\n"
            "db 1\n"
            "%endrep\n"
            "db 2\n",
            "db 2\n",
            "negative iteration count in %rep", 1);

    /* 隐藏特性：%exitrep 立即结束当前及后续迭代，循环后的语句仍执行。 */
    run_ok("%rep 3\n"
           "db 1\n"
           "%exitrep\n"
           "%endrep\n"
           "db 2\n",
           "db 1\n"
           "db 2\n");

    /* 隐藏特性：孤立 %endrep 报错。 */
    run_err("%endrep\n"
            "db 1\n",
            "db 1\n",
            "%endrep without matching %rep", 1);

    /* 隐藏特性：未闭合的 %rep 在行源结束时报告，定位到 %rep 行。 */
    run_err("%rep 2\n"
            "db 1\n",
            "",
            "unterminated %rep block (missing %endrep)", 1);

    /* 隐藏特性：%exitrep 在 %rep 之外报错。 */
    run_err("%exitrep\n"
            "db 1\n",
            "db 1\n",
            "%exitrep outside of a %rep block", 1);

    /* ================================================================
     * 6. 条件指令：%if / %ifdef / %ifidn / %ifnum / ... / %elif / %else / %endif
     * ================================================================ */

    /* 隐藏特性：%if 表达式按 int64 求值，非零进入活动分支。 */
    run_ok("%if 1 + 2 * 3 == 7\n"
           "db 1\n"
           "%endif\n",
           "db 1\n");

    /* 隐藏特性：假分支内容不解析、不展开、不报错；%error/%fatal 同样被抑制。 */
    run_ok("%if 0\n"
           "%bogus\n"
           "%error nope\n"
           "%fatal dead\n"
           "db skipped\n"
           "%endif\n"
           "db 1\n",
           "db 1\n");

    /* 隐藏特性：%ifdef/%ifndef 同时在单行宏与多行宏两个命名空间查询。 */
    run_ok("%define one 1\n"
           "%macro two 0\n"
           "db 2\n"
           "%endmacro\n"
           "%ifdef one\n"
           "db a\n"
           "%endif\n"
           "%ifdef two\n"
           "db b\n"
           "%endif\n"
           "%ifndef three\n"
           "db c\n"
           "%endif\n",
           "db a\n"
           "db b\n"
           "db c\n");

    /* 隐藏特性：%ifidn 比较展开后的记号种类与文本；%ifidni 忽略大小写；
     * 括号内的逗号不切分参数。 */
    run_ok("%define NAME alpha\n"
           "%ifidn alpha, alpha\n"
           "db 1\n"
           "%endif\n"
           "%ifidn alpha, beta\n"
           "db 2\n"
           "%endif\n"
           "%ifidni Alpha, ALPHA\n"
           "db 3\n"
           "%endif\n"
           "%ifidn NAME, alpha\n"
           "db 4\n"
           "%endif\n"
           "%ifidn (a, b), (a, b)\n"
           "db 5\n"
           "%endif\n",
           "db 1\n"
           "db 3\n"
           "db 4\n"
           "db 5\n");

    /* 隐藏特性：%ifnum/%ifstr/%iftoken/%ifempty 都是先展开参数再判断形状：
     * 多记号表达式不算数字，多记号不算单 token，空宏算 empty。 */
    run_ok("%define NUM 42\n"
           "%define EMPTY\n"
           "%ifnum 42\n"
           "db 1\n"
           "%endif\n"
           "%ifnum NUM\n"
           "db 2\n"
           "%endif\n"
           "%ifnum 4 + 2\n"
           "db 3\n"
           "%endif\n"
           "%ifstr 'x'\n"
           "db 4\n"
           "%endif\n"
           "%iftoken foo\n"
           "db 5\n"
           "%endif\n"
           "%iftoken foo bar\n"
           "db 6\n"
           "%endif\n"
           "%ifempty EMPTY\n"
           "db 7\n"
           "%endif\n"
           "%ifempty foo\n"
           "db 8\n"
           "%endif\n",
           "db 1\n"
           "db 2\n"
           "db 4\n"
           "db 5\n"
           "db 7\n");

    /* 隐藏特性：%ifnidn/%ifnidni 是 %ifidn/%ifidni 的负向形式：两侧同样
     * 先宏展开、括号内逗号不切分；两侧不同才为真。 */
    run_ok("%define NAME alpha\n"
           "%ifnidn alpha, beta\n"
           "db 1\n"
           "%endif\n"
           "%ifnidn alpha, alpha\n"
           "db bad\n"
           "%endif\n"
           "%ifnidn NAME, beta\n"
           "db 2\n"
           "%endif\n"
           "%ifnidni Alpha, ALPHA\n"
           "db bad2\n"
           "%endif\n"
           "%ifnidni Alpha, beta\n"
           "db 3\n"
           "%endif\n"
           "%ifnidn (a, b), (a, b)\n"
           "db bad3\n"
           "%endif\n"
           "%ifnidn (a, b), (a, c)\n"
           "db 4\n"
           "%endif\n",
           "db 1\n"
           "db 2\n"
           "db 3\n"
           "db 4\n");

    /* 隐藏特性：%ifnnum/%ifnstr/%ifntoken/%ifnempty 仍先展开再判形状：
     * 多记号不是数字（%ifnnum 为真），空宏对 %ifntoken 为真、对
     * %ifnempty 为假；行尾注释不参与形状判断。 */
    run_ok("%define NUM 42\n"
           "%define EMPTY\n"
           "%ifnnum 4 + 2\n"
           "db 1\n"
           "%endif\n"
           "%ifnnum NUM\n"
           "db bad\n"
           "%endif\n"
           "%ifnstr foo\n"
           "db 2\n"
           "%endif\n"
           "%ifnstr 'x'\n"
           "db bad2\n"
           "%endif\n"
           "%ifntoken foo bar\n"
           "db 3\n"
           "%endif\n"
           "%ifntoken EMPTY\n"
           "db 4\n"
           "%endif\n"
           "%ifntoken foo ; comment\n"
           "db bad3\n"
           "%endif\n"
           "%ifnempty foo\n"
           "db 5\n"
           "%endif\n"
           "%ifnempty EMPTY\n"
           "db bad4\n"
           "%endif\n",
           "db 1\n"
           "db 2\n"
           "db 3\n"
           "db 4\n"
           "db 5\n");

    /* 隐藏特性：%elifnidn 等负向 elif 形式与 %ifn* 一一对应，仍只在
     * 前序分支均未命中时求值。 */
    run_ok("%if 0\n"
           "db 0\n"
           "%elifnidn a, b\n"
           "db 1\n"
           "%else\n"
           "db 2\n"
           "%endif\n"
           "%if 0\n"
           "db 3\n"
           "%elifnidn a, a\n"
           "db 4\n"
           "%elifnnum x y\n"
           "db 5\n"
           "%else\n"
           "db 6\n"
           "%endif\n",
           "db 1\n"
           "db 5\n");

    /* 隐藏特性：非活动分支中的负向条件指令同样先做宏参数代入再求值
     * （与正向 %elif 相同的代入例外）。 */
    run_ok("%macro pick 1\n"
           "%if 0\n"
           "%elifnidn %1, foo\n"
           "db 0\n"
           "%else\n"
           "db 1\n"
           "%endif\n"
           "%endmacro\n"
           "pick foo\n"
           "pick bar\n",
           "db 1\n"
           "db 0\n");

    /* 隐藏特性：负向条件参数不合法时报错且不压帧，文件末尾不会再报
     * 未闭合条件块（极性不影响错误路径）。 */
    run_err("%ifnidn foo\n"
            "db 1\n",
            "db 1\n",
            "%ifnidn expects two arguments separated by ','", 1);

    /* 隐藏特性：%ifmacro/%ifnmacro 只看多行宏命名空间（同名单行宏不算）。 */
    run_ok("%define single 1\n"
           "%macro multi 0\n"
           "db 9\n"
           "%endmacro\n"
           "%ifmacro single\n"
           "db bad\n"
           "%endif\n"
           "%ifmacro multi\n"
           "db ok\n"
           "%endif\n"
           "%ifnmacro single\n"
           "db single_not_multi\n"
           "%endif\n"
           "%ifnmacro multi\n"
           "db bad2\n"
           "%endif\n",
           "db ok\n"
           "db single_not_multi\n");

    /* 隐藏特性：%elif 只在前序分支均未命中时求值；%else 捕获其余情况。 */
    run_ok("%if 0\n"
           "db 0\n"
           "%elif 1\n"
           "db 1\n"
           "%else\n"
           "db 2\n"
           "%endif\n",
           "db 1\n");

    /* 隐藏特性：%elifdef 等系列形式与 %ifdef 一一对应。 */
    run_ok("%define a 1\n"
           "%ifdef nope\n"
           "db 0\n"
           "%elifdef a\n"
           "db 1\n"
           "%else\n"
           "db 2\n"
           "%endif\n",
           "db 1\n");

    /* 隐藏特性：已命中分支后，后续 %elif 参数即使非法也不求值、不报错。 */
    run_ok("%if 1\n"
           "db 1\n"
           "%elifenv a b\n"
           "db 2\n"
           "%endif\n",
           "db 1\n");

    /* 隐藏特性：无匹配 %if 的 %endif/%else/%elif 分别报错。 */
    run_err("%endif\n"
            "db 1\n",
            "db 1\n",
            "%endif without matching %if", 1);
    run_err("%else\n"
            "db 1\n",
            "db 1\n",
            "%else without matching %if", 1);
    run_err("%elif 1\n"
            "db 1\n",
            "db 1\n",
            "%elif without matching %if", 1);

    /* 隐藏特性：%else 之后再出现 %else 报错（第一个 else 仍生效）。 */
    run_err("%if 0\n"
            "%else\n"
            "%else\n"
            "%endif\n"
            "db 1\n",
            "db 1\n",
            "%else after %else", 1);

    /* 隐藏特性：%else 之后再出现 %elif 报错。 */
    run_err("%if 0\n"
            "%else\n"
            "%elif 1\n"
            "%endif\n"
            "db 1\n",
            "db 1\n",
            "%elif after %else", 1);

    /* 隐藏特性：文件结束时未闭合条件块报错，且错误定位到 %if 所在行（消息不含行号）。 */
    run_err("%if 1\n"
            "db 1\n",
            "db 1\n",
            "unterminated conditional block (missing %endif)", 1);

    /* 隐藏特性：%if 缺少表达式时报错，且不压入条件帧（避免产生级联未闭合）。 */
    run_err("%if\n"
            "db 1\n",
            "db 1\n",
            "expected expression in conditional directive", 1);

    /* ================================================================
     * 7. 上下文栈：%push / %pop / %repl / %ifctx / %ifnctx
     * ================================================================ */

    /* 隐藏特性：%push 可省略名字（空名上下文），仍可嵌套 %ifnctx 判断。 */
    run_ok("%push\n"
           "%ifnctx x\n"
           "db 1\n"
           "%endif\n"
           "%pop\n",
           "db 1\n");

    /* 隐藏特性：上下文栈后进先出，%pop 只弹出栈顶。 */
    run_ok("%push a\n"
           "%push b\n"
           "%ifctx b\n"
           "db 1\n"
           "%endif\n"
           "%pop\n"
           "%ifctx a\n"
           "db 2\n"
           "%endif\n"
           "%pop\n",
           "db 1\n"
           "db 2\n");

    /* 隐藏特性：%repl 替换栈顶上下文名，不改变层次。 */
    run_ok("%push a\n"
           "%repl b\n"
           "%ifctx b\n"
           "db 1\n"
           "%endif\n"
           "%ifnctx a\n"
           "db 2\n"
           "%endif\n"
           "%pop\n",
           "db 1\n"
           "db 2\n");

    /* 隐藏特性：%ifctx 上下文名比较大小写敏感。 */
    run_ok("%push Alpha\n"
           "%ifctx alpha\n"
           "db bad\n"
           "%endif\n"
           "%ifctx Alpha\n"
           "db good\n"
           "%endif\n"
           "%pop\n",
           "db good\n");

    /* 隐藏特性：文件结束时未 %pop 的上下文不报错（不会产生未闭合诊断）。 */
    run_ok("%push a\n"
           "db 1\n",
           "db 1\n");

    /* 隐藏特性：%pop 空栈报错。 */
    run_err("%pop\n"
            "db 1\n",
            "db 1\n",
            "%pop without matching %push", 1);

    /* 隐藏特性：%repl 空栈报错（与 %repl 缺名字是不同消息）。 */
    run_err("%repl b\n"
            "db 1\n",
            "db 1\n",
            "%repl without matching %push", 1);

    /* %repl 省略名字合法：栈顶变为匿名上下文（NASM 同义，ADR-0079 D4）。 */
    run_ok("%push a\n"
           "%repl\n"
           "%ifctx a\n"
           "db 9\n"
           "%else\n"
           "db 1\n"
           "%endif\n"
           "%pop\n",
           "db 1\n");
    run_err("%repl 1\n"
            "db 1\n",
            "db 1\n",
            "%repl expects a context identifier", 1);

    /* ================================================================
     * 8. 环境变量条件：%ifenv / %ifnenv
     * ================================================================ */

    /* 隐藏特性：非空值视为真；空值视为假（%ifnenv 为真）；
     * 不存在的变量视为假。 */
    CHECK(env_set("TATUM_UNIT_ENV_ON", "1") == 0);
    CHECK(env_set("TATUM_UNIT_ENV_EMPTY", "") == 0);
    (void)env_unset("TATUM_UNIT_ENV_NONE");
    run_ok("%ifenv TATUM_UNIT_ENV_ON\n"
           "db 1\n"
           "%endif\n"
           "%ifenv TATUM_UNIT_ENV_EMPTY\n"
           "db bad\n"
           "%endif\n"
           "%ifnenv TATUM_UNIT_ENV_EMPTY\n"
           "db 2\n"
           "%endif\n"
           "%ifnenv TATUM_UNIT_ENV_NONE\n"
           "db 3\n"
           "%endif\n",
           "db 1\n"
           "db 2\n"
           "db 3\n");
    (void)env_unset("TATUM_UNIT_ENV_ON");
    (void)env_unset("TATUM_UNIT_ENV_EMPTY");
    (void)env_unset("TATUM_UNIT_ENV_NONE");

    /* 隐藏特性：%ifenv 缺少变量名时报错。 */
    run_err("%ifenv\n"
            "db 1\n",
            "db 1\n",
            "%ifenv expects exactly one environment variable name", 1);

    /* ================================================================
     * 9. 文件指令：%include / %pathsearch / %depend
     * ================================================================ */

    /* 隐藏特性：%include 先相对"当前文件所在目录"搜索（输入名 in.s 即当前目录）。 */
    CHECK(write_file("unit_inc_a.inc", "db from_include\n"));
    run_ok("%include \"unit_inc_a.inc\"\n"
           "db after\n",
           "db from_include\n"
           "db after\n");
    remove("unit_inc_a.inc");

    /* 隐藏特性：当前目录找不到时按 pp_set_include_dirs 的 -I 目录顺序搜索。 */
    (void)MKDIR("unit_incdir");
    CHECK(write_file("unit_incdir/unit_inc_b.inc", "db from_I\n"));
    {
        const char *dirs[] = {"unit_incdir"};
        run_ok_dirs("%include \"unit_inc_b.inc\"\n", dirs, 1, "db from_I\n");
    }

    /* 隐藏特性：搜索顺序为当前目录优先于 -I 目录（同名文件取当前目录）。 */
    CHECK(write_file("unit_order.inc", "db cwd\n"));
    CHECK(write_file("unit_incdir/unit_order.inc", "db idir\n"));
    {
        const char *dirs[] = {"unit_incdir"};
        run_ok_dirs("%include \"unit_order.inc\"\n", dirs, 1, "db cwd\n");
    }
    remove("unit_order.inc");
    remove("unit_incdir/unit_order.inc");

    /* 隐藏特性：%include 的文件名参数可以是展开后得到单个字符串常量的宏。 */
    CHECK(write_file("unit_inc_c.inc", "db via_macro\n"));
    run_ok("%define INC \"unit_inc_c.inc\"\n"
           "%include INC\n",
           "db via_macro\n");
    remove("unit_inc_c.inc");

    /* 隐藏特性：%include 找不到文件时报错，后续行继续处理。 */
    run_err("%include \"unit_missing.inc\"\n"
            "db 1\n",
            "db 1\n",
            "include file 'unit_missing.inc' not found", 1);

    /* 隐藏特性：自包含文件在 PP_MAX_INCLUDE(64) 层触发嵌套上限错误。 */
    CHECK(write_file("unit_self.inc", "%include \"unit_self.inc\"\n"));
    run_err("%include \"unit_self.inc\"\n",
            "",
            "%include nesting exceeds 64 levels", 1);
    remove("unit_self.inc");

    /* 隐藏特性：Windows 下反斜杠路径分隔符同样可用于 %include。 */
#ifdef _WIN32
    CHECK(write_file("unit_incdir/unit_inc_b.inc", "db from_I\n"));
    run_ok("%include \"unit_incdir\\unit_inc_b.inc\"\n",
           "db from_I\n");
#endif
    remove("unit_incdir/unit_inc_b.inc");

    /* 隐藏特性：%pathsearch 找到文件后把"完整路径"以反引号字符串宏定义；
     * 路径由当前文件目录与实参拼接（无目录时前缀 ./）。 */
    CHECK(write_file("unit_path.inc", "db ignored\n"));
    run_ok("%pathsearch PS \"unit_path.inc\"\n"
           "db PS\n",
           "db `./unit_path.inc`\n");
    remove("unit_path.inc");

    /* 隐藏特性：%pathsearch 找不到时只报错、不定义宏。 */
    run_err("%pathsearch PS \"unit_no_path.inc\"\n"
            "db PS\n",
            "db PS\n",
            "pathsearch file 'unit_no_path.inc' not found", 1);

    /* 隐藏特性：%depend 只登记依赖不输出内容；同一文件多次 %depend/%include 去重。 */
    CHECK(write_file("unit_dep_a.inc", "db dep\n"));
    {
        Run r = do_run("%depend \"unit_dep_a.inc\"\n"
                       "%depend \"unit_dep_a.inc\"\n"
                       "%include \"unit_dep_a.inc\"\n",
                       '%', NULL, 0);
        CHECK(r.ok);
        CHECK_I64(r.cap.errors, 0);
        CHECK_I64(r.cap.warnings, 0);
        CHECK_STR(r.out, "db dep\n");
        CHECK_I64(r.ndeps, 1);
    }
    remove("unit_dep_a.inc");

    /* 隐藏特性：%depend 文件不存在时报错。 */
    run_err("%depend \"unit_missing_dep.inc\"\n"
            "db 1\n",
            "db 1\n",
            "depend file 'unit_missing_dep.inc' not found", 1);

    RMDIR("unit_incdir");

    /* ================================================================
     * 10. 诊断与终止：%error / %warning / %fatal / %dnl
     * ================================================================ */

    /* 隐藏特性：%error 的消息参数先展开；错误不终止后续行处理。 */
    run_err("%define WHY boom\n"
            "%error WHY\n"
            "db 1\n",
            "db 1\n",
            "boom", 1);

    /* 隐藏特性：%error 无消息时使用默认文本 "user error"。 */
    run_err("%error\n"
            "db 1\n",
            "db 1\n",
            "user error", 1);

    /* 隐藏特性：%warning 无消息时使用默认文本 "user warning"；警告不影响返回值。 */
    run_warn("%warning\n"
             "db 1\n",
             "db 1\n",
             "user warning");

    /* 隐藏特性：%warning 的消息参数同样先展开。 */
    run_warn("%define W careful\n"
             "%warning W\n"
             "db 1\n",
             "db 1\n",
             "careful");

    /* 隐藏特性：%fatal 立即终止全部处理（后续行不输出、未闭合 %if 不级联报错）。 */
    run_err("%if 1\n"
            "%fatal stop\n"
            "db dead\n"
            "%endif\n"
            "db dead2\n",
            "",
            "stop", 1);

    /* 隐藏特性：行首 %dnl 丢弃整行（连换行一起），不影响后续行。 */
    run_ok("%dnl\n"
           "db 1\n",
           "db 1\n");

    /* 隐藏特性：行内 %dnl 截断其后内容，其前内容照常输出。 */
    run_ok("db 1 %dnl db 2\n"
           "db 3\n",
           "db 1\n"
           "db 3\n");

    /* 隐藏特性：%dnl 在 %define 体内同样截断宏体。 */
    run_ok("%define D db 1 %dnl db 2\n"
           "D\n",
           "db 1\n");

    /* ================================================================
     * 11. 未知指令与自定义前缀
     * ================================================================ */

    /* 隐藏特性：未知 %bogus 按未知指令报错，且不影响后续行。 */
    run_err("%bogus\n"
            "db 1\n",
            "db 1\n",
            "unknown directive '%bogus'", 1);

    /* 隐藏特性：自定义前缀 '!' 下指令名照常识别。 */
    run_prefix("!define X 7\n"
               "db X\n",
               '!', "db 7\n");

    /* 隐藏特性：未知指令的诊断消息使用实际生效的前缀字符。 */
    {
        Run r = do_run("!bogus\n"
                       "db 1\n",
                       '!', NULL, 0);
        CHECK(!r.ok);
        CHECK_I64(r.cap.errors, 1);
        CHECK_STR(r.out, "db 1\n");
        CHECK_STR(r.cap.last_msg, "unknown directive '!bogus'");
    }

    /* ================================================================
     * 12. 预定义宏 __FILE__ / __LINE__
     * ================================================================ */

    /* 隐藏特性：__LINE__ 展开为当前执行的逻辑行号（MK_BUILTIN，展开时求值）。 */
    run_ok("db __LINE__\n"
           "db __LINE__\n",
           "db 1\n"
           "db 2\n");

    /* 隐藏特性：__FILE__ 展开为反引号字符串字面量，内容是当前行源文件名。 */
    run_ok("db __FILE__\n",
           "db `in.s`\n");

    /* 隐藏特性：单行宏包装后仍取调用行（C 语义）——__LINE__ 在展开时按
     * 当前执行行求值，而不是 %define 定义处的行号。 */
    run_ok("%define L __LINE__\n"
           "db L\n",
           "db 2\n");

    /* 隐藏特性：多行宏体内的 __LINE__ 取调用点行号（宏体行以调用位置执行）。 */
    run_ok("%macro M 0\n"
           "db __LINE__\n"
           "%endmacro\n"
           "M\n",
           "db 4\n");

    /* 隐藏特性：%assign 在定义时冻结 __LINE__ 的值（MK_NUM），
     * 与 %define 的调用时求值形成对照。 */
    run_ok("%assign L __LINE__\n"
           "db L\n",
           "db 1\n");

    /* 隐藏特性：__LINE__ 可参与 %if 表达式（条件行也是正在执行的行）。 */
    run_ok("db 0\n"
           "%if __LINE__ == 2\n"
           "db 1\n"
           "%endif\n",
           "db 0\n"
           "db 1\n");

    /* 隐藏特性：预定义宏可被 %undef 删除，之后按普通未知标识符原样透传。 */
    run_ok("%undef __LINE__\n"
           "db __LINE__\n",
           "db __LINE__\n");

    /* 隐藏特性：预定义宏可被重定义，静默生效（NASM 亦静默，ADR-0040 D2）。 */
    run_ok("%define __FILE__ \"user\"\n"
           "db __FILE__\n",
           "db \"user\"\n");

    /* 隐藏特性：宏名大小写敏感，__file__ 不是预定义宏，原样透传。 */
    run_ok("db __file__\n",
           "db __file__\n");

    /* 隐藏特性：%include 文件中 __FILE__ 为实际打开的路径（相对路径经
     * 当前文件目录拼接后为 "./name" 形式）。 */
    CHECK(write_file("inc_builtin.s", "db __FILE__\n"));
    run_ok("%include \"inc_builtin.s\"\n",
           "db `./inc_builtin.s`\n");
    remove("inc_builtin.s");

    /* 隐藏特性：__COUNTER__ 每次展开递增，从 0 开始。 */
    run_ok("db __COUNTER__\n"
           "db __COUNTER__\n"
           "db __COUNTER__\n",
           "db 0\n"
           "db 1\n"
           "db 2\n");

    /* 隐藏特性：同一行多次展开各自计数。 */
    run_ok("dw __COUNTER__ + __COUNTER__\n",
           "dw 0 + 1\n");

    /* 隐藏特性：%define 包装后每次调用各计一次（懒展开，调用时求值）。 */
    run_ok("%define C __COUNTER__\n"
           "db C\n"
           "db C\n",
           "db 0\n"
           "db 1\n");

    /* 隐藏特性：%xdefine 在定义时展开并冻结，计数只发生一次。 */
    run_ok("%xdefine C __COUNTER__\n"
           "db C\n"
           "db C\n",
           "db 0\n"
           "db 0\n");

    /* 隐藏特性：实参预展开只计一次——%define P(x) x + x 中同一实参的
     * __COUNTER__ 展开结果被代入两处，值相同。 */
    run_ok("%define P(x) x + x\n"
           "db P(__COUNTER__)\n"
           "db __COUNTER__\n",
           "db 0 + 0\n"
           "db 1\n");

    /* 隐藏特性：计数跨多行宏调用持续递增，不会因调用而重置。 */
    run_ok("%macro M 0\n"
           "db __COUNTER__\n"
           "%endmacro\n"
           "M\n"
           "M\n",
           "db 0\n"
           "db 1\n");

    /* ================================================================
     * 12b. 标准宏族 __?…?__（ADR-0080）
     * ================================================================ */

    /* 内置宏参与 %ifdef，且大小写敏感 */
    run_ok("%ifdef __?FILE?__\ndb 1\n%else\ndb 2\n%endif\n"
           "%ifdef __?file?__\ndb 3\n%else\ndb 4\n%endif\n",
           "db 1\n"
           "db 4\n");

    /* 数值族：默认 pass=3（只预处理）、bits=16，版本报方言兼容级别 */
    run_ok("db __?BITS?__, __?PASS?__, __?NASM_MAJOR?__, __?NASM_MINOR?__\n",
           "db 16, 3, 3, 2\n");
    run_ok("bits 64\ndb __?BITS?__, __?PTR?__\n",
           "bits 64\ndb 64, qword\n");

    /* __?LINE?__ 取记号所在行（宏体内 = 定义处），与 __LINE__ 不同 */
    run_ok("%macro M 0\ndb __?LINE?__\n%endmacro\nM\n",
           "db 2\n");

    /* 裸标识符形态与反引号文件名 */
    run_ok("db __?OUTPUT_FORMAT?__\n", "db bin\n");
    run_ok("db __?FILE?__\n", "db `in.s`\n");

    /* __?SECT?__ 只跟裸 section，方括号形式不更新 */
    run_ok("section .data\ndb __?SECT?__\n"
           "[section .rodata]\ndb __?SECT?__\n",
           "section .data\ndb [section .data]\n"
           "[section .rodata]\ndb [section .data]\n");

    /* 与预定义宏一样可 %undef */
    run_ok("%undef __?FILE?__\ndb __?FILE?__\n", "db __?FILE?__\n");

    /* ================================================================
     * 13. 宏展开回溯链（宏体内诊断附带 note，由内向外）
     * ================================================================ */

    /* 隐藏特性：多行宏体内的错误附带 note，指出错误来自哪个宏调用；
     * note 位置为该宏的调用点（宏体行号统一指向调用行）。
     * ADR-0098：调用链 note 之后还附带定义处 note（PP105），指向
     * 实际产生诊断的宏体行，而不是 %macro 指令行。 */
    run_err_bt("%macro m 0\n"
               "%bogus\n"
               "%endmacro\n"
               "db 1\n"
               "m\n",
               "db 1\n",
               "unknown directive '%bogus'", 1,
               "in.s:5: in macro 'm' invoked from here\n"
               "in.s:2: from macro 'm' defined here\n");

    /* 隐藏特性：嵌套宏的回溯链由内向外逐帧列出；定义处附注按外层→内层。 */
    run_err_bt("%macro outer 0\n"
               "inner\n"
               "%endmacro\n"
               "%macro inner 0\n"
               "%bogus\n"
               "%endmacro\n"
               "outer\n",
               "",
               "unknown directive '%bogus'", 1,
               "in.s:7: in macro 'inner' invoked from here\n"
               "in.s:7: in macro 'outer' invoked from here\n"
               "in.s:2: from macro 'outer' defined here\n"
               "in.s:5: from macro 'inner' defined here\n");

    /* 隐藏特性：顶层（不在任何宏内）的错误不附带 note。 */
    run_err_bt("%bogus\n",
               "",
               "unknown directive '%bogus'", 1,
               "");

    /* 隐藏特性：每条错误各自附带一份回溯链（不是每行合并一次），
     * 定义处 note 也随链各自发一份，指向各自出错的宏体行。 */
    run_err_bt("%macro m 0\n"
               "%bogus\n"
               "%bogus2\n"
               "%endmacro\n"
               "m\n",
               "",
               "unknown directive '%bogus2'", 2,
               "in.s:5: in macro 'm' invoked from here\n"
               "in.s:2: from macro 'm' defined here\n"
               "in.s:5: in macro 'm' invoked from here\n"
               "in.s:3: from macro 'm' defined here\n");

    /* 隐藏特性：宏体内的警告同样附带回溯 note，且 note 不计入警告数；
     * 定义处 note 计入 notes，但仍不计入 warnings/errors。 */
    {
        Run r = do_run("%macro m 0\n"
                       "%warning careful\n"
                       "%endmacro\n"
                       "m\n",
                       '%', NULL, 0);
        CHECK(r.ok);
        CHECK_I64(r.cap.errors, 0);
        CHECK_I64(r.cap.warnings, 1);
        CHECK_I64(r.cap.notes, 2);
        CHECK_STR(r.cap.last_msg, "careful");
        CHECK_STR(r.cap.notes_text,
                  "in.s:4: in macro 'm' invoked from here\n"
                  "in.s:2: from macro 'm' defined here\n");
    }

    /* %rep 迭代建立回溯帧：先列出 %rep 帧，再列出外围宏链。
     * %rep 帧自身不出定义处附注，外层宏帧的坐标停在转交诊断的 %rep 行。 */
    run_err_bt("%macro m 0\n"
               "%rep 1\n"
               "%bogus\n"
               "%endrep\n"
               "%endmacro\n"
               "m\n",
               "",
               "unknown directive '%bogus'", 1,
               "in.s:6: in %rep body (iteration 1) from here\n"
               "in.s:6: in macro 'm' invoked from here\n"
               "in.s:2: from macro 'm' defined here\n");

    /* 单行宏展开建立回溯帧：先列出单行宏帧，再列出外围多行宏。
     * 单行宏（%define）不出定义处附注，只有多行宏 m 出。 */
    run_err_bt("%define s %str(abc\n"
               "%macro m 0\n"
               "db s\n"
               "%endmacro\n"
               "m\n",
               "",
               "unterminated %str argument list", 1,
               "in.s:5: in macro 's' expanded from here\n"
               "in.s:5: in macro 'm' invoked from here\n"
               "in.s:3: from macro 'm' defined here\n");

    /* 嵌套单行宏：由内向外列出各展开帧。 */
    run_err_bt("%define C() 1\n"
               "%define F(x) C(x)\n"
               "%define G F(1)\n"
               "G\n",
               "",
               "macro 'C' expects 0 argument(s), got 1", 1,
               "in.s:3: in macro 'F' expanded from here\n"
               "in.s:4: in macro 'G' expanded from here\n");

    /* 隐藏特性：宏在 %include 文件中调用时，note 位置指向包含文件；
     * 定义处附注也用定义时所在的文件，而不是主文件。 */
    CHECK(write_file("unit_inc_bt.inc",
                     "%macro m 0\n"
                     "%bogus\n"
                     "%endmacro\n"
                     "m\n"));
    run_err_bt("%include \"unit_inc_bt.inc\"\n",
               "",
               "unknown directive '%bogus'", 1,
               "./unit_inc_bt.inc:4: in macro 'm' invoked from here\n"
               "./unit_inc_bt.inc:2: from macro 'm' defined here\n");
    remove("unit_inc_bt.inc");

    /* ---------------- 预处理器函数（ADR-0077） ---------------- */
    /* 数值族 */
    run_ok("db %abs(-3)\n", "db 3\n");
    run_ok("db %abs(1-5)\n", "db 4\n");
    run_ok("db %eval(1+2*3)\n", "db 7\n");
    run_ok("db %eval(2+3,2*3)\n", "db 5,6\n");
    run_ok("dw %hex(255)\n", "dw 0xff\n");
    run_ok("db %count(1,2,3)\n", "db 3\n");
    run_ok("db %count()\n", "db 1\n");
    run_ok("db %count(a,)\n", "db 2\n");
    /* %count 不展开单行宏与嵌套函数调用，只做 %[...] 间接展开 */
    run_ok("%define L a,b,46\ndb %count(L)\n", "db 1\n");
    run_ok("%define L a,b,46\ndb %count(%[L])\n", "db 3\n");
    run_ok("db %count(%count(1,2,3))\n", "db 1\n");
    run_ok("db %find(a,b,a,c)\n", "db 2\n");
    run_ok("db %find(a,b,c,d)\n", "db 0\n");
    run_ok("db %findi(A,b,a,c)\n", "db 2\n");
    run_ok("db %strlen('abcd')\n", "db 4\n");
    run_ok("db %strlen(12)\n", "db 2\n");
    run_ok("db %strlen(%chr(0))\n", "db 1\n");
    run_ok("db %ord('A')\n", "db 65\n");
    run_ok("db %ord('ABCD',2,2)\n", "db 66,67\n");
    run_ok("db %ord('ABCD',2,0)\n", "db\n");
    /* 字符串族 */
    run_ok("db %substr('abcdef',2), 0\n", "db `bcdef`, 0\n");
    run_ok("db %substr('abcdef',2,3), 0\n", "db `bcd`, 0\n");
    run_ok("db %substr('abcdef',9,2), 0\n", "db ``, 0\n");
    run_ok("db %strcat('ab','cd'), 0\n", "db `abcd`, 0\n");
    run_ok("db %strcat(), 0\n", "db ``, 0\n");
    run_ok("db %b2hs('AB'), 0\n", "db `4142`, 0\n");
    run_ok("db %b2hs('AB',':'), 0\n", "db `41:42`, 0\n");
    run_ok("db %hs2b('41 42'), 0\n", "db `AB`, 0\n");
    run_ok("db %chr(65,66), 0\n", "db `AB`, 0\n");
    run_ok("db %num(255), 0\n", "db `255`, 0\n");
    run_ok("db %num(255,4), 0\n", "db `0255`, 0\n");
    run_ok("db %num(255,2), 0\n", "db `55`, 0\n");
    run_ok("db %num(255,0,-16), 0\n", "db `0xff`, 0\n");
    run_ok("db %num(0), 0\n", "db `0`, 0\n");
    run_ok("%define t %tok('1,2')\ndb t\n", "db 1,2\n");
    /* 选择族 */
    run_ok("db %sel(2,10,20,30)\n", "db 20\n");
    run_ok("db %cond(1,7,8)\n", "db 7\n");
    run_ok("db %cond(0,7,8)\n", "db 8\n");
    run_ok("bits 16\ndb %selbits(1,2,4)\n", "bits 16\ndb 1\n");
    run_ok("bits 32\ndb %selbits(1,2,4)\n", "bits 32\ndb 2\n");
    run_ok("bits 64\ndb %selbits(1,2)\n", "bits 64\ndb 2\n");
    run_ok("db 1%null(,2), 3\n", "db 1, 3\n");
    /* %sel 越界：告警 + 空展开 */
    run_warn("db %sel(0,10), 0x55\n", "db , 0x55\n",
             "%sel selector 0 is out of range, expanding to nothing");
    /* %map：宏参数的分组与 `&` 形参修饰符（字符串化） */
    run_ok("%define p(x) x\n%define q(&x) x\ndb %map(p,1,2), %map(q,1,2)\n",
           "db 1,2, `1`,`2`\n");
    run_ok("%define m(x,y) y\ndb %map(m::2,10,11,12,13)\n", "db 11,13\n");
    /* 谓词族：与 %if 同一份求值器 */
    run_ok("%define a 1\ndb %isdef(a)\n", "db 1\n");
    run_ok("db %isdef(nosuch)\n", "db 0\n");
    run_ok("db %isdef(%strlen)\n", "db 1\n");
    /* 预处理器函数在 % 前缀命名空间里：裸标识符不算定义 */
    run_ok("db %isdef(strlen)\n", "db 0\n");
    run_ok("db %isidn(1,1)\n", "db 1\n");
    run_ok("db %isidn(1,2)\n", "db 0\n");
    run_ok("db %isidni(A,a)\n", "db 1\n");
    run_ok("db %isnum(12)\n", "db 1\n");
    run_ok("db %isnum(-12)\n", "db 1\n");
    run_ok("db %isnum('12')\n", "db 0\n");
    run_ok("db %isstr('x')\n", "db 1\n");
    run_ok("db %istoken(-1)\n", "db 0\n");
    run_ok("db %isempty()\n", "db 1\n");
    run_ok("db %isnempty()\n", "db 0\n");
    /* %define 形参声明修饰符：`&` 转引号字符串，`a+` 贪婪 */
    run_ok("%define f(&x) x\ndb f(hi)\n", "db `hi`\n");
    run_ok("%define f(&&x) x\ndb f('hi')\n", "db 'hi'\n");
    run_ok("%define G(a+) a\ndb G(4,5,6)\n", "db 4,5,6\n");
    run_ok("%define G(a+) %count(a)\ndb G(1,2,3)\n", "db 3\n");
    /* %!NAME：环境变量值按记号插入；不存在则告警 + 空展开 */
    CHECK(env_set("TATUM_UNIT_ENV_ON", "hi") == 0);
    run_ok("db %!TATUM_UNIT_ENV_ON, 0\n", "db hi, 0\n");
    run_ok("db %strlen(%!TATUM_UNIT_ENV_ON)\n", "db 2\n");
    run_warn("db %!TATUM_UNIT_ENV_NOPE, 0\n", "db , 0\n",
             "nonexistent environment variable 'TATUM_UNIT_ENV_NOPE'");
    /* 参数个数与类型错误 */
    run_err("db %abs(1,2)\n", "",
            "%abs expects 1 argument(s), got 2", 1);
    run_err("db %num(1,2,3,4)\n", "",
            "%num expects 1-3 argument(s), got 4", 1);
    run_err("db %num(1,0,-7)\n", "",
            "%num base -7 is not supported (use 2-64 or -2/-8/-10/-16)", 1);
    run_err("db %num(1,0,65)\n", "",
            "%num base 65 is out of range (2-64)", 1);
    run_err("db %realpath(abc)\n", "",
            "%realpath expects a quoted string", 1);

    /* ---------------- 条件与杂项指令（ADR-0078） ---------------- */
    /* %ifdirective：预处理器指令带 %、汇编伪指令裸名，其余（含指令名）为假 */
    run_ok("%ifdirective %define\ndb 1\n%else\ndb 2\n%endif\n", "db 1\n");
    run_ok("%ifdirective %nosuch\ndb 1\n%else\ndb 2\n%endif\n", "db 2\n");
    run_ok("%ifdirective db\ndb 1\n%else\ndb 2\n%endif\n", "db 1\n");
    /* ADR-0083：`default` 现在是汇编伪指令，能力回答必须跟着分派链走。 */
    run_ok("%ifdirective default\ndb 1\n%else\ndb 2\n%endif\n", "db 1\n");
    /* ADR-0198：宽数据与保留伪指令全部进入汇编伪指令名字表。 */
    run_ok("%ifdirective dt\ndb 1\n%else\ndb 2\n%endif\n", "db 1\n");
    run_ok("%ifdirective do\ndb 1\n%else\ndb 2\n%endif\n", "db 1\n");
    run_ok("%ifdirective dy\ndb 1\n%else\ndb 2\n%endif\n", "db 1\n");
    run_ok("%ifdirective dz\ndb 1\n%else\ndb 2\n%endif\n", "db 1\n");
    run_ok("%ifdirective rest\ndb 1\n%else\ndb 2\n%endif\n", "db 1\n");
    run_ok("%ifdirective reso\ndb 1\n%else\ndb 2\n%endif\n", "db 1\n");
    run_ok("%ifdirective resy\ndb 1\n%else\ndb 2\n%endif\n", "db 1\n");
    run_ok("%ifdirective resz\ndb 1\n%else\ndb 2\n%endif\n", "db 1\n");
    run_ok("%ifdirective mov\ndb 1\n%else\ndb 2\n%endif\n", "db 2\n");
    /* ADR-0251：`reflect` 在默认 tatum 方言的分派链上，能力回答必须同步（TC-404）。 */
    run_ok("%ifdirective reflect\ndb 1\n%else\ndb 2\n%endif\n", "db 1\n");
    run_ok("%ifndirective reflect\ndb 1\n%else\ndb 2\n%endif\n", "db 2\n");
    /* 无参 → 假；引号串先解码再判；只看第一个记号 */
    run_ok("%ifdirective\ndb 1\n%else\ndb 2\n%endif\n", "db 2\n");
    run_ok("%ifdirective \"%ifndef\"\ndb 1\n%else\ndb 2\n%endif\n", "db 1\n");
    run_ok("%ifdirective %define x\ndb 1\n%else\ndb 2\n%endif\n", "db 1\n");
    run_ok("%ifdirective x %define\ndb 1\n%else\ndb 2\n%endif\n", "db 2\n");
    run_ok("%ifndirective %nosuch\ndb 1\n%else\ndb 2\n%endif\n", "db 1\n");
    run_ok("db %isdirective(%define), %isndirective(%nosuch)\n", "db 1, 1\n");
    run_ok("%if 0\ndb 0\n%elifdirective %define\ndb 1\n%endif\n", "db 1\n");

    /* %iffile：实参必须是引号串；目录不算文件；不搜索 include 路径 */
    FILE *iff = fopen("unit_iffile.bin", "wb");
    CHECK(iff != NULL);
    fputs("x", iff);
    fclose(iff);
    run_ok("%iffile \"unit_iffile.bin\"\ndb 1\n%else\ndb 2\n%endif\n", "db 1\n");
    run_ok("%iffile \"nosuch.bin\"\ndb 1\n%else\ndb 2\n%endif\n", "db 2\n");
    run_ok("%iffile \"sub/\"\ndb 1\n%else\ndb 2\n%endif\n", "db 2\n");
    run_ok("db %isfile(\"unit_iffile.bin\"), %isnfile(\"nosuch.bin\")\n",
           "db 1, 1\n");
    /* 多余实参告警后忽略（NASM 的 pp-trailing 口径） */
    run_warn("%iffile \"unit_iffile.bin\" \"nosuch.bin\"\ndb 1\n%else\ndb 2\n%endif\n",
             "db 1\n", "trailing garbage after `%iffile' ignored");
    run_err("%iffile\ndb 1\n", "db 1\n", "`%iffile' expects a file name", 1);
    run_err("db %isfile(1)\n", "db 0\n", "`%isfile' expects a file name", 1);
    remove("unit_iffile.bin");

    /* %note：没有清单时纯 no-op（消息照常展开，不产生诊断） */
    run_ok("%note \"hi\"\ndb 1\n", "db 1\n");
    run_ok("%define W 42\n%note val is W\ndb 1\n", "db 1\n");

    /* %pragma：未知命名空间/未知键静默；limit 改活动值 */
    run_ok("%pragma ignore whatever\ndb 1\n", "db 1\n");
    run_ok("%pragma nosuchns ns arg\ndb 1\n", "db 1\n");
    run_ok("%pragma preproc sane_empty_expansion\ndb 1\n", "db 1\n");
    run_ok("%pragma limit nosuch 5\ndb 1\n", "db 1\n");
    run_ok("%pragma limit rep 3\ndb %limit(rep)\n", "db 3\n");
    /* current 与 reset/default 分开：reset 回编译期默认 */
    run_ok("%pragma limit rep 3\ndd %limit(rep), %limit(rep,reset)\n",
           "dd 3, 1000000\n");
    run_ok("dd %limit(rep,maximum)\n", "dd 4294967295\n");
    /* 上限 0 = 不限制 */
    run_ok("%pragma limit rep 0\n%rep 3\ndb 7\n%endrep\n",
           "db 7\ndb 7\ndb 7\n");
    run_err("%pragma limit rep 1\n%rep 2\ndb 1\n%endrep\n", "",
            "%rep iteration count 2 exceeds limit 1", 1);
    run_err("%pragma limit rep xx\ndb 1\n", "db 1\n",
            "%pragma limit expects a decimal value, got 'xx'", 1);

    /* %line 只改报告（字节不变）；非法行号报错 */
    run_ok("%line 100\ndb 1\n", "db 1\n");
    run_ok("%line 100+2\ndb 1\n%line 0\ndb 2\n", "db 1\ndb 2\n");
    run_ok("%line 50 other.asm\ndb 1\n", "db 1\n");
    run_err("%line abc\ndb 1\n", "db 1\n",
            "`%line' expects a line number", 1);

    /* %! + 引号串：变量名含非标识符字符时用它（手册 5.7.13 → 5.14.2） */
    CHECK(env_set("TATUM_UNIT_ENV_ON", "hi") == 0);
    run_ok("db %!\"TATUM_UNIT_ENV_ON\", 0\n", "db hi, 0\n");
    run_warn("db %!\"TATUM_UNIT_ENV_NOPE\", 0\n", "db , 0\n",
             "nonexistent environment variable 'TATUM_UNIT_ENV_NOPE'");
    /* ---- 上下文局部名与栈帧（ADR-0079 / TC-115） ---- */

    /* %$name / %$$name：命中本层局部宏则展开，否则降级为 ..@<序号>.<名字> */
    run_ok("%push c\n%$val equ 7\ndb %$val\n%pop\n",
           "..@1.val equ 7\ndb ..@1.val\n");
    run_ok("%push a\n%$v equ 1\n%push b\ndb %$$v\n%pop\n%pop\n",
           "..@1.v equ 1\ndb ..@1.v\n");
    run_ok("%push c\n%define %$loc 4\ndb %$loc\n%pop\n", "db 4\n");
    run_ok("%push c\n%assign %$n 5\ndb %$n\n%pop\n", "db 5\n");
    /* 局部宏名大小写敏感；%pop 的名字比较大小写不敏感 */
    run_ok("%push c\n%define %$Loc 1\n%define %$loc 2\ndb %$Loc, %$loc\n%pop\n",
           "db 1, 2\n");
    run_ok("%push Abc\n%pop aBC\ndb 1\n", "db 1\n");
    /* 匿名上下文；编号是创建序号，弹出不回收 */
    run_ok("%push\n%$v equ 2\ndb %$v\n%pop\n", "..@1.v equ 2\ndb ..@1.v\n");
    run_ok("%push a\n%pop\n%push b\n%$x equ 1\ndb %$x\n%pop\n",
           "..@2.x equ 1\ndb ..@2.x\n");
    /* 错误路径：栈空、层数不足、%pop 名字不匹配（不弹栈） */
    run_err("%$x equ 1\ndb 1\n", "%$x equ 1\ndb 1\n",
            "'%$x': context stack is empty", 1);
    run_err("%push a\n%$$x equ 1\n%pop\n", "%$$x equ 1\n",
            "'x': context stack is only 1 level deep", 1);
    run_err("%push a\n%push b\n%pop a\ndb %$x\n%pop\n%pop\n", "db ..@2.x\n",
            "'%pop' in wrong context: b, expected a", 1);

    /* %stacksize：四种模型的偏移与基址寄存器，与 bits 无关 */
    run_ok("%stacksize flat\n%arg a:word\nmov eax, [a]\n",
           "mov eax, [(ebp+8)]\n");
    run_ok("%stacksize flat64\n%arg a:dword\nmov rax, [a]\n",
           "mov rax, [(rbp+16)]\n");
    run_ok("%stacksize small\n%arg a:word\nmov ax, [a]\n", "mov ax, [(bp+6)]\n");
    run_ok("%stacksize large\n%arg a:word\nmov ax, [a]\n", "mov ax, [(bp+4)]\n");
    /* 步长按栈槽对齐；一行多参数；ArgOffset 跨指令累加 */
    run_ok("%stacksize flat\n%arg a:word, b:dword\n%arg c:oword\n"
           "mov eax, [a]\nmov eax, [b]\nmov eax, [c]\n",
           "mov eax, [(ebp+8)]\nmov eax, [(ebp+12)]\nmov eax, [(ebp+16)]\n");
    /* %local：负偏移 + %$localsize 累加（尾缀 `= N` 忽略） */
    run_ok("%push f\n%assign %$localsize 0\n%stacksize flat\n"
           "%local a:dword, b:word\n%local c:byte = 8\ndb %$localsize\n"
           "mov eax, [a]\nmov eax, [b]\nmov eax, [c]\n%pop\n",
           "db 12\nmov eax, [(ebp-4)]\nmov eax, [(ebp-8)]\nmov eax, [(ebp-12)]\n");
    /* 无冒号的 %local 仍是宏局部标签（有意偏离，ADR-0079 D5） */
    run_err("%local a\n", "", "%local outside of a macro", 1);
    /* 错误路径 */
    run_err("%stacksize tiny\ndb 1\n", "db 1\n",
            "'%stacksize' invalid size type 'tiny'", 1);
    run_err("%stacksize\ndb 1\n", "db 1\n",
            "%stacksize requires a stack model (flat, flat64, small, large)", 1);
    run_err("%arg\ndb 1\n", "db 1\n",
            "%arg expects at least one 'NAME:SIZE' declaration", 1);
    run_err("%arg a\ndb 1\n", "db 1\n",
            "%arg expects 'NAME:SIZE' declarations", 1);
    run_err("%arg a:\ndb 1\n", "db 1\n",
            "%arg is missing the size type of 'a'", 1);
    run_err("%arg a:foo\ndb 1\n", "db 1\n",
            "'foo' is not a size type in %arg", 1);
    run_err("%local t:dword\ndb 1\n", "db 1\n",
            "'%$localsize': context stack is empty", 1);
    run_err("%push f\n%local t:dword\ndb 1\n%pop\n", "db 1\n",
            "%local needs %$localsize defined by %assign in the current "
            "context", 1);

    /* ---- 标准宏包 `%use` 与能力谓词（ADR-0081 / TC-117） ---- */

    /* 包源码的输出被丢弃，但宏定义副作用留下；加载本身也不发告警 */
    run_ok("%use fp\n%ifdef float8\ndb 1\n%else\ndb 2\n%endif\n", "db 1\n");
    /* macros.pl 的别名少一个下划线：USE_FP 真、USE_FP（无内嵌下划线）假。
     * `%ifdef` 必须跟着别名走到目标，目标未定义就算假（不是「别名存在即真」）。 */
    run_ok("%use fp\n"
           "%ifdef __?USE_FP?__\ndb 1\n%else\ndb 2\n%endif\n"
           "%ifdef __USE_FP__\ndb 3\n%else\ndb 4\n%endif\n",
           "db 1\ndb 4\n");
    /* usable 看包表（未加载也为真），using 只看加载状态 */
    run_ok("%ifusable fp\ndb 1\n%else\ndb 2\n%endif\n"
           "%ifusing fp\ndb 3\n%else\ndb 4\n%endif\n"
           "%use fp\n%ifusing fp\ndb 5\n%endif\n",
           "db 1\ndb 4\ndb 5\n");
    run_err("%use nope\ndb 1\n", "db 1\n",
            "unknown `%use' package: `nope'", 1);

    /* `%[...]` 紧贴在标识符两侧要先粘成完整名字再展开（smartalign 依赖） */
    run_ok("%define N 16\n%define FOO_16 7\ndb FOO_%[N]\n", "db 7\n");
    /* smartalign 的 `%assign` 在汇编前就要 `$`/`$$`：bin 模型下 `$$` = 0 */
    run_ok("%use smartalign\ndb 1\n%assign X ($-$$)\ndb X\n", "db 1\ndb 1\n");
    /* `%?` 自名带不展开标记：`vtern` 能调到同名真指令而不是递归进宏 */
    run_ok("%use vtern\nvpternlogd xmm1,xmm2,xmm3,0xaa\n",
           "  vpternlogd xmm1,xmm2,xmm3,(0xaa)\n");
    /* MASM 包的 `ptr` 只在包加载后改写，`flat:` 前缀被吞掉 */
    run_ok("%use masm\nmov eax, dword ptr foo\n",
           "mov eax, dword [foo]\n");
    /* 两个带参内建：floatize 出整数位模式，ilog2 出 log2 值 */
    run_ok("%use fp\ndb float8(1.5), float8(-2.0)\ndw float16(1.5)\n",
           "db 60, 192\ndw 15872\n");
    run_ok("%use ifunc\ndd ilog2(8), ilog2e(16)\n", "dd (3), (4)\n");

    /* ================================================================
     * MASM 方言预处理器（ADR-0231 D3，TC-328）
     * ================================================================ */

    /* 宏：形参按**名字**代入，与 NASM 的 %1 位置模型不同 */
    run_masm_ok("m MACRO a, b\n    mov ax, a\n    add ax, b\nENDM\n"
                "    m 1, 2\n",
                "    mov ax, 1\n    add ax, 2\n");

    /* `&` 只在紧邻形参时是连接符；`!` 转义让 `+` 原样留下 */
    run_masm_ok("m MACRO r\n    mov &r&x, 0\nENDM\nm a\n", "    mov ax, 0\n");
    run_masm_ok("m MACRO a\n    db a\nENDM\nm 1 !+ 2\n", "    db 1 + 2\n");

    /* 默认值 `:=<...>` 与 `:VARARG`：缺实参取默认值，VARARG 吸收剩余 */
    run_masm_ok("m MACRO a:=<7>, b:=<8>\n    db a, b\nENDM\nm\nm 1\nm 1, 2\n",
                "    db 7, 8\n    db 1, 8\n    db 1, 2\n");

    /* LOCAL：每次调用生成不同的唯一名（`@@L<序号>_<名>`） */
    run_masm_ok("m MACRO\n    LOCAL skip\n    jmp skip\nskip:\n    nop\nENDM\n"
                "m\nm\n",
                "    jmp @@L1_skip\n@@L1_skip:\n    nop\n"
                "    jmp @@L2_skip\n@@L2_skip:\n    nop\n");

    /* 条件汇编：IF/ELSE/ELSEIF 与嵌套 */
    run_masm_ok("IF 1\ndb 1\nELSE\ndb 2\nENDIF\n", "db 1\n");
    run_masm_ok("IF 0\ndb 1\nELSEIF 1\ndb 2\nELSE\ndb 3\nENDIF\n", "db 2\n");
    run_masm_ok("IF 0\nIF 1\ndb 1\nENDIF\nELSE\ndb 2\nENDIF\n", "db 2\n");
    /* IFE 是「等于 0」；MASM 的关系运算符与进制后缀 */
    run_masm_ok("IFE 0\ndb 1\nENDIF\nIF 10h EQ 16\ndb 2\nENDIF\n"
                "IF 101b EQ 5\ndb 3\nENDIF\n",
                "db 1\ndb 2\ndb 3\n");
    /* IFDEF 认文本等价、宏与 `=` 数值等价；IFNDEF 反之 */
    run_masm_ok("X EQU <7>\nIFDEF X\ndb 1\nENDIF\n"
                "m MACRO\nENDM\nIFDEF m\ndb 2\nENDIF\n"
                "n = 1\nIFDEF n\ndb 3\nENDIF\nIFNDEF zzz\ndb 4\nENDIF\n",
                "db 1\ndb 2\nn = 1\ndb 3\ndb 4\n");
    /* IFB/IFNB 看空实参；IFIDN/IFIDNI 比文本（后者忽略大小写） */
    run_masm_ok("IFB <>\ndb 1\nENDIF\nIFNB <x>\ndb 2\nENDIF\n"
                "IFIDN <ab>, <ab>\ndb 3\nENDIF\n"
                "IFIDNI <Ab>, <aB>\ndb 4\nENDIF\n"
                "IFIDN <ab>, <ac>\ndb 5\nENDIF\n",
                "db 1\ndb 2\ndb 3\ndb 4\n");

    /* 重复块：REPT/REPEAT、IRP（逐项）、IRPC（逐字符） */
    run_masm_ok("REPT 2\n    nop\nENDM\n", "    nop\n    nop\n");
    run_masm_ok("REPEAT 1\n    nop\nENDM\n", "    nop\n");
    run_masm_ok("IRP r,<ax,bx>\n    inc r\nENDM\n", "    inc ax\n    inc bx\n");
    run_masm_ok("IRPC c,<12>\n    db c\nENDM\n", "    db 1\n    db 2\n");
    /* WHILE 每轮重求条件；`=` 行按 B2 的语义原样透传 */
    run_masm_ok("n = 0\nWHILE n LT 2\n    db n\nn = n + 1\nENDM\n",
                "n = 0\n    db n\nn = n + 1\n    db n\nn = n + 1\n");

    /* 文本等价：EQU <text> / TEXTEQU / CATSTR / SUBSTR / SIZESTR / INSTR */
    run_masm_ok("X EQU <5>\ndb X\n", "db 5\n");
    run_masm_ok("X TEXTEQU <ab>\ndb X\n", "db ab\n");
    run_masm_ok("a TEXTEQU <ab>\nb TEXTEQU <cd>\nc CATSTR a, b\ndb c\n",
                "db abcd\n");
    /* `<>` 是按字面取：`CATSTR <a>, <b>` 得到 "ab" 而不是 "abcd" */
    run_masm_ok("a TEXTEQU <ab>\nb TEXTEQU <cd>\nc CATSTR <a>, <b>\ndb c\n",
                "db ab\n");
    run_masm_ok("s TEXTEQU <abcdef>\nt SUBSTR s, 2, 3\ndb t\n", "db bcd\n");
    run_masm_ok("n SIZESTR <abcd>\ndb n\n", "db 4\n");
    run_masm_ok("p INSTR <hello>, <ll>\ndb p\n", "db 3\n");
    run_masm_ok("p INSTR 4, <hello>, <l>\ndb p\n", "db 4\n");

    /* PURGE 之后不再是宏；EXITM 提前结束宏体 */
    run_masm_ok("m MACRO\n    nop\nENDM\nPURGE m\nm\n", "m\n");
    run_masm_ok("m MACRO\n    nop\nEXITM\n    ret\nENDM\nm\n", "    nop\n");

    /* 宏体内可以再定义/调用宏，也可以带标签调用（标签先单独成行） */
    run_masm_ok("in MACRO v\n    db v\nENDM\n"
                "out MACRO v\n    in v\nENDM\nout 3\n",
                "    db 3\n");
    run_masm_ok("m MACRO v\n    db v\nENDM\nlbl: m 4\n", "lbl:\n    db 4\n");

    /* 负例：`:REQ` 缺实参、实参过多、未闭合块、孤立 ENDM、未闭合 IF */
    run_masm_err("m MACRO a:REQ\n    db a\nENDM\nm\n",
                 ":REQ parameter 'a' of macro 'm' has no argument", 1);
    run_masm_err("m MACRO a\n    db a\nENDM\nm 1, 2\n",
                 "macro 'm' expects 1 argument(s), got 2", 1);
    run_masm_err("m MACRO a\n    db a\n", "unterminated MACRO/REPT block "
                                         "(missing ENDM)", 1);
    run_masm_err("ENDM\n", "ENDM without a matching block", 1);
    run_masm_err("IF 1\ndb 1\n",
                 "unterminated conditional block (missing ENDIF)", 1);
    run_masm_err("ENDIF\n", "ENDIF without IF", 1);
    run_masm_err("IF zzz\ndb 1\nENDIF\n",
                 "conditional expression is not a constant: zzz", 1);

    /* `.ERR` 族按条件触发，消息由源提供 */
    run_masm_err(".ERR boom\n", ".err: boom", 1);
    run_masm_err(".ERRNZ 1\n", ".errnz: 1", 1);
    run_masm_ok(".ERRNZ 0\ndb 1\n", "db 1\n");
}

TEST_MAIN()
