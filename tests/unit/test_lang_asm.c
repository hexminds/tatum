/* 新语言汇编器（lang_asm）单元测试。
 *
 * 经 lex -> parse -> exec -> assemble 走完整路径，覆盖数据伪指令
 * db/dw/dd/dq、标签与局部标签、前向引用、org、section、值域检查与
 * 错误诊断（未定义符号、重复定义、指令语句、字符串操作数等）。 */

#include "test.h"

#include "diag.h"
#include "lang_asm.h"
#include "lang_ast.h"
#include "lang_exec.h"
#include "lang_ir.h"
#include "lang_lexer.h"
#include "lang_parser.h"
#include "strutil.h"

#include <string.h>

static Diag g_diag;

static void quiet_sink(void *user, int level, const char *file, int line,
                       int col, const char *message) {
    (void)user;
    (void)level;
    (void)file;
    (void)line;
    (void)col;
    (void)message;
}

/* 汇编源码；成功时 out 为 flat binary 字节。 */
static bool asm_src(const char *src, SBuf *out) {
    LangLexOptions lex_opt;
    LangTokVec     tv;
    LangModule     mod;
    LangIr         ir;
    TatumOptions   opt;
    bool           ok;

    memset(&opt, 0, sizeof opt);
    sbuf_init(out);
    lang_lex_options_init(&lex_opt);
    lang_tokvec_init(&tv);
    diag_reset();
    if (!lang_lex("<test>", src, &lex_opt, &tv)) {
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
    ok = lang_exec("<test>", &mod, &opt, &ir);
    if (ok) {
        ok = lang_asm_assemble("<test>", &ir, out);
    }
    lang_ir_free(&ir);
    lang_module_free(&mod);
    return ok;
}

static void asm_ok(const char *src, const unsigned char *want,
                   size_t want_len) {
    SBuf out;
    bool ok = asm_src(src, &out);

    CHECK(ok);
    if (!ok) {
        fprintf(stderr, "  source:\n%s\n", src);
    }
    if (ok) {
        g_checks++;
        if (out.len != want_len ||
            (want_len > 0 && memcmp(out.data, want, want_len) != 0)) {
            g_failures++;
            fprintf(stderr,
                    "FAIL %s:%d: byte mismatch (got %zu bytes, want %zu)\n",
                    __FILE__, __LINE__, out.len, want_len);
            fprintf(stderr, "  got: ");
            for (size_t i = 0; i < out.len; i++) {
                fprintf(stderr, "%02x", (unsigned char)out.data[i]);
            }
            fprintf(stderr, "\n  want: ");
            for (size_t i = 0; i < want_len; i++) {
                fprintf(stderr, "%02x", want[i]);
            }
            fprintf(stderr, "\n  source:\n%s\n", src);
        }
    }
    sbuf_free(&out);
}

static void asm_fail(const char *src) {
    SBuf out;
    bool ok = asm_src(src, &out);

    CHECK(!ok);
    if (ok) {
        fprintf(stderr, "  unexpected success:\n%s\n", src);
    }
    CHECK(diag_error_count() >= 1);
    sbuf_free(&out);
}

static void run_tests(void) {
    diag_init(&g_diag, quiet_sink, NULL);
    diag_bind(&g_diag);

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
        const unsigned char w[] = {0xFF, 0xFF, 0xFF, 0xFF,
                                   0xFF, 0xFF, 0xFF, 0xFF};
        asm_ok("dq 0xFFFFFFFFFFFFFFFF\n", w, sizeof w);
    }
    asm_fail("db 256\n");
    asm_fail("db -129\n");
    asm_fail("dw 65536\n");
    asm_fail("dw -32769\n");
    asm_fail("db\n");
    asm_fail("db 1, , 2\n");
    asm_fail("db \"abc\"\n");
    asm_fail("db foo(1)\n");

    /* ---------------- 标签与符号 ---------------- */

    /* 标签与引用 */
    {
        const unsigned char w[] = {1, 0};
        asm_ok("start: db 1\ndb start\n", w, sizeof w);
    }
    /* 前向引用 */
    {
        const unsigned char w[] = {1, 0};
        asm_ok("db tail\ntail: db 0\n", w, sizeof w);
    }
    /* 局部标签 */
    {
        const unsigned char w[] = {1, 0, 2, 2};
        asm_ok("a: .x: db 1\ndb .x\nb: .x: db 2\ndb .x\n", w, sizeof w);
    }
    /* 标签链定义在同一位置 */
    {
        const unsigned char w[] = {1, 0, 0, 0, 0};
        asm_ok("a: b: db 1\ndw a\ndw b\n", w, sizeof w);
    }
    /* 同名局部标签归属不同普通标签 */
    {
        const unsigned char w[] = {0, 0, 0, 0, 4};
        asm_ok("a: .x: db .x\nb: db 0, 0, 0\n.x: db .x\n", w, sizeof w);
    }
    asm_fail("x: db 1\nx: db 2\n");      /* 重复定义 */
    asm_fail("db missing\n");            /* 未定义符号 */
    asm_fail(".x: db 1\n");              /* 局部标签无归属基 */
    asm_fail("a:\ndb .x\n");             /* 引用不存在的 a.x */
    asm_fail("a:\nb:\ndb .x\n");         /* .x 归属 b，b.x 未定义 */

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
    asm_fail("db 1\norg 0\n");           /* org 必须最先 */
    asm_fail("x:\norg 5\n");             /* 标签之后也不允许 */
    asm_fail("org 1\norg 2\n");          /* 重复 org */
    asm_fail("org x\nx: db 1\n");        /* org 表达式只含常量 */
    asm_fail("org\n");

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
        asm_ok("db 1\nsection .data\ndb 2\nsection .text\ndb 3\n", w,
               sizeof w);
    }
    /* 段名可以是不带点形式 */
    {
        const unsigned char w[] = {2, 1};
        asm_ok("section extra\ndb 2\nsection .text\ndb 1\n", w, sizeof w);
    }
    asm_fail("section\n");
    asm_fail("section .text extra\n");

    /* ---------------- 指令语句 ---------------- */

    asm_fail("mov rax, 1\n");
    asm_fail("start: nop\n");

    /* ---------------- 与宏系统集成 ---------------- */

    /* #local 新鲜名作为标签定义与引用 */
    {
        const unsigned char w[] = {7, 0, 0, 7, 3, 0};
        asm_ok("#macro gen() {\n"
               "    #local slot\n"
               "    slot: db 7\n"
               "    dw slot\n"
               "}\n"
               "gen()\n"
               "gen()\n",
               w, sizeof w);
    }
    /* 编译期名字在执行期替换，汇编期看到的是数值 */
    {
        const unsigned char w[] = {16, 17, 18};
        asm_ok("#const base = 0x10\n"
               "#var n = 0\n"
               "#while (n < 3) {\n"
               "    db base + n\n"
               "    n = n + 1\n"
               "}\n",
               w, sizeof w);
    }

    /* 头记号不是标识符 */
    asm_fail("123\n");
}

TEST_MAIN()
