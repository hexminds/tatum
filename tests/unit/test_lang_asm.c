/* 新语言汇编器（lang_asm）单元测试。
 *
 * 经 lex -> parse -> exec -> assemble 走完整路径，覆盖数据伪指令
 * db/dw/dd/dq、标签与局部标签、前向引用、org、section、值域检查与
 * 错误诊断（未定义符号、重复定义、指令语句、字符串操作数等）。 */

#include "test.h"

#include "diag.h"
#include "lang_asm.h"
#include "lang_ast.h"
#include "lang_cpu_tables.h"
#include "lang_exec.h"
#include "lang_ir.h"
#include "lang_lexer.h"
#include "lang_obj.h"
#include "lang_parser.h"
#include "strutil.h"

#include <stdio.h>
#include <string.h>
#ifdef _MSC_VER
#include <direct.h>
#define TATUM_TEST_MKDIR(d) _mkdir(d)
#define TATUM_TEST_RMDIR(d) _rmdir(d)
#else
#include <sys/stat.h>
#include <unistd.h>  /* rmdir：严格 C11 下不由 sys/stat.h 声明 */
#define TATUM_TEST_MKDIR(d) mkdir(d, 0700)
#define TATUM_TEST_RMDIR(d) rmdir(d)
#endif

/* 文本驻留池：整份单测共用一个，晚于记号/AST/IR 释放（ADR-0037）。 */
static LangPool *g_pool;

static Diag g_diag;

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

/* 汇编源码；成功时 out 为 flat binary 字节。aopt 为 NULL 时使用默认
 * 选项（分支自动松弛）。 */
static bool asm_src_opt(const char *src, const LangAsmOptions *aopt,
                        SBuf *out) {
    LangLexOptions lex_opt;
    LangTokVec     tv;
    LangModule     mod;
    LangIr         ir;
    TatumOptions   opt;
    LangObj        obj;
    bool           ok;

    memset(&opt, 0, sizeof opt);
    sbuf_init(out);
    lang_lex_options_init(&lex_opt);
    /* NASM 方言必须同时传给词法/执行/汇编三段；只给 aopt.nasm 会让
     * `.x` 裸标签与 `struc` 的解析仍走 tatum 方言（TC-116 踩过）。 */
    if (aopt && aopt->nasm) {
        opt.syntax = TATUM_SYNTAX_NASM;
        lex_opt.nasm = 1;
    }
    if (aopt && aopt->asm86) {
        opt.syntax = TATUM_SYNTAX_ASM86;
        lex_opt.asm86 = 1;
    }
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
    ok = lang_exec("<test>", &mod, &opt, g_pool, &ir);
    if (ok) {
        lang_obj_init(&obj);
        ok = lang_asm_assemble("<test>", &ir, aopt, g_pool, &obj);
        if (ok) {
            lang_obj_write_bin(&obj, out);
        }
        lang_obj_free(&obj);
    }
    lang_ir_free(&ir);
    lang_module_free(&mod);
    return ok;
}

static bool asm_src(const char *src, SBuf *out) {
    return asm_src_opt(src, NULL, out);
}

/* 汇编源码并取清单（listing）文本。lst 由本函数初始化、调用方释放；
 * bin 为 NULL 时只取清单，否则同时返回 flat binary 字节（同样由调用方
 * 释放）。 */
static bool asm_listing(const char *src, LangAsmFormat fmt, SBuf *lst,
                        SBuf *bin) {
    LangAsmOptions aopt;
    SBuf           tmp;
    memset(&aopt, 0, sizeof aopt);
    aopt.format = fmt;
    aopt.listing = lst;
    sbuf_init(lst);
    bool ok = asm_src_opt(src, &aopt, bin ? bin : &tmp);
    if (!bin) {
        sbuf_free(&tmp);
    }
    return ok;
}

/* 同 asm_listing，但走 `--syntax=nasm`（TC-298 的 [list] 用例）。 */
static bool asm_listing_nasm(const char *src, LangAsmFormat fmt, SBuf *lst,
                             SBuf *bin) {
    LangAsmOptions aopt;
    SBuf           tmp;
    memset(&aopt, 0, sizeof aopt);
    aopt.format = fmt;
    aopt.nasm = 1;
    aopt.listing = lst;
    sbuf_init(lst);
    bool ok = asm_src_opt(src, &aopt, bin ? bin : &tmp);
    if (!bin) {
        sbuf_free(&tmp);
    }
    return ok;
}

/* 清单第 n 行（0 起）的起始指针；越界（或已到串尾）返回 NULL。 */
static const char *list_nth_line(const char *text, size_t n) {
    const char *p = text;
    for (size_t i = 0; i < n; i++) {
        const char *nl = strchr(p, '\n');
        if (!nl) {
            return NULL;
        }
        p = nl + 1;
    }
    return *p ? p : NULL;
}

/* 清单里第一条以 `prefix` 开头的节的表头行号（0 起）；找不到返回 -1。
 *
 * 附录是「逐段追加」的结构（ADR-0028 加了两节、ADR-0060 又加一节），
 * 断言若写死「第 N 行」，每加一节都得改一遍——所以从这里起按节头定位。 */
static int list_find_section(const char *text, const char *prefix) {
    size_t plen = strlen(prefix);
    for (size_t i = 0;; i++) {
        const char *p = list_nth_line(text, i);
        if (!p) {
            return -1;
        }
        if (strncmp(p, prefix, plen) == 0) {
            return (int)i;
        }
    }
}

/* 清单第 n 行的文本副本（去掉行尾换行；超长截断）。返回静态缓冲区，
 * 仅用于比较与打印，下一次调用即失效。 */
static const char *list_line_copy(const char *text, size_t n) {
    static char buf[512];
    const char *p = list_nth_line(text, n);
    if (!p) {
        buf[0] = '\0';
        return buf;
    }
    const char *nl = strchr(p, '\n');
    size_t      len = nl ? (size_t)(nl - p) : strlen(p);
    if (len >= sizeof buf) {
        len = sizeof buf - 1;
    }
    memcpy(buf, p, len);
    buf[len] = '\0';
    return buf;
}

/* 行是否以 want 结尾（不含换行）。 */
static bool line_ends_with(const char *line, const char *want) {
    if (!line) {
        return false;
    }
    const char *nl = strchr(line, '\n');
    size_t      len = nl ? (size_t)(nl - line) : strlen(line);
    size_t      wlen = strlen(want);
    if (len < wlen) {
        return false;
    }
    return memcmp(line + len - wlen, want, wlen) == 0;
}

static void asm_ok_opt(const char *src, const LangAsmOptions *aopt,
                       const unsigned char *want, size_t want_len) {
    SBuf out;
    bool ok = asm_src_opt(src, aopt, &out);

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

static void asm_ok(const char *src, const unsigned char *want,
                   size_t want_len) {
    asm_ok_opt(src, NULL, want, want_len);
}

/* warn 档（--number-overflow warn，ADR-0068）：断言产物字节、警告条数，
 * 且**没有错误**。A 族越界在这一档报 AS241 后按字段宽度截断，照常出产物。 */
static void asm_warn_ok(const char *src, const LangAsmOptions *aopt,
                        const unsigned char *want, size_t want_len,
                        int n_warn) {
    SBuf out;
    bool ok = asm_src_opt(src, aopt, &out);

    CHECK(ok);
    if (!ok) {
        fprintf(stderr, "  unexpected failure:\n%s\n", src);
    }
    CHECK(diag_warning_count() == n_warn);
    CHECK(diag_error_count() == 0);
    if (ok) {
        CHECK(out.len == want_len);
        if (out.len == want_len) {
            CHECK(want_len == 0 || memcmp(out.data, want, want_len) == 0);
        }
        if (out.len != want_len) {
            fprintf(stderr, "  got %zu bytes, want %zu\n", out.len, want_len);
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

/* 断言恰好 n 条汇编期错误（多错误恢复：一条失败语句只报一条）。 */
static void asm_fail_n(const char *src, int n) {
    SBuf out;
    bool ok = asm_src(src, &out);

    CHECK(!ok);
    if (ok) {
        fprintf(stderr, "  unexpected success:\n%s\n", src);
    }
    CHECK(diag_error_count() == n);
    sbuf_free(&out);
}

/* 累积本次汇编的全部诊断文案，供 asm_fail_msg 做子串断言。诊断是用户可见
 * 接口（见 docs/testing.md §7），能力缺口的文案要能说清缺哪几位扩展。
 * 多错误恢复（ADR-0039 D5）之后一次汇编可能报多条，「最后一条」不再是
 * 断言目标，故整批累积。 */
static char g_last_diag[8192];

static void capture_sink(void *user, int level, const char *code,
                         const char *file, int line,
                         int col, const char *message) {
    (void)code;
    size_t n;
    (void)user;
    (void)level;
    (void)file;
    (void)line;
    (void)col;
    n = strlen(g_last_diag);
    if (n + 2 < sizeof g_last_diag) {
        snprintf(g_last_diag + n, sizeof g_last_diag - n, "%s\n", message);
    }
}

static void asm_fail_msg_opt(const char *src, const LangAsmOptions *aopt,
                             const char *needle) {
    SBuf out;
    bool ok;

    g_last_diag[0] = '\0';
    diag_init(&g_diag, capture_sink, NULL);
    diag_bind(&g_diag);
    ok = asm_src_opt(src, aopt, &out);
    diag_init(&g_diag, quiet_sink, NULL);
    diag_bind(&g_diag);

    CHECK(!ok);
    if (ok) {
        fprintf(stderr, "  unexpected success:\n%s\n", src);
    }
    g_checks++;
    if (strstr(g_last_diag, needle) == NULL) {
        g_failures++;
        fprintf(stderr, "FAIL %s:%d: diagnostic mismatch\n", __FILE__,
                __LINE__);
        fprintf(stderr, "  got:  %s\n  want substring: %s\n  source:\n%s\n",
                g_last_diag, needle, src);
    }
    sbuf_free(&out);
}

static void asm_fail_msg(const char *src, const char *needle) {
    asm_fail_msg_opt(src, NULL, needle);
}

/* 汇编成功，并断言诊断里出现/不出现 needle（用于 AS241 一类警告开关）。 */
static void asm_ok_diag_opt(const char *src, const LangAsmOptions *aopt,
                            const char *needle, bool present) {
    SBuf out;
    g_last_diag[0] = '\0';
    diag_init(&g_diag, capture_sink, NULL);
    diag_bind(&g_diag);
    bool ok = asm_src_opt(src, aopt, &out);
    diag_init(&g_diag, quiet_sink, NULL);
    diag_bind(&g_diag);
    CHECK(ok);
    g_checks++;
    bool found = strstr(g_last_diag, needle) != NULL;
    if (found != present) {
        g_failures++;
        fprintf(stderr, "FAIL %s:%d: diagnostic %s mismatch\n", __FILE__,
                __LINE__, present ? "missing" : "unexpected");
        fprintf(stderr, "  got:  %s\n  needle: %s\n  source:\n%s\n",
                g_last_diag, needle, src);
    }
    sbuf_free(&out);
}

static void run_tests(void) {
    g_pool = lang_pool_new();
    diag_init(&g_diag, quiet_sink, NULL);
    diag_bind(&g_diag);

    /* ---------------- TC-173：128 位能力掩码 ---------------- */
    {
        CpuFeat lo = cpu_feat_bit(0);
        CpuFeat hi = cpu_feat_bit(64);
        CpuFeat top = cpu_feat_bit(127);
        char    buf[192];

        CHECK_I64(hi.w[0], 0);
        CHECK_I64(hi.w[1], 1);
        CHECK_I64(top.w[0], 0);
        CHECK_I64(top.w[1] >> 63, 1);
        CHECK(cpu_feat_is_zero(cpu_feat_zero()));
        CHECK(!cpu_feat_is_zero(lo));
        CHECK(!cpu_feat_is_zero(hi));
        CHECK(cpu_feat_contains(hi, hi));
        CHECK(!cpu_feat_contains(lo, hi));
        CHECK(cpu_feat_contains(lo, cpu_feat_zero()));
        CHECK(cpu_feat_eq(CPU_FEAT_I386, cpu_feat_bit(2)));
        CHECK(!cpu_feat_eq(lo, hi));
        CHECK_STR(cpu_feat_name(cpu_feat_zero(), buf, sizeof buf),
                  "an unsupported instruction set");
        CHECK_STR(cpu_feat_name(top, buf, sizeof buf),
                  "an unsupported instruction set");
    }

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
    /* dd 的两端：无符号上界与有符号下界都收，越一格就拒 */
    {
        const unsigned char w[] = {0xFF, 0xFF, 0xFF, 0xFF};
        asm_ok("dd 4294967295\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x00, 0x00, 0x00, 0x80};
        asm_ok("dd -2147483648\n", w, sizeof w);
    }
    asm_fail("dd 4294967296\n");
    asm_fail("dd -2147483649\n");
    /* dq 不做值域检查：2^63 与全 1 都按 64 位位模式写出（字面量只要放得
     * 进 64 位；更宽的 `0x10000000000000000` 在词法阶段报 AS010） */
    {
        const unsigned char w[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80};
        asm_ok("dq 9223372036854775808\n", w, sizeof w);
    }
    /* 越界是**错误**不是警告：NASM 会 warning 后截断（`db 256` → `00`），
     * tatum 拒收。文案钉住「哪个伪指令装不下」，避免将来被当兼容性 bug
     * 「修」成截断（syntax §9.7、FR-72 同源）。 */
    asm_fail_msg("db 256\n", "value 256 out of range for db");
    asm_fail_msg("dw -32769\n", "value -32769 out of range for dw");
    asm_fail_msg("dd 4294967296\n", "value 4294967296 out of range for dd");
    /* 显式截断的正确写法（syntax §9.7 推荐）：取低位与 NASM 的静默截断
     * 结果相同，但意图写在源码里 */
    {
        const unsigned char w[] = {0x61, 0x62};
        asm_ok("db 0x6261 & 0xFF, 0x6261 >> 8\n", w, sizeof w);
    }
    /* `trunc(...)`（ADR-0061）：按元素宽度取低位、跳过 AS023。四种宽度都
     * 与算术写法**并列**断言——两者必须同字节，否则是实现的掩码算错了。 */
    {
        const unsigned char w[] = {0x61, 0x61};
        asm_ok("db trunc(0x6261)\ndb 0x6261 & 0xFF\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x61, 0x62, 0x61, 0x62};
        asm_ok("dw trunc(0x6261)\ndw 0x6261 & 0xFFFF\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x61, 0x62, 0x00, 0x00,
                                   0x61, 0x62, 0x00, 0x00};
        asm_ok("dd trunc(0x6261)\ndd 0x6261 & 0xFFFFFFFF\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x61, 0x62, 0, 0, 0, 0, 0, 0,
                                   0x61, 0x62, 0, 0, 0, 0, 0, 0};
        asm_ok("dq trunc(0x6261)\ndq 0x6261 & 0xFFFFFFFFFFFFFFFF\n", w,
               sizeof w);
    }
    /* 没有括号就是普通符号（与 `strict` 同构，允许同名标签/常量） */
    {
        const unsigned char w[] = {7};
        asm_ok("#const trunc = 7\ndb trunc\n", w, sizeof w);
    }
    /* 必须占满整个操作数：允许 `trunc(x) + 1` 就等于允许表达式级函数 */
    asm_fail_msg("db trunc(1) + 1\n", "must span the whole data operand");
    asm_fail_msg("db trunc()\n", "exactly one operand");
    asm_fail_msg("db trunc(1, 2)\n", "exactly one operand");
    asm_fail_msg("db trunc('ab')\n", "requires a numeric operand");
    /* 嵌套合法（同宽度截两次 = 一次），且不落进 AS013 */
    {
        const unsigned char w[] = {0x61};
        asm_ok("db trunc(trunc(0x6261))\n", w, sizeof w);
    }
    /* 混排：只有带 trunc 的那个操作数被截断 */
    {
        const unsigned char w[] = {0x01, 'a', 'b'};
        asm_ok("db trunc(1), 'ab'\n", w, sizeof w);
    }
    /* 负数与超宽常量都按低位取 */
    {
        const unsigned char w[] = {0xFF, 0x89, 0x89, 0x67};
        asm_ok("db trunc(-1)\ndb trunc(0x123456789)\n"
               "dw trunc(0x123456789)\n",
               w, sizeof w);
    }
    /* bin 模式下符号有确定值，照常截断；object 模式需要重定位的那条拒绝
     * （截断是编译期断言，链接器才知道最终值） */
    {
        const unsigned char w[] = {1, 0};
        asm_ok("s: db 1\ndb trunc(s)\n", w, sizeof w);
    }
    {
        LangAsmOptions aopt;
        memset(&aopt, 0, sizeof aopt);
        aopt.format = LANG_FMT_ELF64;
        asm_fail_msg_opt("section .data\ns: db 1\na: db trunc(s)\n", &aopt,
                         "requires a numeric operand");
    }
    /* TC-228 / ADR-0168：空 db 由 AS127 改为接受、产 0 字节。 */
    asm_ok("db\n", NULL, 0);
    asm_fail("db 1, , 2\n");

    /* ---------------- 引号与转义语义（ADR-0069） ---------------- */
    {
        /* 控制字符全集：\a \b \e \f \n \r \t \v。 */
        const unsigned char w[] = {0x07, 0x08, 0x1B, 0x0C, 0x0A, 0x0D,
                                   0x09, 0x0B};
        asm_ok("db `\\a\\b\\e\\f\\n\\r\\t\\v`\n", w, sizeof w);
    }
    {
        /* 八进制最多 3 位且取低 8 位（\400 = 0）；\x 吃 1..2 位。 */
        const unsigned char w[] = {0x00, 0x41, 0x41, 0x04, 0x00};
        asm_ok("db `\\0\\101\\x41\\x4\\400`\n", w, sizeof w);
    }
    {
        /* \u/\U 把码点编成 UTF-8。 */
        const unsigned char w[] = {0xC3, 0xA9, 0xF0, 0x9F, 0x98, 0x80};
        asm_ok("db `\\u00e9\\U0001F600`\n", w, sizeof w);
    }
    {
        /* 五个单字符转义：\\ \' \" \` \?。 */
        const unsigned char w[] = {'\\', '\'', '"', '`', '?'};
        asm_ok("db `\\\\\\'\\\"\\`\\?`\n", w, sizeof w);
    }
    {
        /* 反引号可做字符常量。 */
        const unsigned char w[] = {0xB8, 0x0A, 0x00, 0x00, 0x00};
        asm_ok("mov eax, `\\n`\n", w, sizeof w);
    }
    {
        /* 单引号字符常量不解转义：'\n' 是 5C 6E -> 0x6E5C。 */
        const unsigned char w[] = {0xB8, 0x5C, 0x6E, 0x00, 0x00};
        asm_ok("mov eax, '\\n'\n", w, sizeof w);
    }
    /* 双引号在表达式位置仍拒收（ADR-0069 D3）。 */
    asm_fail_msg("mov eax, \"A\"\n", "use single quotes or backquotes");
    /* 严格侧偏离四条（D5）：NASM 静默通过，我们报错。 */
    asm_fail_msg("db `\\q`\n", "unknown escape sequence");
    asm_fail_msg("db `\\x`\n", "invalid \\x escape");
    asm_fail_msg("db `\\uD800`\n", "invalid \\u or \\U escape");
    asm_fail_msg("db `\\U00110000`\n", "invalid \\u or \\U escape");
    /* 空反引号串不产生字节。 */
    asm_ok("db ``\n", NULL, 0);

    /* ---------------- 收窄点两族（ADR-0068） ---------------- */

    /* 默认档（error）：A 族越界仍拒收，文案与 ADR-0031 D2 时一致 */
    asm_fail_msg("mov al, 300\n", "value 300 out of range for mov");
    {
        LangAsmOptions aopt;
        memset(&aopt, 0, sizeof aopt);
        aopt.number_overflow = 1;
        /* warn 档：A 族报 AS241 后按**字段宽度**截断，照常出产物——与
         * `trunc(...)` / `& 0xFF` 同字节，这就是「收窄」的定义。 */
        {
            const unsigned char w[] = {0x2C};
            asm_warn_ok("db 300\n", &aopt, w, sizeof w, 1);
        }
        {
            const unsigned char w[] = {0x45, 0x23};
            asm_warn_ok("dw 0x12345\n", &aopt, w, sizeof w, 1);
        }
        {
            const unsigned char w[] = {0xFF, 0xFF, 0xFF, 0xFF};
            asm_warn_ok("dd 0x1FFFFFFFF\n", &aopt, w, sizeof w, 1);
        }
        {
            const unsigned char w[] = {0xB0, 0x2C};
            asm_warn_ok("mov al, 300\n", &aopt, w, sizeof w, 1);
        }
        {
            const unsigned char w[] = {0xC6, 0x00, 0x2C};
            asm_warn_ok("mov byte [rax], 300\n", &aopt, w, sizeof w, 1);
        }
        /* 每处一条，不聚合（ADR-0068 D5） */
        {
            const unsigned char w[] = {0x2C, 0x2D};
            asm_warn_ok("db 300, 301\n", &aopt, w, sizeof w, 2);
        }
        /* `trunc` 是逐点显式声明，warn 档下依然静默（wrap 优先） */
        {
            const unsigned char w[] = {0x2C};
            asm_warn_ok("db trunc(300)\n", &aopt, w, sizeof w, 0);
        }
        /* 默认档合法的输入，warn 档产物逐字节相同（只影响越界路径） */
        {
            const unsigned char w[] = {1, 2, 0xFF};
            asm_warn_ok("db 1, 2, 0xFF\n", &aopt, w, sizeof w, 0);
        }
        /* B 族不受该选项影响：值域参与**形式选择**的位置照旧拒收 */
        asm_fail_msg_opt("shl rax, -1\n", &aopt, "shift count");
    }
    /* 字符串可出现在任何宽度（ADR-0031 D7）：整元素对齐，超出才补零 */
    {
        const unsigned char w[] = {'a', 'b'};
        asm_ok("dw \"ab\"\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {'a', 'b', 'c', 0};
        asm_ok("dw \"abc\"\n", w, sizeof w);
    }
    /* 汇编器不认函数调用（syntax §8.2 / §4.2）：宏层不展开 `#expr`，
     * `db twice(5)` 原样落到这里。断文案而不只断失败——这条 AS013 是
     * 「宏层没展开」在汇编器侧的唯一可观察点。 */
    asm_fail_msg("db foo(1)\n",
                 "function calls are not supported in assembly operands");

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
    /* 局部引用合并（ADR-0037）：`merge_local_refs` 把操作数里的 `.x` 拼成
     * 「归属基.x」并驻留池；没有 `.` 记号时直接沿用原切片（零分配）。
     * 两条路径都不改变字节，这里钉住合并路径的分支与数据两种用法。 */
    {
        const unsigned char w[] = {0xEB, 0x01, 0x90, 0xC3};
        asm_ok("l:\n    jmp .x\n    nop\n.x:\n    ret\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xE8, 0x01, 0x00, 0x00, 0x00, 0x90, 0xC3};
        asm_ok("l:\n    call .x\n    nop\n.x:\n    ret\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x3D, 0x0B, 0x00, 0x00, 0x00,
                                   0x0B, 0x00, 0x00, 0x00, 0x00};
        asm_ok("l:\n    cmp rax, .k\n    dd .k\n    db 0\n.k:\n", w, sizeof w);
    }
    /* 局部引用出现在第二条语句之后仍取最近的归属基 */
    {
        const unsigned char w[] = {0x04, 0x00, 0x00, 0x00};
        asm_ok("l:\n    dd .y - l\n.y:\n", w, sizeof w);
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
    /* TC-228 / ADR-0168：空 org 是空宏调用，接受且 0 字节。 */
    asm_ok("org\n", NULL, 0);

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

    /* ---------------- cpu ---------------- */

    /* cpu 不产生输出，可位于 org 之前 */
    {
        const unsigned char w[] = {0x00, 0x01};
        asm_ok("cpu haswell\norg 0x100\nx: dw x\n", w, sizeof w);
    }
    /* 型号隐含指令集：haswell（AVX2）包含 SSE4.1 */
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x0A, 0xC1, 0x03};
        asm_ok("cpu haswell\nroundss xmm0, xmm1, 3\n", w, sizeof w);
    }
    /* 指令集名可带点，大小写不敏感 */
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x0B, 0xC1, 0x00};
        asm_ok("cpu SSE4.1\nroundsd xmm0, xmm1, 0\n", w, sizeof w);
    }
    /* 带标点的型号名 */
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x0A, 0xC1, 0x01};
        asm_ok("cpu skylake-avx512\nroundss xmm0, xmm1, 1\n", w, sizeof w);
    }
    /* 从该指令起向后生效：之前的指令不受限制 */
    {
        const unsigned char w[] = {0xF2, 0x0F, 0x58, 0xC1, 0xF3,
                                   0x0F, 0x58, 0xC1};
        asm_ok("addsd xmm0, xmm1\ncpu sse\naddss xmm0, xmm1\n", w,
               sizeof w);
    }
    /* cpu all 恢复不受限 */
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x0A, 0xC1, 0x00};
        asm_ok("cpu x86-64\ncpu all\nroundss xmm0, xmm1, 0\n", w,
               sizeof w);
    }
    /* 后续 cpu 覆盖此前设置 */
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x0B, 0xC1, 0x00};
        asm_ok("cpu sse2\ncpu sse4.1\nroundsd xmm0, xmm1, 0\n", w,
               sizeof w);
    }
    /* 能力检查对助记符大小写不敏感 */
    {
        const unsigned char w[] = {0x0F, 0x58, 0xC1};
        asm_ok("cpu sse2\nADDPS xmm0, xmm1\n", w, sizeof w);
    }
    /* 指令表覆盖掩码提取指令 */
    {
        const unsigned char w[] = {0x0F, 0x50, 0xC0};
        asm_ok("cpu sse\nmovmskps eax, xmm0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x50, 0xC0};
        asm_ok("cpu sse2\nmovmskpd eax, xmm0\n", w, sizeof w);
    }
    asm_fail("cpu\n");                                 /* 缺少名字 */
    asm_fail("cpu bogus\n");                           /* 未知名字 */
    asm_fail("cpu x86-64\nroundss xmm0, xmm1, 0\n");   /* 基线无 SSE4.1 */
    asm_fail("cpu sse2\nroundsd xmm0, xmm1, 0\n");
    asm_fail("cpu sse\nmovsd xmm0, xmm1\n");           /* movsd 需要 SSE2 */
    asm_fail("cpu core2\nroundss xmm0, xmm1, 0\n");    /* core2 只有 SSSE3 */
    asm_fail("cpu sse4.1\nroundss xmm0, xmm1, 0\n"
             "cpu sse2\nroundsd xmm0, xmm1, 0\n");     /* 再次限制 */
    asm_fail("cpu x86-64\nROUNDSS xmm0, xmm1, 0\n");   /* 大写助记符 */
    asm_fail("cpu sse\nmovmskpd eax, xmm0\n");         /* movmskpd 需要 SSE2 */

    /* 16/32 位型号：无法执行 64 位输出，按方案甲拒绝 */
    asm_fail("cpu 8086\n");
    asm_fail("cpu 80286\n");
    asm_fail("cpu 386dx\n");
    asm_fail("cpu 80386\n");                           /* 别名同样拒绝 */
    asm_fail("cpu pentium-mmx\n");
    asm_fail("cpu k6-2\n");

    /* 64 位型号按自身扩展能力门控 */
    asm_fail("cpu k8\nroundss xmm0, xmm1, 0\n");       /* K8 只有 SSE2 */
    asm_fail("cpu core\nroundss xmm0, xmm1, 0\n");     /* Core 只有 SSSE3 */
    {
        const unsigned char w[] = {0xF2, 0x0F, 0x58, 0xC1};
        asm_ok("cpu k8\naddsd xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0x0F, 0x58, 0xC1};
        asm_ok("cpu athlon64\naddsd xmm0, xmm1\n", w, sizeof w); /* 别名 */
    }
    {
        const unsigned char w[] = {0xF3, 0x0F, 0x58, 0xC1};
        asm_ok("cpu pentium4-em64t\naddss xmm0, xmm1\n", w, sizeof w);
    }

    /* ---------------- AVX-512VL 门控（B3） ----------------
     * 规则：EVEX 形式的有效向量长度小于 512 位时，硬件要求 AVX512VL。
     * 例外是 LL 被忽略的标量形式（数据行 .LIG.，如 vaddss），它们只属
     * AVX512F。无装饰符且存在 VEX 等价形式时命中 VEX 路径，不受本规则
     * 影响。字节均按 NASM 3.02 核对。 */

    /* 纯 VEX 路径：avx512f 下无装饰符的 xmm 形式仍是 VEX */
    {
        const unsigned char w[] = {0xC5, 0xE8, 0x58, 0xCB};
        asm_ok("cpu avx512f\nvaddps xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    /* 512 位 EVEX 只需 avx512f */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x48, 0x58, 0xCB};
        asm_ok("cpu avx512f\nvaddps zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    /* 标量形式豁免：EVEX.LLIG 的 vaddss 只属 AVX512F，不因 128 位
     * 向量长度被要求 avx512vl（Intel SDM CPUID 表） */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6E, 0x89, 0x58, 0xCB};
        asm_ok("cpu avx512f\nvaddss xmm1{k1}{z}, xmm2, xmm3\n", w, sizeof w);
    }
    /* xmm/ymm 的 EVEX 形式必须由 avx512vl 许可 */
    asm_fail("cpu avx512f\nvaddps xmm1{k1}, xmm2, xmm3\n");
    asm_fail("cpu avx512f\nvpternlogd xmm1, xmm2, xmm3, 1\n");
    asm_fail("cpu avx512f\nvprold xmm1, xmm2, 1\n");
    asm_fail("cpu avx512f\nvpermi2d xmm1, xmm2, xmm3\n");
    asm_fail("cpu avx512bw\nvpaddb xmm1{k1}, xmm2, xmm3\n"); /* BW 家族同样 */
    /* 启用 vl 后同样输入通过，字节与 NASM 一致 */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x09, 0x58, 0xCB};
        asm_ok("cpu avx512vl\nvaddps xmm1{k1}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0x6D, 0x08, 0x25, 0xCB, 0x01};
        asm_ok("cpu avx512vl\nvpternlogd xmm1, xmm2, xmm3, 1\n", w, sizeof w);
    }
    /* avx512vl 不含 BW：仅声明 vl 时 vpaddb 仍应被 BW 拒绝 */
    asm_fail("cpu avx512vl\nvpaddb xmm1{k1}, xmm2, xmm3\n");
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x09, 0xFC, 0xCB};
        asm_ok("cpu skylake-avx512\nvpaddb xmm1{k1}, xmm2, xmm3\n", w,
               sizeof w);
    }
    /* 带 VL 的完整型号同样可用 */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x08, 0x76, 0xCB};
        asm_ok("cpu skylake-avx512\nvpermi2d xmm1, xmm2, xmm3\n", w,
               sizeof w);
    }
    /* 未声明 cpu 时不限制（既有行为） */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x75, 0x08, 0x72, 0xCA, 0x01};
        asm_ok("vprold xmm1, xmm2, 1\n", w, sizeof w);
    }

    /* ---------------- B2.5 半宽转换（pd→udq/dq/ps 族） ----------------
     * 收窄转换的目的宽度是源的一半：L2 目的 ymm、L1/L0 目的 xmm，同一
     * 目的宽度跨两个 LL，靠内存宽度（m128/m256）或广播数量区分。字节
     * 均按 NASM 3.02 核对。 */

    {
        const unsigned char w[] = {0x62, 0xF1, 0xFC, 0x48, 0x78, 0xCA};
        asm_ok("cpu avx512f\nvcvttpd2udq ymm1, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFC, 0x49, 0x78, 0xCA};
        asm_ok("cpu avx512f\nvcvttpd2udq ymm1{k1}, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFC, 0x28, 0x78, 0xCA};
        asm_ok("cpu skylake-avx512\nvcvttpd2udq xmm1, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFC, 0x08, 0x78, 0xCA};
        asm_ok("cpu skylake-avx512\nvcvttpd2udq xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFC, 0xAA, 0x78, 0xCA};
        asm_ok("cpu skylake-avx512\nvcvttpd2udq xmm1{k2}{z}, ymm2\n", w,
               sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFC, 0x08, 0x78, 0x48, 0x04};
        asm_ok("cpu skylake-avx512\nvcvttpd2udq xmm1, [rax+0x40]\n", w,
               sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFC, 0x4B, 0x79, 0xCA};
        asm_ok("cpu avx512f\nvcvtpd2udq ymm1{k3}, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFD, 0x48, 0xE6, 0xCA};
        asm_ok("cpu avx512f\nvcvttpd2dq ymm1, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFF, 0x48, 0xE6, 0xCA};
        asm_ok("cpu avx512f\nvcvtpd2dq ymm1, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFD, 0xA9, 0x5A, 0xCA};
        asm_ok("cpu skylake-avx512\nvcvtpd2ps xmm1{k1}{z}, ymm2\n", w,
               sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFF, 0x48, 0xE6, 0x48, 0x01};
        asm_ok("cpu avx512f\nvcvtpd2dq ymm1, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFC, 0x08, 0x78, 0x48, 0x02};
        asm_ok("cpu skylake-avx512\nvcvttpd2udq xmm1, [rax+32]\n", w,
               sizeof w);
    }

    /* 广播形式：同一操作的 L0/L1/L2 行签名相同，只有 {1toN} 的数量不同，
     * 由数据行的 BC<N> 参与匹配。 */
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFC, 0x58, 0x78, 0x08};
        asm_ok("cpu avx512f\nvcvttpd2udq ymm1, [rax]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFC, 0x18, 0x78, 0x08};
        asm_ok("cpu skylake-avx512\nvcvttpd2udq xmm1, [rax]{1to2}\n", w,
               sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFC, 0x38, 0x79, 0x08};
        asm_ok("cpu skylake-avx512\nvcvtpd2udq xmm1, [rax]{1to4}\n", w,
               sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFD, 0x38, 0x5A, 0x08};
        asm_ok("cpu skylake-avx512\nvcvtpd2ps xmm1, [rax]{1to4}\n", w,
               sizeof w);
    }
    /* 广播数量与形式宽度不符时必须是干净的错误，不能编出错误字节 */
    asm_fail("cpu skylake-avx512\nvcvttpd2udq ymm1, [rax]{1to4}\n");
    asm_fail("cpu skylake-avx512\nvcvtpd2ps xmm1, [rax]{1to8}\n");

    /* 收窄族：xmm/ymm 目的仍需 avx512vl；存在 VEX 等价形式时按行序走 VEX */
    asm_fail("cpu avx512f\nvcvttpd2udq xmm1, ymm2\n");
    {
        const unsigned char w[] = {0xC5, 0xFD, 0xE6, 0xCA};
        asm_ok("cpu skylake-avx512\nvcvttpd2dq xmm1, ymm2\n", w, sizeof w);
    }
    {
        /* 无宽度前缀的内存默认 128 位源（VEX.L0） */
        const unsigned char w[] = {0xC5, 0xF9, 0xE6, 0x48, 0x20};
        asm_ok("cpu skylake-avx512\nvcvttpd2dq xmm1, [rax+32]\n", w,
               sizeof w);
    }
    /* 目的不能是 zmm（L2 目的为 ymm） */
    asm_fail("cpu avx512f\nvcvtpd2udq zmm1, zmm2\n");

    /* ---------------- B2.5 下半：DQ 族与 vfpclass 广播 ----------------
     * 宽源/窄源转换的 LL 与广播数量都和源宽度绑定，广播行一律用 BC<N>
     * 显式声明数量（源宽度≠向量宽度，不能按向量宽度反推）。字节均按
     * NASM 3.02 核对。 */

    /* ps→qq/uqq：源半宽（L0 源 m64、L1 源 m128、L2 源 m256） */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7D, 0x08, 0x7A, 0xCA};
        asm_ok("cpu skylake-avx512\nvcvttps2qq xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7D, 0x28, 0x7A, 0xCA};
        asm_ok("cpu skylake-avx512\nvcvttps2qq ymm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7D, 0x48, 0x7A, 0xCA};
        asm_ok("cpu avx512dq\nvcvttps2qq zmm1, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7D, 0x08, 0x7A, 0x48, 0x02};
        asm_ok("cpu skylake-avx512\nvcvttps2qq xmm1, [rax+16]\n", w,
               sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7D, 0x18, 0x7A, 0x08};
        asm_ok("cpu skylake-avx512\nvcvttps2qq xmm1, [rax]{1to2}\n", w,
               sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7D, 0x38, 0x7A, 0x08};
        asm_ok("cpu skylake-avx512\nvcvttps2qq ymm1, [rax]{1to4}\n", w,
               sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7D, 0x58, 0x7A, 0x08};
        asm_ok("cpu avx512dq\nvcvttps2qq zmm1, [rax]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7D, 0x28, 0x7B, 0xCA};
        asm_ok("cpu skylake-avx512\nvcvtps2qq ymm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7D, 0x08, 0x78, 0xCA};
        asm_ok("cpu skylake-avx512\nvcvttps2uqq xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7D, 0x48, 0x79, 0xCA};
        asm_ok("cpu avx512dq\nvcvtps2uqq zmm1, ymm2\n", w, sizeof w);
    }
    /* qq→ps 收窄：L0/L1 目的同为 xmm，广播行靠 BC2/BC4 区分 */
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFC, 0x48, 0x5B, 0xCA};
        asm_ok("cpu avx512dq\nvcvtqq2ps ymm1, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFC, 0x28, 0x5B, 0xCA};
        asm_ok("cpu skylake-avx512\nvcvtqq2ps xmm1, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFC, 0x08, 0x5B, 0xCA};
        asm_ok("cpu skylake-avx512\nvcvtqq2ps xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFC, 0x18, 0x5B, 0x08};
        asm_ok("cpu skylake-avx512\nvcvtqq2ps xmm1, [rax]{1to2}\n", w,
               sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFC, 0x38, 0x5B, 0x08};
        asm_ok("cpu skylake-avx512\nvcvtqq2ps xmm1, [rax]{1to4}\n", w,
               sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFC, 0x58, 0x5B, 0x08};
        asm_ok("cpu avx512dq\nvcvtqq2ps ymm1, [rax]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFF, 0x38, 0x7A, 0x08};
        asm_ok("cpu skylake-avx512\nvcvtuqq2ps xmm1, [rax]{1to4}\n", w,
               sizeof w);
    }
    /* udq/dq→pd 加宽（avx512f） */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7E, 0x48, 0x7A, 0xCA};
        asm_ok("cpu avx512f\nvcvtudq2pd zmm1, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7E, 0x38, 0x7A, 0x08};
        asm_ok("cpu avx512vl\nvcvtudq2pd ymm1, [rax]{1to4}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7E, 0x48, 0xE6, 0xCA};
        asm_ok("cpu avx512f\nvcvtdq2pd zmm1, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7E, 0x58, 0xE6, 0x08};
        asm_ok("cpu avx512f\nvcvtdq2pd zmm1, [rax]{1to8}\n", w, sizeof w);
    }
    /* vfpclass 广播：k 目的无向量操作数，数量只能靠 BC<N> */
    {
        const unsigned char w[] = {0x62, 0xF3, 0x7D, 0x18, 0x66, 0x18, 0xFF};
        asm_ok("cpu skylake-avx512\nvfpclassps k3, [rax]{1to4}, 0xFF\n", w,
               sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0x7D, 0x38, 0x66, 0x18, 0xFF};
        asm_ok("cpu skylake-avx512\nvfpclassps k3, [rax]{1to8}, 0xFF\n", w,
               sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0x7D, 0x58, 0x66, 0x18, 0xFF};
        asm_ok("cpu avx512dq\nvfpclassps k3, [rax]{1to16}, 0xFF\n", w,
               sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0xFD, 0x18, 0x66, 0x18, 0xFF};
        asm_ok("cpu skylake-avx512\nvfpclasspd k3, [rax]{1to2}, 0xFF\n", w,
               sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0xFD, 0x58, 0x66, 0x18, 0xFF};
        asm_ok("cpu avx512dq\nvfpclasspd k3, [rax]{1to8}, 0xFF\n", w,
               sizeof w);
    }

    /* 负例：半宽族仍需 avx512vl（L2 除外） */
    asm_fail("cpu avx512dq\nvcvttps2qq ymm1, xmm2\n");
    asm_fail("cpu avx512dq\nvcvtqq2ps xmm1, [rax]{1to4}\n");
    asm_fail("cpu avx512dq\nvfpclassps k3, [rax]{1to4}, 0xFF\n");
    /* 负例：广播数量与源宽度不符 */
    asm_fail("cpu skylake-avx512\nvcvttps2qq ymm1, [rax]{1to8}\n");
    asm_fail("cpu skylake-avx512\nvcvtqq2ps xmm1, [rax]{1to8}\n");
    asm_fail("cpu avx512dq\nvfpclassps k3, [rax]{1to2}, 0xFF\n");


    /* ---------------- C3a gather / scatter（VSIB） ---------------- */
    /* 掩码挂在目的上（gather）或 VSIB 内存目的上（scatter）；EVEX 版
     * 没有 AVX2 的第三向量操作数。字节全部经 NASM 3.02 核对。 */
    /* 三宽度基本形态 */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x09, 0x92, 0x0C, 0x10};
        asm_ok("cpu skylake-avx512\nvgatherdps xmm1{k1}, [rax+xmm2]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x29, 0x92, 0x0C, 0x10};
        asm_ok("cpu skylake-avx512\nvgatherdps ymm1{k1}, [rax+ymm2]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x49, 0x92, 0x0C, 0x10};
        asm_ok("cpu skylake-avx512\nvgatherdps zmm1{k1}, [rax+zmm2]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xFD, 0x09, 0x92, 0x0C, 0x10};
        asm_ok("cpu skylake-avx512\nvgatherdpd xmm1{k1}, [rax+xmm2]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xFD, 0x29, 0x92, 0x0C, 0x10};
        asm_ok("cpu skylake-avx512\nvgatherdpd ymm1{k1}, [rax+xmm2]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xFD, 0x49, 0x92, 0x0C, 0x10};
        asm_ok("cpu skylake-avx512\nvgatherdpd zmm1{k1}, [rax+ymm2]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x29, 0x93, 0x0C, 0x10};
        asm_ok("cpu skylake-avx512\nvgatherqps xmm1{k1}, [rax+ymm2]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x49, 0x93, 0x0C, 0x10};
        asm_ok("cpu skylake-avx512\nvgatherqps ymm1{k1}, [rax+zmm2]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xFD, 0x49, 0x93, 0x0C, 0x10};
        asm_ok("cpu skylake-avx512\nvgatherqpd zmm1{k1}, [rax+zmm2]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x09, 0x90, 0x0C, 0x10};
        asm_ok("cpu skylake-avx512\nvpgatherdd xmm1{k1}, [rax+xmm2]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xFD, 0x29, 0x90, 0x0C, 0x10};
        asm_ok("cpu skylake-avx512\nvpgatherdq ymm1{k1}, [rax+xmm2]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x29, 0x91, 0x0C, 0x10};
        asm_ok("cpu skylake-avx512\nvpgatherqd xmm1{k1}, [rax+ymm2]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xFD, 0x49, 0x91, 0x0C, 0x10};
        asm_ok("cpu skylake-avx512\nvpgatherqq zmm1{k1}, [rax+zmm2]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x09, 0xA2, 0x1C, 0x10};
        asm_ok("cpu skylake-avx512\nvscatterdps [rax+xmm2]{k1}, xmm3\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xFD, 0x29, 0xA2, 0x1C, 0x10};
        asm_ok("cpu skylake-avx512\nvscatterdpd [rax+xmm2]{k1}, ymm3\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x29, 0xA3, 0x1C, 0x10};
        asm_ok("cpu skylake-avx512\nvscatterqps [rax+ymm2]{k1}, xmm3\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xFD, 0x09, 0xA3, 0x1C, 0x10};
        asm_ok("cpu skylake-avx512\nvscatterqpd [rax+xmm2]{k1}, xmm3\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x49, 0xA0, 0x1C, 0x10};
        asm_ok("cpu skylake-avx512\nvpscatterdd [rax+zmm2]{k1}, zmm3\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xFD, 0x49, 0xA0, 0x1C, 0x10};
        asm_ok("cpu skylake-avx512\nvpscatterdq [rax+ymm2]{k1}, zmm3\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x49, 0xA1, 0x1C, 0x10};
        asm_ok("cpu skylake-avx512\nvpscatterqd [rax+zmm2]{k1}, ymm3\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xFD, 0x49, 0xA1, 0x1C, 0x10};
        asm_ok("cpu skylake-avx512\nvpscatterqq [rax+zmm2]{k1}, zmm3\n",
               w, sizeof w);
    }

    /* 寻址：无基址、disp8×N（N=数据元素字节）、scale、4 号变址、rsp 基址 */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x09, 0x92, 0x0C, 0x15, 0x00, 0x00, 0x00, 0x00};
        asm_ok("cpu skylake-avx512\nvgatherdps xmm1{k1}, [xmm2]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x09, 0x92, 0x4C, 0x10, 0x10};
        asm_ok("cpu skylake-avx512\nvgatherdps xmm1{k1}, [rax+xmm2+64]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x09, 0x92, 0x4C, 0x10, 0x08};
        asm_ok("cpu skylake-avx512\nvgatherdps xmm1{k1}, [rax+xmm2+32]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xFD, 0x09, 0x92, 0x4C, 0x10, 0x08};
        asm_ok("cpu skylake-avx512\nvgatherdpd xmm1{k1}, [rax+xmm2+64]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x09, 0x92, 0x0C, 0x90};
        asm_ok("cpu skylake-avx512\nvgatherdps xmm1{k1}, [rax+xmm2*4]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x09, 0x92, 0x0C, 0x20};
        asm_ok("cpu skylake-avx512\nvgatherdps xmm1{k1}, [rax+xmm4]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x09, 0x92, 0x0C, 0x14};
        asm_ok("cpu skylake-avx512\nvgatherdps xmm1{k1}, [rsp+xmm2]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xFD, 0x09, 0xA2, 0x5C, 0x10, 0x08};
        asm_ok("cpu skylake-avx512\nvscatterdpd [rax+xmm2+64]{k1}, xmm3\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x29, 0xA3, 0x5C, 0x10, 0x08};
        asm_ok("cpu skylake-avx512\nvscatterqps [rax+ymm2+32]{k1}, xmm3\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x09, 0xA2, 0x1C, 0x15, 0x00, 0x00, 0x00, 0x00};
        asm_ok("cpu skylake-avx512\nvscatterdps [xmm2]{k1}, xmm3\n",
               w, sizeof w);
    }

    /* 16..31 号寄存器：VSIB 索引 bit4 走 EVEX.V'；xmm/ymm 高位
     * 寄存器在无装饰符时也要落到 EVEX 形式 */
    {
        const unsigned char w[] = {0x62, 0xB2, 0x7D, 0x01, 0x92, 0x0C, 0x30};
        asm_ok("cpu skylake-avx512\nvgatherdps xmm1{k1}, [rax+xmm30]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xD2, 0x7D, 0x02, 0x92, 0x4C, 0x35, 0x00};
        asm_ok("cpu skylake-avx512\nvgatherdps xmm1{k2}, [r13+xmm22]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0x82, 0x7D, 0x41, 0x92, 0x44, 0x35, 0x00};
        asm_ok("cpu skylake-avx512\nvgatherdps zmm16{k1}, [r13+zmm30]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0x32, 0x7D, 0x0B, 0x92, 0x4C, 0x0D, 0x40};
        asm_ok("cpu skylake-avx512\nvgatherdps xmm9{k3}, [rbp+xmm9+256]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xA2, 0x7D, 0x01, 0x92, 0x0C, 0x30};
        asm_ok("cpu skylake-avx512\nvgatherdps xmm17{k1}, [rax+xmm30]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xB2, 0xFD, 0x47, 0x91, 0x4C, 0x38, 0x01};
        asm_ok("cpu skylake-avx512\nvpgatherqq zmm1{k7}, [rax+zmm31+8]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xB2, 0x7D, 0x22, 0xA2, 0x1C, 0x30};
        asm_ok("cpu skylake-avx512\nvscatterdps [rax+ymm30]{k2}, ymm3\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0x52, 0x7D, 0x44, 0xA1, 0x4C, 0x35, 0x00};
        asm_ok("cpu skylake-avx512\nvpscatterqd [r13+zmm22]{k4}, ymm9\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE1, 0x74, 0x08, 0x58, 0xC2};
        asm_ok("cpu skylake-avx512\nvaddps xmm16, xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xB1, 0x74, 0x01, 0x58, 0xCA};
        asm_ok("cpu skylake-avx512\nvaddps xmm1{k1}, xmm17, xmm18\n",
               w, sizeof w);
    }

    /* 负例：VL 门控、{z}、GPR 变址、缺变址、变址宽度不符、源宽度不符、
     * VSIB 内存漏到 GPR 路径、无 EVEX 形式时的高位寄存器 */
    asm_fail("cpu avx512dq\nvgatherdps xmm1{k1}, [rax+xmm2]\n");    asm_fail("cpu skylake-avx512\nvgatherdps xmm1{k1}{z}, [rax+xmm2]\n");    asm_fail("cpu skylake-avx512\nvgatherdps xmm1{k1}, [rax+rbx]\n");    asm_fail("cpu skylake-avx512\nvgatherdps xmm1{k1}, [rax]\n");    asm_fail("cpu skylake-avx512\nvgatherdpd zmm1{k1}, [rax+zmm2]\n");    asm_fail("cpu skylake-avx512\nvgatherqps ymm1{k1}, [rax+ymm2]\n");    asm_fail("cpu skylake-avx512\nvscatterdps [rax+xmm2]{k1}{z}, xmm3\n");    asm_fail("cpu skylake-avx512\nvscatterdps [rax+ymm2]{k1}, xmm3\n");    asm_fail("cpu skylake-avx512\nmov rax, [ymm0]\n");    asm_fail("cpu skylake-avx512\nmov rax, [xmm0]\n");    asm_fail("cpu skylake-avx512\nmovaps xmm16, xmm0\n");
    /* ---------------- 指令编码 ---------------- */

    {
        const unsigned char w[] = {0x90};
        asm_ok("nop\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC3};
        asm_ok("ret\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC2, 0x08, 0x00};
        asm_ok("ret 8\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x05};
        asm_ok("syscall\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xCD, 0x80};
        asm_ok("int 0x80\n", w, sizeof w);
    }
    /* mov：立即数按寄存器宽度选择编码。64 位目的 + 非负 32 位常量走
     * 零扩展短形式（ADR-0032 D1）：`B8+r id` 写 32 位目的，硬件零扩展，
     * 5 字节且值正确。 */
    {
        const unsigned char w[] = {0xB8, 0x01, 0x00, 0x00, 0x00};
        asm_ok("mov rax, 1\n", w, sizeof w);
    }
    /* 负数放不进零扩展形式，落回符号扩展的 C7/iz（7 字节） */
    {
        const unsigned char w[] = {0x48, 0xC7, 0xC0, 0xFF, 0xFF, 0xFF, 0xFF};
        asm_ok("mov rax, -1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xB8, 0x01, 0x00, 0x00, 0x00};
        asm_ok("mov eax, 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0xB8, 0x01, 0x00};
        asm_ok("mov ax, 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xB0, 0x01};
        asm_ok("mov al, 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x41, 0xB8, 0x01, 0x00, 0x00, 0x00};
        asm_ok("mov r8d, 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x40, 0xB4, 0x01}; /* spl 强制 REX */
        asm_ok("mov spl, 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x41, 0xB9, 0x01, 0x00, 0x00, 0x00};
        asm_ok("mov r9, 1\n", w, sizeof w);
    }
    /* 负数走 C7/iz，REX.W+B 同发 */
    {
        const unsigned char w[] = {0x49, 0xC7, 0xC1, 0xFF, 0xFF, 0xFF, 0xFF};
        asm_ok("mov r9, -1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x41, 0xB9, 0x01, 0x00, 0x00, 0x00};
        asm_ok("mov r9d, 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x41, 0xB9, 0x01, 0x00};
        asm_ok("mov r9w, 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x41, 0xB0, 0x01};
        asm_ok("mov r8b, 1\n", w, sizeof w);
    }
    asm_fail("mov qword [rax], 0x100000000\n"); /* qword 立即数仅 imm32 */
    {
        const unsigned char w[] = {0x48, 0xB8, 0x88, 0x77, 0x66, 0x55,
                                   0x44, 0x33, 0x22, 0x11};
        asm_ok("movabs rax, 0x1122334455667788\n", w, sizeof w);
    }
    /* mov：寄存器与内存 */
    {
        const unsigned char w[] = {0x48, 0x89, 0xD8};
        asm_ok("mov rax, rbx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x89, 0xC3};
        asm_ok("mov rbx, rax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x8B, 0x45, 0xF8};
        asm_ok("mov rax, [rbp - 8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x89, 0x45, 0xF8};
        asm_ok("mov [rbp - 8], rax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x44, 0x8B, 0x00};
        asm_ok("mov r8d, [rax]\n", w, sizeof w);
    }
    /* mov：内存 + 立即数必须显式宽度 */
    {
        const unsigned char w[] = {0x48, 0xC7, 0x00, 0x01, 0x00, 0x00, 0x00};
        asm_ok("mov qword [rax], 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC6, 0x00, 0x01};
        asm_ok("mov byte [rax], 1\n", w, sizeof w);
    }
    /* mov：RIP 相对 */
    {
        const unsigned char w[] = {0x48, 0x8B, 0x05, 0x01, 0x00, 0x00, 0x00,
                                   0xC3, 0,    0,    0,    0,    0,
                                   0,    0,    0};
        asm_ok("mov rax, [rel table]\nret\ntable: dq 0\n", w, sizeof w);
    }
    /* RIP 相对：位移按指令末尾计算，尾随立即数不得计入 */
    {
        const unsigned char w[] = {0xC7, 0x05, 0, 0, 0, 0, 1, 0, 0, 0,
                                   0,    0,    0, 0};
        asm_ok("mov dword [rel b], 1\nb: dd 0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF9, 0x70, 0x05, 0, 0, 0, 0, 0,
                                   0,    0,    0,    0};
        asm_ok("vpshufd xmm0, [rel f], 0\nf: dd 0\n", w, sizeof w);
    }
    /* RIP 相对：lock 前缀写在指令体外，位移计算必须覆盖它 */
    {
        const unsigned char w[] = {0xF0, 0x01, 0x05, 0, 0, 0, 0,
                                   0,    0,    0,    0};
        asm_ok("lock add dword [rel a], eax\na: dd 0\n", w, sizeof w);
    }
    /* 地址模式：base + index*scale + disp */
    {
        const unsigned char w[] = {0x48, 0x8D, 0x44, 0x8B, 0x08};
        asm_ok("lea rax, [rbx + rcx*4 + 8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x89, 0x54, 0x88, 0x08};
        asm_ok("mov [rax + rcx*4 + 8], rdx\n", w, sizeof w);
    }
    /* 绝对地址：无基址/索引时使用 SIB base=101 + disp32 */
    {
        const unsigned char w[] = {0x48, 0x8B, 0x04, 0x25, 0x00,
                                   0x10, 0x00, 0x00};
        asm_ok("mov rax, [0x1000]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x89, 0x04, 0x25, 0x00,
                                   0x10, 0x00, 0x00};
        asm_ok("mov [0x1000], rax\n", w, sizeof w);
    }
    /* rm=101 的基址必须带 disp8，避免与 RIP 相对混淆 */
    {
        const unsigned char w[] = {0x48, 0x8B, 0x45, 0x00};
        asm_ok("mov rax, [rbp]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x49, 0x8B, 0x45, 0x00};
        asm_ok("mov rax, [r13]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x8B, 0x04, 0x24};
        asm_ok("mov rax, [rsp]\n", w, sizeof w);
    }
        /* ALU：寄存器/立即数。常量立即数按值域自动选择 83 /N ib 短形式
     * （-128..127 内），超出值域或含符号引用时使用 81 /N iz 宽形式 */
    {
        const unsigned char w[] = {0x48, 0x01, 0xD8};
        asm_ok("add rax, rbx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x83, 0xC0, 0x01};
        asm_ok("add rax, 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x83, 0xC0, 0x05};
        asm_ok("add eax, 5\n", w, sizeof w);
    }
    {
        /* 累加器短形式 05 id（ADR-0020 之后 eax 行也在位）：5 字节，
         * 比 81 /0 的 6 字节短，与 NASM 3.02 一致。 */
        const unsigned char w[] = {0x05, 0x2C, 0x01, 0x00, 0x00};
        asm_ok("add eax, 300\n", w, sizeof w);
    }
    {
        /* 符号立即数走 64 位累加器短形式（ADR-0031 D3）：6 字节放置
         * `add`，sym 因此落在偏移 6——与 NASM 同字节。 */
        const unsigned char w[] = {0x48, 0x05, 0x06, 0x00, 0x00, 0x00,
                                   0x05, 0x00, 0x00, 0x00};
        asm_ok("add rax, sym\nsym: dd 5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x83, 0xEC, 0x08};
        asm_ok("sub rsp, 8\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x25, 0xFF, 0x00, 0x00, 0x00};
        asm_ok("and eax, 0xFF\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x83, 0xE0, 0x7F};
        asm_ok("and eax, 0x7F\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x83, 0xF8, 0x00};
        asm_ok("cmp rax, 0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x83, 0xF8, 0x80};
        asm_ok("cmp rax, -128\n", w, sizeof w);
    }
    {
        /* 64 位累加器短形式 3D id（ADR-0031 D3），比 81 /7 少一字节。 */
        const unsigned char w[] = {0x48, 0x3D, 0x7F, 0xFF, 0xFF, 0xFF};
        asm_ok("cmp rax, -129\n", w, sizeof w);
    }
    /* strict：强制指定立即数编码宽度（跳过短形式自动选择） */
    {
        const unsigned char w[] = {0x48, 0x83, 0xC0, 0x04, 0x05, 0x00, 0x00, 0x00};
        asm_ok("add rax, strict byte sym\nsym: dd 5\n", w, sizeof w);
    }
    {
        /* strict 指定的是立即数**宽度**，不是形式：4 字节宽度落在累加器
         * 短形式 05 id 上（ADR-0031 D3），与 NASM 同字节。 */
        const unsigned char w[] = {0x48, 0x05, 0x05, 0x00, 0x00, 0x00};
        asm_ok("add rax, strict dword 5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x83, 0xC0, 0x04, 0x05, 0x00, 0x00, 0x00};
        asm_ok("add rax, strict byte sym\nsym: dd 5\n", w, sizeof w);
    }
    asm_fail("add rax, strict byte 300\n");
    asm_fail("add rax, strict word 5\n");
    asm_fail("add rax, strict 5\n");
    asm_fail("add strict byte rax, 5\n");
    {
        const unsigned char w[] = {0x48, 0x31, 0xC0};
        asm_ok("xor rax, rax\n", w, sizeof w);
    }
    {
        /* A9 id（ADR-0031 D3）：7 → 6 字节，与 NASM 一致。 */
        const unsigned char w[] = {0x48, 0xA9, 0x01, 0x00, 0x00, 0x00};
        asm_ok("test rax, 1\n", w, sizeof w);
    }
    /* 单操作数 */
    {
        const unsigned char w[] = {0x48, 0xFF, 0xC0};
        asm_ok("inc rax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xFE, 0x08};
        asm_ok("dec byte [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0xF7, 0xD8};
        asm_ok("neg rax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0xF7, 0xD0};
        asm_ok("not rax\n", w, sizeof w);
    }
    /* push / pop */
    {
        const unsigned char w[] = {0x50};
        asm_ok("push rax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x5B};
        asm_ok("pop rbx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x6A, 0x01};
        asm_ok("push 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x68, 0x2C, 0x01, 0x00, 0x00};
        asm_ok("push 300\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x68, 0x05, 0x00, 0x00, 0x00, 0x21, 0x00, 0x00, 0x00};
        asm_ok("push sym\nsym: dd 33\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x6A, 0x21};
        asm_ok("push strict byte 33\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x68, 0x21, 0x00, 0x00, 0x00};
        asm_ok("push strict dword 33\n", w, sizeof w);
    }
    asm_fail("push strict byte 300\n");
    {
        const unsigned char w[] = {0xFF, 0x30};
        asm_ok("push qword [rax]\n", w, sizeof w);
    }
    /* push/pop：16 位、扩展寄存器与默认 64 位（D64）形式 */
    {
        const unsigned char w[] = {0x41, 0x50};
        asm_ok("push r8\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x50};
        asm_ok("push ax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x41, 0x58};
        asm_ok("pop r8\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x58};
        asm_ok("pop ax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0xFF, 0x30};
        asm_ok("push word [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x41, 0x8F, 0x00};
        asm_ok("pop qword [r8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x6A, 0xFF};
        asm_ok("push -1\n", w, sizeof w);
    }
    asm_fail("push 0x100000000\n"); /* 仅接受符号扩展的 imm32 */
    asm_fail("push eax\n");
    asm_fail("pop eax\n");
    asm_fail("pop 1\n");
    /* ret/int 的立即数域 */
    {
        const unsigned char w[] = {0xC2, 0xFF, 0xFF};
        asm_ok("ret 0xFFFF\n", w, sizeof w);
    }
    asm_fail("ret 0x10000\n");
    asm_fail("int 0x100\n");
    /* 直接分支：默认自动松弛到 rel8 */
    {
        const unsigned char w[] = {0xEB, 0xFE};
        asm_ok("f: jmp f\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x74, 0xFE};
        asm_ok("f: je f\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xE8, 0xFB, 0xFF, 0xFF, 0xFF};
        asm_ok("f: call f\n", w, sizeof w);
    }
    /* 短跳转放得下时保持 rel8 */
    {
        unsigned char w[123];
        w[0] = 0xEB;
        w[1] = 0x78;
        memset(w + 2, 0, 120);
        w[122] = 0xC3;
        asm_ok("jmp done\n"
               "dq 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0\n"
               "done: ret\n",
               w, sizeof w);
    }
    /* 距离超出 rel8 时升级为 rel32 */
    {
        unsigned char w[134];
        w[0] = 0xE9;
        w[1] = 0x80;
        w[2] = 0x00;
        w[3] = 0x00;
        w[4] = 0x00;
        memset(w + 5, 0, 128);
        w[133] = 0xC3;
        asm_ok("jmp done\n"
               "dq 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0\n"
               "done: ret\n",
               w, sizeof w);
    }
    /* 间接跳转/调用 */
    {
        const unsigned char w[] = {0xFF, 0xE0};
        asm_ok("jmp rax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xFF, 0xD0};
        asm_ok("call rax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x41, 0xFF, 0x20};
        asm_ok("jmp qword [r8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x41, 0xFF, 0x10};
        asm_ok("call qword [r8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xFF, 0x20};
        asm_ok("jmp [rax]\n", w, sizeof w);
    }
    asm_fail("jmp dword [rax]\n"); /* 间接分支仅接受 64 位操作数 */
    /* branch-relax=none：直接分支固定 rel32 */
    {
        LangAsmOptions aopt;
        const unsigned char w[] = {0xE9, 0x01, 0x00, 0x00,
                                   0x00, 0xC3, 0xC3};
        memset(&aopt, 0, sizeof aopt);
        aopt.branch_relax = 1;
        aopt.format = LANG_FMT_BIN;
        asm_ok_opt("jmp done\nret\ndone: ret\n", &aopt, w, sizeof w);
    }
    {
        LangAsmOptions aopt;
        const unsigned char w[] = {0x0F, 0x84, 0x01, 0x00, 0x00, 0x00,
                                   0xC3, 0xC3};
        memset(&aopt, 0, sizeof aopt);
        aopt.branch_relax = 1;
        aopt.format = LANG_FMT_BIN;
        asm_ok_opt("je done\nret\ndone: ret\n", &aopt, w, sizeof w);
    }
    /* 编码择优三档（TC-301 / ADR-0213）：opt_level = 1 为 -O0、2 为 -O1、
     * 0（默认）为 -O2+。期望字节来自 NASM 3.02 实测（ADR-0213 §2.1）。 */
    {
        LangAsmOptions o0;
        memset(&o0, 0, sizeof o0);
        o0.opt_level = TATUM_OPT_NONE; /* -O0 */
        o0.format = LANG_FMT_BIN;
        {
            const unsigned char w[] = {0x05, 0x01, 0x00, 0x00, 0x00};
            asm_ok_opt("bits 32\nadd eax, 1\n", &o0, w, sizeof w);
        }
        {
            const unsigned char w[] = {0x68, 0x01, 0x00, 0x00, 0x00};
            asm_ok_opt("bits 32\npush 1\n", &o0, w, sizeof w);
        }
        {
            const unsigned char w[] = {0x69, 0xC0, 0x02, 0x00, 0x00, 0x00};
            asm_ok_opt("bits 32\nimul eax, eax, 2\n", &o0, w, sizeof w);
        }
        {
            const unsigned char w[] = {0xE9, 0x01, 0x00, 0x00,
                                       0x00, 0xC3, 0xC3};
            asm_ok_opt("bits 32\njmp done\nret\ndone: ret\n", &o0, w,
                       sizeof w);
        }
        {
            /* -O0 的 jcc 仍按 rel8 是否放得下选短形。 */
            const unsigned char w[] = {0x74, 0x01, 0xC3, 0xC3};
            asm_ok_opt("bits 32\nje done\nret\ndone: ret\n", &o0, w,
                       sizeof w);
        }
        {
            /* mov r64 在 -O0 只走 movabs。 */
            const unsigned char w[] = {0x48, 0xB8, 0x01, 0x00, 0x00, 0x00,
                                       0x00, 0x00, 0x00, 0x00};
            asm_ok_opt("bits 64\nmov rax, 1\n", &o0, w, sizeof w);
        }
        {
            const unsigned char w[] = {0x49, 0xB8, 0x01, 0x00, 0x00, 0x00,
                                       0x00, 0x00, 0x00, 0x00};
            asm_ok_opt("bits 64\nmov r8, 1\n", &o0, w, sizeof w);
        }
        {
            const unsigned char w[] = {0x48, 0xB8, 0xFF, 0xFF, 0xFF, 0xFF,
                                       0xFF, 0xFF, 0xFF, 0xFF};
            asm_ok_opt("bits 64\nmov rax, -1\n", &o0, w, sizeof w);
        }
        {
            /* 内存目的行不受档位影响。 */
            const unsigned char w[] = {0x48, 0xC7, 0x00, 0x01, 0x00,
                                       0x00, 0x00};
            asm_ok_opt("bits 64\nmov qword [rax], 1\n", &o0, w, sizeof w);
        }
    }
    {
        LangAsmOptions o1;
        memset(&o1, 0, sizeof o1);
        o1.opt_level = TATUM_OPT_IMM; /* -O1 */
        o1.format = LANG_FMT_BIN;
        {
            const unsigned char w[] = {0x83, 0xC0, 0x01};
            asm_ok_opt("bits 32\nadd eax, 1\n", &o1, w, sizeof w);
        }
        {
            const unsigned char w[] = {0x6A, 0x01};
            asm_ok_opt("bits 32\npush 1\n", &o1, w, sizeof w);
        }
        {
            const unsigned char w[] = {0x6B, 0xC0, 0x02};
            asm_ok_opt("bits 32\nimul eax, eax, 2\n", &o1, w, sizeof w);
        }
        {
            /* -O1 的 jmp/jcc 都恒近（非单调：比 -O0 的短 jcc 更长）。 */
            const unsigned char w[] = {0xE9, 0x01, 0x00, 0x00,
                                       0x00, 0xC3, 0xC3};
            asm_ok_opt("bits 32\njmp done\nret\ndone: ret\n", &o1, w,
                       sizeof w);
        }
        {
            const unsigned char w[] = {0x0F, 0x84, 0x01, 0x00, 0x00, 0x00,
                                       0xC3, 0xC3};
            asm_ok_opt("bits 32\nje done\nret\ndone: ret\n", &o1, w,
                       sizeof w);
        }
        {
            const unsigned char w[] = {0x48, 0xB8, 0x01, 0x00, 0x00, 0x00,
                                       0x00, 0x00, 0x00, 0x00};
            asm_ok_opt("bits 64\nmov rax, 1\n", &o1, w, sizeof w);
        }
    }
    {
        /* 显式 byte / short / near 优先于档位（NASM 方言）。 */
        LangAsmOptions o0n;
        memset(&o0n, 0, sizeof o0n);
        o0n.opt_level = TATUM_OPT_NONE;
        o0n.nasm = 1;
        o0n.format = LANG_FMT_BIN;
        {
            const unsigned char w[] = {0x83, 0xC0, 0x01};
            asm_ok_opt("bits 32\nadd eax, byte 1\n", &o0n, w, sizeof w);
        }
        {
            const unsigned char w[] = {0xEB, 0x00};
            asm_ok_opt("bits 32\njmp short l\nl:\n", &o0n, w, sizeof w);
        }
        {
            const unsigned char w[] = {0x0F, 0x84, 0x00, 0x00, 0x00, 0x00};
            asm_ok_opt("bits 32\njz near l\nl:\n", &o0n, w, sizeof w);
        }
    }
    /* 默认档（opt_level = 0）仍是全择优，与不带 -O 一致。 */
    {
        const unsigned char w[] = {0x83, 0xC0, 0x01, 0xEB, 0x00};
        asm_ok("bits 32\nadd eax, 1\njmp l\nl:\n", w, sizeof w);
    }

    /* `$` 目标：松弛阶段必须按分支自身位置求值 `$` */
    {
        const unsigned char w[] = {0xE9, 0x7C, 0xFF, 0xFF, 0xFF};
        asm_ok("jmp $-127\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xEB, 0x03};
        asm_ok("jmp $+5\n", w, sizeof w);
    }

    /* 指令错误路径 */
    asm_fail("xtest\n");           /* 尚未支持的指令（0F 01 D5） */
    asm_fail("inc [rax]\n");       /* 缺少宽度前缀 */
    asm_fail("mov [rax], 1\n");    /* 缺少宽度前缀 */
    asm_fail("mov [rax], [rbx]\n");
    asm_fail("mov ah, r8b\n");     /* 高字节寄存器与 REX 冲突 */
    asm_fail("add rax\n");
    asm_fail("jmp missing\n");
    asm_fail("ret 1, 2\n");
    /* imm64（ADR-0031 D1）：放不进 32 位符号扩展的值落到 B8+io。 */
    {
        const unsigned char w[] = {0x48, 0xB8, 0x00, 0x00, 0x00, 0x00,
                                   0x01, 0x00, 0x00, 0x00};
        asm_ok("mov rax, 0x100000000\n", w, sizeof w);
    }
    /* 静默错码的护栏（ADR-0031 D2）：0xFFFFFFFF 不能走 C7（会变成 -1）。
     * ADR-0032 D1 之后它走零扩展形式 `B8+r id`——5 字节且值正确。 */
    {
        const unsigned char w[] = {0xB8, 0xFF, 0xFF, 0xFF, 0xFF};
        asm_ok("mov rax, 0xFFFFFFFF\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xB8, 0x00, 0x00, 0x00, 0x80};
        asm_ok("mov rax, 0x80000000\n", w, sizeof w);
    }
    /* 两个形式都放不下时才落到 10 字节的 B8/io */
    {
        const unsigned char w[] = {0x48, 0xB8, 0x00, 0x00, 0x00, 0x00,
                                   0x01, 0x00, 0x00, 0x00};
        asm_ok("mov rax, 0x100000000\n", w, sizeof w);
    }
    /* 零扩展形式不接受负数与超界常量：二者分别由 C7/iz 与 B8/io 接住，
     * 值域由 insn_imm_selectable 的 idz 分支判（BLOCKED，不报错）。 */
    /* 没有 imm64 形式的助记符：值放不进符号扩展的 32 位就只能报错 */
    asm_fail("and rax, 0xFFFFFFFF\n");
    asm_fail("test rax, 0x80000000\n");
    asm_fail("mov qword [rax], 0xFFFFFFFF\n");

    /* ---------------- 整数扩展指令 ---------------- */

    /* movsx / movzx：源宽度由寄存器或内存宽度前缀决定 */
    {
        const unsigned char w[] = {0x0F, 0xB6, 0xC0};
        asm_ok("movzx eax, al\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x0F, 0xB6, 0x00};
        asm_ok("movzx rax, byte [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xBF, 0xC0};
        asm_ok("movsx eax, ax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x44, 0x0F, 0xBE, 0xC0};
        asm_ok("movsx r8d, al\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x63, 0xC0};
        asm_ok("movsx rax, eax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x63, 0x00};
        asm_ok("movsx rax, dword [rax]\n", w, sizeof w);
    }
    /* movsxd 是 63 /r 的别名（ADR-0031 D4、ADR-0167）：gpr64 与
     * `movsx rax, r/m32` 同字节；gpr32 是 SDM 的 MOVSXD r32, r/m32。 */
    {
        const unsigned char w[] = {0x48, 0x63, 0xC0};
        asm_ok("movsxd rax, eax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x63, 0x00};
        asm_ok("movsxd rax, dword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x63, 0xC3};
        asm_ok("movsxd eax, ebx\n", w, sizeof w);
    }
    asm_fail("movsxd rax, [rax]\n"); /* 与 movsx 一致：内存源要宽度词 */
    asm_fail("movsxd eax, [rax]\n");
    asm_fail("bits 32\nmovsxd eax, ebx\n"); /* 32 位形式仅长模式 */
    {
        const unsigned char w[] = {0x66, 0x41, 0x0F, 0xB6, 0x00};
        asm_ok("movzx ax, byte [r8]\n", w, sizeof w);
    }
    asm_fail("movzx rax, eax\n");     /* movzx 无 32 位源 */
    asm_fail("movsx eax, eax\n");     /* movsx 32 位源仅支持 64 位目标 */
    {
        /* ADR-0173：r16 目的形式存在，同宽（无意义但合法）也照 NASM 接受。
         * 原先这里按「目标宽度必须大于源」判负，前提同样不成立。 */
        const unsigned char w[] = {0x66, 0x0F, 0xB7, 0xC0};
        asm_ok("movzx ax, ax\n", w, sizeof w);
    }
    asm_fail("movsx al, byte [rax]\n");
    asm_fail("movzx eax, [rax]\n");   /* 内存源缺少宽度前缀 */
    asm_fail("movzx eax, 1\n");

    /* TC-227 / ADR-0167：NASM 的宽度固定别名与纯改名别名。宽度固定
     * 别名等价于给源操作数写 byte/word；纯改名别名字节全同基础指令。 */
    {
        const unsigned char w[] = {0x67, 0x0F, 0xBE, 0x03};
        asm_ok("movsxb eax, [ebx]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xBE, 0xC3};
        asm_ok("movsxb eax, bl\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x67, 0x66, 0x0F, 0xBE, 0x03};
        asm_ok("movsxb ax, [ebx]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xBF, 0xC3};
        asm_ok("movsxw eax, bx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x67, 0x0F, 0xBF, 0x03};
        asm_ok("movsxw eax, [ebx]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x0F, 0xBF, 0x04, 0x0B};
        asm_ok("movsxw rax, [rbx+rcx]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x67, 0x0F, 0xB6, 0x03};
        asm_ok("movzxb eax, [ebx]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xB7, 0xC3};
        asm_ok("movzxw eax, bx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x0F, 0xB7, 0x04, 0x0B};
        asm_ok("movzxw rax, [rbx+rcx]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xB6, 0xC3};
        asm_ok("movzxb ax, bl\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x71, 0xF7, 0xC3};
        asm_ok("cpu bmi2\nsalx eax, ebx, ecx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xF1, 0xF7, 0xC3};
        asm_ok("cpu bmi2\nsalx rax, rbx, rcx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x67, 0xC4, 0xE2, 0x7A, 0xB1, 0x00};
        asm_ok("cpu avxneconvert\nvbcstnebf16ps xmm0, [eax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x67, 0xC4, 0xE2, 0x7E, 0xB1, 0x00};
        asm_ok("cpu avxneconvert\nvbcstnebf16ps ymm0, [eax]\n", w, sizeof w);
    }
    asm_fail("movsxb eax, bx\n");
    asm_fail("movsxw eax, bl\n");
    asm_fail("movzxb eax, bx\n");
    asm_fail("movzxw eax, bl\n");
    asm_fail("movsxb eax, word [ebx]\n");
    asm_fail("movsxw eax, byte [ebx]\n");
    {
        /* ADR-0173 翻转这两条：SDM Vol.2B 确有 MOVSX/MOVZX r16, r/m16，
         * NASM 实测与 TC-233 正例同字节。 */
        const unsigned char msx[] = {0x66, 0x0F, 0xBF, 0xC3};
        const unsigned char mzx[] = {0x66, 0x0F, 0xB7, 0xC3};
        asm_ok("movsxw ax, bx\n", msx, sizeof msx);
        asm_ok("movzxw ax, bx\n", mzx, sizeof mzx);
    }
    asm_fail("cpu bmi2\nsalx eax, ebx, 3\n");
    asm_fail("cpu bmi2\nsalx ax, bx, cx\n");
    asm_fail("movsxb eax\n");
    {
        CHECK(lang_is_mnemonic("movsxb"));
        CHECK(lang_is_mnemonic("MOVSXW"));
        CHECK(lang_is_mnemonic("movzxb"));
        CHECK(lang_is_mnemonic("movzxw"));
        CHECK(lang_is_mnemonic("salx"));
        CHECK(lang_is_mnemonic("vbcstnebf16ps"));
        CHECK(!lang_is_mnemonic("movsxx"));
    }

    /* TC-278：FMA 的 123/312/321 置换名是**纯改名**（NASM 实测：
     * 123→213、312→132、321→231），操作数顺序不变；期望字节与对应
     * 基础形式逐字节相同。杂项别名同理，ud0/ud1/nop2 是独立编码。 */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x71, 0x98, 0xC2};
        asm_ok("vfmadd312ps xmm0, xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x71, 0xA8, 0xC2};
        asm_ok("vfmadd123ps xmm0, xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x71, 0xB8, 0xC2};
        asm_ok("vfmadd321ps xmm0, xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xF1, 0x9A, 0xC2};
        asm_ok("vfmsub312pd xmm0, xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x71, 0xAD, 0xC2};
        asm_ok("vfnmadd123ss xmm0, xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xF1, 0xBF, 0xC2};
        asm_ok("vfnmsub321sd xmm0, xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x71, 0x96, 0xC2};
        asm_ok("vfmaddsub312ps xmm0, xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xF1, 0xA7, 0xC2};
        asm_ok("vfmsubadd123pd xmm0, xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x75, 0xA8, 0x00};
        asm_ok("vfmadd123ps ymm0, ymm1, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0x98, 0xCB};
        asm_ok("vfmadd312ps zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xCC};
        asm_ok("brkpt\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF1};
        asm_ok("int01\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xCC};
        asm_ok("int03\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x90};
        asm_ok("nop2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xFF};
        asm_ok("ud0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xB9};
        asm_ok("ud1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x0B};
        asm_ok("ud2a\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xB9};
        asm_ok("ud2b\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x67, 0xC5, 0xFF, 0xF0, 0x00};
        asm_ok("vldqqu ymm0, [eax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFD, 0x6F, 0xC1};
        asm_ok("vmovqqa ymm0, ymm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x67, 0xC5, 0xFD, 0x7F, 0x08};
        asm_ok("vmovqqa [eax], ymm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFE, 0x6F, 0xC1};
        asm_ok("vmovqqu ymm0, ymm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x67, 0xC5, 0xFD, 0xE7, 0x00};
        asm_ok("vmovntqq [eax], ymm0\n", w, sizeof w);
    }
    /* TC-278 补：NASM 的 VEX 旧名只收 256 位；128 位必须拒绝。 */
    asm_fail("vldqqu xmm0, [eax]\n");
    asm_fail("vldqqu ymm0, dword [eax]\n");
    asm_fail("vmovqqa xmm0, xmm1\n");
    asm_fail("vmovqqa [eax], xmm1\n");
    asm_fail("vmovqqu xmm0, xmm1\n");
    asm_fail("vmovntqq [eax], xmm0\n");
    /* TC-278 补：ud0/ud1/ud2 的 reg,rm 形式（NASM 同字节）。 */
    {
        const unsigned char w[] = {0x0F, 0xFF, 0xC3};
        asm_ok("ud0 eax, ebx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x0F, 0xFF, 0xC3};
        asm_ok("ud0 rax, rbx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xFF, 0xC3};
        asm_ok("ud0 ax, bx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x67, 0x0F, 0xFF, 0x03};
        asm_ok("ud0 eax, [ebx]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xB9, 0xC3};
        asm_ok("ud1 eax, ebx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x0B, 0xC3};
        asm_ok("ud2a eax, ebx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xB9, 0xC3};
        asm_ok("ud2b eax, ebx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x0F, 0x0B, 0xC3};
        asm_ok("ud2 rax, rbx\n", w, sizeof w);
    }
    asm_fail("ud0 eax, ax\n");
    {
        /* 别名不改标签命名空间：带冒号时仍是标签，本身不发射字节。 */
        const unsigned char w[] = {0x90};
        asm_ok("vfmadd123ps:\n    nop\n", w, sizeof w);
    }
    {
        CHECK(lang_is_mnemonic("vfmadd312ps"));
        CHECK(lang_is_mnemonic("VFMADD123PD"));
        CHECK(lang_is_mnemonic("vldqqu"));
        CHECK(lang_is_mnemonic("ud2b"));
        CHECK(!lang_is_mnemonic("vfmadd999ps"));
    }

    /* imul：单操作数 / 双操作数 / 三操作数（立即数固定 0x69） */
    {
        const unsigned char w[] = {0x48, 0xF7, 0xE8};
        asm_ok("imul rax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x0F, 0xAF, 0xD9};
        asm_ok("imul rbx, rcx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x6B, 0xC3, 0x05};
        asm_ok("imul eax, ebx, 5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x6B, 0xC3, 0x05};
        asm_ok("imul rax, rbx, 5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x69, 0xC3, 0x2C, 0x01, 0x00, 0x00};
        asm_ok("imul eax, ebx, 300\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x69, 0xC3, 0x07, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00};
        asm_ok("imul rax, rbx, sym\nsym: dd 5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x6B, 0x00, 0x05};
        asm_ok("imul eax, dword [rax], 5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x69, 0xC0, 0x05, 0x00, 0x00, 0x00};
        asm_ok("imul rax, 5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0xF7, 0x28};
        asm_ok("imul word [rax]\n", w, sizeof w);
    }
    asm_fail("imul al, bl\n");        /* 无 8 位双操作数形式 */
    asm_fail("imul rax, eax, 5\n");
    asm_fail("imul rax, rbx, rcx\n"); /* 第三操作数必须是立即数 */
    asm_fail("imul 1\n");

    /* mul / div / idiv：F6/F7 的 /4、/6、/7 */
    {
        const unsigned char w[] = {0x48, 0xF7, 0xE3};
        asm_ok("mul rbx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF7, 0xF1};
        asm_ok("div ecx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0xF7, 0xFA};
        asm_ok("idiv rdx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF6, 0x20};
        asm_ok("mul byte [rax]\n", w, sizeof w);
    }
    asm_fail("mul 1\n");
    asm_fail("div rax, rbx\n");

    /* 移位/循环移位：cl（D2/D3）、隐式 1（D0/D1）与 imm8（C0/C1）。
     * D0/D1 原先带 B16，非 16 位模式被迫退回 C0/C1（ADR-0025 D1）。 */
    {
        const unsigned char w[] = {0x48, 0xD1, 0xE0};
        asm_ok("shl rax, 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD3, 0xE8};
        asm_ok("shr eax, cl\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0xC1, 0xFB, 0x03};
        asm_ok("sar rbx, 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD0, 0xC0};
        asm_ok("rol al, 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD2, 0x08};
        asm_ok("ror byte [rax], cl\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0xC1, 0xE0, 0x02};
        asm_ok("shl ax, 2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x49, 0xD3, 0xE0};
        asm_ok("shl r8, cl\n", w, sizeof w);
    }
    asm_fail("shl rax, dl\n");    /* 计数只能是 cl */
    asm_fail("shl rax\n");
    asm_fail("shl 1, 2\n");
    asm_fail("shl rax, -1\n");    /* 计数不能为负 */

    /* cmovcc：0F 40+cc */
    {
        const unsigned char w[] = {0x48, 0x0F, 0x44, 0xC3};
        asm_ok("cmovz rax, rbx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x45, 0xC1};
        asm_ok("cmovne eax, ecx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x4F, 0xC3};
        asm_ok("cmovg ax, bx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x4D, 0x0F, 0x42, 0xC1};
        asm_ok("cmovb r8, r9\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x4C, 0x00};
        asm_ok("cmovl eax, [rax]\n", w, sizeof w);
    }
    asm_fail("cmovz al, bl\n");
    asm_fail("cmovz eax, xmm0\n");
    asm_fail("cmovz eax, 1\n");

    /* setcc：0F 90+cc */
    {
        const unsigned char w[] = {0x0F, 0x94, 0xC0};
        asm_ok("setz al\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x41, 0x0F, 0x95, 0xC0};
        asm_ok("setne r8b\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x97, 0x00};
        asm_ok("seta byte [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x98, 0x43, 0x01};
        asm_ok("sets byte [rbx + 1]\n", w, sizeof w);
    }
    asm_fail("setz eax\n");
    asm_fail("setz word [rax]\n");   /* 唯一的宽度档是 m8 */
    asm_fail("setz al, bl\n");
    /* 裸内存：唯一 m8 形式，宽度不必写（ADR-0054 D7 / TC-069）。
     * `gprm8` 不能改成这样——它被多宽度助记符共用，那些是真多解。 */
    {
        const unsigned char w[] = {0x0F, 0x94, 0x00};
        asm_ok("setz [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x92, 0x00};
        asm_ok("setb [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x9F, 0x00};
        asm_ok("setnle [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x94, 0x43, 0x01};
        asm_ok("setz [rbx + 1]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x42, 0xC3}; /* cmovc = cmovb */
        asm_ok("cmovc eax, ebx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x92, 0xC0}; /* setc = setb */
        asm_ok("setc al\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x94, 0xC4};
        asm_ok("setz ah\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x40, 0x0F, 0x94, 0xC4}; /* spl 强制 REX */
        asm_ok("setz spl\n", w, sizeof w);
    }
    asm_fail("cmovz eax, word [rax]\n");

    /* xchg / bswap */
    {
        /* 64 位短形式（ADR-0030 D1）：48 93 比 87 /r 少一个字节 */
        const unsigned char w[] = {0x48, 0x93};
        asm_ok("xchg rax, rbx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x86, 0x08};
        asm_ok("xchg byte [rax], cl\n", w, sizeof w);
    }
    {
        /* 90+rd 的短形式：2 字节，比 87 /r 的 3 字节短（ADR-0020 D6
         * 之后 32 位累加器行也在位），与 NASM 3.02 一致。 */
        const unsigned char w[] = {0x41, 0x90};
        asm_ok("xchg eax, r8d\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xC8};
        asm_ok("bswap eax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x0F, 0xC8};
        asm_ok("bswap rax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x41, 0x0F, 0xC8};
        asm_ok("bswap r8d\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x49, 0x0F, 0xC9};
        asm_ok("bswap r9\n", w, sizeof w);
    }
    asm_fail("xchg [rax], [rbx]\n");
    asm_fail("xchg eax, 1\n");
    asm_fail("xchg ah, r8b\n");     /* 高字节寄存器与 REX 冲突 */
    asm_fail("bswap ax\n");
    asm_fail("bswap byte [rax]\n");
    asm_fail("bswap\n");

    /* ---------------- 浮点数据伪指令 ---------------- */

    {
        const unsigned char w[] = {0x00, 0x00, 0xC0, 0x3F};
        asm_ok("float 1.5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x00, 0x00, 0x00, 0xC0};
        asm_ok("float -2.0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x00, 0x00, 0x7A, 0x44};
        asm_ok("float 1e3\n", w, sizeof w);
    }
    /* 整数按位模式写入 */
    {
        const unsigned char w[] = {0x00, 0x00, 0x80, 0x3F};
        asm_ok("float 0x3f800000\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x18, 0x2D, 0x44, 0x54,
                                   0xFB, 0x21, 0x09, 0x40};
        asm_ok("double 3.141592653589793\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x00, 0x00, 0x80, 0x3F,
                                   0x00, 0x00, 0x00, 0x40};
        asm_ok("float 1.0, 2.0\n", w, sizeof w);
    }
    /* 浮点字面量只在 float/double 初始化中合法 */
    asm_fail("dd 1.5\n");
    asm_fail("db 1.5\n");
    asm_fail("mov eax, 1.5\n");
    asm_fail("float\n");
    asm_fail("double\n");
    asm_fail("float 1.0e999\n");

    /* ---------------- SSE 指令 ---------------- */

    {
        const unsigned char w[] = {0xF3, 0x0F, 0x10, 0xC1};
        asm_ok("movss xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0x0F, 0x10, 0xC1};
        asm_ok("movsd xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0x0F, 0x10, 0x00};
        asm_ok("movsd xmm0, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x0F, 0x11, 0x08};
        asm_ok("movss [rax], xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x0F, 0x58, 0xD3};
        asm_ok("addss xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0x45, 0x0F, 0x58, 0xC1};
        asm_ok("addsd xmm8, xmm9\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x0F, 0x59, 0x43, 0x04};
        asm_ok("mulss xmm0, dword [rbx + 4]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0x0F, 0x5C, 0x4D, 0xF8};
        asm_ok("subsd xmm1, [rbp - 8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x0F, 0x5E, 0xC1};
        asm_ok("divss xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x0F, 0x51, 0xC1};
        asm_ok("sqrtss xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0x0F, 0x51, 0xD3};
        asm_ok("sqrtsd xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x0F, 0x5D, 0xC1};
        asm_ok("minss xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0x0F, 0x5F, 0xC1};
        asm_ok("maxsd xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x2F, 0xC1};
        asm_ok("comiss xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x2E, 0xC1};
        asm_ok("ucomisd xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x54, 0xC1};
        asm_ok("andps xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x57, 0xC0};
        asm_ok("xorps xmm0, xmm0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x28, 0xC1};
        asm_ok("movaps xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x10, 0x00};
        asm_ok("movups xmm0, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x0A, 0xC1, 0x03};
        asm_ok("roundss xmm0, xmm1, 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x0B, 0xD3, 0x00};
        asm_ok("roundsd xmm2, xmm3, 0\n", w, sizeof w);
    }
    /* 整数与浮点转换 */
    {
        const unsigned char w[] = {0xF3, 0x0F, 0x2A, 0xC0};
        asm_ok("cvtsi2ss xmm0, eax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0x48, 0x0F, 0x2A, 0xC0};
        asm_ok("cvtsi2sd xmm0, rax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x0F, 0x2A, 0x08};
        asm_ok("cvtsi2ss xmm1, dword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0x48, 0x0F, 0x2A, 0x08};
        asm_ok("cvtsi2sd xmm1, qword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x0F, 0x2C, 0xC0};
        asm_ok("cvttss2si eax, xmm0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0x48, 0x0F, 0x2C, 0xC1};
        asm_ok("cvttsd2si rax, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x44, 0x0F, 0x2D, 0xC0};
        asm_ok("cvtss2si r8d, xmm0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x0F, 0x5A, 0xC1};
        asm_ok("cvtss2sd xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0x0F, 0x5A, 0xC1};
        asm_ok("cvtsd2ss xmm0, xmm1\n", w, sizeof w);
    }

    /* ---------------- SSE2 打包浮点指令 ---------------- */

    {
        const unsigned char w[] = {0x66, 0x0F, 0x28, 0xC1};
        asm_ok("movapd xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x10, 0x00};
        asm_ok("movupd xmm0, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x29, 0x08};
        asm_ok("movapd [rax], xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x58, 0xD3};
        asm_ok("addpd xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x58, 0xD3};
        asm_ok("addps xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x5C, 0x00};
        asm_ok("subpd xmm0, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x59, 0xC1};
        asm_ok("mulps xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x45, 0x0F, 0x5E, 0xC1};
        asm_ok("divpd xmm8, xmm9\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x51, 0xC1};
        asm_ok("sqrtpd xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x51, 0xC1};
        asm_ok("sqrtps xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x5D, 0xC1};
        asm_ok("minpd xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x5F, 0xC1};
        asm_ok("maxps xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x54, 0xC1};
        asm_ok("andpd xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x57, 0xC0};
        asm_ok("xorpd xmm0, xmm0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x14, 0xC1};
        asm_ok("unpcklpd xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x15, 0xC1};
        asm_ok("unpckhps xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xC2, 0xC1, 0x02};
        asm_ok("cmppd xmm0, xmm1, 2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xC2, 0xC1, 0x01};
        asm_ok("cmpps xmm0, xmm1, 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x0F, 0xC2, 0xC1, 0x00};
        asm_ok("cmpss xmm0, xmm1, 0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0x0F, 0xC2, 0xC1, 0x03};
        asm_ok("cmpsd xmm0, xmm1, 3\n", w, sizeof w);
    }
    /* TC-164 / ADR-0116：SSE 谓词比较别名走源码层别名入口。 */
    {
        const unsigned char w[] = {0x0F, 0xC2, 0xC1, 0x00};
        asm_ok("bits 16\ncmpeqps xmm0, xmm1\n", w, sizeof w);
        asm_ok("bits 32\ncmpeqps xmm0, xmm1\n", w, sizeof w);
        asm_ok("bits 64\ncmpeqps xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xC2, 0xC1, 0x07};
        asm_ok("cmpordpd xmm0, xmm1\n", w, sizeof w);
    }
    {
        asm_fail("cmpeqps xmm0\n");
        asm_fail("cmpeqps xmm0, xmm1, 0\n");
        asm_fail("cpu 8086\ncmpeqps xmm0, xmm1\n");
        asm_fail("cmeqps xmm0, xmm1\n");
    }
    {
        CHECK(lang_is_mnemonic("cmpeqps"));
        CHECK(lang_is_mnemonic("cmpordsd"));
        CHECK(!lang_is_mnemonic("cmeqps"));
    }
    /* TC-165 / ADR-0117：SSE/VEX 近似倒数与倒数平方根（0F 52/53）。 */
    {
        const unsigned char w[] = {0x0F, 0x52, 0xC1};
        asm_ok("bits 16\nrsqrtps xmm0, xmm1\n", w, sizeof w);
        asm_ok("bits 32\nrsqrtps xmm0, xmm1\n", w, sizeof w);
        asm_ok("bits 64\nrsqrtps xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x0F, 0x52, 0xC1};
        asm_ok("rsqrtss xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x53, 0xC1};
        asm_ok("rcpps xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x0F, 0x53, 0xC1};
        asm_ok("rcpss xmm0, xmm1\n", w, sizeof w);
    }
    {
        /* 内存操作数走同一 ModRM 路径（64 位下用 [rax]，避免 0x67 前缀）。 */
        const unsigned char w[] = {0x0F, 0x53, 0x00};
        asm_ok("rcpps xmm0, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFC, 0x52, 0xC1};
        asm_ok("vrsqrtps ymm0, ymm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF2, 0x52, 0xC2};
        asm_ok("vrsqrtss xmm0, xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFC, 0x53, 0xC1};
        asm_ok("vrcpps ymm0, ymm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF2, 0x53, 0xC2};
        asm_ok("vrcpss xmm0, xmm1, xmm2\n", w, sizeof w);
    }
    {
        /* VEX 两操作数形式在 xmm 上也合法（VEX.128）。 */
        const unsigned char w[] = {0xC5, 0xF8, 0x53, 0xC1};
        asm_ok("vrcpps xmm0, xmm1\n", w, sizeof w);
    }
    {
        /* 负例：SSE 与 VEX 都不接受三个操作数以外的多余操作数。 */
        asm_fail("rcpps xmm0, xmm1, xmm2\n");
        asm_fail("vrcpps xmm0, xmm1, xmm2\n");
        asm_fail("rsqrtss xmm0, xmm1, xmm2\n");
        asm_fail("rcpps ymm0, ymm1\n");
        asm_fail("cpu 8086\nrcpps xmm0, xmm1\n");
        asm_fail("cpu 8086\nvrcpps ymm0, ymm1\n");
    }
    {
        CHECK(lang_is_mnemonic("rcpps"));
        CHECK(lang_is_mnemonic("vrsqrtss"));
        CHECK(!lang_is_mnemonic("rcpsss"));
    }
    /* TC-167 / ADR-0119：64 位元素宽打包比较（0F 38 37 的 W0 形态）。 */
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x37, 0xC1};
        asm_ok("bits 16\npcmpgtq xmm0, xmm1\n", w, sizeof w);
        asm_ok("bits 32\npcmpgtq xmm0, xmm1\n", w, sizeof w);
        asm_ok("bits 64\npcmpgtq xmm0, xmm1\n", w, sizeof w);
    }
    {
        /* 内存操作数走同一 ModRM 路径（64 位下用 [rax]，避免 0x67 前缀）。 */
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x37, 0x00};
        asm_ok("pcmpgtq xmm0, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x71, 0x37, 0xC2};
        asm_ok("vpcmpgtq xmm0, xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x75, 0x37, 0xC2};
        asm_ok("vpcmpgtq ymm0, ymm1, ymm2\n", w, sizeof w);
    }
    {
        /* 负例：ISA 无 MMX 形式；VEX 必须三操作数；CPU 门控 sse42/avx2。 */
        asm_fail("bits 64\npcmpgtq mm0, mm1\n");
        asm_fail("bits 64\nvpcmpgtq xmm0, xmm1\n");
        asm_fail("bits 64\npcmpgtq xmm0, xmm1, xmm2\n");
        asm_fail("cpu 8086\npcmpgtq xmm0, xmm1\n");
        asm_fail("cpu 8086\nvpcmpgtq ymm0, ymm1, ymm2\n");
    }
    {
        CHECK(lang_is_mnemonic("pcmpgtq"));
        CHECK(!lang_is_mnemonic("pcmpgtqq"));
    }
    /* TC-168 / ADR-0120：同一助记符有「只收寄存器」与「收内存但要显式
     * 宽度」两种形式时，内存缺尺寸必须报缺尺寸（与 VEX 形态一致），
     * 寄存器写错仍报类型错误。注意 `asm_fail_msg` 只收文案、不收码，
     * 断言用文案原文。 */
    {
        asm_fail_msg("cvtsi2sd xmm0, [rax]\n",
                     "operand size required for 'cvtsi2sd'");
        asm_fail_msg("cvtsi2sd xmm0, [rax]\n", "dword or qword");
        asm_fail_msg("cvtsi2ss xmm0, [rax]\n",
                     "operand size required for 'cvtsi2ss'");
        asm_fail_msg("cvtsi2sd xmm0, bl\n",
                     "must be a 32-bit general register");
    }
    /* TC-166 / ADR-0118：vcmp 谓词别名走解析式入口，imm8 为 SDM 谓词编号。 */
    {
        const unsigned char w[] = {0xC5, 0xF0, 0xC2, 0xC2, 0x00};
        asm_ok("vcmpeqps xmm0, xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF4, 0xC2, 0xC2, 0x01};
        asm_ok("vcmplt_osps ymm0, ymm1, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF1, 0xC2, 0xC2, 0x19};
        asm_ok("vcmpnge_uqpd xmm0, xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF4, 0xC2, 0xC2, 0x0B};
        asm_ok("vcmpfalseps ymm0, ymm1, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF0, 0xC2, 0xC2, 0x1F};
        asm_ok("vcmptrue_usps xmm0, xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF3, 0xC2, 0x00, 0x16};
        asm_ok("vcmpnle_uqsd xmm0, xmm1, [rax]\n", w, sizeof w);
    }
    {
        /* 传统 SSE：8 个短谓词，新增 neq/nlt/nle 后全族可用。 */
        const unsigned char w[] = {0x0F, 0xC2, 0xC1, 0x04};
        asm_ok("cmpneqps xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x0F, 0xC2, 0xC1, 0x06};
        asm_ok("cmpnless xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0x0F, 0xC2, 0xC1, 0x04};
        asm_ok("cmpneqsd xmm0, xmm1\n", w, sizeof w);
    }
    {
        /* 省略中位是 NASM 方言特性：tatum 方言要求三操作数（NASM 侧见矩阵
         * 的 `vcmp2-*` 用例）。 */
        asm_fail("vcmpeqps xmm0, xmm1\n");
    }
    {
        /* k 目标形式（EVEX）随基础指令自动可用。 */
        const unsigned char w[] = {0x62, 0xF1, 0x7C, 0x08, 0xC2, 0xC9, 0x00};
        asm_ok("vcmpeqps k1, xmm0, xmm1\n", w, sizeof w);
    }
    /* TC-254 / ADR-0191：`eq_oq` 只接受 k 目标形式，四种类型与
     * 128/256/512 位宽度均与 NASM 逐字节相同。 */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7C, 0x08, 0xC2, 0xC9, 0x00};
        asm_ok("vcmpeq_oqps k1, xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7C, 0x28, 0xC2, 0xC9, 0x00};
        asm_ok("vcmpeq_oqps k1, ymm0, ymm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFD, 0x48, 0xC2, 0xD1, 0x00};
        asm_ok("vcmpeq_oqpd k2, zmm0, zmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7E, 0x08, 0xC2, 0xC9, 0x00};
        asm_ok("vcmpeq_oqss k1, xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFF, 0x08, 0xC2, 0xD9, 0x00};
        asm_ok("vcmpeq_oqsd k3, xmm0, xmm1\n", w, sizeof w);
    }
    {
        /* 负例：传统族没有 `_os` 后缀；`eq_oq` 的 VEX 形式（xmm/ymm
         * 目的）仍拒收。 */
        asm_fail("cmpneq_osps xmm0, xmm1\n");
        asm_fail("vcmpeq_oqps xmm0, xmm1, xmm2\n");
        asm_fail("vcmpngeps\n");
        asm_fail("vcmpnge_uqxx xmm0, xmm1, xmm2\n");
    }
    {
        CHECK(lang_is_mnemonic("vcmpnge_uqpd"));
        CHECK(lang_is_mnemonic("vcmpeq_oqps"));
        CHECK(lang_is_mnemonic("cmpneqsd"));
        CHECK(!lang_is_mnemonic("vcmpnge_uqxx"));
    }
    /* TC-169 / ADR-0121：PCLMULQDQ 别名族。名字等价于基础指令加固定
     * imm8（首段 lq/hq → bit0、次段 → bit4），编码全走基础形式。 */
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x44, 0xC1, 0x00};
        asm_ok("pclmullqlqdq xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x44, 0xC1, 0x01};
        asm_ok("pclmulhqlqdq xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x44, 0xC1, 0x10};
        asm_ok("pclmullqhqdq xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x44, 0xC1, 0x11};
        asm_ok("pclmulhqhqdq xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x67, 0x66, 0x0F, 0x3A, 0x44, 0x03, 0x11};
        asm_ok("pclmulhqhqdq xmm0, [ebx]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x71, 0x44, 0xC2, 0x11};
        asm_ok("vpclmulhqhqdq xmm0, xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x75, 0x44, 0xC2, 0x11};
        asm_ok("vpclmulhqhqdq ymm0, ymm1, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0x75, 0x48, 0x44, 0xC2, 0x11};
        asm_ok("vpclmulhqhqdq zmm0, zmm1, zmm2\n", w, sizeof w);
    }
    {
        /* 别名不接受立即数操作数（与 NASM 相同）；VEX 省略中位只在
         * `--syntax nasm` 下成立（ADR-0074 D3），tatum 方言按个数拒绝。 */
        asm_fail("pclmulhqhqdq xmm0, xmm1, 0x11\n");
        asm_fail("vpclmulhqhqdq xmm0, xmm1\n");
        asm_fail("cpu 8086\npclmulhqhqdq xmm0, xmm1\n");
    }
    {
        CHECK(lang_is_mnemonic("pclmulhqhqdq"));
        CHECK(lang_is_mnemonic("VPCLMULLQLQDQ"));
        CHECK(!lang_is_mnemonic("pclmulqqdq"));
    }
    {
        const unsigned char w[] = {0x0F, 0xC6, 0xC1, 0x1B};
        asm_ok("shufps xmm0, xmm1, 0x1B\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xC6, 0xD3, 0x01};
        asm_ok("shufpd xmm2, xmm3, 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x5A, 0xC1};
        asm_ok("cvtps2pd xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x5A, 0x00};
        asm_ok("cvtps2pd xmm0, qword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x5A, 0xC1};
        asm_ok("cvtpd2ps xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x5B, 0xC1};
        asm_ok("cvtdq2ps xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x5B, 0xC1};
        asm_ok("cvtps2dq xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x0F, 0x5B, 0xC1};
        asm_ok("cvttps2dq xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x0F, 0xE6, 0xC1};
        asm_ok("cvtdq2pd xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0x0F, 0xE6, 0xC1};
        asm_ok("cvtpd2dq xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xE6, 0xC1};
        asm_ok("cvttpd2dq xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x50, 0xC0};
        asm_ok("movmskps eax, xmm0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x44, 0x0F, 0x50, 0xC1};
        asm_ok("movmskpd r8d, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x41, 0x0F, 0x50, 0xC1};
        asm_ok("movmskpd eax, xmm9\n", w, sizeof w);
    }

    /* 打包浮点错误路径 */
    asm_fail("movapd xmm0, qword [rax]\n");
    asm_fail("movupd xmm0, eax\n");
    asm_fail("addps xmm0, eax\n");
    asm_fail("cmppd xmm0, xmm1\n");
    asm_fail("shufpd xmm0, xmm1, 256\n");
    asm_fail("movmskps rax, xmm0\n");
    asm_fail("movmskpd eax, [rax]\n");
    asm_fail("cvtps2pd xmm0, dword [rax]\n");
    asm_fail("cmpsd xmm0, xmm1, 4, 5\n");

    /* ---------------- SSE2 打包整数指令 ---------------- */

    {
        const unsigned char w[] = {0x66, 0x0F, 0xFC, 0xC1};
        asm_ok("paddb xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xFD, 0xD3};
        asm_ok("paddw xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xFE, 0x00};
        asm_ok("paddd xmm0, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x45, 0x0F, 0xD4, 0xC1};
        asm_ok("paddq xmm8, xmm9\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xF8, 0xC1};
        asm_ok("psubb xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xFB, 0xC1};
        asm_ok("psubq xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xEC, 0xC1};
        asm_ok("paddsb xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xDD, 0xC1};
        asm_ok("paddusw xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xE8, 0xC1};
        asm_ok("psubsb xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xD8, 0xC1};
        asm_ok("psubusb xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xD5, 0xC1};
        asm_ok("pmullw xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xE5, 0xC1};
        asm_ok("pmulhw xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xE4, 0xC1};
        asm_ok("pmulhuw xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xF5, 0xC1};
        asm_ok("pmaddwd xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xDB, 0xC1};
        asm_ok("pand xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xDF, 0xC1};
        asm_ok("pandn xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xEB, 0xC1};
        asm_ok("por xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xEF, 0xC0};
        asm_ok("pxor xmm0, xmm0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x74, 0xC1};
        asm_ok("pcmpeqb xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x76, 0xC1};
        asm_ok("pcmpeqd xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x65, 0xC1};
        asm_ok("pcmpgtw xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x60, 0xC1};
        asm_ok("punpcklbw xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x6C, 0xC1};
        asm_ok("punpcklqdq xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x6D, 0xC1};
        asm_ok("punpckhqdq xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x63, 0xC1};
        asm_ok("packsswb xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x6B, 0xC1};
        asm_ok("packssdw xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x67, 0xC1};
        asm_ok("packuswb xmm0, xmm1\n", w, sizeof w);
    }
    /* 移位：xmm 源形式 */
    {
        const unsigned char w[] = {0x66, 0x0F, 0xF1, 0xC1};
        asm_ok("psllw xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xF2, 0xC1};
        asm_ok("pslld xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xF3, 0xC1};
        asm_ok("psllq xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xD1, 0xC1};
        asm_ok("psrlw xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xD2, 0xC1};
        asm_ok("psrld xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xD3, 0xC1};
        asm_ok("psrlq xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xE1, 0xC1};
        asm_ok("psraw xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xE2, 0xC1};
        asm_ok("psrad xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xF1, 0x00};
        asm_ok("psllw xmm0, [rax]\n", w, sizeof w);
    }
    /* 移位：imm8 组形式 */
    {
        const unsigned char w[] = {0x66, 0x0F, 0x71, 0xF0, 0x03};
        asm_ok("psllw xmm0, 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x72, 0xF2, 0x04};
        asm_ok("pslld xmm2, 4\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x73, 0xF1, 0x05};
        asm_ok("psllq xmm1, 5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x71, 0xD0, 0x02};
        asm_ok("psrlw xmm0, 2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x72, 0xD0, 0x02};
        asm_ok("psrld xmm0, 2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x73, 0xD0, 0x02};
        asm_ok("psrlq xmm0, 2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x71, 0xE0, 0x01};
        asm_ok("psraw xmm0, 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x72, 0xE0, 0x01};
        asm_ok("psrad xmm0, 1\n", w, sizeof w);
    }
    /* imm8 形式的 REX 扩展 */
    {
        const unsigned char w[] = {0x66, 0x41, 0x0F, 0x71, 0xF0, 0x03};
        asm_ok("psllw xmm8, 3\n", w, sizeof w);
    }
    /* 字节级整寄存器移位 */
    {
        const unsigned char w[] = {0x66, 0x0F, 0x73, 0xF8, 0x04};
        asm_ok("pslldq xmm0, 4\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x73, 0xD8, 0x04};
        asm_ok("psrldq xmm0, 4\n", w, sizeof w);
    }
    /* 洗牌 */
    {
        const unsigned char w[] = {0x66, 0x0F, 0x70, 0xC1, 0x1B};
        asm_ok("pshufd xmm0, xmm1, 0x1B\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0x0F, 0x70, 0xC1, 0xE4};
        asm_ok("pshuflw xmm0, xmm1, 0xE4\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x0F, 0x70, 0xC1, 0xE4};
        asm_ok("pshufhw xmm0, xmm1, 0xE4\n", w, sizeof w);
    }
    /* 传送 */
    {
        const unsigned char w[] = {0x66, 0x0F, 0x6F, 0xC1};
        asm_ok("movdqa xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x7F, 0x08};
        asm_ok("movdqa [rax], xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x0F, 0x6F, 0x00};
        asm_ok("movdqu xmm0, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x0F, 0x7F, 0x00};
        asm_ok("movdqu [rax], xmm0\n", w, sizeof w);
    }
    /* 传统 SSE 存储形式的 REX.R/B 高位编码 */
    {
        const unsigned char w[] = {0x45, 0x0F, 0x29, 0x08};
        asm_ok("movaps [r8], xmm9\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x22, 0x00};
        asm_ok("pmovsxbq xmm0, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x6E, 0xC0};
        asm_ok("movd xmm0, eax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x7E, 0xC0};
        asm_ok("movd eax, xmm0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x6E, 0x00};
        asm_ok("movd xmm0, dword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x7E, 0x00};
        asm_ok("movd dword [rax], xmm0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x45, 0x0F, 0x6E, 0xC1};
        asm_ok("movd xmm8, r9d\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x48, 0x0F, 0x6E, 0xC0};
        asm_ok("movq xmm0, rax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x48, 0x0F, 0x7E, 0xC0};
        asm_ok("movq rax, xmm0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x0F, 0x7E, 0xC1};
        asm_ok("movq xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x0F, 0x7E, 0x00};
        asm_ok("movq xmm0, qword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xD6, 0x00};
        asm_ok("movq qword [rax], xmm0\n", w, sizeof w);
    }

    /* 打包整数错误路径与 cpu 能力 */
    asm_fail("paddb xmm0, eax\n");
    asm_fail("paddb xmm0, dword [rax]\n");
    asm_fail("psllw xmm0, 256\n");
    asm_fail("psraw xmm0, xmm1, 2\n");
    asm_fail("pslldq xmm0, xmm1\n");
    asm_fail("pshufd xmm0, xmm1\n");
    asm_fail("movdqa xmm0, dword [rax]\n");
    asm_fail("movdqa xmm0, eax\n");
    asm_fail("movd xmm0, rax\n");
    asm_fail("movd rax, xmm0\n");
    asm_fail("movq xmm0, eax\n");
    asm_fail("movq eax, xmm0\n");
    asm_fail("movq xmm0, dword [rax]\n");
    asm_fail("movd xmm0, eax, ebx\n");
    asm_fail("cpu sse\npaddb xmm0, xmm1\n");
    asm_fail("cpu sse\nmovdqa xmm0, xmm1\n");
    {
        const unsigned char w[] = {0x66, 0x0F, 0xFC, 0xC1};
        asm_ok("cpu sse2\npaddb xmm0, xmm1\n", w, sizeof w);
    }

    /* ---------------- 常用整数与 SSE2 杂项指令 ---------------- */

    /* adc/sbb */
    {
        const unsigned char w[] = {0x48, 0x11, 0xD8};
        asm_ok("adc rax, rbx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x10, 0xD8};
        asm_ok("adc al, bl\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x83, 0xD8, 0x01};
        asm_ok("sbb eax, 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x83, 0x18, 0x01};
        asm_ok("sbb word [rax], 1\n", w, sizeof w);
    }
    /* 符号扩展 / 累加器转换 */
    {
        const unsigned char w[] = {0x66, 0x98};
        asm_ok("cbw\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x98};
        asm_ok("cwde\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x98};
        asm_ok("cdqe\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x99};
        asm_ok("cwd\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x99};
        asm_ok("cdq\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x99};
        asm_ok("cqo\n", w, sizeof w);
    }
    /* 零操作数指令 */
    {
        const unsigned char w[] = {0xC9};
        asm_ok("leave\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xCC};
        asm_ok("int3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF4};
        asm_ok("hlt\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x0B};
        asm_ok("ud2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF8, 0xF9, 0xF5, 0xFC, 0xFD};
        asm_ok("clc\nstc\ncmc\ncld\nstd\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x9F, 0x9E};
        asm_ok("lahf\nsahf\n", w, sizeof w);
    }
    /* bt/bts/btr/btc */
    {
        const unsigned char w[] = {0x48, 0x0F, 0xA3, 0xC8};
        asm_ok("bt rax, rcx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xAB, 0xC8};
        asm_ok("bts eax, ecx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xB3, 0x18};
        asm_ok("btr word [rax], bx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x4C, 0x0F, 0xBB, 0x08};
        asm_ok("btc qword [rax], r9\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x0F, 0xBA, 0xE0, 0x05};
        asm_ok("bt rax, 5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xBA, 0x28, 0x07};
        asm_ok("bts dword [rax], 7\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xBA, 0xF0, 0x01};
        asm_ok("btr eax, 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x0F, 0xBA, 0xF9, 0x02};
        asm_ok("btc rcx, 2\n", w, sizeof w);
    }
    /* bsf/bsr */
    {
        const unsigned char w[] = {0x0F, 0xBC, 0xC3};
        asm_ok("bsf eax, ebx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x0F, 0xBD, 0x03};
        asm_ok("bsr rax, [rbx]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x45, 0x0F, 0xBC, 0xC1};
        asm_ok("bsf r8d, r9d\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xBA, 0xE8, 0x03};
        asm_ok("bts ax, 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x0F, 0xBA, 0xE0, 0xFF};
        asm_ok("bt rax, 0xFF\n", w, sizeof w);
    }
    asm_fail("bt rax, 0x100\n"); /* 位索引为 imm8 */
    {
        const unsigned char w[] = {0x66, 0x0F, 0xBC, 0xC3};
        asm_ok("bsf ax, bx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x45, 0x0F, 0xBD, 0xC1};
        asm_ok("bsr r8w, r9w\n", w, sizeof w);
    }
    /* pavg/pmin/pmax */
    {
        const unsigned char w[] = {0x66, 0x0F, 0xE0, 0xC1};
        asm_ok("pavgb xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xE3, 0xC1};
        asm_ok("pavgw xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xEA, 0xC1};
        asm_ok("pminsw xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xEE, 0xC1};
        asm_ok("pmaxsw xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xDA, 0xC1};
        asm_ok("pminub xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xDE, 0xC1};
        asm_ok("pmaxub xmm0, xmm1\n", w, sizeof w);
    }
    /* 半宽传送与寄存器形式 */
    {
        const unsigned char w[] = {0x0F, 0x12, 0x00};
        asm_ok("movlps xmm0, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x13, 0x00};
        asm_ok("movlps [rax], xmm0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x16, 0x00};
        asm_ok("movhps xmm0, qword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x17, 0x00};
        asm_ok("movhps qword [rax], xmm0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x12, 0x00};
        asm_ok("movlpd xmm0, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x13, 0x00};
        asm_ok("movlpd [rax], xmm0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x16, 0x00};
        asm_ok("movhpd xmm0, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x17, 0x00};
        asm_ok("movhpd [rax], xmm0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x12, 0xC1};
        asm_ok("movhlps xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x16, 0xC1};
        asm_ok("movlhps xmm0, xmm1\n", w, sizeof w);
    }
    /* 非临时存储与掩码存储 */
    {
        const unsigned char w[] = {0x66, 0x0F, 0xE7, 0x08};
        asm_ok("movntdq [rax], xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xC3, 0x08};
        asm_ok("movnti [rax], ecx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x0F, 0xC3, 0x08};
        asm_ok("movnti qword [rax], rcx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xC3, 0x08};
        asm_ok("movnti dword [rax], ecx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xF7, 0xC1};
        asm_ok("maskmovdqu xmm0, xmm1\n", w, sizeof w);
    }
    /* 缓存控制与屏障 */
    {
        const unsigned char w[] = {0x0F, 0xAE, 0x38};
        asm_ok("clflush [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xAE, 0x38};
        asm_ok("clflush dword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x18, 0x00};
        asm_ok("prefetchnta [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x18, 0x08};
        asm_ok("prefetcht0 [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x18, 0x10};
        asm_ok("prefetcht1 [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x18, 0x18};
        asm_ok("prefetcht2 [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x90};
        asm_ok("pause\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xAE, 0xE8, 0x0F, 0xAE,
                                   0xF0, 0x0F, 0xAE, 0xF8};
        asm_ok("lfence\nmfence\nsfence\n", w, sizeof w);
    }

    /* 错误路径与 cpu 能力 */
    asm_fail("adc rax, al\n");
    asm_fail("bt rax, 1, 2\n");
    asm_fail("bt rax, al\n");
    asm_fail("bt [rax], 1\n");
    asm_fail("bts 3, rax\n");
    asm_fail("bsf eax, 1\n");
    asm_fail("bsf [rax], ecx\n");
    asm_fail("bsf al, bl\n");
    asm_fail("movlps xmm0, xmm1\n");
    asm_fail("movaps [rax], [rbx]\n"); /* 传统 SSE 无内存到内存形式 */
    asm_fail("movaps xmm0, rax\n");
    asm_fail("movhlps xmm0, [rax]\n");
    asm_fail("movntdq xmm0, xmm1\n");
    asm_fail("movnti eax, ecx\n");
    asm_fail("movnti [rax], xmm0\n");
    asm_fail("clflush rax\n");
    asm_fail("pause eax\n");
    asm_fail("cbw eax\n");
    asm_fail("cpu sse\npavgb xmm0, xmm1\n");
    asm_fail("cpu sse\nmovlpd xmm0, [rax]\n");
    asm_fail("cpu sse\npause\n");
    asm_fail("cpu sse\nlfence\n"); /* lfence/mfence/sfence 需要 SSE2 */
    {
        const unsigned char w[] = {0x0F, 0xAE, 0xE8};
        asm_ok("cpu sse2\nlfence\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xE0, 0xC1};
        asm_ok("cpu sse2\npavgb xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x12, 0x00};
        asm_ok("cpu sse\nmovlps xmm0, [rax]\n", w, sizeof w);
    }

    /* ---------------- x87 指令 ---------------- */

    {
        const unsigned char w[] = {0xD9, 0x00};
        asm_ok("fld dword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDD, 0x00};
        asm_ok("fld qword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDB, 0x28};
        asm_ok("fld tword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0xC1};
        asm_ok("fld st(1)\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0xC0};
        asm_ok("fld st\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0x10};
        asm_ok("fst dword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDD, 0x10};
        asm_ok("fst qword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDD, 0xD2};
        asm_ok("fst st(2)\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDD, 0x18};
        asm_ok("fstp qword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDB, 0x38};
        asm_ok("fstp tword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDD, 0xD9};
        asm_ok("fstp st(1)\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDF, 0x00};
        asm_ok("fild word [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDB, 0x00};
        asm_ok("fild dword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDF, 0x28};
        asm_ok("fild qword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDF, 0x10};
        asm_ok("fist word [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDB, 0x10};
        asm_ok("fist dword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDF, 0x38};
        asm_ok("fistp qword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD8, 0x00};
        asm_ok("fadd dword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDC, 0x00};
        asm_ok("fadd qword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD8, 0xC1};
        asm_ok("fadd st(0), st(1)\n", w, sizeof w);
    }
    /* st0..st7 与 st(0)..st(7) 等价（ADR-0031 D4）：反汇编文本用前者 */
    {
        const unsigned char w[] = {0xD8, 0xC1};
        asm_ok("fadd st0, st1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD8, 0xC1};
        asm_ok("fadd st1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDD, 0xC0};
        asm_ok("ffree st0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0xC2};
        asm_ok("fld st2\n", w, sizeof w);
    }
    asm_fail("fld st8\n");
    asm_fail("fld st(8)\n");
    {
        const unsigned char w[] = {0xDC, 0xC1};
        asm_ok("fadd st(1), st(0)\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD8, 0xCA};
        asm_ok("fmul st(2)\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD8, 0xE1};
        asm_ok("fsub st(0), st(1)\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDC, 0xE9};
        asm_ok("fsub st(1), st(0)\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD8, 0xE9};
        asm_ok("fsubr st(0), st(1)\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDC, 0xE1};
        asm_ok("fsubr st(1), st(0)\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD8, 0xF1};
        asm_ok("fdiv st(0), st(1)\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDC, 0xF1};
        asm_ok("fdivr st(1), st(0)\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDE, 0xC1};
        asm_ok("faddp\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDE, 0xC2};
        asm_ok("faddp st(2), st(0)\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDE, 0xC9};
        asm_ok("fmulp st(1), st(0)\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDE, 0xE9};
        asm_ok("fsubp st(1), st(0)\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDE, 0xE1};
        asm_ok("fsubrp st(1), st(0)\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDE, 0xF9};
        asm_ok("fdivp st(1), st(0)\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDE, 0xF1};
        asm_ok("fdivrp st(1), st(0)\n", w, sizeof w);
    }
    /* TC-208 / ADR-0151：x87 零操作数隐式形式（NASM 3.02 实测）。
     * 算术族落到 p 形式的 `st(1), st(0)`，其余落到 `st(1)`。 */
    {
        const unsigned char w[] = {0xDE, 0xC1};
        asm_ok("fadd\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDE, 0xC9};
        asm_ok("fmul\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDE, 0xE9};
        asm_ok("fsub\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDE, 0xE1};
        asm_ok("fsubr\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDE, 0xF9};
        asm_ok("fdiv\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDE, 0xF1};
        asm_ok("fdivr\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0xC1};
        asm_ok("fld\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDD, 0xD1};
        asm_ok("fst\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDD, 0xD9};
        asm_ok("fstp\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDD, 0xC1};
        asm_ok("ffree\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDB, 0xF1};
        asm_ok("fcomi\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDF, 0xF1};
        asm_ok("fcomip\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDB, 0xE9};
        asm_ok("fucomi\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDF, 0xE9};
        asm_ok("fucomip\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDA, 0xC1};
        asm_ok("fcmovb\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDA, 0xC9};
        asm_ok("fcmove\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDA, 0xD1};
        asm_ok("fcmovbe\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDA, 0xD9};
        asm_ok("fcmovu\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDB, 0xC1};
        asm_ok("fcmovnb\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDB, 0xC9};
        asm_ok("fcmovne\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDB, 0xD1};
        asm_ok("fcmovnbe\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDB, 0xD9};
        asm_ok("fcmovnu\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDA, 0x00};
        asm_ok("fiadd dword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDE, 0x00};
        asm_ok("fiadd word [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDA, 0x08};
        asm_ok("fimul dword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDA, 0x20};
        asm_ok("fisub dword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDE, 0x30};
        asm_ok("fidiv word [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD8, 0xD1};
        asm_ok("fcom\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD8, 0xD1};
        asm_ok("fcom st(1)\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD8, 0xD9};
        asm_ok("fcomp st(1)\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD8, 0x10};
        asm_ok("fcom dword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDC, 0x10};
        asm_ok("fcom qword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD8, 0x18};
        asm_ok("fcomp dword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDE, 0xD9};
        asm_ok("fcompp\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDD, 0xE1};
        asm_ok("fucom st(1)\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDD, 0xE9};
        asm_ok("fucomp st(1)\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDA, 0xE9};
        asm_ok("fucompp\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDB, 0xF1};
        asm_ok("fcomi st(0), st(1)\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDB, 0xF1};
        asm_ok("fcomi st(1)\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDF, 0xF1};
        asm_ok("fcomip st(1)\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDB, 0xE9};
        asm_ok("fucomi st(1)\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDF, 0xE9};
        asm_ok("fucomip st(1)\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0xE0};
        asm_ok("fchs\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0xE1};
        asm_ok("fabs\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0xFA};
        asm_ok("fsqrt\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0xFC};
        asm_ok("frndint\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0xF8};
        asm_ok("fprem\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0xF5};
        asm_ok("fprem1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0xFD};
        asm_ok("fscale\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0xFE};
        asm_ok("fsin\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0xFF};
        asm_ok("fcos\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0xFB};
        asm_ok("fsincos\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0xF3};
        asm_ok("fpatan\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0xF0};
        asm_ok("f2xm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0xF1};
        asm_ok("fyl2x\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0xF9};
        asm_ok("fyl2xp1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0xE8};
        asm_ok("fld1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0xEE};
        asm_ok("fldz\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0xEB};
        asm_ok("fldpi\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0xEA};
        asm_ok("fldl2e\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0xE9};
        asm_ok("fldl2t\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0xEC};
        asm_ok("fldlg2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0xED};
        asm_ok("fldln2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0xC9};
        asm_ok("fxch\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0xCA};
        asm_ok("fxch st(2)\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDD, 0xC1};
        asm_ok("ffree st(1)\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDF, 0xE0};
        asm_ok("fnstsw ax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDF, 0xE0};
        asm_ok("fnstsw\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x9B, 0xDF, 0xE0};
        asm_ok("fstsw ax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDD, 0x38};
        asm_ok("fnstsw word [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x9B, 0xDD, 0x38};
        asm_ok("fstsw word [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0x38};
        asm_ok("fnstcw word [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0x28};
        asm_ok("fldcw word [rax]\n", w, sizeof w);
    }
    /* 裸内存：x87 控制字/状态字在硬件上只有 m16 一档，宽度不必写
     * （ADR-0054 D7 / TC-069）。`fstsw` 的 WAIT 变体自带 9B。 */
    {
        const unsigned char w[] = {0xD9, 0x28};
        asm_ok("fldcw [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0x38};
        asm_ok("fnstcw [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDD, 0x38};
        asm_ok("fnstsw [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x9B, 0xDD, 0x38};
        asm_ok("fstsw [rax]\n", w, sizeof w);
    }
    asm_fail("fldcw dword [rax]\n");   /* 只有 m16 一档 */
    /* TC-170 / ADR-0122：x87 控制字 / BCD / 整数比较族。
     * `9B`（FWAIT）是**独立指令**，必须排在地址尺寸前缀之前（BUG-032）：
     * `fstsw word [eax]` 应为 `9B 67 DD 38` 而不是 `67 9B DD 38`。 */
    {
        const unsigned char w[] = {0x9B, 0xD9, 0x38};
        asm_ok("fstcw word [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x9B, 0x67, 0xD9, 0x38};
        asm_ok("fstcw [eax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x9B, 0x67, 0xDD, 0x38};
        asm_ok("fstsw word [eax]\n", w, sizeof w);
    }
    {
        /* 80 位 BCD：`m80` 类型词允许省略宽度（与 `m16` 同口径）。 */
        const unsigned char w[] = {0xDF, 0x20};
        asm_ok("fbld tword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x67, 0xDF, 0x20};
        asm_ok("fbld [eax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x67, 0xDF, 0x30};
        asm_ok("fbstp [eax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x67, 0xDE, 0x10};
        asm_ok("ficom word [eax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x67, 0xDA, 0x10};
        asm_ok("ficom dword [eax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x67, 0xDE, 0x18};
        asm_ok("ficomp word [eax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x67, 0xDA, 0x18};
        asm_ok("ficomp dword [eax]\n", w, sizeof w);
    }
    {
        /* 多宽度并存仍要显式尺寸（ADR-0122 D6：不跟随 NASM 的 32 位缺省）。 */
        asm_fail("ficom [eax]\n");
        asm_fail("ficomp [eax]\n");
        asm_fail("fbld qword [rax]\n");
        CHECK(lang_is_mnemonic("fstcw"));
        CHECK(lang_is_mnemonic("FBSTP"));
        CHECK(!lang_is_mnemonic("fstcww"));
    }
    /* TC-171 / ADR-0123：VEX 遗留移动与 MXCSR 状态族（VEX.128）。
     * 三操作数的半/低 64 位移动走 NDS（中位源进 vvvv），存储形式走 /s。 */
    {
        const unsigned char w[] = {0xC5, 0xF0, 0x12, 0xC2};
        asm_ok("vmovhlps xmm0, xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF0, 0x16, 0xC2};
        asm_ok("vmovlhps xmm0, xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF1, 0x16, 0x00};
        asm_ok("vmovhpd xmm0, xmm1, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF9, 0x17, 0x00};
        asm_ok("vmovhpd [rax], xmm0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF0, 0x16, 0x00};
        asm_ok("vmovhps xmm0, xmm1, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF8, 0x17, 0x00};
        asm_ok("vmovhps [rax], xmm0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF1, 0x12, 0x00};
        asm_ok("vmovlpd xmm0, xmm1, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF9, 0x13, 0x00};
        asm_ok("vmovlpd [rax], xmm0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF0, 0x12, 0x00};
        asm_ok("vmovlps xmm0, xmm1, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF8, 0x13, 0x00};
        asm_ok("vmovlps [rax], xmm0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x79, 0x2A, 0x00};
        asm_ok("vmovntdqa xmm0, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF9, 0xF7, 0xC1};
        asm_ok("vmaskmovdqu xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF8, 0xAE, 0x10};
        asm_ok("vldmxcsr [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF8, 0xAE, 0x18};
        asm_ok("vstmxcsr [rax]\n", w, sizeof w);
    }
    {
        /* 地址尺寸前缀在 VEX 之前（与 NASM 一致）。 */
        const unsigned char w[] = {0x67, 0xC5, 0xF1, 0x16, 0x00};
        asm_ok("vmovhpd xmm0, xmm1, [eax]\n", w, sizeof w);
        const unsigned char w2[] = {0x67, 0xC5, 0xF8, 0xAE, 0x10};
        asm_ok("vldmxcsr [eax]\n", w2, sizeof w2);
        const unsigned char w3[] = {0x67, 0xC5, 0xF8, 0xAE, 0x18};
        asm_ok("vstmxcsr [eax]\n", w3, sizeof w3);
    }
    {
        /* 省略中位（两操作数）取目的为源，只在 `--syntax nasm` 下成立
         * （ADR-0074 D3）；tatum 方言按操作数个数拒绝。寄存器与内存
         * 两种第二操作数都要覆盖：内存形式展开后 vvvv 取目的。 */
        const unsigned char w[] = {0xC5, 0xF8, 0x12, 0xC1};
        const unsigned char w2[] = {0xC5, 0xF8, 0x16, 0xC1};
        const unsigned char w3[] = {0xC5, 0xF9, 0x16, 0x00};
        const unsigned char w4[] = {0xC5, 0xF8, 0x16, 0x00};
        const unsigned char w5[] = {0xC5, 0xF9, 0x12, 0x00};
        const unsigned char w6[] = {0xC5, 0xF8, 0x12, 0x00};
        LangAsmOptions aopt;
        memset(&aopt, 0, sizeof aopt);
        aopt.nasm = 1;
        asm_ok_opt("vmovhlps xmm0, xmm1\n", &aopt, w, sizeof w);
        asm_ok_opt("vmovlhps xmm0, xmm1\n", &aopt, w2, sizeof w2);
        asm_ok_opt("vmovhpd xmm0, [rax]\n", &aopt, w3, sizeof w3);
        asm_ok_opt("vmovhps xmm0, [rax]\n", &aopt, w4, sizeof w4);
        asm_ok_opt("vmovlpd xmm0, [rax]\n", &aopt, w5, sizeof w5);
        asm_ok_opt("vmovlps xmm0, [rax]\n", &aopt, w6, sizeof w6);
        asm_fail("vmovhlps xmm0, xmm1\n");
        asm_fail("vmovlhps xmm0, xmm1\n");
        asm_fail("vmovhpd xmm0, [rax]\n");
        asm_fail("vmovhps xmm0, [rax]\n");
        asm_fail("vmovlpd xmm0, [rax]\n");
        asm_fail("vmovlps xmm0, [rax]\n");
    }
    {
        const unsigned char w[] = {0xC5, 0xF1, 0x16, 0x00};
        asm_ok("vmovhpd xmm0, xmm1, qword [rax]\n", w, sizeof w);
    }
    {
        /* 负例：第三位必须是寄存器 / 只接受两操作数 / 8086 无 AVX。 */
        asm_fail("vmovhlps xmm0, xmm1, [rax]\n");
        asm_fail("vmaskmovdqu xmm0, xmm1, xmm2\n");
        asm_fail("vmovntdqa xmm0, xmm1\n");
        asm_fail("cpu 8086\nvldmxcsr [rax]\n");
        CHECK(lang_is_mnemonic("vmovhlps"));
        CHECK(lang_is_mnemonic("VSTMXCSR"));
        CHECK(!lang_is_mnemonic("vmovhlpss"));
    }
    /* TC-172 / ADR-0124：系统新指令小族。rdpid/lkgs 的 32/16 位拼写与
     * 64/32 位拼写字节相同；movdiri 的 W 位选 m32/m64，REX.R 由源寄存器
     * 高位决定；cldemote/lkgs 的内存形式带 0x67 变体。 */
    {
        const unsigned char w[] = {0xF3, 0x0F, 0xC7, 0xF8};
        asm_ok("rdpid eax\n", w, sizeof w);
        asm_ok("rdpid rax\n", w, sizeof w);
        const unsigned char w2[] = {0xF3, 0x41, 0x0F, 0xC7, 0xF8};
        asm_ok("rdpid r8\n", w2, sizeof w2);
    }
    {
        const unsigned char w[] = {0x0F, 0x1C, 0x00};
        asm_ok("cldemote [rax]\n", w, sizeof w);
        const unsigned char w2[] = {0x67, 0x0F, 0x1C, 0x00};
        asm_ok("cldemote [eax]\n", w2, sizeof w2);
    }
    {
        const unsigned char w[] = {0x0F, 0x38, 0xF9, 0x00};
        asm_ok("movdiri [rax], eax\n", w, sizeof w);
        const unsigned char w2[] = {0x48, 0x0F, 0x38, 0xF9, 0x00};
        asm_ok("movdiri [rax], rax\n", w2, sizeof w2);
        const unsigned char w3[] = {0x44, 0x0F, 0x38, 0xF9, 0x00};
        asm_ok("movdiri [rax], r8d\n", w3, sizeof w3);
        const unsigned char w4[] = {0x4C, 0x0F, 0x38, 0xF9, 0x00};
        asm_ok("movdiri [rax], r8\n", w4, sizeof w4);
    }
    {
        const unsigned char w[] = {0xF3, 0x0F, 0xAE, 0xE0};
        asm_ok("ptwrite eax\n", w, sizeof w);
        const unsigned char w2[] = {0xF3, 0x48, 0x0F, 0xAE, 0xE0};
        asm_ok("ptwrite rax\n", w2, sizeof w2);
    }
    {
        const unsigned char w[] = {0xF3, 0x0F, 0xC7, 0xF0};
        asm_ok("senduipi rax\n", w, sizeof w);
        const unsigned char w2[] = {0xF3, 0x41, 0x0F, 0xC7, 0xF0};
        asm_ok("senduipi r8\n", w2, sizeof w2);
    }
    {
        const unsigned char w[] = {0xF2, 0x0F, 0xAE, 0xF0};
        asm_ok("umwait eax\n", w, sizeof w);
        const unsigned char w2[] = {0x66, 0x0F, 0xAE, 0xF0};
        asm_ok("tpause eax\n", w2, sizeof w2);
    }
    {
        const unsigned char w[] = {0xF2, 0x0F, 0x00, 0xF0};
        asm_ok("lkgs eax\n", w, sizeof w);
        asm_ok("lkgs ax\n", w, sizeof w);
        const unsigned char w2[] = {0xF2, 0x0F, 0x00, 0x30};
        asm_ok("lkgs word [rax]\n", w2, sizeof w2);
        asm_ok("lkgs [rax]\n", w2, sizeof w2);
        const unsigned char w3[] = {0x67, 0xF2, 0x0F, 0x00, 0x30};
        asm_ok("lkgs [eax]\n", w3, sizeof w3);
    }
    {
        /* 负例：宽度不匹配、地址尺寸不支持的写法、8086 能力门控。 */
        asm_fail("senduipi eax\n");
        asm_fail("umwait rax\n");
        asm_fail("tpause rax\n");
        asm_fail("lkgs dword [rax]\n");
        asm_fail("lkgs qword [rax]\n");
        asm_fail("cpu 8086\nrdpid eax\n");
        CHECK(lang_is_mnemonic("RDPID"));
        CHECK(lang_is_mnemonic("cldemote"));
        CHECK(lang_is_mnemonic("MOVDIRI"));
        CHECK(lang_is_mnemonic("ptwrite"));
        CHECK(lang_is_mnemonic("SENDUIPI"));
        CHECK(lang_is_mnemonic("umwait"));
        CHECK(lang_is_mnemonic("TPAUSE"));
        CHECK(lang_is_mnemonic("LKGS"));
        CHECK(!lang_is_mnemonic("rdpidd"));
    }
    /* TC-174 / ADR-0126：操作数即地址的三条指令。寄存器宽度由地址尺寸
     * 选择：64 位模式下 r32 发 0x67、r64 不发；32/16 位模式按默认地址
     * 尺寸切换。movdir64b/enqcmd(s) 的内存地址寄存器必须与目的寄存器
     * 同宽，否则 AS258。 */
    {
        const unsigned char w64[] = {0xF3, 0x0F, 0xAE, 0xF0};
        asm_ok("umonitor rax\n", w64, sizeof w64);
        asm_ok("bits 32\numonitor eax\n", w64, sizeof w64);
        asm_ok("bits 16\numonitor ax\n", w64, sizeof w64);
        const unsigned char w67[] = {0x67, 0xF3, 0x0F, 0xAE, 0xF0};
        asm_ok("umonitor eax\n", w67, sizeof w67);
        asm_ok("bits 32\numonitor ax\n", w67, sizeof w67);
        asm_ok("bits 16\numonitor eax\n", w67, sizeof w67);
        const unsigned char wr8[] = {0xF3, 0x41, 0x0F, 0xAE, 0xF0};
        asm_ok("umonitor r8\n", wr8, sizeof wr8);
        const unsigned char wr15d[] = {0x67, 0xF3, 0x41, 0x0F, 0xAE, 0xF7};
        asm_ok("umonitor r15d\n", wr15d, sizeof wr15d);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0xF8, 0x03};
        asm_ok("movdir64b rax, [rbx]\n", w, sizeof w);
        asm_ok("bits 32\nmovdir64b eax, [ebx]\n", w, sizeof w);
        const unsigned char w67[] = {0x67, 0x66, 0x0F, 0x38, 0xF8, 0x03};
        asm_ok("movdir64b eax, [ebx]\n", w67, sizeof w67);
        const unsigned char w16[] = {0x66, 0x0F, 0x38, 0xF8, 0x07};
        asm_ok("bits 16\nmovdir64b ax, [bx]\n", w16, sizeof w16);
        const unsigned char w16_67[] = {0x67, 0x66, 0x0F, 0x38, 0xF8, 0x07};
        asm_ok("bits 32\nmovdir64b ax, [bx]\n", w16_67, sizeof w16_67);
        const unsigned char wr8[] = {0x66, 0x45, 0x0F, 0x38, 0xF8, 0x00};
        asm_ok("movdir64b r8, [r8]\n", wr8, sizeof wr8);
        const unsigned char wr8d[] = {0x67, 0x66, 0x45, 0x0F, 0x38, 0xF8,
                                      0x00};
        asm_ok("movdir64b r8d, [r8d]\n", wr8d, sizeof wr8d);
    }
    {
        const unsigned char w[] = {0xF2, 0x0F, 0x38, 0xF8, 0x03};
        asm_ok("enqcmd rax, [rbx]\n", w, sizeof w);
        const unsigned char w67[] = {0x67, 0xF2, 0x0F, 0x38, 0xF8, 0x03};
        asm_ok("enqcmd eax, [ebx]\n", w67, sizeof w67);
        const unsigned char w16[] = {0xF2, 0x0F, 0x38, 0xF8, 0x07};
        asm_ok("bits 16\nenqcmd ax, [bx]\n", w16, sizeof w16);
        const unsigned char w16_67[] = {0x67, 0xF2, 0x0F, 0x38, 0xF8, 0x07};
        asm_ok("bits 32\nenqcmd ax, [bx]\n", w16_67, sizeof w16_67);
        const unsigned char ws[] = {0xF3, 0x0F, 0x38, 0xF8, 0x03};
        asm_ok("enqcmds rax, [rbx]\n", ws, sizeof ws);
        const unsigned char ws67[] = {0x67, 0xF3, 0x0F, 0x38, 0xF8, 0x03};
        asm_ok("enqcmds eax, [ebx]\n", ws67, sizeof ws67);
    }
    {
        /* 型号能力门控：三个键都不在 haswell/nehalem 的闭包里。 */
        asm_fail_msg("cpu haswell\numonitor rax\n", "WAITPKG");
        asm_fail_msg("cpu haswell\nmovdir64b rax, [rbx]\n", "MOVDIR");
        asm_fail_msg("cpu nehalem\nenqcmd rax, [rbx]\n", "ENQCMD");
    }
    {
        /* 负例：长模式无 16 位寻址；地址尺寸必须与目的寄存器同宽。 */
        asm_fail_msg("bits 64\numonitor ax\n",
                     "not available in 64-bit mode");
        asm_fail_msg("bits 32\numonitor rax\n",
                     "only available in 64-bit mode");
        asm_fail_msg("bits 64\nmovdir64b ax, [bx]\n",
                     "not available in 64-bit mode");
        asm_fail_msg("bits 64\nmovdir64b eax, [rbx]\n",
                     "address operands");
        asm_fail_msg("bits 64\nmovdir64b rax, [ebx]\n",
                     "address operands");
        asm_fail_msg("bits 64\nmovdir64b rax, qword [rbx]\n",
                     "64-byte memory operand");
        asm_fail_msg("bits 64\nenqcmd eax, [rbx]\n", "address operands");
        asm_fail_msg("bits 64\nenqcmds rax, [ebx]\n", "address operands");
        CHECK(lang_is_mnemonic("UMONITOR"));
        CHECK(lang_is_mnemonic("movdir64b"));
        CHECK(lang_is_mnemonic("ENQCMD"));
        CHECK(lang_is_mnemonic("enqcmds"));
        CHECK(!lang_is_mnemonic("umonitors"));
    }
    /* TC-185 / ADR-0129：AVX-512 整数补口。字节全部经 NASM 3.02 与
     * iced-x86 核对；重点钉住三处口径：8D 的 W 位是 vpermw（W0 是
     * vpermb）、compress/expand 字节族的 disp8×1 与字族 disp8×2、
     * vpexpand* 没有存储形式。 */
    {
        const unsigned char w[] = {0x62, 0xF1, 0xF5, 0x48, 0xDB, 0xC2};
        asm_ok("vpandq zmm0, zmm1, zmm2\n", w, sizeof w);
        const unsigned char wk[] = {0x62, 0xF1, 0xF5, 0xCB, 0xDB, 0xC2};
        asm_ok("vpandq zmm0{k3}{z}, zmm1, zmm2\n", wk, sizeof wk);
        const unsigned char wm[] = {0x62, 0xF1, 0xF5, 0x48, 0xDB, 0x40, 0x01};
        asm_ok("vpandq zmm0, zmm1, [rax+0x40]\n", wm, sizeof wm);
        const unsigned char wb[] = {0x62, 0xF1, 0xF5, 0x58, 0xDB, 0x40, 0x01};
        asm_ok("vpandq zmm0, zmm1, [rax+8]{1to8}\n", wb, sizeof wb);
        const unsigned char wn[] = {0x62, 0xF1, 0xF5, 0x48, 0xDF, 0xC2};
        asm_ok("vpandnq zmm0, zmm1, zmm2\n", wn, sizeof wn);
        const unsigned char wo[] = {0x62, 0xF1, 0xF5, 0x48, 0xEB, 0xC2};
        asm_ok("vporq zmm0, zmm1, zmm2\n", wo, sizeof wo);
        const unsigned char wx[] = {0x62, 0xF1, 0xF5, 0x48, 0xEF, 0xC2};
        asm_ok("vpxorq zmm0, zmm1, zmm2\n", wx, sizeof wx);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xF5, 0x48, 0x8D, 0xC2};
        asm_ok("vpermw zmm0, zmm1, zmm2\n", w, sizeof w);
        const unsigned char wm[] = {0x62, 0xF2, 0xF5, 0x08, 0x8D, 0x40, 0x01};
        asm_ok("vpermw xmm0, xmm1, [rax+0x10]\n", wm, sizeof wm);
        const unsigned char wy[] = {0x62, 0xF2, 0xF5, 0x28, 0x8D, 0xC2};
        asm_ok("vpermw ymm0, ymm1, ymm2\n", wy, sizeof wy);
    }
    {
        /* disp8 按元素字节数压缩：字节族 ×1、字族 ×2。 */
        const unsigned char wb[] = {0x62, 0xF2, 0x7D, 0x09, 0x63, 0x00};
        asm_ok("vpcompressb [rax]{k1}, xmm0\n", wb, sizeof wb);
        const unsigned char wbd[] = {0x62, 0xF2, 0x7D, 0x09, 0x63, 0x50,
                                     0x10};
        asm_ok("vpcompressb [rax+0x10]{k1}, xmm2\n", wbd, sizeof wbd);
        const unsigned char wbr[] = {0x62, 0xF2, 0x7D, 0x89, 0x63, 0xC8};
        asm_ok("vpcompressb xmm0{k1}{z}, xmm1\n", wbr, sizeof wbr);
        const unsigned char wwd[] = {0x62, 0xF2, 0xFD, 0x09, 0x63, 0x50,
                                     0x10};
        asm_ok("vpcompressw [rax+0x20]{k1}, xmm2\n", wwd, sizeof wwd);
        const unsigned char eb[] = {0x62, 0xF2, 0x7D, 0x89, 0x62, 0x40,
                                    0x10};
        asm_ok("vpexpandb xmm0{k1}{z}, [rax+0x10]\n", eb, sizeof eb);
        const unsigned char ew[] = {0x62, 0xF2, 0xFD, 0x89, 0x62, 0x40,
                                    0x10};
        asm_ok("vpexpandw xmm0{k1}{z}, [rax+0x20]\n", ew, sizeof ew);
        asm_fail_msg("bits 64\nvpexpandb [rax]{k1}, xmm0\n",
                     "must be an xmm, ymm or zmm register");
    }
    {
        const unsigned char wb[] = {0x62, 0xF2, 0x7D, 0x08, 0x54, 0xC1};
        asm_ok("vpopcntb xmm0, xmm1\n", wb, sizeof wb);
        const unsigned char ww[] = {0x62, 0xF2, 0xFD, 0x48, 0x54, 0xC1};
        asm_ok("vpopcntw zmm0, zmm1\n", ww, sizeof ww);
        const unsigned char wd[] = {0x62, 0xF2, 0x7D, 0x89, 0x55, 0x40,
                                    0x01};
        asm_ok("vpopcntd xmm0{k1}{z}, [rax+0x10]\n", wd, sizeof wd);
        const unsigned char wq[] = {0x62, 0xF2, 0xFD, 0x48, 0x55, 0xC1};
        asm_ok("vpopcntq zmm0, zmm1\n", wq, sizeof wq);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x75, 0x08, 0x50, 0xC2};
        asm_ok("vpdpbusd xmm0, xmm1, xmm2\n", w, sizeof w);
        const unsigned char wm[] = {0x62, 0xF2, 0x75, 0x48, 0x50, 0x40, 0x01};
        asm_ok("vpdpbusd zmm0, zmm1, [rax+0x40]\n", wm, sizeof wm);
        const unsigned char wb[] = {0x62, 0xF2, 0x75, 0x58, 0x50, 0x40, 0x01};
        asm_ok("vpdpbusd zmm0, zmm1, [rax+4]{1to16}\n", wb, sizeof wb);
        const unsigned char wds[] = {0x62, 0xF2, 0x75, 0x48, 0x51, 0xC2};
        asm_ok("vpdpbusds zmm0, zmm1, zmm2\n", wds, sizeof wds);
        const unsigned char wsd[] = {0x62, 0xF2, 0x75, 0x48, 0x52, 0xC2};
        asm_ok("vpdpwssd zmm0, zmm1, zmm2\n", wsd, sizeof wsd);
        const unsigned char wsds[] = {0x62, 0xF2, 0x75, 0x48, 0x53, 0xC2};
        asm_ok("vpdpwssds zmm0, zmm1, zmm2\n", wsds, sizeof wsds);
    }
    {
        const unsigned char lw[] = {0x62, 0xF3, 0xF5, 0x08, 0x70, 0xC2, 0x03};
        asm_ok("vpshldw xmm0, xmm1, xmm2, 3\n", lw, sizeof lw);
        const unsigned char ld[] = {0x62, 0xF3, 0x75, 0x08, 0x71, 0xC2, 0x03};
        asm_ok("vpshldd xmm0, xmm1, xmm2, 3\n", ld, sizeof ld);
        const unsigned char lq[] = {0x62, 0xF3, 0xF5, 0x08, 0x71, 0xC2, 0x03};
        asm_ok("vpshldq xmm0, xmm1, xmm2, 3\n", lq, sizeof lq);
        const unsigned char rw[] = {0x62, 0xF3, 0xF5, 0x08, 0x72, 0xC2, 0x03};
        asm_ok("vpshrdw xmm0, xmm1, xmm2, 3\n", rw, sizeof rw);
        const unsigned char rd[] = {0x62, 0xF3, 0x75, 0x08, 0x73, 0xC2, 0x03};
        asm_ok("vpshrdd xmm0, xmm1, xmm2, 3\n", rd, sizeof rd);
        const unsigned char rq[] = {0x62, 0xF3, 0xF5, 0x08, 0x73, 0xC2, 0x03};
        asm_ok("vpshrdq xmm0, xmm1, xmm2, 3\n", rq, sizeof rq);
        const unsigned char lvw[] = {0x62, 0xF2, 0xF5, 0x08, 0x70, 0xC2};
        asm_ok("vpshldvw xmm0, xmm1, xmm2\n", lvw, sizeof lvw);
        const unsigned char lvd[] = {0x62, 0xF2, 0x75, 0x08, 0x71, 0xC2};
        asm_ok("vpshldvd xmm0, xmm1, xmm2\n", lvd, sizeof lvd);
        const unsigned char lvq[] = {0x62, 0xF2, 0xF5, 0x08, 0x71, 0xC2};
        asm_ok("vpshldvq xmm0, xmm1, xmm2\n", lvq, sizeof lvq);
        const unsigned char rvw[] = {0x62, 0xF2, 0xF5, 0x08, 0x72, 0xC2};
        asm_ok("vpshrdvw xmm0, xmm1, xmm2\n", rvw, sizeof rvw);
        const unsigned char rvd[] = {0x62, 0xF2, 0x75, 0x08, 0x73, 0xC2};
        asm_ok("vpshrdvd xmm0, xmm1, xmm2\n", rvd, sizeof rvd);
        const unsigned char rvq[] = {0x62, 0xF2, 0xF5, 0x08, 0x73, 0xC2};
        asm_ok("vpshrdvq xmm0, xmm1, xmm2\n", rvq, sizeof rvq);
        const unsigned char lvdm[] = {0x62, 0xF2, 0x75, 0x48, 0x71, 0x40,
                                      0x01};
        asm_ok("vpshldvd zmm0, zmm1, [rax+0x40]\n", lvdm, sizeof lvdm);
    }
    {
        /* 型号能力门控与助记符登记。 */
        asm_fail_msg("cpu haswell\nvpopcntb xmm0, xmm1\n", "AVX-512BITALG");
        asm_fail_msg("cpu haswell\nvpdpbusd xmm0, xmm1, xmm2\n",
                     "AVX-512VNNI");
        CHECK(lang_is_mnemonic("VPANDQ"));
        CHECK(lang_is_mnemonic("vpermw"));
        CHECK(lang_is_mnemonic("vpcompressb"));
        CHECK(lang_is_mnemonic("vpshrdvq"));
        CHECK(!lang_is_mnemonic("vpandqq"));
    }
    /* TC-186 / ADR-0130：AVX-512 浮点补口。字节经 NASM 3.02 与 iced-x86
     * 核对；重点钉住四处口径：128 位通道源 T16、256 位通道源 T32、
     * i64x2 的 L1/L2 两档、vfixupimm 广播与标量 rcp/rsqrt 的元素压缩。 */
    {
        const unsigned char i4[] = {0x62, 0xF3, 0x75, 0x48, 0x18, 0xC2,
                                    0x01};
        asm_ok("vinsertf32x4 zmm0, zmm1, xmm2, 1\n", i4, sizeof i4);
        const unsigned char i4m[] = {0x62, 0xF3, 0x75, 0x48, 0x18, 0x40,
                                     0x01, 0x01};
        asm_ok("vinsertf32x4 zmm0, zmm1, [rax+0x10], 1\n", i4m, sizeof i4m);
        const unsigned char i4d[] = {0x62, 0xF3, 0x75, 0x48, 0x18, 0x40,
                                     0x04, 0x01};
        asm_ok("vinsertf32x4 zmm0, zmm1, [rax+0x40], 1\n", i4d, sizeof i4d);
        const unsigned char i8[] = {0x62, 0xF3, 0x75, 0x48, 0x1A, 0xC2,
                                    0x02};
        asm_ok("vinsertf32x8 zmm0, zmm1, ymm2, 2\n", i8, sizeof i8);
        const unsigned char i8m[] = {0x62, 0xF3, 0x75, 0x48, 0x1A, 0x40,
                                     0x01, 0x02};
        asm_ok("vinsertf32x8 zmm0, zmm1, [rax+0x20], 2\n", i8m, sizeof i8m);
        const unsigned char i8d[] = {0x62, 0xF3, 0x75, 0x48, 0x1A, 0x40,
                                     0x02, 0x02};
        asm_ok("vinsertf32x8 zmm0, zmm1, [rax+0x40], 2\n", i8d, sizeof i8d);
    }
    {
        const unsigned char f4[] = {0x62, 0xF3, 0xF5, 0x48, 0x1A, 0xC2,
                                    0x02};
        asm_ok("vinsertf64x4 zmm0, zmm1, ymm2, 2\n", f4, sizeof f4);
        const unsigned char f4m[] = {0x62, 0xF3, 0xF5, 0x48, 0x1A, 0x40,
                                     0x01, 0x02};
        asm_ok("vinsertf64x4 zmm0, zmm1, [rax+0x20], 2\n", f4m, sizeof f4m);
        const unsigned char x4[] = {0x62, 0xF3, 0x75, 0x48, 0x38, 0xC2,
                                    0x03};
        asm_ok("vinserti32x4 zmm0, zmm1, xmm2, 3\n", x4, sizeof x4);
        const unsigned char x8[] = {0x62, 0xF3, 0x75, 0x48, 0x3A, 0xC2,
                                    0x03};
        asm_ok("vinserti32x8 zmm0, zmm1, ymm2, 3\n", x8, sizeof x8);
        const unsigned char q2l1[] = {0x62, 0xF3, 0xF5, 0x28, 0x38, 0xC2,
                                      0x01};
        asm_ok("vinserti64x2 ymm0, ymm1, xmm2, 1\n", q2l1, sizeof q2l1);
        const unsigned char q2l2[] = {0x62, 0xF3, 0xF5, 0x48, 0x38, 0x40,
                                      0x01, 0x01};
        asm_ok("vinserti64x2 zmm0, zmm1, [rax+0x10], 1\n", q2l2,
               sizeof q2l2);
        const unsigned char q4[] = {0x62, 0xF3, 0xF5, 0x48, 0x3A, 0xC2,
                                    0x01};
        asm_ok("vinserti64x4 zmm0, zmm1, ymm2, 1\n", q4, sizeof q4);
    }
    {
        const unsigned char e4[] = {0x62, 0xF3, 0x7D, 0x48, 0x19, 0xC8,
                                    0x01};
        asm_ok("vextractf32x4 xmm0, zmm1, 1\n", e4, sizeof e4);
        const unsigned char e4m[] = {0x62, 0xF3, 0x7D, 0x48, 0x19, 0x48,
                                     0x01, 0x01};
        asm_ok("vextractf32x4 [rax+0x10], zmm1, 1\n", e4m, sizeof e4m);
        const unsigned char e4d[] = {0x62, 0xF3, 0x7D, 0x48, 0x19, 0x48,
                                     0x04, 0x01};
        asm_ok("vextractf32x4 [rax+0x40], zmm1, 1\n", e4d, sizeof e4d);
        const unsigned char e8[] = {0x62, 0xF3, 0x7D, 0x48, 0x1B, 0xC8,
                                    0x01};
        asm_ok("vextractf32x8 ymm0, zmm1, 1\n", e8, sizeof e8);
        const unsigned char e8m[] = {0x62, 0xF3, 0x7D, 0x48, 0x1B, 0x48,
                                     0x01, 0x01};
        asm_ok("vextractf32x8 [rax+0x20], zmm1, 1\n", e8m, sizeof e8m);
    }
    {
        const unsigned char f4e[] = {0x62, 0xF3, 0xFD, 0x48, 0x1B, 0xC8,
                                     0x01};
        asm_ok("vextractf64x4 ymm0, zmm1, 1\n", f4e, sizeof f4e);
        const unsigned char f4m[] = {0x62, 0xF3, 0xFD, 0x48, 0x1B, 0x48,
                                     0x01, 0x01};
        asm_ok("vextractf64x4 [rax+0x20], zmm1, 1\n", f4m, sizeof f4m);
        const unsigned char x4[] = {0x62, 0xF3, 0x7D, 0x48, 0x39, 0xC8,
                                    0x01};
        asm_ok("vextracti32x4 xmm0, zmm1, 1\n", x4, sizeof x4);
        const unsigned char x8[] = {0x62, 0xF3, 0x7D, 0x48, 0x3B, 0xC8,
                                    0x01};
        asm_ok("vextracti32x8 ymm0, zmm1, 1\n", x8, sizeof x8);
        const unsigned char q2l1[] = {0x62, 0xF3, 0xFD, 0x28, 0x39, 0xC8,
                                      0x01};
        asm_ok("vextracti64x2 xmm0, ymm1, 1\n", q2l1, sizeof q2l1);
        const unsigned char q2l2[] = {0x62, 0xF3, 0xFD, 0x48, 0x39, 0x48,
                                      0x01, 0x01};
        asm_ok("vextracti64x2 [rax+0x10], zmm1, 1\n", q2l2, sizeof q2l2);
        const unsigned char q4[] = {0x62, 0xF3, 0xFD, 0x48, 0x3B, 0xC8,
                                    0x01};
        asm_ok("vextracti64x4 ymm0, zmm1, 1\n", q4, sizeof q4);
    }
    {
        const unsigned char ps[] = {0x62, 0xF3, 0x75, 0x48, 0x54, 0xC2,
                                    0x03};
        asm_ok("vfixupimmps zmm0, zmm1, zmm2, 3\n", ps, sizeof ps);
        const unsigned char psm[] = {0x62, 0xF3, 0x75, 0x48, 0x54, 0x40,
                                     0x01, 0x03};
        asm_ok("vfixupimmps zmm0, zmm1, [rax+0x40], 3\n", psm, sizeof psm);
        const unsigned char psb[] = {0x62, 0xF3, 0x75, 0x58, 0x54, 0x40,
                                     0x10, 0x03};
        asm_ok("vfixupimmps zmm0, zmm1, [rax+0x40]{1to16}, 3\n", psb,
               sizeof psb);
        const unsigned char pdb[] = {0x62, 0xF3, 0xF5, 0x58, 0x54, 0x40,
                                     0x08, 0x03};
        asm_ok("vfixupimmpd zmm0, zmm1, [rax+0x40]{1to8}, 3\n", pdb,
               sizeof pdb);
        const unsigned char hip[] = {0x62, 0xA3, 0x75, 0x40, 0x54, 0xC2,
                                     0x03};
        asm_ok("vfixupimmps zmm16, zmm17, zmm18, 3\n", hip, sizeof hip);
    }
    {
        const unsigned char ss[] = {0x62, 0xF2, 0x75, 0x08, 0x4D, 0x40,
                                    0x01};
        asm_ok("vrcp14ss xmm0, xmm1, [rax+4]\n", ss, sizeof ss);
        const unsigned char ssd[] = {0x62, 0xF2, 0x75, 0x08, 0x4D, 0x40,
                                     0x10};
        asm_ok("vrcp14ss xmm0, xmm1, [rax+0x40]\n", ssd, sizeof ssd);
        const unsigned char sd[] = {0x62, 0xF2, 0xF5, 0x08, 0x4D, 0x40,
                                    0x01};
        asm_ok("vrcp14sd xmm0, xmm1, [rax+8]\n", sd, sizeof sd);
        const unsigned char rss[] = {0x62, 0xF2, 0x75, 0x08, 0x4F, 0xC2};
        asm_ok("vrsqrt14ss xmm0, xmm1, xmm2\n", rss, sizeof rss);
        const unsigned char rsd[] = {0x62, 0xF2, 0xF5, 0x08, 0x4F, 0x40,
                                     0x08};
        asm_ok("vrsqrt14sd xmm0, xmm1, [rax+0x40]\n", rsd, sizeof rsd);
    }
    {
        /* 门控、缺 imm8 与助记符登记。 */
        asm_fail_msg("cpu haswell\nvinsertf32x4 zmm0, zmm1, xmm2, 1\n",
                     "AVX-512F");
        asm_fail_msg("cpu haswell\nvinserti64x2 ymm0, ymm1, xmm2, 1\n",
                     "AVX-512DQ");
        asm_fail_msg("bits 64\nvfixupimmps zmm0, zmm1, zmm2\n",
                     "expects 4 operands");
        CHECK(lang_is_mnemonic("VINSERTF32X4"));
        CHECK(lang_is_mnemonic("vextracti64x2"));
        CHECK(lang_is_mnemonic("vfixupimmpd"));
        CHECK(lang_is_mnemonic("vrsqrt14sd"));
        CHECK(!lang_is_mnemonic("vinsertf32x3"));
    }
    /* TC-187 / ADR-0131：AVX-512 标量浮点补口。字节经 NASM 3.02 与
     * iced-x86 核对；重点钉住标量 vgetmant 的 0F3A:27、ss/sd 的元素字节
     * 元组 T4/T8、vfpclass 的 k 目的无 NDS，以及 BUG-037（vrcp28sd/
     * vrsqrt28sd 的 sd 元组应为 T8）。 */
    {
        const unsigned char ss[] = {0x62, 0xF3, 0x75, 0x08, 0x55, 0xC2,
                                    0x03};
        asm_ok("vfixupimmss xmm0, xmm1, xmm2, 3\n", ss, sizeof ss);
        const unsigned char ssm[] = {0x62, 0xF3, 0x75, 0x08, 0x55, 0x40,
                                     0x01, 0x03};
        asm_ok("vfixupimmss xmm0, xmm1, [rax+4], 3\n", ssm, sizeof ssm);
        const unsigned char ssd[] = {0x62, 0xF3, 0x75, 0x08, 0x55, 0x40,
                                     0x10, 0x03};
        asm_ok("vfixupimmss xmm0, xmm1, [rax+0x40], 3\n", ssd, sizeof ssd);
        const unsigned char ssmk[] = {0x62, 0xF3, 0x75, 0x8B, 0x55, 0xC2,
                                      0x03};
        asm_ok("vfixupimmss xmm0{k3}{z}, xmm1, xmm2, 3\n", ssmk,
               sizeof ssmk);
        const unsigned char sd[] = {0x62, 0xF3, 0xF5, 0x08, 0x55, 0x40,
                                    0x01, 0x03};
        asm_ok("vfixupimmsd xmm0, xmm1, [rax+8], 3\n", sd, sizeof sd);
        const unsigned char sdd[] = {0x62, 0xF3, 0xF5, 0x08, 0x55, 0x40,
                                     0x08, 0x03};
        asm_ok("vfixupimmsd xmm0, xmm1, [rax+0x40], 3\n", sdd, sizeof sdd);
        const unsigned char sdmk[] = {0x62, 0xF3, 0xF5, 0x8B, 0x55, 0xC2,
                                      0x03};
        asm_ok("vfixupimmsd xmm0{k3}{z}, xmm1, xmm2, 3\n", sdmk,
               sizeof sdmk);
    }
    {
        const unsigned char ss[] = {0x62, 0xF3, 0x7D, 0x08, 0x67, 0xCA,
                                    0x03};
        asm_ok("vfpclassss k1, xmm2, 3\n", ss, sizeof ss);
        const unsigned char ssm[] = {0x62, 0xF3, 0x7D, 0x08, 0x67, 0x48,
                                     0x01, 0x03};
        asm_ok("vfpclassss k1, [rax+4], 3\n", ssm, sizeof ssm);
        const unsigned char ssd[] = {0x62, 0xF3, 0x7D, 0x08, 0x67, 0x48,
                                     0x10, 0x03};
        asm_ok("vfpclassss k1, [rax+0x40], 3\n", ssd, sizeof ssd);
        const unsigned char sd[] = {0x62, 0xF3, 0xFD, 0x08, 0x67, 0xCA,
                                    0x03};
        asm_ok("vfpclasssd k1, xmm2, 3\n", sd, sizeof sd);
        const unsigned char sdd[] = {0x62, 0xF3, 0xFD, 0x08, 0x67, 0x48,
                                     0x08, 0x03};
        asm_ok("vfpclasssd k1, [rax+0x40], 3\n", sdd, sizeof sdd);
        const unsigned char sdmk[] = {0x62, 0xF3, 0xFD, 0x09, 0x67, 0x50,
                                      0x01, 0x03};
        asm_ok("vfpclasssd k2{k1}, [rax+8], 3\n", sdmk, sizeof sdmk);
    }
    {
        const unsigned char ss[] = {0x62, 0xF3, 0x75, 0x08, 0x27, 0xC2,
                                    0x03};
        asm_ok("vgetmantss xmm0, xmm1, xmm2, 3\n", ss, sizeof ss);
        const unsigned char ssm[] = {0x62, 0xF3, 0x75, 0x08, 0x27, 0x40,
                                     0x01, 0x03};
        asm_ok("vgetmantss xmm0, xmm1, [rax+4], 3\n", ssm, sizeof ssm);
        const unsigned char ssd[] = {0x62, 0xF3, 0x75, 0x08, 0x27, 0x40,
                                     0x10, 0x03};
        asm_ok("vgetmantss xmm0, xmm1, [rax+0x40], 3\n", ssd, sizeof ssd);
        const unsigned char sd[] = {0x62, 0xF3, 0xF5, 0x08, 0x27, 0x40,
                                    0x01, 0x03};
        asm_ok("vgetmantsd xmm0, xmm1, [rax+8], 3\n", sd, sizeof sd);
        const unsigned char sdd[] = {0x62, 0xF3, 0xF5, 0x08, 0x27, 0x40,
                                     0x08, 0x03};
        asm_ok("vgetmantsd xmm0, xmm1, [rax+0x40], 3\n", sdd, sizeof sdd);
        const unsigned char sdmk[] = {0x62, 0xF3, 0xF5, 0x8B, 0x27, 0x40,
                                      0x01, 0x03};
        asm_ok("vgetmantsd xmm0{k3}{z}, xmm1, [rax+8], 3\n", sdmk,
               sizeof sdmk);
    }
    {
        const unsigned char hi1[] = {0x62, 0xA3, 0x75, 0x00, 0x55, 0xC2,
                                     0x03};
        asm_ok("vfixupimmss xmm16, xmm17, xmm18, 3\n", hi1, sizeof hi1);
        const unsigned char hi2[] = {0x62, 0xB3, 0x7D, 0x08, 0x67, 0xCA,
                                     0x03};
        asm_ok("vfpclassss k1, xmm18, 3\n", hi2, sizeof hi2);
        const unsigned char hi3[] = {0x62, 0xA3, 0xF5, 0x00, 0x27, 0xC2,
                                     0x03};
        asm_ok("vgetmantsd xmm16, xmm17, xmm18, 3\n", hi3, sizeof hi3);
    }
    {
        /* BUG-037：sd 标量的 disp8 比例是 8（T8），不是 4（T4）。 */
        const unsigned char rs[] = {0x62, 0xF2, 0xF5, 0x08, 0xCB, 0x40,
                                    0x01};
        asm_ok("cpu avx512er\nvrcp28sd xmm0, xmm1, [rax+8]\n", rs,
               sizeof rs);
        const unsigned char rd[] = {0x62, 0xF2, 0xF5, 0x08, 0xCB, 0x40,
                                    0x08};
        asm_ok("cpu avx512er\nvrcp28sd xmm0, xmm1, [rax+0x40]\n", rd,
               sizeof rd);
        const unsigned char qs[] = {0x62, 0xF2, 0xF5, 0x08, 0xCD, 0x40,
                                    0x01};
        asm_ok("cpu avx512er\nvrsqrt28sd xmm0, xmm1, [rax+8]\n", qs,
               sizeof qs);
        const unsigned char qd[] = {0x62, 0xF2, 0xF5, 0x08, 0xCD, 0x40,
                                    0x08};
        asm_ok("cpu avx512er\nvrsqrt28sd xmm0, xmm1, [rax+0x40]\n", qd,
               sizeof qd);
    }
    {
        /* 失败路径与助记符登记。 */
        asm_fail_msg("bits 64\nvfixupimmss xmm0, xmm1, xmm2\n",
                     "expects 4 operands");
        asm_fail("bits 64\nvfixupimmss xmm0, xmm1, qword [rax], 3\n");
        asm_fail("bits 64\nvgetmantss zmm0, zmm1, zmm2, 3\n");
        asm_fail("bits 64\nvfpclassss xmm0, xmm1, 3\n");
        asm_fail_msg("bits 64\nvfpclasssd k1, xmm2\n", "expects 3 operands");
        asm_fail_msg("cpu haswell\nvfixupimmss xmm0, xmm1, xmm2, 3\n",
                     "AVX-512F");
        asm_fail_msg("cpu avx512f\nvfpclassss k1, xmm2, 3\n", "AVX-512DQ");
        CHECK(lang_is_mnemonic("VFIXUPIMMSS"));
        CHECK(lang_is_mnemonic("vfpclasssd"));
        CHECK(lang_is_mnemonic("vgetmantss"));
        CHECK(!lang_is_mnemonic("vgetmantsx"));
    }
    /* TC-188 / ADR-0132：VEX 修约与 EVEX 无符号转换。字节经 NASM 3.02
     * 与 iced-x86 核对；重点钉住 vround 只有 VEX 形态（NASM/iced 都拒
     * zmm）、vroundss/sd 的四操作数 NDS、vcvt*2usi 的 GPR 目的（NM）、
     * ER/SAE 两类装饰符与 ss/sd 的 T4/T8 元组。 */
    {
        const unsigned char ss[] = {0xC4, 0xE3, 0x71, 0x0A, 0xC2, 0x03};
        asm_ok("vroundss xmm0, xmm1, xmm2, 3\n", ss, sizeof ss);
        const unsigned char ssm[] = {0xC4, 0xE3, 0x71, 0x0A, 0x40, 0x04,
                                     0x03};
        asm_ok("vroundss xmm0, xmm1, [rax+4], 3\n", ssm, sizeof ssm);
        const unsigned char ssd[] = {0xC4, 0xE3, 0x71, 0x0A, 0x40, 0x40,
                                     0x03};
        asm_ok("vroundss xmm0, xmm1, [rax+0x40], 3\n", ssd, sizeof ssd);
        const unsigned char sd[] = {0xC4, 0xE3, 0x71, 0x0B, 0xC2, 0x03};
        asm_ok("vroundsd xmm0, xmm1, xmm2, 3\n", sd, sizeof sd);
        const unsigned char sdm[] = {0xC4, 0xE3, 0x71, 0x0B, 0x40, 0x08,
                                     0x03};
        asm_ok("vroundsd xmm0, xmm1, [rax+8], 3\n", sdm, sizeof sdm);
        const unsigned char ps[] = {0xC4, 0xE3, 0x79, 0x08, 0xC1, 0x03};
        asm_ok("vroundps xmm0, xmm1, 3\n", ps, sizeof ps);
        const unsigned char psy[] = {0xC4, 0xE3, 0x7D, 0x08, 0xC1, 0x03};
        asm_ok("vroundps ymm0, ymm1, 3\n", psy, sizeof psy);
        const unsigned char psm[] = {0xC4, 0xE3, 0x7D, 0x08, 0x00, 0x03};
        asm_ok("vroundps ymm0, [rax], 3\n", psm, sizeof psm);
        const unsigned char pd[] = {0xC4, 0xE3, 0x79, 0x09, 0xC1, 0x03};
        asm_ok("vroundpd xmm0, xmm1, 3\n", pd, sizeof pd);
        const unsigned char pdy[] = {0xC4, 0xE3, 0x7D, 0x09, 0xC1, 0x03};
        asm_ok("vroundpd ymm0, ymm1, 3\n", pdy, sizeof pdy);
        const unsigned char hi[] = {0xC4, 0x43, 0x09, 0x0A, 0xFD, 0x07};
        asm_ok("vroundss xmm15, xmm14, xmm13, 7\n", hi, sizeof hi);
    }
    {
        const unsigned char ss[] = {0x62, 0xF1, 0x7E, 0x08, 0x79, 0xC0};
        asm_ok("vcvtss2usi eax, xmm0\n", ss, sizeof ss);
        const unsigned char ssr[] = {0x62, 0xF1, 0xFE, 0x08, 0x79, 0xC0};
        asm_ok("vcvtss2usi rax, xmm0\n", ssr, sizeof ssr);
        const unsigned char ssm[] = {0x62, 0xF1, 0x7E, 0x08, 0x79, 0x40,
                                     0x01};
        asm_ok("vcvtss2usi eax, [rax+4]\n", ssm, sizeof ssm);
        const unsigned char ssd[] = {0x62, 0xF1, 0x7E, 0x08, 0x79, 0x40,
                                     0x10};
        asm_ok("vcvtss2usi eax, [rax+0x40]\n", ssd, sizeof ssd);
        const unsigned char sd[] = {0x62, 0xF1, 0x7F, 0x08, 0x79, 0xC0};
        asm_ok("vcvtsd2usi eax, xmm0\n", sd, sizeof sd);
        const unsigned char sdr[] = {0x62, 0xF1, 0xFF, 0x08, 0x79, 0xC0};
        asm_ok("vcvtsd2usi rax, xmm0\n", sdr, sizeof sdr);
        const unsigned char sdm[] = {0x62, 0xF1, 0x7F, 0x08, 0x79, 0x40,
                                     0x01};
        asm_ok("vcvtsd2usi eax, [rax+8]\n", sdm, sizeof sdm);
        const unsigned char sdd[] = {0x62, 0xF1, 0x7F, 0x08, 0x79, 0x40,
                                     0x08};
        asm_ok("vcvtsd2usi eax, [rax+0x40]\n", sdd, sizeof sdd);
    }
    {
        const unsigned char ss[] = {0x62, 0xF1, 0x7E, 0x08, 0x78, 0xC0};
        asm_ok("vcvttss2usi eax, xmm0\n", ss, sizeof ss);
        const unsigned char ssr[] = {0x62, 0xF1, 0xFE, 0x08, 0x78, 0xC0};
        asm_ok("vcvttss2usi rax, xmm0\n", ssr, sizeof ssr);
        const unsigned char sd[] = {0x62, 0xF1, 0x7F, 0x08, 0x78, 0xC0};
        asm_ok("vcvttsd2usi eax, xmm0\n", sd, sizeof sd);
        const unsigned char sdr[] = {0x62, 0xF1, 0xFF, 0x08, 0x78, 0xC0};
        asm_ok("vcvttsd2usi rax, xmm0\n", sdr, sizeof sdr);
    }
    {
        const unsigned char hi1[] = {0x62, 0xB1, 0x7F, 0x08, 0x79, 0xC0};
        asm_ok("vcvtsd2usi eax, xmm16\n", hi1, sizeof hi1);
        const unsigned char hi2[] = {0x62, 0x91, 0xFE, 0x08, 0x78, 0xC7};
        asm_ok("vcvttss2usi rax, xmm31\n", hi2, sizeof hi2);
    }
    {
        /* ER（非截断）与 SAE（截断）两类装饰符；LL 位编码舍入模式。 */
        const unsigned char er[] = {0x62, 0xF1, 0xFF, 0x18, 0x79, 0xC0};
        asm_ok("vcvtsd2usi rax, xmm0, {rn-sae}\n", er, sizeof er);
        const unsigned char erz[] = {0x62, 0xF1, 0xFF, 0x78, 0x79, 0xC0};
        asm_ok("vcvtsd2usi rax, xmm0, {rz-sae}\n", erz, sizeof erz);
        const unsigned char erd[] = {0x62, 0xF1, 0x7E, 0x38, 0x79, 0xC0};
        asm_ok("vcvtss2usi eax, xmm0, {rd-sae}\n", erd, sizeof erd);
        const unsigned char sae[] = {0x62, 0xF1, 0x7F, 0x18, 0x78, 0xC0};
        asm_ok("vcvttsd2usi eax, xmm0, {sae}\n", sae, sizeof sae);
        const unsigned char saer[] = {0x62, 0xF1, 0xFE, 0x18, 0x78, 0xC0};
        asm_ok("vcvttss2usi rax, xmm0, {sae}\n", saer, sizeof saer);
    }
    {
        /* 失败路径与助记符登记。 */
        asm_fail_msg("bits 64\nvroundss xmm0, xmm1, xmm2\n",
                     "expects 4 operands");
        asm_fail("bits 64\nvroundps zmm0, zmm1, 3\n");   /* 无 EVEX 形态 */
        asm_fail("bits 64\nvroundps xmm0, ymm1, 3\n");   /* vx 必须等宽 */
        asm_fail("bits 64\nvcvtss2usi ax, xmm0\n");      /* 目的 32/64 位 */
        asm_fail("bits 64\nvcvtsd2usi eax, dword [rax]\n"); /* sd 源 m64 */
        asm_fail("bits 64\nvcvtss2usi rax{k1}, xmm0\n");    /* GPR 目的无掩码 */
        asm_fail("bits 64\nvcvttss2usi rax, xmm0, {rn-sae}\n"); /* SAE 族 */
        asm_fail("bits 64\nvroundps xmm0, xmm1, 3, {sae}\n");   /* VEX 无装饰符 */
        asm_fail_msg("cpu haswell\nvcvtsd2usi eax, xmm0\n", "AVX-512F");
        asm_fail("cpu sse41\nvroundps xmm0, xmm1, 3\n");
        CHECK(lang_is_mnemonic("VROUNDPS"));
        CHECK(lang_is_mnemonic("vroundss"));
        CHECK(lang_is_mnemonic("vcvtsd2usi"));
        CHECK(lang_is_mnemonic("VCVTTSD2USI"));
        CHECK(!lang_is_mnemonic("vroundsx"));
    }
    {
        const unsigned char w[] = {0xDB, 0xE3};
        asm_ok("fninit\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x9B, 0xDB, 0xE3};
        asm_ok("finit\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDB, 0xE2};
        asm_ok("fnclex\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x9B, 0xDB, 0xE2};
        asm_ok("fclex\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x9B};
        asm_ok("fwait\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0xD0};
        asm_ok("fnop\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0xF6};
        asm_ok("fdecstp\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0xF7};
        asm_ok("fincstp\n", w, sizeof w);
    }
    /* x87 内存形式的 REX 扩展 */
    {
        const unsigned char w[] = {0x41, 0xD9, 0x00};
        asm_ok("fld dword [r8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x41, 0xDF, 0x28};
        asm_ok("fild qword [r8]\n", w, sizeof w);
    }
    /* WAIT 前缀位于 REX 之前：9B 41 DD /7 */
    {
        const unsigned char w[] = {0x9B, 0x41, 0xDD, 0x38};
        asm_ok("fstsw word [r8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0x18};
        asm_ok("fstp dword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDF, 0x18};
        asm_ok("fistp word [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDB, 0x18};
        asm_ok("fistp dword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD8, 0xE1};
        asm_ok("fsub st(1)\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD8, 0xF9};
        asm_ok("fdivr st(0), st(1)\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDE, 0xC2};
        asm_ok("faddp st(2)\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDE, 0x28};
        asm_ok("fisubr word [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDA, 0x38};
        asm_ok("fidivr dword [rax]\n", w, sizeof w);
    }
    asm_fail("fld [rax]\n");
    asm_fail("fld word [rax]\n");
    asm_fail("fadd st(1), st(2)\n");
    asm_fail("fadd eax\n");
    asm_fail("fstsw bx\n");
    asm_fail("fucom dword [rax]\n");
    asm_fail("cpu sse2\nfisttp dword [rax]\n"); /* fisttp 需要 SSE3 */

    /* 浮点指令错误路径 */
    asm_fail("movss xmm0, eax\n");
    asm_fail("addsd xmm0, eax\n");
    asm_fail("mov rax, xmm0\n");
    asm_fail("mov xmm0, rax\n");
    asm_fail("cvtsi2ss xmm0, [rax]\n");
    asm_fail("cvttss2si al, xmm0\n");
    asm_fail("roundss xmm0, xmm1\n");
    asm_fail("movaps xmm0, dword [rax]\n");
    asm_fail("movss xmm0, xmm1, xmm2\n");
    asm_fail("fld [rax]\n");
    asm_fail("fadd st(1), st(2)\n");
    asm_fail("fld st(8)\n");
    asm_fail("fst tword [rax]\n");
    asm_fail("fucom [rax]\n");
    asm_fail("fnstsw bx\n");
    asm_fail("fadd xmm0\n");
    asm_fail("fld st(1), st(0)\n");
    asm_fail("fcompp st(1)\n");
    asm_fail("faddp st(1), st(1)\n");

    /* ---------------- 汇编期设施与数据表达力 ---------------- */

    /* $：当前位置（org 基址 + 段输出偏移 + 段内偏移） */
    {
        const unsigned char w[] = {0, 1};
        asm_ok("db $, $\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x00, 0x01};
        asm_ok("org 0x100\nx: dw $\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {1, 0, 0};
        asm_ok("db 1\nhere: dw $ - here\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xAA, 0xBB, 0x02, 0x00};
        asm_ok("section .data\ndb 0xAA\n"
               "section .text\ndb 0xBB\ndw $\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x02, 0x00, 0x02};
        asm_ok("dw end\nend: db $\n", w, sizeof w);
    }

    /* align：按段内偏移对齐，默认填充 0x00 */
    {
        const unsigned char w[] = {1, 0, 0, 0};
        asm_ok("db 1\nalign 4\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {1, 0x90, 0x90, 0x90};
        asm_ok("db 1\nalign 4, 0x90\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {1, 0, 0, 0, 0, 0, 0, 0};
        asm_ok("dd 1\nalign 8\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {5};
        asm_ok("align 1\ndb 5\n", w, sizeof w);
    }
    /* 已对齐时不产生填充 */
    asm_ok("align 8\n", NULL, 0);
    {
        const unsigned char w[] = {0x90, 0, 0, 0};
        asm_ok("nop\nalign 4\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {1, 0x41, 0x41, 0x41};
        asm_ok("db 1\nalign 4, 'A'\n", w, sizeof w);
    }
    asm_fail("align\n");
    asm_fail("align 0\n");
    asm_fail("align 3\n");
    asm_fail("align -4\n");
    asm_fail("align x\n");
    asm_fail("align $\n");
    asm_fail("align 4, 256\n");
    asm_fail("align 4, 1, 2\n");

    /* NASM 方言标准宏（ADR-0080 D6/D7），逐字节判据同 nasm 3.02 */
    {
        LangAsmOptions aopt;
        memset(&aopt, 0, sizeof aopt);
        aopt.nasm = 1;
        const unsigned char w[] = {0xd8, 0xff, 0xff, 0xff,
                                   0xd8, 0xff, 0xff, 0xff,
                                   0x04, 0x00, 0x00, 0x00};
        asm_ok_opt("bits 16\nstruc pt, -40\n .x resd 1\nendstruc\n"
                   "dd pt, pt.x, pt_size\n", &aopt, w, sizeof w);
        asm_fail_msg_opt("bits 16\nstruc pt -40\n", &aopt,
                         "optional ', <base>'");
        const unsigned char ab[] = {1, 0, 0, 0, 2};
        asm_ok_opt("bits 16\ndb 1\nalignb 4\ndb 2\n", &aopt, ab, sizeof ab);
        const unsigned char sa[] = {1};
        asm_ok_opt("bits 16\nsectalign 16\ndb 1\n", &aopt, sa, sizeof sa);
        asm_ok_opt("bits 16\nsectalign on\nsectalign off\ndb 1\n", &aopt,
                   sa, sizeof sa);
        asm_fail_msg_opt("bits 16\nsectalign 3\n", &aopt, "not power of two");
    }

    /* NASM bin 多节按节对齐拼接（ADR-0082 / TC-118）。 */
    {
        LangAsmOptions aopt;
        memset(&aopt, 0, sizeof aopt);
        aopt.nasm = 1;
        const unsigned char base[] = {0x11, 0, 0, 0, 0xAA};
        asm_ok_opt("bits 32\nsection .text\ndb 0x11\n"
                   "section .data\ndb 0xAA\n", &aopt, base, sizeof base);
        const unsigned char align16[] = {
            0x11, 0, 0, 0, 0, 0, 0, 0, 0,
            0, 0, 0, 0, 0, 0, 0, 0xAA
        };
        asm_ok_opt("bits 32\nsection .text\ndb 0x11\n"
                   "section .data align=16\ndb 0xAA\n",
                   &aopt, align16, sizeof align16);
        asm_ok_opt("bits 32\nsection .data\ndb 0xAA\n"
                   "section .text\ndb 0x11\n", &aopt, base, sizeof base);
        asm_ok_opt("bits 32\nsection .text\ndb 0x11\n"
                   "section .empty\nsection .data\ndb 0xAA\n",
                   &aopt, base, sizeof base);
        asm_ok_opt("bits 32\nsection .text\ndb 0x11\n"
                   "section .bss\nresb 3\n"
                   "section .data\ndb 0xAA\n", &aopt, base, sizeof base);
        const unsigned char org3[] = {0x11, 0xAA};
        asm_ok_opt("bits 32\norg 3\nsection .text\ndb 0x11\n"
                   "section .data\ndb 0xAA\n", &aopt, org3, sizeof org3);
        /* tatum 方言仍紧排，不受 NASM 节对齐影响。 */
        const unsigned char tight[] = {0x11, 0xAA};
        asm_ok("bits 32\nsection .text\ndb 0x11\n"
               "section .data\ndb 0xAA\n", tight, sizeof tight);
    }

    /* NASM `default rel|abs`（ADR-0083 / TC-119），逐字节判据同 nasm 3.02。 */
    {
        LangAsmOptions aopt;
        memset(&aopt, 0, sizeof aopt);
        aopt.nasm = 1;
        const unsigned char dr[] = {
            0x48, 0x8B, 0x05, 0, 0, 0, 0,
            0, 0, 0, 0, 0, 0, 0, 0
        };
        asm_ok_opt("bits 64\ndefault rel\nmov rax, [x]\nx: dq 0\n",
                   &aopt, dr, sizeof dr);
        const unsigned char da[] = {
            0x48, 0x8B, 0x04, 0x25, 0x08, 0, 0, 0,
            0, 0, 0, 0, 0, 0, 0, 0
        };
        asm_ok_opt("bits 64\ndefault rel\ndefault abs\nmov rax, [x]\nx: dq 0\n",
                   &aopt, da, sizeof da);
        asm_ok_opt("bits 64\ndefault rel\nmov rax, [abs x]\nx: dq 0\n",
                   &aopt, da, sizeof da);
        asm_ok_opt("bits 64\ndefault abs\nmov rax, [rel x]\nx: dq 0\n",
                   &aopt, dr, sizeof dr);
        const unsigned char d32[] = {0xA1, 0x05, 0, 0, 0, 0, 0, 0, 0};
        asm_ok_opt("bits 32\ndefault rel\nmov eax, [x]\nx: dd 0\n",
                   &aopt, d32, sizeof d32);
        asm_fail_msg_opt("bits 64\ndefault weird\nmov rax, [x]\nx: dq 0\n",
                         &aopt, "invalid parameter");
        asm_fail_msg("default rel\n", "unsupported instruction 'default'");
    }

    /* NASM 方括号伪指令（ADR-0208 / TC-294），逐字节判据同 NASM 3.02。 */
    {
        LangAsmOptions aopt;
        memset(&aopt, 0, sizeof aopt);
        aopt.nasm = 1;
        asm_ok_opt("[bits 64]\nmov rax, rbx\n",
                   &aopt, (const unsigned char *)"\x48\x89\xD8", 3);
        asm_ok_opt("[org 0x100]\ndb 1\n",
                   &aopt, (const unsigned char *)"\x01", 1);
        asm_ok_opt("[section .text]\ndb 1\n",
                   &aopt, (const unsigned char *)"\x01", 1);
        asm_ok_opt("[global f]\nf:\nret\n",
                   &aopt, (const unsigned char *)"\xC3", 1);
        asm_ok_opt("[extern puts]\n", &aopt, NULL, 0);
        asm_ok_opt("[bits 16]\n[cpu 8086]\nmov ax, bx\n",
                   &aopt, (const unsigned char *)"\x89\xD8", 2);
        const unsigned char bdr[] = {
            0x48, 0x8B, 0x05, 0, 0, 0, 0,
            0, 0, 0, 0, 0, 0, 0, 0
        };
        asm_ok_opt("[default rel]\nbits 64\nmov rax, [x]\nx: dq 0\n",
                   &aopt, bdr, sizeof bdr);
        /* 非法写法与 NASM 同判：缺失 ']' 由语句分组层报 PA011；
         * ']' 后残留与未识别名字由本层报 AS277。 */
        asm_fail_msg_opt("[bits 64\n", &aopt, "unterminated");
        asm_fail_msg_opt("[bits 64] db 1\n", &aopt,
                         "garbage found after bracket directive");
        asm_fail_msg_opt("[db 1]\n", &aopt,
                         "unrecognized bracket directive 'db'");
        /* 默认方言不认方括号伪指令，仍走 AS165。 */
        asm_fail_msg("[bits 64]\n",
                     "expected label, directive or instruction");
    }

    /* NASM 的 [absolute] 绝对空间（ADR-0209 / TC-297），判据同 NASM 3.02：
     * 标签是绝对常量、res* / alignb 只推进偏移、进入具名节后恢复发字节。 */
    {
        LangAsmOptions aopt;
        memset(&aopt, 0, sizeof aopt);
        aopt.nasm = 1;
        const unsigned char lab[] = {
            0x00, 0x01, 0x00, 0x00, 0x04, 0x01, 0x00, 0x00
        };
        asm_ok_opt("[absolute 0x100]\nfoo: resb 4\nbar: resw 2\n"
                   "[section .text]\ndd foo, bar\n",
                   &aopt, lab, sizeof lab);
        asm_ok_opt("[absolute 0]\nresb 1\n", &aopt, NULL, 0);
        asm_ok_opt("[absolute 0x100]\nx: resb 4\ny equ $\n"
                   "[section .text]\ndd y\n",
                   &aopt, (const unsigned char *)"\x04\x01\x00\x00", 4);
        const unsigned char alb[] = {
            0x00, 0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00
        };
        asm_ok_opt("[absolute 0]\nx: resb 1\nalignb 8\ny: resb 1\n"
                   "[section .text]\ndd x, y\n",
                   &aopt, alb, sizeof alb);
        asm_ok_opt("[absolute 0]\n[absolute 4]\nx: resb 1\n"
                   "[section .text]\ndd x\n",
                   &aopt, (const unsigned char *)"\x04\x00\x00\x00", 4);
        asm_ok_opt("[absolute 0]\nalign 8\n", &aopt, NULL, 0);
        asm_ok_opt("absolute 0x100\nx: resb 4\n[section .text]\ndd x\n",
                   &aopt, (const unsigned char *)"\x00\x01\x00\x00", 4);
        /* 绝对空间状态不能泄漏到整趟之后的分支松弛：`jmp $` 在进入
         * 绝对空间之前，目标仍按节内位置求值（NASM 字节 EB FE）。 */
        asm_ok_opt("bits 64\njmp $\n[absolute 0x100]\n", &aopt,
                   (const unsigned char *)"\xEB\xFE", 2);
        /* 绝对空间内不发射字节：数据/指令/需要填充的 align 都报 AS279。 */
        asm_fail_msg_opt("[absolute 0]\ndd 1\n", &aopt,
                         "cannot emit bytes in absolute space");
        asm_fail_msg_opt("[absolute 0]\nnop\n", &aopt,
                         "cannot emit bytes in absolute space");
        asm_fail_msg_opt("[absolute 0]\nx: resb 1\nalign 8\n", &aopt,
                         "cannot emit bytes in absolute space");
        /* 基址必须是布局期常量；struc 是另一套绝对偏移上下文，不能嵌套。 */
        asm_fail_msg_opt("[absolute]\n", &aopt,
                         "requires a base expression");
        asm_fail_msg_opt("[absolute NOPE]\nx: resb 1\n", &aopt,
                         "not defined yet");
        asm_fail_msg_opt("struc s\n[absolute 0]\nendstruc\n", &aopt,
                         "inside a struc definition");
        /* 默认方言仍把语句首的 '[' 当非法语句。 */
        asm_fail_msg("[absolute 0]\n",
                     "expected label, directive or instruction");
    }

    /* NASM 方括号内段超越（ADR-0084 / TC-120），逐字节判据同 nasm 3.02。 */
    {
        LangAsmOptions aopt;
        memset(&aopt, 0, sizeof aopt);
        aopt.nasm = 1;
        asm_ok_opt("bits 16\nmov ax, [es:di]\n",
                   &aopt, (const unsigned char *)"\x26\x8B\x05", 3);
        asm_ok_opt("bits 16\nmov ax, [es:di+4]\n",
                   &aopt, (const unsigned char *)"\x26\x8B\x45\x04", 4);
        asm_ok_opt("bits 16\nmov ax, [cs:bx]\n",
                   &aopt, (const unsigned char *)"\x2E\x8B\x07", 3);
        asm_ok_opt("bits 32\nmov eax, [fs:eax]\n",
                   &aopt, (const unsigned char *)"\x64\x8B\x00", 3);
        asm_ok_opt("bits 16\njmp far [es:bx+si+8]\n",
                   &aopt, (const unsigned char *)"\x26\xFF\x68\x08", 4);
        asm_ok_opt("bits 16\nles dx, [es:di+0x10]\n",
                   &aopt, (const unsigned char *)"\x26\xC4\x55\x10", 4);
        /* 长模式仍只认 fs/gs（ADR-0031 D5），不跟随 NASM 照发无效前缀。 */
        asm_ok_opt("bits 64\nmov rax, [fs:rbx]\n",
                   &aopt, (const unsigned char *)"\x64\x48\x8B\x03", 4);
        /* 段寄存器必须写在方括号内首位：错位与冲突都拒收。 */
        asm_fail_msg_opt("bits 16\nmov ax, [bx+es:di]\n", &aopt,
                         "segment override must be written outside the brackets");
        asm_fail_msg_opt("bits 16\nmov ax, [es:ds:di]\n", &aopt,
                         "at most one segment override is allowed per instruction");
        asm_fail_msg_opt("bits 16\nmov ax, ds:[es:bx]\n", &aopt,
                         "at most one segment override is allowed per instruction");
        asm_fail_msg_opt("bits 64\nmov rax, [es:rbx]\n", &aopt,
                         "has no effect in 64-bit mode");
        /* 默认方言不变：`[es:bx]` 仍报 AS029（见 16 位段超越用例）。 */
    }

    /* resb/resw/resd/resq：预留零字节，数量必须第一趟可确定 */
    {
        const unsigned char w[] = {0, 0, 0};
        asm_ok("resb 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {1, 0, 0, 0, 0};
        asm_ok("db 1\nresw 2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        asm_ok("resd 1\nresq 1\n", w, sizeof w);
    }
    asm_ok("resb 0\n", NULL, 0);
    {
        const unsigned char w[] = {0, 0};
        asm_ok("resb 1 + 1\n", w, sizeof w);
    }
    asm_fail("resb\n");
    asm_fail("resb -1\n");
    asm_fail("resb x\n");
    asm_fail("resb $\n");
    asm_fail("resb 1, 2\n");
    asm_fail("resq 0x2000000000000000\n");

    /* rest/reso/resy/resz（ADR-0198 D1）：10/16/32/64 字节元素。 */
    {
        unsigned char w[30] = {0};
        asm_ok("rest 3\n", w, sizeof w);
    }
    {
        unsigned char w[32] = {0};
        asm_ok("reso 2\n", w, sizeof w);
        asm_ok("resy 1\n", w, sizeof w);
    }
    {
        unsigned char w[64] = {0};
        asm_ok("resz 1\n", w, sizeof w);
    }
    {
        unsigned char w[30] = {0};
        asm_ok("rest 2 + 1\n", w, sizeof w);
    }
    asm_fail_msg("rest\n", "requires a count");

    /* dt/do/dy/dz（ADR-0198 D3/D4、ADR-0199）：字符串补零；整数拒绝；
     * dt/do 的 80/128 位浮点初值逐字节对齐 NASM 3.02；dy/dz 无浮点格式。 */
    {
        unsigned char w[10] = {0x61, 0x62, 0x63};
        asm_ok("dt 'abc'\n", w, sizeof w);
    }
    {
        unsigned char w[20] = {0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68,
                               0x69, 0x6A, 0x6B, 0x6C, 0x6D, 0x6E, 0x6F, 0x70};
        asm_ok("dt 'abcdefghijklmnop'\n", w, sizeof w);
    }
    {
        unsigned char w[16] = {0x61, 0x62, 0x63};
        asm_ok("do 'abc'\n", w, sizeof w);
    }
    {
        unsigned char w[32] = {0x61, 0x62, 0x63};
        asm_ok("dy 'abc'\n", w, sizeof w);
    }
    {
        unsigned char w[64] = {0x61, 0x62, 0x63};
        asm_ok("dz 'abc'\n", w, sizeof w);
    }
    asm_ok("dt\n", NULL, 0);
    asm_ok("do\n", NULL, 0);
    asm_ok("dy\n", NULL, 0);
    asm_ok("dz\n", NULL, 0);
    asm_fail_msg("dt 1\n", "integer supplied as 80-bit data");
    asm_fail_msg("do 1\n", "integer supplied as 128-bit data");
    asm_fail_msg("dy 1\n", "integer supplied as 256-bit data");
    asm_fail_msg("dz 1\n", "integer supplied as 512-bit data");

    /* 期望值来源：NASM 3.02（`nasm -f bin`，`bits 64`）逐字节对拍。 */
    {
        const unsigned char w[] = {0x00, 0x00, 0x00, 0x00, 0x00,
                                   0x00, 0x00, 0x00, 0x00, 0x00};
        asm_ok("dt 0.0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x00, 0x00, 0x00, 0x00, 0x00,
                                   0x00, 0x00, 0x00, 0x00, 0x80};
        asm_ok("dt -0.0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x00, 0x00, 0x00, 0x00, 0x00,
                                   0x00, 0x00, 0x80, 0xff, 0x3f};
        asm_ok("dt 1.0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xcd, 0xcc, 0xcc, 0xcc, 0xcc,
                                   0xcc, 0xcc, 0xcc, 0xfb, 0x3f};
        asm_ok("dt 0.1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x3b, 0xdf, 0x4f, 0x8d, 0x97,
                                   0x6e, 0x12, 0x83, 0xf5, 0x3f};
        asm_ok("dt 1.0e-3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xcd, 0xf6, 0x7e, 0x5c, 0xa9,
                                   0xb2, 0x2c, 0xd7, 0xfe, 0x7f};
        asm_ok("dt 1e4932\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x00, 0x00, 0x00, 0x00, 0x00,
                                   0x00, 0x00, 0x80, 0xff, 0x7f};
        asm_ok("dt 1e4933\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xf0, 0x57, 0x93, 0xf2, 0xc8,
                                   0x47, 0x12, 0x26, 0x00, 0x00};
        asm_ok("dt 1e-4932\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x03, 0x00, 0x00, 0x00, 0x00,
                                   0x00, 0x00, 0x00, 0x00, 0x00};
        asm_ok("dt 1e-4950\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x00, 0x00, 0x00, 0x00, 0x00,
                                   0x00, 0x00, 0x00, 0x00, 0x00};
        asm_ok("dt 1e-4951\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x9a, 0x99, 0x99, 0x99, 0x99, 0x99,
                                   0x99, 0x99, 0x99, 0x99, 0x99, 0x99,
                                   0x99, 0x99, 0xfb, 0x3f};
        asm_ok("do 0.1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0x10, 0x58, 0x39, 0xb4, 0xc8,
                                   0x76, 0xbe, 0x9f, 0x1a, 0x2f, 0xdd,
                                   0x24, 0x06, 0xf5, 0x3f};
        asm_ok("do 1.0e-3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                   0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                   0x00, 0x00, 0xff, 0x7f};
        asm_ok("do 1e4933\n", w, sizeof w);
    }
    /* 十六进制浮点与下划线只在 NASM 词法下是浮点记号。 */
    {
        LangAsmOptions nopt;
        memset(&nopt, 0, sizeof nopt);
        nopt.nasm = 1;
        const unsigned char w[] = {0x00, 0x00, 0x00, 0x00, 0x00,
                                   0x00, 0x00, 0xc0, 0x00, 0x40};
        asm_ok_opt("dt 0x1.8p+1\n", &nopt, w, sizeof w);
    }
    {
        LangAsmOptions nopt;
        memset(&nopt, 0, sizeof nopt);
        nopt.nasm = 1;
        const unsigned char w[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                   0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                   0x00, 0x80, 0x00, 0x40};
        asm_ok_opt("do 0x1.8p+1\n", &nopt, w, sizeof w);
    }
    asm_fail_msg("dy 1.0\n", "no 256-bit floating-point format");
    asm_fail_msg("dz 1.0\n", "no 512-bit floating-point format");

    /* 字符串与字符常量 */
    {
        const unsigned char w[] = {0x61, 0x62, 0x63};
        asm_ok("db \"abc\"\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x61, 0};
        asm_ok("db \"a\", 0\n", w, sizeof w);
    }
    asm_ok("db \"\"\n", NULL, 0);
    {
        const unsigned char w[] = {0x61, 0x5C, 0x6E, 0x62};
        asm_ok("db \"a\\nb\"\n", w, sizeof w);
    }
    {
        /* 反引号才处理转义（ADR-0069 D1）。 */
        const unsigned char w[] = {0x61, 0x0A, 0x62};
        asm_ok("db `a\\nb`\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x61, 0x5C, 0x74, 0x62};
        asm_ok("db \"a\\tb\"\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x61, 0x09, 0x62};
        asm_ok("db `a\\tb`\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x5C, 0x78, 0x34, 0x31,
                                   0x5C, 0x78, 0x34, 0x32};
        asm_ok("db \"\\x41\\x42\"\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x41, 0x42};
        asm_ok("db `\\x41\\x42`\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x5C, 0x5C};
        asm_ok("db \"\\\\\"\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x5C};
        asm_ok("db `\\\\`\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x41};
        asm_ok("db 'A'\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x42};
        asm_ok("db 'A' + 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x41, 0x00};
        asm_ok("dw 'A'\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0A, 0, 0, 0, 0, 0, 0, 0};
        asm_ok("dq `\\n`\n", w, sizeof w);
    }
    {
        /* 单引号的 '\n' 是两个字节 5C 6E，按小端打包进 dq。 */
        const unsigned char w[] = {0x5C, 0x6E, 0, 0, 0, 0, 0, 0};
        asm_ok("dq '\\n'\n", w, sizeof w);
    }
    asm_fail("db `\\q`\n");
    asm_fail("db `\\x`\n");
    asm_fail("db \"abc\n");

    /* ---------------- 字符串指令与串前缀 ---------------- */

    /* 全部字符串指令的无操作数形式（宽度决定 66/REX.W） */
    {
        const unsigned char w[] = {0xA4};
        asm_ok("movsb\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0xA5};
        asm_ok("movsw\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xA5};
        asm_ok("movsd\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0xA5};
        asm_ok("movsq\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xAA};
        asm_ok("stosb\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0xAB};
        asm_ok("stosw\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xAB};
        asm_ok("stosd\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0xAB};
        asm_ok("stosq\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xAC};
        asm_ok("lodsb\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0xAD};
        asm_ok("lodsw\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xAD};
        asm_ok("lodsd\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0xAD};
        asm_ok("lodsq\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xA6};
        asm_ok("cmpsb\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0xA7};
        asm_ok("cmpsw\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xA7};
        asm_ok("cmpsd\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0xA7};
        asm_ok("cmpsq\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xAE};
        asm_ok("scasb\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0xAF};
        asm_ok("scasw\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xAF};
        asm_ok("scasd\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0xAF};
        asm_ok("scasq\n", w, sizeof w);
    }
    /* movsd/cmpsd 带操作数时仍按 SSE 指令处理 */
    {
        const unsigned char w[] = {0xF2, 0x0F, 0x10, 0xC1};
        asm_ok("movsd xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0x0F, 0xC2, 0xC1, 0x00};
        asm_ok("cmpsd xmm0, xmm1, 0\n", w, sizeof w);
    }

    /* rep / repe / repne */
    {
        const unsigned char w[] = {0xF3, 0xA4};
        asm_ok("rep movsb\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x66, 0xA5};
        asm_ok("rep movsw\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x48, 0xA5};
        asm_ok("rep movsq\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0xAB};
        asm_ok("rep stosd\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x48, 0xAB};
        asm_ok("rep stosq\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0xAC};
        asm_ok("rep lodsb\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x48, 0xAD};
        asm_ok("rep lodsq\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0xA6};
        asm_ok("repe cmpsb\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0xA7};
        asm_ok("repne cmpsd\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0xAE};
        asm_ok("repe scasb\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0x48, 0xAF};
        asm_ok("repne scasq\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0xA4};
        asm_ok("REP MOVSB\n", w, sizeof w);
    }
    /* 前缀组合错误 */
    asm_fail("rep\n");
    asm_fail("rep add eax, ebx\n");
    asm_fail("rep cmpsb\n");
    asm_fail("repe movsb\n");
    asm_fail("repne stosb\n");
    asm_fail("rep movsb rax\n");
    asm_fail("lock rep movsb\n");
    asm_fail("rep lock add [rax], rbx\n");
    asm_fail("rdtsc eax\n");

    /* ---------------- lock 与原子指令 ---------------- */

    {
        const unsigned char w[] = {0xF0, 0x48, 0x01, 0x18};
        asm_ok("lock add [rax], rbx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF0, 0x11, 0x18};
        asm_ok("lock adc dword [rax], ebx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF0, 0x48, 0x21, 0x18};
        asm_ok("lock and [rax], rbx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF0, 0x31, 0x18};
        asm_ok("lock xor dword [rax], ebx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF0, 0x48, 0x29, 0x18};
        asm_ok("lock sub [rax], rbx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF0, 0x48, 0x19, 0x18};
        asm_ok("lock sbb [rax], rbx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF0, 0xFF, 0x00};
        asm_ok("lock inc dword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF0, 0x48, 0xFF, 0x08};
        asm_ok("lock dec qword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF0, 0x48, 0xF7, 0x18};
        asm_ok("lock neg qword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF0, 0xF7, 0x10};
        asm_ok("lock not dword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF0, 0x48, 0x87, 0x18};
        asm_ok("lock xchg [rax], rbx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF0, 0x0F, 0xBA, 0x28, 0x03};
        asm_ok("lock bts dword [rax], 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF0, 0x48, 0x0F, 0xBA, 0x38, 0x03};
        asm_ok("lock btc qword [rax], 3\n", w, sizeof w);
    }

    /* xadd / cmpxchg 的独立编码 */
    {
        const unsigned char w[] = {0x0F, 0xC1, 0xD8};
        asm_ok("xadd eax, ebx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xC0, 0x18};
        asm_ok("xadd byte [rax], bl\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xC1, 0x18};
        asm_ok("xadd word [rax], bx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x0F, 0xC1, 0x18};
        asm_ok("xadd qword [rax], rbx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF0, 0x48, 0x0F, 0xC1, 0x18};
        asm_ok("lock xadd [rax], rbx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xB1, 0xD8};
        asm_ok("cmpxchg eax, ebx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xB0, 0x18};
        asm_ok("cmpxchg byte [rax], bl\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF0, 0x48, 0x0F, 0xB1, 0x18};
        asm_ok("lock cmpxchg [rax], rbx\n", w, sizeof w);
    }

    /* cmpxchg8b / cmpxchg16b */
    {
        const unsigned char w[] = {0x0F, 0xC7, 0x08};
        asm_ok("cmpxchg8b qword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x41, 0x0F, 0xC7, 0x08};
        asm_ok("cmpxchg8b [r8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF0, 0x0F, 0xC7, 0x08};
        asm_ok("lock cmpxchg8b [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x0F, 0xC7, 0x08};
        asm_ok("cmpxchg16b [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF0, 0x48, 0x0F, 0xC7, 0x08};
        asm_ok("lock cmpxchg16b [rax]\n", w, sizeof w);
    }
    /* lock / 原子指令错误路径 */
    asm_fail("lock\n");
    asm_fail("lock add eax, ebx\n");
    asm_fail("lock mov [rax], rbx\n");
    asm_fail("lock cmpxchg [rax], 1\n");
    asm_fail("lock cmpxchg8b rax\n");
    asm_fail("lock cmpxchg8b dword [rax]\n");
    asm_fail("cmpxchg8b rax\n");
    asm_fail("cmpxchg16b qword [rax]\n");
    asm_fail("cmpxchg8b dword [rax]\n");
    asm_fail("xadd eax, 1\n");
    asm_fail("xadd [rax], [rbx]\n");

    /* ---------------- 系统信息指令与 cpu 能力 ---------------- */

    {
        const unsigned char w[] = {0x0F, 0xA2};
        asm_ok("cpuid\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x31};
        asm_ok("rdtsc\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x01, 0xF9};
        asm_ok("rdtscp\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x33};
        asm_ok("rdpmc\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x01, 0xD0};
        asm_ok("xgetbv\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x01, 0xD1};
        asm_ok("xsetbv\n", w, sizeof w);
    }
    asm_fail("cpuid eax\n");
    asm_fail("xgetbv 1\n");
    /* cpu 限制 */
    {
        const unsigned char w[] = {0x0F, 0x01, 0xF9};
        asm_ok("cpu nehalem\nrdtscp\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x01, 0xD0};
        asm_ok("cpu sandybridge\nxgetbv\n", w, sizeof w);
    }
    asm_fail("cpu sse2\nrdtscp\n");  /* rdtscp 需要 RDTSCP */
    asm_fail("cpu sse2\nxgetbv\n");  /* xgetbv 需要 XSAVE */
    {
        const unsigned char w[] = {0x48, 0x0F, 0xC7, 0x08};
        asm_ok("cpu x86-64\ncmpxchg16b [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xC7, 0x08};
        asm_ok("cpu cx8\ncmpxchg8b [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xA4};
        asm_ok("cpu cx8\nmovsb\n", w, sizeof w);
    }
    /* movsd 无操作数时按字符串指令处理，不受 SSE2 能力限制 */
    {
        const unsigned char w[] = {0xA5};
        asm_ok("cpu cx8\nmovsd\n", w, sizeof w);
    }
    asm_fail("cpu sse\nmovsd xmm0, xmm1\n");
    asm_fail("cpu sse4.2\nrdtscp\n");
    asm_fail("cpu avx\nxgetbv\n");
    asm_fail("cpu cx8\ncmpxchg16b [rax]\n");

    /* ---------------- 位计数、字节序与随机数指令 ---------------- */

    {
        const unsigned char w[] = {0xF3, 0x0F, 0xB8, 0xC3};
        asm_ok("popcnt eax, ebx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x48, 0x0F, 0xB8, 0xC3};
        asm_ok("popcnt rax, rbx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x66, 0x0F, 0xB8, 0xC3};
        asm_ok("popcnt ax, bx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x0F, 0xB8, 0x00};
        asm_ok("popcnt eax, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x0F, 0xBD, 0xC3};
        asm_ok("lzcnt eax, ebx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x48, 0x0F, 0xBC, 0xC3};
        asm_ok("tzcnt rax, rbx\n", w, sizeof w);
    }
    asm_fail("popcnt [rax], ebx\n");
    asm_fail("popcnt eax, 1\n");
    asm_fail("popcnt al, bl\n");

    {
        const unsigned char w[] = {0xF2, 0x0F, 0x38, 0xF1, 0xC3};
        asm_ok("crc32 eax, ebx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0x0F, 0x38, 0xF0, 0xC3};
        asm_ok("crc32 eax, bl\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0xF2, 0x0F, 0x38, 0xF1, 0xC3};
        asm_ok("crc32 eax, bx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0x48, 0x0F, 0x38, 0xF1, 0xC3};
        asm_ok("crc32 rax, rbx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0x48, 0x0F, 0x38, 0xF0, 0xC3};
        asm_ok("crc32 rax, bl\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0x0F, 0x38, 0xF1, 0x00};
        asm_ok("crc32 eax, dword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0x0F, 0x38, 0xF0, 0x00};
        asm_ok("crc32 eax, byte [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0xF2, 0x0F, 0x38, 0xF1, 0x00};
        asm_ok("crc32 eax, word [rax]\n", w, sizeof w);
    }
    /* 字节源允许 high8 寄存器（无 REX），高位寄存器则需 REX.R/B */
    {
        const unsigned char w[] = {0xF2, 0x0F, 0x38, 0xF0, 0xC4};
        asm_ok("crc32 eax, ah\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0x4D, 0x0F, 0x38, 0xF0, 0xCA};
        asm_ok("crc32 r9, r10b\n", w, sizeof w);
    }
    asm_fail("crc32 rax, ebx\n");
    asm_fail("crc32 eax, rbx\n");
    asm_fail("crc32 ax, bx\n");
    asm_fail("crc32 eax, 1\n");

    {
        const unsigned char w[] = {0x0F, 0x38, 0xF0, 0x00};
        asm_ok("movbe eax, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x38, 0xF1, 0x00};
        asm_ok("movbe [rax], eax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0xF0, 0x00};
        asm_ok("movbe ax, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x45, 0x0F, 0x38, 0xF1, 0x08};
        asm_ok("movbe [r8], r9w\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x0F, 0x38, 0xF0, 0x00};
        asm_ok("movbe rax, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x4C, 0x0F, 0x38, 0xF0, 0x00};
        asm_ok("movbe r8, [rax]\n", w, sizeof w);
    }
    asm_fail("movbe eax, ebx\n");
    asm_fail("movbe al, [rax]\n");
    asm_fail("movbe ax, dword [rax]\n");
    asm_fail("movbe eax, qword [rax]\n");

    {
        const unsigned char w[] = {0x0F, 0xC7, 0xF0};
        asm_ok("rdrand eax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xC7, 0xF0};
        asm_ok("rdrand ax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x41, 0x0F, 0xC7, 0xF1};
        asm_ok("rdrand r9w\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x0F, 0xC7, 0xF0};
        asm_ok("rdrand rax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xC7, 0xF8};
        asm_ok("rdseed eax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x49, 0x0F, 0xC7, 0xF8};
        asm_ok("rdseed r8\n", w, sizeof w);
    }
    asm_fail("rdrand [rax]\n");
    asm_fail("rdrand al\n");

    /* ---------------- 端口与系统/描述符指令 ---------------- */

    {
        const unsigned char w[] = {0xEC};
        asm_ok("in al, dx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0xED};
        asm_ok("in ax, dx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xED};
        asm_ok("in eax, dx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xE4, 0x60};
        asm_ok("in al, 0x60\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xE5, 0x60};
        asm_ok("in eax, 0x60\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xEE};
        asm_ok("out dx, al\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0xEF};
        asm_ok("out dx, ax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xEF};
        asm_ok("out dx, eax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xE6, 0x60};
        asm_ok("out 0x60, al\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xE7, 0x60};
        asm_ok("out 0x60, eax\n", w, sizeof w);
    }
    asm_fail("in eax, bx\n");
    asm_fail("in rax, dx\n");
    asm_fail("in al, 256\n");
    asm_fail("out al, dx\n");

    {
        const unsigned char w[] = {0x0F, 0x32};
        asm_ok("rdmsr\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x30};
        asm_ok("wrmsr\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x34};
        asm_ok("sysenter\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x35};
        asm_ok("sysexit\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x01, 0xF8};
        asm_ok("swapgs\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x01, 0xEE};
        asm_ok("rdpkru\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x01, 0xEF};
        asm_ok("wrpkru\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x01, 0xEE};
        asm_ok("cpu tigerlake\nrdpkru\n", w, sizeof w);
    }
    asm_fail("cpu sandybridge\nrdpkru\n"); /* rdpkru/wrpkru 需要 PKU */
    {
        const unsigned char w[] = {0x0F, 0x08};
        asm_ok("invd\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x09};
        asm_ok("wbinvd\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x06};
        asm_ok("clts\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xFA};
        asm_ok("cli\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xFB};
        asm_ok("sti\n", w, sizeof w);
    }
    asm_fail("cli 1\n");

    {
        const unsigned char w[] = {0x0F, 0x01, 0x00};
        asm_ok("sgdt [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x01, 0x08};
        asm_ok("sidt [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x01, 0x10};
        asm_ok("lgdt [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x01, 0x18};
        asm_ok("lidt [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x01, 0x00};
        asm_ok("sgdt tword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x01, 0x38};
        asm_ok("invlpg [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x01, 0x38};
        asm_ok("invlpg byte [rax]\n", w, sizeof w);
    }
    asm_fail("sgdt rax\n");
    asm_fail("sgdt qword [rax]\n");
    asm_fail("invlpg word [rax]\n");

    /* 描述符类指令：操作数宽度必须由 0x66 表达（ADR-0011 / TC-008）。
     * bits 64 默认 32 位，故 16 位寄存器目的要发 66；内存形式由操作码
     * 固定为 r/m16，不发 66。 */
    {
        const unsigned char w[] = {0x66, 0x0F, 0x00, 0xC0};
        asm_ok("sldt ax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x00, 0xC0};
        asm_ok("sldt eax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x0F, 0x00, 0xC0};
        asm_ok("sldt rax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x00, 0xC8};
        asm_ok("str ax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x00, 0xC8};
        asm_ok("str eax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x00, 0xD0};
        asm_ok("lldt ax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x00, 0xD8};
        asm_ok("ltr ax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x00, 0xE0};
        asm_ok("verr ax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x00, 0xE8};
        asm_ok("verw ax\n", w, sizeof w);
    }
    {
        /* smsw ax 刻意与 NASM 3.02 不同：NASM 漏发 66，编出的是
         * smsw eax（ADR-0011 决策 3）。 */
        const unsigned char w[] = {0x66, 0x0F, 0x01, 0xE0};
        asm_ok("smsw ax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x01, 0xE0};
        asm_ok("smsw eax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x0F, 0x01, 0xE0};
        asm_ok("smsw rax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x01, 0xF0};
        asm_ok("lmsw ax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x00, 0x00};
        asm_ok("sldt word [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x00, 0x08};
        asm_ok("str word [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x01, 0x20};
        asm_ok("smsw word [rax]\n", w, sizeof w);
    }
    /* bits 16：默认 16 位，16 位形式不发 66，32 位形式反过来要发 66。 */
    {
        const unsigned char w[] = {0x0F, 0x00, 0xC0};
        asm_ok("bits 16\nsldt ax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x00, 0xC8};
        asm_ok("bits 16\nstr ax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x01, 0xE0};
        asm_ok("bits 16\nsmsw ax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x00, 0xC0};
        asm_ok("bits 16\nsldt eax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x00, 0xC8};
        asm_ok("bits 16\nstr eax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x01, 0xE0};
        asm_ok("bits 16\nsmsw eax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x00, 0xD0};
        asm_ok("bits 16\nlldt ax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x01, 0xF0};
        asm_ok("bits 16\nlmsw ax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x00, 0x07};
        asm_ok("bits 16\nsldt word [bx]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x00, 0x0F};
        asm_ok("bits 16\nstr word [bx]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x01, 0x27};
        asm_ok("bits 16\nsmsw word [bx]\n", w, sizeof w);
    }
    asm_fail("lldt eax\n");
    asm_fail("lmsw eax\n");
    asm_fail("smsw al\n");
    asm_fail("sldt dword [rax]\n");
    /* bits 16 没有 64 位操作数形式：必须报错，不能静默编成 16 位形式。 */
    asm_fail("bits 16\nsldt rax\n");
    asm_fail("bits 16\nstr rax\n");
    asm_fail("bits 16\nsmsw rax\n");

    /* cpu 能力：新增扩展指令 */
    {
        const unsigned char w[] = {0xF3, 0x0F, 0xB8, 0xC3};
        asm_ok("cpu nehalem\npopcnt eax, ebx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x48, 0x0F, 0xBC, 0xC3};
        asm_ok("cpu haswell\ntzcnt rax, rbx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0x0F, 0x38, 0xF1, 0xC3};
        asm_ok("cpu sse4.2\ncrc32 eax, ebx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x38, 0xF0, 0x00};
        asm_ok("cpu movbe\nmovbe eax, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xC7, 0xF0};
        asm_ok("cpu ivybridge\nrdrand eax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xC7, 0xF8};
        asm_ok("cpu broadwell\nrdseed eax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x01, 0xEE};
        asm_ok("cpu tigerlake\nrdpkru\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x01, 0xEE};
        asm_ok("cpu skylake-avx512\nrdpkru\n", w, sizeof w);
    }
    asm_fail("cpu sse4.2\npopcnt eax, ebx\n");
    asm_fail("cpu ivybridge\ntzcnt eax, ebx\n");
    asm_fail("cpu sse4.1\ncrc32 eax, ebx\n");
    asm_fail("cpu popcnt\nmovbe eax, [rax]\n");
    asm_fail("cpu sandybridge\nrdrand eax\n");
    asm_fail("cpu haswell\nrdseed eax\n");
    asm_fail("cpu broadwell\nrdpkru\n");
    asm_fail("cpu skylake\nrdpkru\n");
    asm_fail("cpu icelake\nrdpkru\n");
    asm_fail("cpu zen4\nrdpkru\n");

    /* ---------------- SSE3 ---------------- */

    {
        const unsigned char w[] = {0xF2, 0x0F, 0xD0, 0xC1};
        asm_ok("addsubps xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xD0, 0xC1};
        asm_ok("addsubpd xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0x0F, 0x7C, 0xC1};
        asm_ok("haddps xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x7C, 0xC1};
        asm_ok("haddpd xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0x0F, 0x7D, 0xC1};
        asm_ok("hsubps xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x7D, 0xC1};
        asm_ok("hsubpd xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x0F, 0x12, 0xC1};
        asm_ok("movsldup xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x0F, 0x16, 0xC1};
        asm_ok("movshdup xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0x0F, 0x12, 0xC1};
        asm_ok("movddup xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0x0F, 0x12, 0x00};
        asm_ok("movddup xmm0, qword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0x0F, 0xF0, 0x00};
        asm_ok("lddqu xmm0, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDB, 0x08};
        asm_ok("fisttp dword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDF, 0x08};
        asm_ok("fisttp word [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDD, 0x08};
        asm_ok("fisttp qword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x01, 0xC8};
        asm_ok("monitor\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x01, 0xC9};
        asm_ok("mwait\n", w, sizeof w);
    }
    asm_fail("cpu sse2\nmonitor\n"); /* monitor/mwait 需要 SSE3 */
    asm_fail("cpu sse2\nmwait\n");
    asm_fail("lddqu xmm0, xmm1\n");
    asm_fail("lddqu xmm0, qword [rax]\n");
    asm_fail("fisttp [rax]\n");
    asm_fail("addsubps xmm0, eax\n");

    /* ---------------- SSSE3 ---------------- */

    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x00, 0xC1};
        asm_ok("pshufb xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x00, 0x00};
        asm_ok("pshufb xmm0, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x01, 0xC1};
        asm_ok("phaddw xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x02, 0xC1};
        asm_ok("phaddd xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x03, 0xC1};
        asm_ok("phaddsw xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x04, 0xC1};
        asm_ok("pmaddubsw xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x05, 0xC1};
        asm_ok("phsubw xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x06, 0xC1};
        asm_ok("phsubd xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x07, 0xC1};
        asm_ok("phsubsw xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x08, 0xC1};
        asm_ok("psignb xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x09, 0xC1};
        asm_ok("psignw xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x0A, 0xC1};
        asm_ok("psignd xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x0B, 0xC1};
        asm_ok("pmulhrsw xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x1C, 0xC1};
        asm_ok("pabsb xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x1D, 0xC1};
        asm_ok("pabsw xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x1E, 0xC1};
        asm_ok("pabsd xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x0F, 0xC1, 0x05};
        asm_ok("palignr xmm0, xmm1, 5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x0F, 0x00, 0x07};
        asm_ok("palignr xmm0, [rax], 7\n", w, sizeof w);
    }
    asm_fail("pshufb xmm0, eax\n");
    asm_fail("pshufb eax, xmm1\n");
    asm_fail("palignr xmm0, xmm1\n");
    asm_fail("palignr xmm0, xmm1, 256\n");

    /* ---------------- SSE4.1 ---------------- */

    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x0C, 0xC1, 0x03};
        asm_ok("blendps xmm0, xmm1, 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x0D, 0xC1, 0x02};
        asm_ok("blendpd xmm0, xmm1, 2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x0E, 0xC1, 0x0F};
        asm_ok("pblendw xmm0, xmm1, 0x0F\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x14, 0xC1};
        asm_ok("blendvps xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x15, 0xC1};
        asm_ok("blendvpd xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x10, 0xC1};
        asm_ok("pblendvb xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x40, 0xC1, 0x0F};
        asm_ok("dpps xmm0, xmm1, 0x0F\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x41, 0xC1, 0x01};
        asm_ok("dppd xmm0, xmm1, 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x42, 0xC1, 0x00};
        asm_ok("mpsadbw xmm0, xmm1, 0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x08, 0xC1, 0x02};
        asm_ok("roundps xmm0, xmm1, 2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x09, 0xC1, 0x01};
        asm_ok("roundpd xmm0, xmm1, 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x17, 0xC1};
        asm_ok("ptest xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x2A, 0x00};
        asm_ok("movntdqa xmm0, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x2B, 0xC1};
        asm_ok("packusdw xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x29, 0xC1};
        asm_ok("pcmpeqq xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x28, 0xC1};
        asm_ok("pmuldq xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x40, 0xC1};
        asm_ok("pmulld xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x41, 0xC1};
        asm_ok("phminposuw xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x38, 0xC1};
        asm_ok("pminsb xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x39, 0xC1};
        asm_ok("pminsd xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x3A, 0xC1};
        asm_ok("pminuw xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x3B, 0xC1};
        asm_ok("pminud xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x3C, 0xC1};
        asm_ok("pmaxsb xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x3D, 0xC1};
        asm_ok("pmaxsd xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x3E, 0xC1};
        asm_ok("pmaxuw xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x3F, 0xC1};
        asm_ok("pmaxud xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x20, 0xC1};
        asm_ok("pmovsxbw xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x30, 0x00};
        asm_ok("pmovzxbw xmm0, qword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x31, 0x00};
        asm_ok("pmovzxbd xmm0, dword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x32, 0x00};
        asm_ok("pmovzxbq xmm0, word [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x21, 0xC1, 0x10};
        asm_ok("insertps xmm0, xmm1, 0x10\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x21, 0x00, 0x00};
        asm_ok("insertps xmm0, dword [rax], 0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x17, 0xC8, 0x00};
        asm_ok("extractps eax, xmm1, 0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x17, 0x08, 0x03};
        asm_ok("extractps dword [rax], xmm1, 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x14, 0xC8, 0x00};
        asm_ok("pextrb eax, xmm1, 0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x14, 0xC9, 0x01};
        asm_ok("pextrb ecx, xmm1, 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x16, 0xC8, 0x00};
        asm_ok("pextrd eax, xmm1, 0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x48, 0x0F, 0x3A, 0x16, 0xC8, 0x02};
        asm_ok("pextrq rax, xmm1, 2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x20, 0xC0, 0x00};
        asm_ok("pinsrb xmm0, eax, 0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x20, 0x00, 0x01};
        asm_ok("pinsrb xmm0, byte [rax], 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x22, 0xC0, 0x00};
        asm_ok("pinsrd xmm0, eax, 0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x48, 0x0F, 0x3A, 0x22, 0xC0, 0x01};
        asm_ok("pinsrq xmm0, rax, 1\n", w, sizeof w);
    }
    /* 提取到内存（m8/m32/m64）与省略宽度前缀 */
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x14, 0x08, 0x03};
        asm_ok("pextrb byte [rax], xmm1, 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x14, 0x08, 0x00};
        asm_ok("pextrb [rax], xmm1, 0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x16, 0x08, 0x00};
        asm_ok("pextrd dword [rax], xmm1, 0\n", w, sizeof w);
    }
    /* 插入自内存，以及 xmm8-r15 的 REX.R/B 组合 */
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x22, 0x00, 0x02};
        asm_ok("pinsrd xmm0, dword [rax], 2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x4D, 0x0F, 0x3A, 0x16, 0x08, 0x01};
        asm_ok("pextrq [r8], xmm9, 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x4D, 0x0F, 0x3A, 0x22, 0x08, 0x00};
        asm_ok("pinsrq xmm9, [r8], 0\n", w, sizeof w);
    }
    asm_fail("movntdqa xmm0, xmm1\n");
    asm_fail("pmovzxbw xmm0, dword [rax]\n");
    asm_fail("extractps rax, xmm1, 0\n");
    asm_fail("pextrb al, xmm1, 0\n");
    asm_fail("pextrq eax, xmm1, 0\n");
    asm_fail("pextrq dword [rax], xmm1, 0\n"); /* 内存宽度必须为 64 位 */
    asm_fail("pinsrb xmm0, al, 0\n");
    asm_fail("pinsrd xmm0, al, 0\n");
    asm_fail("ptest xmm0, xmm1, 0\n");

    /* ---------------- SSE4.2 ---------------- */

    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x63, 0xC1, 0x00};
        asm_ok("pcmpistri xmm0, xmm1, 0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x62, 0xC1, 0x0C};
        asm_ok("pcmpistrm xmm0, xmm1, 0x0C\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x61, 0xC1, 0x01};
        asm_ok("pcmpestri xmm0, xmm1, 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x60, 0x00, 0x00};
        asm_ok("pcmpestrm xmm0, [rax], 0\n", w, sizeof w);
    }
    asm_fail("pcmpistri xmm0, eax, 0\n");
    asm_fail("pcmpistri xmm0, xmm1\n");

    /* cpu 能力：SSE3/SSSE3/SSE4 扩展指令 */
    {
        const unsigned char w[] = {0xF2, 0x0F, 0xD0, 0xC1};
        asm_ok("cpu sse3\naddsubps xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x00, 0xC1};
        asm_ok("cpu ssse3\npshufb xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x08, 0xC1, 0x02};
        asm_ok("cpu sse4.1\nroundps xmm0, xmm1, 2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x63, 0xC1, 0x00};
        asm_ok("cpu sse4.2\npcmpistri xmm0, xmm1, 0\n", w, sizeof w);
    }
    asm_fail("cpu sse2\naddsubps xmm0, xmm1\n");
    asm_fail("cpu sse2\npshufb xmm0, xmm1\n");
    asm_fail("cpu sse3\npalignr xmm0, xmm1, 0\n");
    asm_fail("cpu ssse3\nblendps xmm0, xmm1, 0\n");
    asm_fail("cpu ssse3\nptest xmm0, xmm1\n");
    asm_fail("cpu sse4.1\npcmpistri xmm0, xmm1, 0\n");

    /* ---------------- AVX（VEX 浮点/传送子集）---------------- */

    {
        const unsigned char w[] = {0xC5, 0xF4, 0x58, 0xC2};
        asm_ok("vaddps ymm0, ymm1, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xDB, 0x5C, 0xDD};
        asm_ok("vsubsd xmm3, xmm4, xmm5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFC, 0x51, 0xD3};
        asm_ok("vsqrtps ymm2, ymm3\n", w, sizeof w);
    }
    /* 高寄存器与 0F38/0F3A 映射强制 3 字节 VEX */
    {
        const unsigned char w[] = {0xC4, 0x41, 0x31, 0x5E, 0xC2};
        asm_ok("vdivpd xmm8, xmm9, xmm10\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0x33, 0x58, 0x00};
        asm_ok("vaddsd xmm8, xmm9, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xDD, 0x57, 0xDD};
        asm_ok("vxorpd ymm3, ymm4, ymm5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF7, 0x7C, 0xC2};
        asm_ok("vhaddps ymm0, ymm1, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xEA, 0x51, 0xCB};
        asm_ok("vsqrtss xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    /* 传送：寄存器/内存、装载/存储 */
    {
        const unsigned char w[] = {0xC5, 0xFC, 0x28, 0xE5};
        asm_ok("vmovaps ymm4, ymm5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFC, 0x29, 0x30};
        asm_ok("vmovaps [rax], ymm6\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFC, 0x10, 0x43, 0x08};
        asm_ok("vmovups ymm0, [rbx+8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF8, 0x11, 0x08};
        asm_ok("vmovups [rax], xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFD, 0x6F, 0xC1};
        asm_ok("vmovdqa ymm0, ymm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFE, 0x6F, 0x10};
        asm_ok("vmovdqu ymm2, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFA, 0x10, 0x08};
        asm_ok("vmovss xmm1, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFB, 0x11, 0x10};
        asm_ok("vmovsd [rax], xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xEA, 0x10, 0xCB};
        asm_ok("vmovss xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    /* vmovss/vmovsd：两操作数寄存器与内存都可编码（TC-288：寄存器形式
     * 走 NDD，vvvv=目的）；三操作数 merge 只接受寄存器。 */
    {
        const unsigned char w[] = {0xC5, 0xF2, 0x10, 0xCA};
        asm_ok("vmovss xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF3, 0x10, 0xCA};
        asm_ok("vmovsd xmm1, xmm2\n", w, sizeof w);
    }
    asm_fail("vmovss xmm1, xmm2, [rax]\n");
    asm_fail("vmovsd xmm1, xmm2, [rax]\n");
    {
        const unsigned char w[] = {0xC5, 0xFB, 0x12, 0xCA};
        asm_ok("vmovddup xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF9, 0x6E, 0xC0};
        asm_ok("vmovd xmm0, eax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF9, 0x7E, 0xC8};
        asm_ok("vmovd eax, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xF9, 0x6E, 0xC0};
        asm_ok("vmovq xmm0, rax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xF9, 0x7E, 0xC8};
        asm_ok("vmovq rax, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFA, 0x11, 0x08};
        asm_ok("vmovss [rax], xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF9, 0x6E, 0x00};
        asm_ok("vmovd xmm0, dword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF9, 0x7E, 0x08};
        asm_ok("vmovd [rax], xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFA, 0x7E, 0x00};
        asm_ok("vmovq xmm0, qword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF9, 0xD6, 0x08};
        asm_ok("vmovq [rax], xmm1\n", w, sizeof w);
    }
    /* vmovq 的内存形式走 WIG 编码（VEX2、无 W 位），与 GPR 形式分属不同
     * 数据行——GPR 那条必须 W1，只能是 VEX3（ADR-0042）。 */
    {
        const unsigned char w[] = {0xC5, 0xFA, 0x7E, 0x00};
        asm_ok("vmovq xmm0, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFA, 0x7E, 0x40, 0x08};
        asm_ok("vmovq xmm0, [rax+8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0x79, 0xD6, 0x4C, 0x58, 0x08};
        asm_ok("vmovq [rax+rbx*2+8], xmm9\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0x7A, 0x7E, 0x00};
        asm_ok("vmovq xmm8, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0x79, 0xD6, 0x00};
        asm_ok("vmovq [rax], xmm8\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFA, 0x7E, 0x00};
        asm_ok("bits 32\nvmovq xmm0, [eax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF9, 0xD6, 0x00};
        asm_ok("bits 32\nvmovq [eax], xmm0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFA, 0x7E, 0x07};
        asm_ok("bits 16\nvmovq xmm0, [bx]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFD, 0xE7, 0x08};
        asm_ok("vmovntdq [rax], ymm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFC, 0x2B, 0x20};
        asm_ok("vmovntps [rax], ymm4\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFF, 0xF0, 0x18};
        asm_ok("vlddqu ymm3, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFC, 0x50, 0xCA};
        asm_ok("vmovmskps ecx, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF8, 0x77};
        asm_ok("vzeroupper\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFC, 0x77};
        asm_ok("vzeroall\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x7D, 0x18, 0x00};
        asm_ok("vbroadcastss ymm0, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x7D, 0x19, 0xCA};
        asm_ok("vbroadcastsd ymm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x75, 0x18, 0xC2, 0x01};
        asm_ok("vinsertf128 ymm0, ymm1, xmm2, 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x7D, 0x19, 0xC8, 0x00};
        asm_ok("vextractf128 xmm0, ymm1, 0\n", w, sizeof w);
    }
    /* 128 位形式：L=0 且广播源为 xmm/m32 */
    {
        const unsigned char w[] = {0xC5, 0xFB, 0xF0, 0x08};
        asm_ok("vlddqu xmm1, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF9, 0x50, 0xC0};
        asm_ok("vmovmskpd eax, xmm0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x79, 0x18, 0x00};
        asm_ok("vbroadcastss xmm0, [rax]\n", w, sizeof w);
    }

    /* AVX 错误路径 */
    asm_fail("vaddps ymm0, xmm1, ymm2\n");
    asm_fail("vaddps xmm0, xmm1, ymm2\n");
    asm_fail("vaddps ymm0, ymm1\n");
    asm_fail("vsqrtss ymm0, ymm1, ymm2\n");
    asm_fail("vmovaps ymm0, dword [rax]\n");
    asm_fail("vmovaps ymm0, oword [rax]\n");
    asm_fail("vmovaps xmm0, dword [rax]\n");
    asm_fail("vmovq xmm0, eax\n");
    asm_fail("vmovd xmm0, rax\n");
    asm_fail("vmovddup [rax], xmm0\n");
    asm_fail("vbroadcastsd xmm0, xmm1\n");
    asm_fail("vlddqu ymm0, ymm1\n");   /* 仅内存源 */
    asm_fail("vmovmskps ax, xmm0\n");  /* 目标必须 32 位通用寄存器 */
    asm_fail("vinsertf128 xmm0, ymm1, xmm2, 0\n");
    asm_fail("vextractf128 ymm0, ymm1, 0\n");
    asm_fail("vmovss xmm0, xmm1, ymm2\n");
    asm_fail("vzeroupper eax\n");
    /* ymm 不是通用寄存器，不能参与整数指令或地址计算 */
    asm_fail("mov rax, [ymm0]\n");
    asm_fail("mov ymm0, rax\n");
    asm_fail("push ymm0\n");

    /* ---------------- AVX2（打包整数子集）---------------- */

    {
        const unsigned char w[] = {0xC5, 0xF5, 0xFE, 0xC2};
        asm_ok("vpaddd ymm0, ymm1, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xD9, 0xDB, 0xDD};
        asm_ok("vpand xmm3, xmm4, xmm5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0x41, 0x35, 0xEF, 0xC2};
        asm_ok("vpxor ymm8, ymm9, ymm10\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF5, 0xFC, 0x03};
        asm_ok("vpaddb ymm0, ymm1, [rbx]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF1, 0x76, 0xC2};
        asm_ok("vpcmpeqd xmm0, xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF5, 0x67, 0xC2};
        asm_ok("vpackuswb ymm0, ymm1, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x6D, 0x40, 0xCB};
        asm_ok("vpmulld ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x75, 0x00, 0xC2};
        asm_ok("vpshufb ymm0, ymm1, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFD, 0x70, 0xC1, 0x1B};
        asm_ok("vpshufd ymm0, ymm1, 0x1B\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xED, 0x72, 0xF3, 0x04};
        asm_ok("vpslld ymm2, ymm3, 4\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFD, 0x73, 0xD9, 0x08};
        asm_ok("vpsrldq ymm0, ymm1, 8\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF1, 0xF1, 0xC2};
        asm_ok("vpsllw xmm0, xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xE1, 0xE1, 0xD4};
        asm_ok("vpsraw xmm2, xmm3, xmm4\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF5, 0xF2, 0xC2};
        asm_ok("vpslld ymm0, ymm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x7D, 0x30, 0xC1};
        asm_ok("vpmovzxbw ymm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x79, 0x31, 0x00};
        asm_ok("vpmovzxbd xmm0, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x7D, 0x1C, 0xCA};
        asm_ok("vpabsb ymm1, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x7D, 0x17, 0xC1};
        asm_ok("vptest ymm0, ymm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x75, 0x38, 0xC2, 0x00};
        asm_ok("cpu haswell\nvinserti128 ymm0, ymm1, xmm2, 0\n", w,
               sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x7D, 0x39, 0x08, 0x00};
        asm_ok("cpu haswell\nvextracti128 [rax], ymm1, 0\n", w, sizeof w);
    }

    {
        const unsigned char w[] = {0xC4, 0xE2, 0x7D, 0x19, 0x00};
        asm_ok("vbroadcastsd ymm0, qword [rax]\n", w, sizeof w);
    }

    /* 迁移族补充：VEX_INT2 / VEX_PMOV / VEX_SHUF / VEX_SHIFT 形式 */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x79, 0x1C, 0xCA};
        asm_ok("vpabsb xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x79, 0x1C, 0x00};
        asm_ok("vpabsb xmm0, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x79, 0x1E, 0x1B};
        asm_ok("vpabsd xmm3, [rbx]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x79, 0x17, 0xC1};
        asm_ok("vptest xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x79, 0x0E, 0xC1};
        asm_ok("cpu avx\nvtestps xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x7D, 0x0F, 0xCA};
        asm_ok("cpu avx\nvtestpd ymm1, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x79, 0x20, 0xCA};
        asm_ok("vpmovsxbw xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x7D, 0x20, 0xCA};
        asm_ok("vpmovsxbw ymm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x79, 0x20, 0x00};
        asm_ok("vpmovsxbw xmm0, qword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x79, 0x23, 0x03};
        asm_ok("vpmovsxwd xmm0, [rbx]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x79, 0x35, 0xCA};
        asm_ok("vpmovzxdq xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x7D, 0x35, 0x00};
        asm_ok("vpmovzxdq ymm0, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF9, 0x70, 0xD3, 0x05};
        asm_ok("vpshufd xmm2, xmm3, 5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFB, 0x70, 0xCA, 0x03};
        asm_ok("vpshuflw xmm1, xmm2, 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFA, 0x70, 0xCA, 0x03};
        asm_ok("vpshufhw xmm1, xmm2, 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFD, 0x70, 0x00, 0x1B};
        asm_ok("vpshufd ymm0, [rax], 0x1B\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xE9, 0xF1, 0xCB};
        asm_ok("vpsllw xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF1, 0x71, 0xF2, 0x03};
        asm_ok("vpsllw xmm1, xmm2, 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xED, 0xF1, 0x08};
        asm_ok("vpsllw ymm1, ymm2, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF5, 0x72, 0xF2, 0x04};
        asm_ok("vpslld ymm1, ymm2, 4\n", w, sizeof w);
    }
    /* 立即数移位的内存源：VEX 形式只有寄存器源，但 128/256/512 位的内存源
     * 由 EVEX 形式接住（SDM：`VPSLLD zmm1{k1}{z}, zmm2/m512/m32bcst, imm8`
     * 属 FVI 类，EVEX.vvvv 作目的、ModRM.rm 可读内存）。期望字节取自 NASM。 */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x28, 0x72, 0x33, 0x04};
        asm_ok("vpslld ymm2, [rbx], 4\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7D, 0x08, 0x71, 0x30, 0x03};
        asm_ok("vpsllw xmm0, [rax], 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x75, 0x08, 0x73, 0x18, 0x01};
        asm_ok("vpsrldq xmm1, [rax], 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF1, 0x73, 0xFA, 0x07};
        asm_ok("vpslldq xmm1, xmm2, 7\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xE1, 0x73, 0xDC, 0x01};
        asm_ok("vpsrldq xmm3, xmm4, 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF1, 0x71, 0xE2, 0x05};
        asm_ok("vpsraw xmm1, xmm2, 5\n", w, sizeof w);
    }

    /* AVX2 错误路径 */
    asm_fail("vpaddd ymm0, ymm1\n");
    asm_fail("vpaddd ymm0, xmm1, ymm2\n");
    asm_fail("vpand xmm0, xmm1, dword [rax]\n");
    asm_fail("vpshufd ymm0, ymm1, 256\n");
    asm_fail("vpslld ymm0, ymm1\n");
    asm_fail("vinserti128 xmm0, ymm1, xmm2, 0\n");
    /* 迁移族补充：形式匹配与值域 */
    asm_fail("vpabsb xmm0, ymm1\n");             /* 共享宽度不一致 */
    asm_fail("vpmovsxbw xmm0, ymm1\n");          /* xmm 形式源须为 xmm/m64 */
    asm_fail("vpmovsxbw xmm0, word [rax]\n");    /* 显式宽度须为 m64 */
    asm_fail("vpmovzxdq xmm0, xmm1, xmm2\n");    /* 操作数数量不符 */
    asm_fail("vpshufd xmm0, ymm1, 0\n");         /* 共享宽度不一致 */
    asm_fail("vpshuflw xmm0, xmm1\n");           /* 缺少 imm8 */
    asm_fail("vpshufhw xmm0, xmm1, 256\n");      /* imm8 值域 */
    asm_fail("vpsllw xmm0, 3\n");                /* 缺少操作数 */
    asm_fail("vpsllw xmm0, ymm1, xmm2\n");       /* 共享宽度不一致 */
    asm_fail("vpsllw xmm0, xmm1, 256\n");        /* imm8 值域 */
    asm_fail("vpsllw xmm0, xmm1, byte [rax]\n"); /* 计数内存须为 m128 */
    asm_fail("vpslldq xmm0, xmm1, xmm2\n");      /* dq 族仅 imm8 形式 */

    /* cpu 能力：AVX 与 AVX2 分离 */
    {
        const unsigned char w[] = {0xC5, 0xF4, 0x58, 0xC2};
        asm_ok("cpu avx\nvaddps ymm0, ymm1, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF5, 0xFE, 0xC2};
        asm_ok("cpu haswell\nvpaddd ymm0, ymm1, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF4, 0x58, 0xC2};
        asm_ok("cpu avx\ncpu all\nvaddps ymm0, ymm1, ymm2\n", w, sizeof w);
    }
    asm_fail("cpu sse2\nvaddps ymm0, ymm1, ymm2\n");
    asm_fail("cpu avx\nvpaddd ymm0, ymm1, ymm2\n");
    asm_fail("cpu sse4.2\nvzeroupper\n");
    /* 迁移族的 cpu 门控 */
    asm_fail("cpu sse2\nvpshufd xmm0, xmm1, 0\n"); /* vpshufd 需要 AVX2 */
    asm_fail("cpu avx\nvpabsb xmm0, xmm1\n");      /* vpabsb 需要 AVX2 */
    asm_fail("cpu sse2\nvtestps xmm0, xmm1\n");    /* vtestps 需要 AVX */

    /* ---------------- AVX 转换/比较/洗牌/排列/掩码传送 ---------------- */

    /* 转换：标量浮点互转 */
    {
        const unsigned char w[] = {0xC5, 0xF2, 0x5A, 0xC2};
        asm_ok("vcvtss2sd xmm0, xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xDB, 0x5A, 0xDD};
        asm_ok("vcvtsd2ss xmm3, xmm4, xmm5\n", w, sizeof w);
    }
    /* 转换：扩宽（目标决定 l，内存源为半宽） */
    {
        const unsigned char w[] = {0xC5, 0xFC, 0x5A, 0xD3};
        asm_ok("vcvtps2pd ymm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFC, 0x5A, 0x00};
        asm_ok("vcvtps2pd ymm0, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF8, 0x5A, 0x00};
        asm_ok("vcvtps2pd xmm0, qword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFE, 0xE6, 0xC1};
        asm_ok("vcvtdq2pd ymm0, xmm1\n", w, sizeof w);
    }
    /* 转换：收窄（目标恒 xmm，l 随源） */
    {
        const unsigned char w[] = {0xC5, 0xFD, 0x5A, 0xC1};
        asm_ok("vcvtpd2ps xmm0, ymm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF9, 0x5A, 0xC1};
        asm_ok("vcvtpd2ps xmm0, xmm1\n", w, sizeof w);
    }
    /* 收窄内存源：裸内存按 256 位处理 */
    {
        /* 无宽度前缀的内存默认 128 位源（VEX.L0，与 NASM 一致） */
        const unsigned char w[] = {0xC5, 0xF9, 0x5A, 0x00};
        asm_ok("vcvtpd2ps xmm0, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFF, 0xE6, 0xC1};
        asm_ok("vcvtpd2dq xmm0, ymm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF9, 0xE6, 0xC1};
        asm_ok("vcvttpd2dq xmm0, xmm1\n", w, sizeof w);
    }
    /* 转换：同宽 */
    {
        const unsigned char w[] = {0xC5, 0xFC, 0x5B, 0xC1};
        asm_ok("vcvtdq2ps ymm0, ymm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF9, 0x5B, 0x00};
        asm_ok("vcvtps2dq xmm0, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFA, 0x5B, 0xC1};
        asm_ok("vcvttps2dq xmm0, xmm1\n", w, sizeof w);
    }
    /* 转换：浮点转整数（W 位随目标宽度） */
    {
        const unsigned char w[] = {0xC5, 0xFA, 0x2D, 0xC1};
        asm_ok("vcvtss2si eax, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xFA, 0x2D, 0xC1};
        asm_ok("vcvtss2si rax, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFA, 0x2C, 0x08};
        asm_ok("vcvttss2si ecx, dword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xFB, 0x2D, 0xD2};
        asm_ok("vcvtsd2si rdx, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFB, 0x2C, 0x00};
        asm_ok("vcvttsd2si eax, qword [rax]\n", w, sizeof w);
    }
    /* 转换：整数转浮点（W 位随整数源宽度，内存源必须写宽度前缀） */
    {
        const unsigned char w[] = {0xC5, 0xF2, 0x2A, 0xC0};
        asm_ok("vcvtsi2ss xmm0, xmm1, eax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xF2, 0x2A, 0xC0};
        asm_ok("vcvtsi2ss xmm0, xmm1, rax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF3, 0x2A, 0x00};
        asm_ok("vcvtsi2sd xmm0, xmm1, dword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xF3, 0x2A, 0x00};
        asm_ok("vcvtsi2sd xmm0, xmm1, qword [rax]\n", w, sizeof w);
    }
    /* 标量比较 */
    {
        const unsigned char w[] = {0xC5, 0xF8, 0x2F, 0xC1};
        asm_ok("vcomiss xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF8, 0x2E, 0x00};
        asm_ok("vucomiss xmm0, dword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF9, 0x2F, 0xC1};
        asm_ok("vcomisd xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF9, 0x2E, 0x1B};
        asm_ok("vucomisd xmm3, qword [rbx]\n", w, sizeof w);
    }
    /* 打包/标量比较（带 imm8 谓词） */
    {
        const unsigned char w[] = {0xC5, 0xF4, 0xC2, 0xC2, 0x00};
        asm_ok("vcmpps ymm0, ymm1, ymm2, 0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF1, 0xC2, 0xC2, 0x05};
        asm_ok("vcmppd xmm0, xmm1, xmm2, 5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xEA, 0xC2, 0x08, 0x07};
        asm_ok("vcmpss xmm1, xmm2, dword [rax], 7\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF3, 0xC2, 0x00, 0x00};
        asm_ok("vcmpsd xmm0, xmm1, qword [rax], 0\n", w, sizeof w);
    }
    /* 洗牌与解包 */
    {
        const unsigned char w[] = {0xC5, 0xF4, 0xC6, 0xC2, 0x1B};
        asm_ok("vshufps ymm0, ymm1, ymm2, 0x1B\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF1, 0xC6, 0x00, 0x02};
        asm_ok("vshufpd xmm0, xmm1, [rax], 2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF4, 0x14, 0xC2};
        asm_ok("vunpcklps ymm0, ymm1, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF0, 0x15, 0xC2};
        asm_ok("vunpckhps xmm0, xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF5, 0x14, 0x00};
        asm_ok("vunpcklpd ymm0, ymm1, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF1, 0x15, 0xC2};
        asm_ok("vunpckhpd xmm0, xmm1, xmm2\n", w, sizeof w);
    }
    /* vtestps/vtestpd */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x7D, 0x0E, 0xC1};
        asm_ok("vtestps ymm0, ymm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x79, 0x0F, 0x00};
        asm_ok("vtestpd xmm0, [rax]\n", w, sizeof w);
    }
    /* 排列 */
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x75, 0x06, 0xC2, 0x01};
        asm_ok("vperm2f128 ymm0, ymm1, ymm2, 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x75, 0x46, 0x00, 0x00};
        asm_ok("vperm2i128 ymm0, ymm1, [rax], 0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x79, 0x04, 0xC1, 0x1B};
        asm_ok("vpermilps xmm0, xmm1, 0x1B\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x7D, 0x05, 0xCA, 0x03};
        asm_ok("vpermilpd ymm1, ymm2, 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x7D, 0x04, 0x13, 0x00};
        asm_ok("vpermilps ymm2, [rbx], 0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x75, 0x0C, 0xC2};
        asm_ok("vpermilps ymm0, ymm1, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x71, 0x0D, 0xC2};
        asm_ok("vpermilpd xmm0, xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x75, 0x16, 0xC2};
        asm_ok("vpermps ymm0, ymm1, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x75, 0x36, 0x00};
        asm_ok("vpermd ymm0, ymm1, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0xFD, 0x00, 0xC1, 0x1B};
        asm_ok("vpermq ymm0, ymm1, 0x1B\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0xFD, 0x01, 0x13, 0x01};
        asm_ok("vpermpd ymm2, [rbx], 1\n", w, sizeof w);
    }
    /* 高寄存器强制 3 字节 VEX 且 W=1 */
    {
        const unsigned char w[] = {0xC4, 0x43, 0xFD, 0x00, 0xC1, 0x1B};
        asm_ok("vpermq ymm8, ymm9, 0x1B\n", w, sizeof w);
    }
    /* 掩码传送：装载与存储 */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x75, 0x2C, 0x00};
        asm_ok("vmaskmovps ymm0, ymm1, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x75, 0x2E, 0x10};
        asm_ok("vmaskmovps [rax], ymm1, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0x2D, 0x08};
        asm_ok("vmaskmovpd xmm1, xmm2, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x71, 0x2F, 0x10};
        asm_ok("vmaskmovpd [rax], xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x75, 0x8C, 0x00};
        asm_ok("vpmaskmovd ymm0, ymm1, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xF5, 0x8C, 0x00};
        asm_ok("vpmaskmovq ymm0, ymm1, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xF5, 0x8E, 0x10};
        asm_ok("vpmaskmovq [rax], ymm1, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x71, 0x8E, 0x10};
        asm_ok("vpmaskmovd [rax], xmm1, xmm2\n", w, sizeof w);
    }

    /* AVX 浮点补齐错误路径 */
    asm_fail("vcvtps2pd ymm0, ymm1\n");        /* 源必须 xmm/内存 */
    asm_fail("vcvtps2pd ymm0, qword [rax]\n"); /* l=1 时内存为 128 位 */
    asm_fail("vcvtpd2ps ymm0, ymm1\n");        /* 目标必须 xmm */
    asm_fail("vcvtpd2ps xmm0, qword [rax]\n"); /* 内存无 128/256 位前缀 */
    asm_fail("vcvtdq2ps ymm0, xmm1\n");        /* 同宽转换宽度不一致 */
    asm_fail("vcvtss2si xmm0, xmm1\n");        /* 目标必须通用寄存器 */
    asm_fail("vcvtss2si eax, ymm1\n");         /* 源必须 xmm */
    asm_fail("vcvtss2si ax, xmm1\n");          /* 目标宽度 32/64 位 */
    asm_fail("vcvtsi2ss xmm0, xmm1, [rax]\n"); /* 内存源必须写宽度前缀 */
    asm_fail("vcvtsi2ss xmm0, xmm1, word [rax]\n");
    asm_fail("vcvtsi2ss xmm0, xmm1, xmm2\n");  /* 整数源不能是向量寄存器 */
    asm_fail("vcvtsi2sd ymm0, xmm1, eax\n");   /* 目标必须 xmm */
    asm_fail("vcomiss ymm0, ymm1\n");          /* 标量比较仅 xmm */
    asm_fail("vcomiss xmm0\n");
    asm_fail("vcmpps ymm0, ymm1, ymm2\n");     /* 缺 imm8 */
    asm_fail("vcmpps ymm0, ymm1, ymm2, 256\n");
    asm_fail("vcmppd xmm0, xmm1, ymm2, 0\n");  /* 宽度不一致 */
    asm_fail("vshufps xmm0, xmm1, 1\n");       /* 缺第二源 */
    asm_fail("vunpcklps ymm0, ymm1, xmm2\n");
    asm_fail("vperm2f128 xmm0, xmm1, xmm2, 0\n");
    asm_fail("vperm2f128 ymm0, ymm1, xmm2, 0\n"); /* 源必须 ymm/m256 */
    asm_fail("vpermilps xmm0, xmm1\n");
    asm_fail("vpermilps ymm0, ymm1, xmm2\n");  /* 控制向量宽度不一致 */
    asm_fail("vpermps xmm0, xmm1, xmm2\n");    /* 仅 ymm */
    asm_fail("vpermq xmm0, xmm1, 0\n");
    asm_fail("vpermpd ymm0, ymm1\n");          /* 缺 imm8 */
    asm_fail("vmaskmovps ymm0, ymm1, ymm2\n"); /* 装载源必须内存 */
    asm_fail("vmaskmovps [rax], ymm1\n");
    asm_fail("vmaskmovpd xmm0, ymm1, [rax]\n"); /* 掩码与目标宽度不一致 */
    asm_fail("vpmaskmovd ymm0, ymm1, ymm2\n");

    /* cpu 能力：新增指令的 AVX/AVX2 门控 */
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x75, 0x06, 0xC2, 0x01};
        asm_ok("cpu avx\nvperm2f128 ymm0, ymm1, ymm2, 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF0, 0xC2, 0xC2, 0x00};
        asm_ok("cpu avx\nvcmpps xmm0, xmm1, xmm2, 0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0xFD, 0x00, 0xC1, 0x1B};
        asm_ok("cpu avx2\nvpermq ymm0, ymm1, 0x1B\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xF5, 0x8C, 0x00};
        asm_ok("cpu haswell\nvpmaskmovq ymm0, ymm1, [rax]\n", w, sizeof w);
    }
    asm_fail("cpu sse4.2\nvcvtps2pd xmm0, xmm1\n");
    asm_fail("cpu sse4.2\nvtestps xmm0, xmm1\n");
    asm_fail("cpu avx\nvperm2i128 ymm0, ymm1, ymm2, 0\n");
    asm_fail("cpu avx\nvpermps ymm0, ymm1, ymm2\n");
    asm_fail("cpu avx\nvpmaskmovd ymm0, ymm1, [rax]\n");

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
    /* ---------------- AVX-512（EVEX） ----------------
     * 全部期望字节经本机 NASM 2.16+ 与 iced-x86 双重核对。 */
    /* 基础算术：reg/reg、mem、掩码/零合并 */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x48, 0x58, 0xCB};
        asm_ok("cpu avx512f\nvaddps zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0xC9, 0x58, 0xCB};
        asm_ok("cpu avx512f\nvaddps zmm1{k1}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x4B, 0x58, 0x08};
        asm_ok("cpu avx512f\nvaddps zmm1{k3}, zmm2, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x75, 0x48, 0xFE, 0xC2};
        asm_ok("cpu avx512f\nvpaddd zmm0, zmm1, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x4D, 0xCA, 0xDB, 0xEF};
        asm_ok("cpu avx512f\nvpandd zmm5{k2}{z}, zmm6, zmm7\n", w, sizeof w);
    }
    /* 移位立即数（EVEX.NDD：dest 在 vvvv、src 在 rm） */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x75, 0x48, 0x72, 0xF2, 0x04};
        asm_ok("cpu avx512f\nvpslld zmm1, zmm2, 4\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x65, 0x4F, 0x72, 0xD4, 0x01};
        asm_ok("cpu avx512f\nvpsrld zmm3{k7}, zmm4, 1\n", w, sizeof w);
    }
    /* 掩码传送（load/store） */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7E, 0x48, 0x6F, 0x00};
        asm_ok("cpu avx512f\nvmovdqu32 zmm0, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7E, 0x48, 0x7F, 0x00};
        asm_ok("cpu avx512f\nvmovdqu32 [rax], zmm0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7F, 0x48, 0x6F, 0x00};
        asm_ok("cpu avx512bw\nvmovdqu8 zmm0, [rax]\n", w, sizeof w);
    }
    /* disp8×64 压缩：位移为 64 的倍数时编为 disp8（值/64），
     * 否则使用 disp32 */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x48, 0x58, 0x48, 0x01};
        asm_ok("cpu avx512f\nvaddps zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x48, 0x58, 0x48, 0x02};
        asm_ok("cpu avx512f\nvaddps zmm1, zmm2, [rax+128]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x48, 0x58, 0x48, 0xFF};
        asm_ok("cpu avx512f\nvaddps zmm1, zmm2, [rax-64]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x48, 0x58, 0x88,
                                   0x41, 0x00, 0x00, 0x00};
        asm_ok("cpu avx512f\nvaddps zmm1, zmm2, [rax+65]\n", w, sizeof w);
    }
    /* 高寄存器（16..31）与 R'/V'/B' 扩展位 */
    {
        const unsigned char w[] = {0x62, 0xA1, 0x74, 0x40, 0x58, 0xC2};
        asm_ok("cpu avx512f\nvaddps zmm16, zmm17, zmm18\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0x01, 0x0C, 0x40, 0x58, 0xFD};
        asm_ok("cpu avx512f\nvaddps zmm31, zmm30, zmm29\n", w, sizeof w);
    }
    /* 装饰符强制 EVEX：xmm/ymm 亦用 EVEX 编码（LL=0/1） */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x89, 0x58, 0xCB};
        asm_ok("cpu avx512vl\nvaddps xmm1{k1}{z}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x29, 0x58, 0xCB};
        asm_ok("cpu avx512vl\nvaddps ymm1{k1}, ymm2, ymm3\n", w, sizeof w);
    }
    /* 错误路径 */
    asm_fail("cpu avx512f\nvaddps zmm0, ymm1, zmm2\n");       /* 宽度不一致 */
    asm_fail("cpu avx512f\nvaddps zmm0, zmm1, zmm2, zmm3\n"); /* 操作数数量 */
    asm_fail("cpu avx\nvaddps zmm0, zmm1, zmm2\n");           /* 未启用 avx512f */
    asm_fail("cpu avx512f\nvmovdqu8 zmm0, [rax]\n");          /* 未启用 avx512bw */
    asm_fail("cpu avx512f\nvaddps zmm0{k0}, zmm1, zmm2\n");   /* k0 非法 */
    asm_fail("cpu avx512f\nvaddps zmm0{z}, zmm1, zmm2\n");    /* {z} 需要掩码 */
    asm_fail("cpu avx\nvaddps xmm0{k1}, xmm1, xmm2\n");       /* 装饰符仅 EVEX */
    asm_fail("cpu avx512f\nvaddps zmm0, zmm1{k2}, zmm3\n");   /* 掩码仅目标操作数 */
    /* ---------------- AVX-512 第二批：掩码目标比较/测试、转换、TFV ----------------
     * 全部期望字节经本机 NASM 2.16+ 与 iced-x86 双重核对。 */
    /* 掩码目标：k 目的编码进 ModRM.reg，{kN} 装饰符编码进 aaa */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0x76, 0xCB};
        asm_ok("cpu avx512f\nvpcmpeqd k1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x4A, 0x76, 0xCB};
        asm_ok("cpu avx512f\nvpcmpeqd k1{k2}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0x76, 0x18};
        asm_ok("cpu avx512f\nvpcmpeqd k3, zmm2, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xCD, 0x4F, 0x29, 0xEF};
        asm_ok("cpu avx512f\nvpcmpeqq k5{k7}, zmm6, zmm7\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x4A, 0x66, 0xCB};
        asm_ok("cpu avx512f\nvpcmpgtd k1{k2}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xF5, 0x48, 0x37, 0xC2};
        asm_ok("cpu avx512f\nvpcmpgtq k0, zmm1, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x65, 0x49, 0x27, 0x50, 0x02};
        asm_ok("cpu avx512f\nvptestmd k2{k1}, zmm3, [rax+128]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xF5, 0x48, 0x27, 0xFA};
        asm_ok("cpu avx512f\nvptestmq k7, zmm1, zmm2\n", w, sizeof w);
    }
    /* 转换：vcvtps2pd（HV 元组 disp8×32）、vcvtpd2ps（L2 强制 512） */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7C, 0x48, 0x5B, 0xCA};
        asm_ok("cpu avx512f\nvcvtdq2ps zmm1, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7C, 0x48, 0x5B, 0x48, 0x01};
        asm_ok("cpu avx512f\nvcvtdq2ps zmm1, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7C, 0x48, 0x5A, 0xCA};
        asm_ok("cpu avx512f\nvcvtps2pd zmm1, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7C, 0x48, 0x5A, 0x48, 0x01};
        asm_ok("cpu avx512f\nvcvtps2pd zmm1, [rax+32]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7C, 0x29, 0x5A, 0xCA};
        asm_ok("cpu avx512vl\nvcvtps2pd ymm1{k1}, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFD, 0x48, 0x5A, 0xCA};
        asm_ok("cpu avx512f\nvcvtpd2ps ymm1, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFD, 0x48, 0x5A, 0x48, 0x02};
        asm_ok("cpu avx512vl\nvcvtpd2ps ymm1, [rax+128]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFD, 0x89, 0x5A, 0xCA};
        asm_ok("cpu avx512vl\nvcvtpd2ps xmm1{k1}{z}, xmm2\n", w, sizeof w);
    }
    /* TFV 全向量元组：N 随形式宽度（xmm→16、ymm→32、zmm→64） */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x09, 0x58, 0x48, 0x01};
        asm_ok("cpu avx512vl\nvaddps xmm1{k1}, xmm2, [rax+16]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x29, 0x58, 0x48, 0x01};
        asm_ok("cpu avx512vl\nvaddps ymm1{k1}, ymm2, [rax+32]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0xCA, 0x58, 0x48, 0x01};
        asm_ok("cpu avx512f\nvaddps zmm1{k2}{z}, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    /* 错误路径 */
    asm_fail("cpu avx512f\nvpcmpeqd k1{k2}{z}, zmm2, zmm3\n"); /* k 目的无 {z} */
    asm_fail("cpu avx512f\nvpcmpeqd zmm1, zmm2, zmm3\n");    /* 目的必须是 k */
    asm_fail("cpu avx512f\nvpcmpeqd k1, zmm2, ymm3\n");      /* 宽度不一致 */
    asm_fail("cpu avx\nvpcmpeqd k1, zmm2, zmm3\n");          /* 未启用 avx512f */
    /* ---------------- AVX-512 第三批：广播 {1toN} 与 W1 修正 ----------------
     * 全部期望字节经本机 NASM 2.16+ 与 iced-x86 双重核对。 */
    /* pd/q 形式的 EVEX.W1（批 1 数据修正） */
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x48, 0x58, 0xCB};
        asm_ok("cpu avx512f\nvaddpd zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x48, 0x5C, 0xCB};
        asm_ok("cpu avx512f\nvsubpd zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x48, 0x59, 0xCB};
        asm_ok("cpu avx512f\nvmulpd zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x48, 0xD4, 0xCB};
        asm_ok("cpu avx512f\nvpaddq zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    /* 广播 {1toN}：EVEX.b=1，disp8 按元素大小压缩（T4/T8） */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x58, 0x58, 0x08};
        asm_ok("cpu avx512f\nvaddps zmm1, zmm2, dword [rax]{1to16}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0xD9, 0x58, 0x08};
        asm_ok("cpu avx512f\nvaddps zmm1{k1}{z}, zmm2, [rax]{1to16}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x38, 0x58, 0x08};
        asm_ok("cpu avx512vl\nvaddps ymm1, ymm2, dword [rax]{1to8}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x18, 0x58, 0x08};
        asm_ok("cpu avx512vl\nvaddps xmm1, xmm2, dword [rax]{1to4}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x58, 0x58, 0x08};
        asm_ok("cpu avx512f\nvaddpd zmm1, zmm2, qword [rax]{1to8}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x58, 0x59, 0x48, 0x01};
        asm_ok("cpu avx512f\nvmulps zmm1, zmm2, dword [rax+4]{1to16}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x58, 0xFE, 0x48, 0x20};
        asm_ok("cpu avx512f\nvpaddd zmm1, zmm2, dword [rax+128]{1to16}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x58, 0xD4, 0x08};
        asm_ok("cpu avx512f\nvpaddq zmm1, zmm2, qword [rax]{1to8}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0xDA, 0xDB, 0x08};
        asm_ok("cpu avx512f\nvpandd zmm1{k2}{z}, zmm2, dword [rax]{1to16}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x5A, 0x76, 0x08};
        asm_ok("cpu avx512f\nvpcmpeqd k1{k2}, zmm2, dword [rax]{1to16}\n",
               w, sizeof w);
    }
    /* 错误路径 */
    asm_fail("cpu avx512f\nvaddps zmm1, zmm2, dword [rax]{1to8}\n");  /* N 不符 */
    asm_fail("cpu avx512f\nvaddps zmm1, zmm2, dword [rax]\n");        /* 广播词需装饰符 */
    asm_fail("cpu avx512f\nvaddps zmm1, zmm2{k1}, dword [rax]\n");    /* 装饰符仅目的 */
    asm_fail("cpu avx512f\nvaddps zmm1{k1}, zmm2, qword [rax]{1to8}\n"); /* 元素不符 */
    /* ---------------- AVX-512 第四批：标量形式与嵌入式舍入/SAE ----------------
     * 全部期望字节经本机 NASM 2.16+ 与 iced-x86 双重核对。
     * 装饰符挂在目标操作数上（与 NASM 的尾部独立装饰符等价）。 */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6E, 0x18, 0x58, 0xCB};
        asm_ok("cpu avx512f\nvaddss xmm1{rn-sae}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6E, 0x78, 0x58, 0xCB};
        asm_ok("cpu avx512f\nvaddss xmm1{rz-sae}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6E, 0x89, 0x58, 0xCB};
        asm_ok("cpu avx512f\nvaddss xmm1{k1}{z}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6E, 0x39, 0x58, 0xCB};
        asm_ok("cpu avx512f\nvaddss xmm1{k1}{rd-sae}, xmm2, xmm3\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xEF, 0x58, 0x58, 0xCB};
        asm_ok("cpu avx512f\nvaddsd xmm1{ru-sae}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xEF, 0x89, 0x58, 0xCB};
        asm_ok("cpu avx512f\nvaddsd xmm1{k1}{z}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6E, 0x18, 0x5E, 0xCB};
        asm_ok("cpu avx512f\nvdivss xmm1{rn-sae}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xEF, 0x78, 0x5E, 0xCB};
        asm_ok("cpu avx512f\nvdivsd xmm1{rz-sae}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6E, 0x18, 0x51, 0xCB};
        asm_ok("cpu avx512f\nvsqrtss xmm1{rn-sae}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xEF, 0x18, 0x51, 0xCB};
        asm_ok("cpu avx512f\nvsqrtsd xmm1{rn-sae}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xEF, 0x0B, 0x5C, 0x08};
        asm_ok("cpu avx512f\nvsubsd xmm1{k3}, xmm2, qword [rax]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6E, 0x8A, 0x58, 0x08};
        asm_ok("cpu avx512f\nvaddss xmm1{k2}{z}, xmm2, dword [rax]\n",
               w, sizeof w);
    }
    /* 错误路径 */
    asm_fail("cpu avx512f\nvaddss xmm1{rn-sae}, xmm2, dword [rax]{1to4}\n"); /* 舍入+广播 */
    asm_fail("cpu avx\nvaddss xmm1{rn-sae}, xmm2, xmm3\n");       /* 装饰符仅 EVEX */
    asm_fail("cpu avx512f\nvaddss xmm1{rd-sae}{ru-sae}, xmm2, xmm3\n"); /* 重复 */
    /* ---------------- AVX-512 B4：嵌入式舍入/SAE、ER 族、PF 族、标量 range ----
     * 期望字节全部由本机 NASM 3.02 对拍得出（temp/gs/cmp_b4.py，105 例）。
     * 权限分两类且**不能互推**：`ER` 只接受 {rn,rd,ru,rz}-sae（VADDPS/
     * VDIVPS/VSQRTPS 等），`SAE` 只接受裸 {sae}（VMAXPS/VGETEXPPS/
     * VCVTTPS2DQ 等），VRANGESS 两者都不接受。两者都由数据行声明。 */
    /* 打包 512 的嵌入式舍入：LL 位编码舍入模式，b=1 */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x18, 0x58, 0xCB};
        asm_ok("cpu avx512f\nvaddps zmm1, zmm2, zmm3, {rn-sae}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x99, 0x59, 0xCB};
        asm_ok("cpu avx512f\nvmulpd zmm1{k1}{z}, zmm2, zmm3, {rn-sae}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x78, 0x5E, 0xCB};
        asm_ok("cpu avx512f\nvdivps zmm1, zmm2, zmm3, {rz-sae}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7C, 0x18, 0x51, 0xCA};
        asm_ok("cpu avx512f\nvsqrtps zmm1, zmm2, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFD, 0xF9, 0x51, 0xCA};
        asm_ok("cpu avx512f\nvsqrtpd zmm1{k1}{z}, zmm2, {rz-sae}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x48, 0x58, 0xCB};
        asm_ok("cpu avx512f\nvaddps zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    /* SAE-only 形式：裸 {sae}，LL 恒为 00 */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x18, 0x5F, 0xCB};
        asm_ok("cpu avx512f\nvmaxps zmm1, zmm2, zmm3, {sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x1A, 0x5D, 0xCB};
        asm_ok("cpu avx512f\nvminpd zmm1{k2}, zmm2, zmm3, {sae}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x18, 0x42, 0xCA};
        asm_ok("cpu avx512f\nvgetexpps zmm1, zmm2, {sae}\n", w, sizeof w);
    }
    /* 转换类：VCVTPS2DQ 走 ER，VCVTTPS2DQ 走 SAE */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7D, 0x18, 0x5B, 0xCA};
        asm_ok("cpu avx512f\nvcvtps2dq zmm1, zmm2, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7E, 0x18, 0x5B, 0xCA};
        asm_ok("cpu avx512f\nvcvttps2dq zmm1, zmm2, {sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFD, 0x18, 0x5A, 0xCA};
        asm_ok("cpu avx512f\nvcvtpd2ps ymm1, zmm2, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x38, 0x2C, 0xCB};
        asm_ok("cpu avx512f\nvscalefps zmm1, zmm2, zmm3, {rd-sae}\n",
               w, sizeof w);
    }
    /* 补齐的 EVEX 打包行：VDIV/VSQRT/VMIN/VMAX 与广播 */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x58, 0x5E, 0x08};
        asm_ok("cpu avx512f\nvdivps zmm1, zmm2, dword [rax]{1to16}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x58, 0x5E, 0x08};
        asm_ok("cpu avx512f\nvdivpd zmm1, zmm2, qword [rax]{1to8}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFD, 0x58, 0x51, 0x08};
        asm_ok("cpu avx512f\nvsqrtpd zmm1, qword [rax]{1to8}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x58, 0x5C, 0x08};
        asm_ok("cpu avx512f\nvsubps zmm1, zmm2, dword [rax]{1to16}\n",
               w, sizeof w);
    }
    /* 标量 range：唯一带 imm8 的 AVX-512DQ 舍入类指令，不接受任何装饰符 */
    {
        const unsigned char w[] = {0x62, 0xF3, 0x6D, 0x08, 0x51, 0xCB, 0x00};
        asm_ok("cpu avx512dq\nvrangess xmm1, xmm2, xmm3, 0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0xED, 0x0B, 0x51, 0x08, 0x0F};
        asm_ok("cpu avx512dq\nvrangesd xmm1{k3}, xmm2, [rax], 0x0F\n",
               w, sizeof w);
    }
    /* AVX512ER：512 位打包 + 标量，只接受裸 {sae} */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x99, 0xC8, 0xCA};
        asm_ok("cpu avx512er\nvexp2ps zmm1{k1}{z}, zmm2, {sae}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x99, 0xCB, 0xCB};
        asm_ok("cpu avx512er\nvrcp28ss xmm1{k1}{z}, xmm2, xmm3, {sae}\n",
               w, sizeof w);
    }
    /* AVX512PF：单内存操作数，ModRM.reg 是操作码扩展，LL 恒 512 */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x49, 0xC6, 0x0C, 0x10};
        asm_ok("cpu avx512pf\nvgatherpf0dps [rax+zmm2]{k1}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xFD, 0x49, 0xC6, 0x4C,
                                   0x10, 0x08};
        asm_ok("cpu avx512pf\nvgatherpf0dpd [rax+ymm2+64]{k1}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xB2, 0xFD, 0x47, 0xC7, 0x34, 0x38};
        asm_ok("cpu avx512pf\nvscatterpf1qpd [rax+zmm31]{k7}\n", w, sizeof w);
    }
    /* 错误路径 */
    asm_fail("cpu avx512f\nvaddps zmm1, zmm2, zmm3, {sae}\n");   /* ER 形式无裸 sae */
    asm_fail("cpu avx512f\nvmaxps zmm1, zmm2, zmm3, {rn-sae}\n"); /* SAE-only 形式 */
    asm_fail("cpu avx512f\nvdivps zmm1, zmm2, zmm3, {sae}\n");   /* 同上 */
    asm_fail("cpu avx512f\nvaddps ymm1, ymm2, ymm3, {rn-sae}\n"); /* 打包仅 512 */
    asm_fail("cpu avx512f\nvaddps zmm1, zmm2, [rax], {rn-sae}\n"); /* 需寄存器源 */
    asm_fail("cpu avx512f\nvaddss xmm1, xmm2, xmm3{sae}\n");      /* 装饰符仅目的 */
    asm_fail("cpu avx512f\nvaddss xmm1{rn-sae}, xmm2, xmm3, {rz-sae}\n");
    asm_fail("cpu avx512f\nvaddss xmm1, xmm2, xmm3, {k1}\n");   /* 独立装饰符仅舍入 */
    asm_fail("cpu avx512f\nvaddss xmm1, xmm2, xmm3, {1to4}\n");
    asm_fail("cpu avx512f\nvrangess xmm1, xmm2, xmm3\n");        /* 缺 imm8 */
    asm_fail("cpu avx512dq\nvrangess xmm1, xmm2, xmm3, 0, {sae}\n");
    asm_fail("cpu avx512f\nvexp2ps zmm1, zmm2, {sae}\n");        /* 需 avx512er */
    asm_fail("cpu avx512er\nvexp2ps zmm1, zmm2, {rn-sae}\n");    /* ER 族只收 sae */
    asm_fail("cpu avx512f\nvgatherpf0dps [rax+zmm2]{k1}\n");     /* 需 avx512pf */
    asm_fail("cpu avx512pf\nvgatherpf0dpd [rax+zmm2]{k1}\n");    /* 变址宽度 */
    asm_fail("cpu avx512pf\nvgatherpf1qps [xmm2]{k3}\n");        /* LL 恒 512 */
    asm_fail("cpu avx512pf\nvgatherpf0dps [rax+zmm2]{k1}{z}\n");  /* 无零合并 */
    /* ---------------- AVX-512 B5：数据移动与广播的 EVEX 形式 ----------------
     * 期望字节由 NASM 3.02 对拍得出（temp/gs/cmp_b5.py，85 例）。
     * 三条实测结论：VMOVAPS/VMOVUPS/VMOVAPD/VMOVUPD 的 EVEX 形式**没有
     * 广播**（"broadcast not permitted on this operand"）；VMOVD/VMOVQ
     * 与 VMOVNT* 不接受任何装饰符；VMOVQ 的寄存器形式 EVEX 用 W1
     * （VEX 版 W 被忽略、编出 W0）。 */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7C, 0x48, 0x28, 0xCA};
        asm_ok("cpu avx512f\nvmovaps zmm1, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFC, 0x28, 0xCA};
        asm_ok("cpu avx\nvmovaps ymm1, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7C, 0xC9, 0x28, 0xCA};
        asm_ok("cpu avx512f\nvmovaps zmm1{k1}{z}, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7C, 0x49, 0x29, 0x08};
        asm_ok("cpu avx512f\nvmovaps [rax]{k1}, zmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7C, 0x49, 0x28, 0x48, 0x01};
        asm_ok("cpu avx512f\nvmovaps zmm1{k1}, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFD, 0x48, 0x28, 0xCA};
        asm_ok("cpu avx512f\nvmovapd zmm1, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7C, 0x49, 0x11, 0x08};
        asm_ok("cpu avx512f\nvmovups [rax]{k1}, zmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFD, 0x48, 0x11, 0x08};
        asm_ok("cpu avx512f\nvmovupd [rax], zmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFF, 0x48, 0x12, 0x48, 0x01};
        asm_ok("cpu avx512f\nvmovddup zmm1, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7E, 0x4B, 0x12, 0x08};
        asm_ok("cpu avx512f\nvmovsldup zmm1{k3}, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7E, 0x48, 0x16, 0xCA};
        asm_ok("cpu avx512f\nvmovshdup zmm1, zmm2\n", w, sizeof w);
    }
    /* 标量 VMOVSS/VMOVSD：LIG（不受 VL 门控），合并形式与内存形式都有 */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6E, 0x89, 0x10, 0xCB};
        asm_ok("cpu avx512f\nvmovss xmm1{k1}{z}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7E, 0x09, 0x11, 0x48, 0x01};
        asm_ok("cpu avx512f\nvmovss [rax+4]{k1}, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFF, 0x89, 0x10, 0x48, 0x01};
        asm_ok("cpu avx512f\nvmovsd xmm1{k1}{z}, [rax+8]\n", w, sizeof w);
    }
    /* VMOVD / VMOVQ：EVEX 无装饰符；VMOVQ 寄存器形式为 W1 */
    {
        const unsigned char w[] = {0x62, 0xE1, 0x7D, 0x08, 0x6E, 0x40, 0x01};
        asm_ok("cpu avx512vl\nvmovd xmm16, [rax+4]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE1, 0xFE, 0x08, 0x7E, 0xC2};
        asm_ok("cpu avx512vl\nvmovq xmm16, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE1, 0xFD, 0x08, 0x7E, 0x40, 0x01};
        asm_ok("cpu avx512vl\nvmovq [rax+8], xmm16\n", w, sizeof w);
    }
    /* 非临时存储的 EVEX 形式 */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7C, 0x48, 0x2B, 0x48, 0x01};
        asm_ok("cpu avx512f\nvmovntps [rax+0x40], zmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7D, 0x48, 0xE7, 0x08};
        asm_ok("cpu avx512f\nvmovntdq [rax], zmm1\n", w, sizeof w);
    }
    /* VBROADCASTSS/SD：元素元组（dword N=4、qword N=8），SD 最小 256 位 */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0xC9, 0x18, 0x48, 0x01};
        asm_ok("cpu avx512f\nvbroadcastss zmm1{k1}{z}, [rax+4]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x48, 0x18, 0xCA};
        asm_ok("cpu avx512f\nvbroadcastss zmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xFD, 0xC9, 0x19, 0x48, 0x01};
        asm_ok("cpu avx512f\nvbroadcastsd zmm1{k1}{z}, [rax+8]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xFD, 0x48, 0x19, 0x48, 0x08};
        asm_ok("cpu avx512f\nvbroadcastsd zmm1, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0xFD, 0x28, 0x19, 0x40, 0x08};
        asm_ok("cpu avx512vl\nvbroadcastsd ymm16, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7C, 0x29, 0x28, 0xCA};
        asm_ok("cpu avx512vl\nvmovaps ymm1{k1}, ymm2\n", w, sizeof w);
    }
    /* 错误路径 */
    asm_fail("cpu avx512f\nvmovaps zmm1{k2}, dword [rax]{1to16}\n"); /* 无广播 */
    asm_fail("cpu avx512f\nvmovd xmm1{k1}{z}, eax\n");        /* VMOVD 无装饰符 */
    asm_fail("cpu avx512f\nvmovntps [rax]{k1}, zmm1\n");      /* NT 存储无掩码 */
    asm_fail("cpu avx512f\nvmovaps [rax]{k1}{z}, zmm1\n");    /* 内存目的无 {z} */
    asm_fail("cpu avx512vl\nvbroadcastsd xmm1{k1}, xmm2\n");  /* SD 最小 256 */
    asm_fail("cpu avx512f\nvmovd xmm16, eax\n");              /* 需 avx512vl */
    asm_fail("cpu avx\nvmovaps zmm1, zmm2\n");                /* 需 avx512f */
    /* ---------------- AVX-512 B5：打包整数片的 EVEX 形式 ----------------
     * 期望字节由 NASM 3.02 对拍得出（temp/gs/cmp_b5i.py，68 例）。
     * 三个实测结论：VPSADBW 的 EVEX 形式**没有掩码**（SDM 指令列写作
     * "VPSADBW zmm1, zmm2, zmm3/m512"，数据行必须带 NM）；无广播的 BW
     * 形式（VPABSB/W、VPMADDWD、VPMULLW/HW/HUW、VPSADBW）内存操作数
     * 必须整宽，写 dword/word 会因尺寸不符被拒；qword 广播（VPMULDQ/
     * VPMULUDQ/VPSUBQ）走 W1 + T8，dword 广播走 T4。 */
    /* 二元绝对值与三元乘法/比较：512 位基本形态 */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x48, 0x1E, 0xCA};
        asm_ok("cpu avx512f\nvpabsd zmm1, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x48, 0x1C, 0xCA};
        asm_ok("cpu avx512bw\nvpabsb zmm1, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x48, 0x1D, 0xCA};
        asm_ok("cpu avx512bw\nvpabsw zmm1, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0xF5, 0xCB};
        asm_ok("cpu avx512bw\nvpmaddwd zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0xD5, 0xCB};
        asm_ok("cpu avx512bw\nvpmullw zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0xE5, 0xCB};
        asm_ok("cpu avx512bw\nvpmulhw zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0xE4, 0xCB};
        asm_ok("cpu avx512bw\nvpmulhuw zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0xF6, 0xCB};
        asm_ok("cpu avx512bw\nvpsadbw zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x48, 0xFB, 0xCB};
        asm_ok("cpu avx512f\nvpsubq zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0x28, 0xCB};
        asm_ok("cpu avx512f\nvpmuldq zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x48, 0xF4, 0xCB};
        asm_ok("cpu avx512f\nvpmuludq zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0x3D, 0xCB};
        asm_ok("cpu avx512f\nvpmaxsd zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0x39, 0xCB};
        asm_ok("cpu avx512f\nvpminsd zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0x3F, 0xCB};
        asm_ok("cpu avx512f\nvpmaxud zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0x3B, 0xCB};
        asm_ok("cpu avx512f\nvpminud zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0x40, 0xCB};
        asm_ok("cpu avx512f\nvpmulld zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    /* 广播：dword 走 T4（disp8×4），qword 走 W1 + T8（disp8×8） */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x59, 0x3D, 0x08};
        asm_ok("cpu avx512f\nvpmaxsd zmm1{k1}, zmm2, dword [rax]{1to16}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x59, 0x28, 0x08};
        asm_ok("cpu avx512f\nvpmuldq zmm1{k1}, zmm2, qword [rax]{1to8}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x59, 0xFB, 0x08};
        asm_ok("cpu avx512f\nvpsubq zmm1{k1}, zmm2, qword [rax]{1to8}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0x3D, 0x48, 0x10};
        asm_ok("cpu avx512f\nvpmaxsd zmm1, zmm2, dword [rax+0x40]{1to16}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x58, 0xFB, 0x48, 0x08};
        asm_ok("cpu avx512f\nvpsubq zmm1, zmm2, qword [rax+0x40]{1to8}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0x28, 0x48, 0x10};
        asm_ok("cpu avx512f\nvpmuldq zmm1, zmm2, qword [rax+128]{1to8}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0xDB, 0x40, 0x48, 0x04};
        asm_ok("cpu avx512f\nvpmulld zmm1{k3}{z}, zmm2, dword [rax+16]{1to16}\n",
               w, sizeof w);
    }
    /* 128/256 位（VL）与高位寄存器 */
    {
        const unsigned char w[] = {0x62, 0xE2, 0x7D, 0x08, 0x1E, 0xC2};
        asm_ok("cpu avx512vl\nvpabsd xmm16, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x7D, 0x28, 0x1D, 0xC2};
        asm_ok("cpu skylake-avx512\nvpabsw ymm16, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0xED, 0x28, 0x28, 0xC3};
        asm_ok("cpu avx512vl\nvpmuldq ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x3A, 0xFB, 0x48, 0x08};
        asm_ok("cpu avx512vl\nvpsubq ymm1{k2}, ymm2, qword [rax+0x40]{1to4}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x18, 0x40, 0x48, 0x04};
        asm_ok("cpu avx512vl\nvpmulld xmm1, xmm2, dword [rax+16]{1to4}\n",
               w, sizeof w);
    }
    /* 整宽内存操作数（无广播形式）：disp8×64 */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x48, 0x1C, 0x48, 0x01};
        asm_ok("cpu avx512bw\nvpabsb zmm1, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0xD5, 0x48, 0x01};
        asm_ok("cpu avx512bw\nvpmullw zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    /* 掩码与零合并 */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0xCA, 0xD5, 0xCB};
        asm_ok("cpu avx512bw\nvpmullw zmm1{k2}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0x81, 0x45, 0x40, 0xF6, 0xF0};
        asm_ok("cpu avx512bw\nvpsadbw zmm22, zmm23, zmm24\n", w, sizeof w);
    }
    /* VEX 回退（128/256 位仍走 VEX，非 EVEX） */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x7D, 0x1E, 0xCA};
        asm_ok("cpu avx2\nvpabsd ymm1, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0x3D, 0xCB};
        asm_ok("cpu avx2\nvpmaxsd xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xED, 0xFB, 0xCB};
        asm_ok("cpu avx2\nvpsubq ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0x40, 0xCB};
        asm_ok("cpu avx2\nvpmulld xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    /* 错误路径 */
    asm_fail("cpu avx512bw\nvpsadbw zmm1{k7}, zmm2, zmm3\n");   /* 无掩码 */
    asm_fail("cpu avx512bw\nvpsadbw zmm1{k7}{z}, zmm2, zmm3\n");
    asm_fail("cpu avx512f\nvpabsd zmm1, zmm2, zmm3\n");         /* 参数个数 */
    asm_fail("cpu avx512bw\nvpabsb zmm1, zmm2, dword [rax]{1to16}\n");
    asm_fail("cpu avx512f\nvpmaxsd zmm1, zmm2, qword [rax]{1to8}\n"); /* 元素宽 */
    asm_fail("cpu avx512f\nvpsubq zmm1, zmm2, dword [rax]{1to16}\n");
    asm_fail("cpu avx512bw\nvpmullw zmm1, zmm2, word [rax]{1to32}\n");
    asm_fail("cpu avx512bw\nvpmullw zmm1, zmm2, dword [rax+0x40]\n"); /* 需整宽 */
    asm_fail("cpu avx512f\nvpmullw zmm1, zmm2, zmm3\n");        /* 需 avx512bw */
    asm_fail("cpu avx2\nvpabsd zmm1, zmm2\n");                  /* 需 avx512f */

    /* ---------------- AVX-512 B5：洗牌/解包与 dword 变量移位 ----------------
     * 期望字节由 NASM 3.02 对拍得出（temp/gs/cmp_b5s.py，87 例）。
     * 三条实测结论：VPSLLDQ/VPSRLDQ 的 EVEX 形式**没有掩码**（整向量字节
     * 移位无法按元素屏蔽），数据行须带 NM；VPSHUFHW/LW 按字操作、**没有
     * 广播**，而 VPSHUFD 有 m32bcst；VSHUFFPS/PD 与 VPERMIL* 两种形态都
     * 支持广播，但必须按正确参数个数书写（imm8 在末位），否则 NASM 报的
     * "broadcast not permitted" 其实是参数个数不对。 */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7D, 0x48, 0x70, 0xCA, 0x1B};
        asm_ok("cpu skylake-avx512\nvpshufd zmm1, zmm2, 0x1B\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7D, 0xCB, 0x70, 0xCA, 0x1B};
        asm_ok("cpu skylake-avx512\nvpshufd zmm1{k3}{z}, zmm2, 0x1B\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7D, 0x58, 0x70, 0x08, 0x1B};
        asm_ok("cpu skylake-avx512\nvpshufd zmm1, dword [rax]{1to16}, 0x1B\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7D, 0x48, 0x70, 0x48, 0x01, 0x1B};
        asm_ok("cpu skylake-avx512\nvpshufd zmm1, [rax+0x40], 0x1B\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7F, 0x48, 0x70, 0xCA, 0x1B};
        asm_ok("cpu skylake-avx512\nvpshuflw zmm1, zmm2, 0x1B\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7E, 0x49, 0x70, 0x48, 0x01, 0x1B};
        asm_ok("cpu skylake-avx512\nvpshufhw zmm1{k1}, [rax+0x40], 0x1B\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x75, 0x48, 0x73, 0xFA, 0x04};
        asm_ok("cpu skylake-avx512\nvpslldq zmm1, zmm2, 4\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x75, 0x48, 0x73, 0x78, 0x01, 0x04};
        asm_ok("cpu skylake-avx512\nvpslldq zmm1, [rax+0x40], 4\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x75, 0x48, 0x73, 0x58, 0x01, 0x04};
        asm_ok("cpu skylake-avx512\nvpsrldq zmm1, [rax+0x40], 4\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x75, 0x48, 0x72, 0xE2, 0x04};
        asm_ok("cpu skylake-avx512\nvpsrad zmm1, zmm2, 4\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x75, 0x4B, 0x72, 0xE2, 0x04};
        asm_ok("cpu skylake-avx512\nvpsrad zmm1{k3}, zmm2, 4\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x75, 0x58, 0x72, 0x20, 0x04};
        asm_ok("cpu skylake-avx512\nvpsrad zmm1, dword [rax]{1to16}, 4\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x75, 0x48, 0x72, 0x60, 0x01, 0x04};
        asm_ok("cpu skylake-avx512\nvpsrad zmm1, [rax+0x40], 4\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0x47, 0xCB};
        asm_ok("cpu skylake-avx512\nvpsllvd zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x6D, 0x47, 0xCB};
        asm_ok("cpu avx2\nvpsllvd ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x5B, 0x45, 0x08};
        asm_ok("cpu skylake-avx512\nvpsrlvd zmm1{k3}, zmm2, dword [rax]{1to16}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0x46, 0x48, 0x10};
        asm_ok("cpu skylake-avx512\nvpsravd zmm1, zmm2, dword [rax+0x40]{1to16}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0x7D, 0x48, 0x04, 0xCA, 0x1B};
        asm_ok("cpu skylake-avx512\nvpermilps zmm1, zmm2, 0x1B\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0x7D, 0x58, 0x04, 0x08, 0x1B};
        asm_ok("cpu skylake-avx512\nvpermilps zmm1, dword [rax]{1to16}, 0x1B\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0x0C, 0xCB};
        asm_ok("cpu skylake-avx512\nvpermilps zmm1, zmm2, zmm3\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x5B, 0x0C, 0x08};
        asm_ok("cpu skylake-avx512\nvpermilps zmm1{k3}, zmm2, dword [rax]{1to16}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0xFD, 0x48, 0x05, 0xCA, 0x05};
        asm_ok("cpu skylake-avx512\nvpermilpd zmm1, zmm2, 0x05\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0xFD, 0x58, 0x05, 0x08, 0x05};
        asm_ok("cpu skylake-avx512\nvpermilpd zmm1, qword [rax]{1to8}, 0x05\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0x0D, 0xCB};
        asm_ok("cpu skylake-avx512\nvpermilpd zmm1, zmm2, zmm3\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x48, 0xC6, 0xCB, 0x1B};
        asm_ok("cpu skylake-avx512\nvshufps zmm1, zmm2, zmm3, 0x1B\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x58, 0xC6, 0x08, 0x1B};
        asm_ok("cpu skylake-avx512\nvshufps zmm1, zmm2, dword [rax]{1to16}, 0x1B\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x58, 0xC6, 0x08, 0x05};
        asm_ok("cpu skylake-avx512\nvshufpd zmm1, zmm2, qword [rax]{1to8}, 0x05\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x48, 0x14, 0xCB};
        asm_ok("cpu skylake-avx512\nvunpcklps zmm1, zmm2, zmm3\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0xDB, 0x14, 0x08};
        asm_ok("cpu skylake-avx512\nvunpcklps zmm1{k3}{z}, zmm2, dword [rax]{1to16}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x58, 0x15, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvunpckhpd zmm1, zmm2, qword [rax+0x40]{1to8}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE1, 0x7D, 0x28, 0x70, 0xC2, 0x1B};
        asm_ok("cpu skylake-avx512\nvpshufd ymm16, ymm2, 0x1B\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE1, 0x6C, 0x18, 0x14, 0x00};
        asm_ok("cpu skylake-avx512\nvunpcklps xmm16, xmm2, dword [rax]{1to4}\n",
               w, sizeof w);
    }
    /* 错误路径 */
    asm_fail("cpu skylake-avx512\nvpslldq zmm1{k1}, zmm2, 4\n");   /* 无掩码 */
    asm_fail("cpu skylake-avx512\nvpsrldq zmm1{k1}{z}, zmm2, 4\n");
    asm_fail("cpu skylake-avx512\nvpshufhw zmm1, dword [rax]{1to16}, 0x1B\n");
    asm_fail("cpu skylake-avx512\nvshufpd zmm1, zmm2, dword [rax]{1to16}, 0x05\n");
    asm_fail("cpu skylake-avx512\nvunpcklpd zmm1, zmm2, dword [rax]{1to16}\n");
    asm_fail("cpu skylake-avx512\nvpsllvd zmm1, zmm2, qword [rax]{1to8}\n");
    asm_fail("cpu skylake-avx512\nvpshufd zmm1, zmm2, zmm3\n");      /* 参数个数 */
    asm_fail("cpu avx2\nvpshufd zmm1, zmm2, 0x1B\n");                /* 需 avx512f */
    asm_fail("cpu avx512f\nvpslldq zmm1, zmm2, 4\n");                /* 需 avx512bw */
    asm_fail("cpu avx512f\nvpshufd ymm16, ymm2, 0x1B\n");            /* 需 avx512vl */

    /* ---------------- TC-224：AVX-512 EVEX 尾差（P20 审计收口） ----------------
     * 期望字节由 NASM 3.02 对拍（ADR-0164 §2）：六个 EVEX move 的寄存器源、
     * vpalignr 的 EVEX 形态、以及 vpsllq/vpsrlq/vpsraq 的 xmm/m128 可变计数。 */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7D, 0x08, 0x6F, 0xC1};
        asm_ok("cpu skylake-avx512\nvmovdqa32 xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFD, 0x28, 0x6F, 0xC1};
        asm_ok("cpu skylake-avx512\nvmovdqa64 ymm0, ymm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7F, 0x0A, 0x6F, 0xC3};
        asm_ok("cpu skylake-avx512\nvmovdqu8 xmm0{k2}, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFF, 0x48, 0x6F, 0xC1};
        asm_ok("cpu avx512bw\nvmovdqu16 zmm0, zmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7E, 0x28, 0x6F, 0xC1};
        asm_ok("cpu skylake-avx512\nvmovdqu32 ymm0, ymm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFE, 0x08, 0x6F, 0xC1};
        asm_ok("cpu skylake-avx512\nvmovdqu64 xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0x75, 0x48, 0x0F, 0xC2, 0x01};
        asm_ok("cpu avx512f\nvpalignr zmm0, zmm1, zmm2, 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x67, 0x62, 0xF3, 0x75, 0xC9,
                                   0x0F, 0x00, 0x01};
        asm_ok("cpu avx512f\nvpalignr zmm0{k1}{z}, zmm1, [eax], 1\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0x75, 0x89, 0x0F, 0xC2, 0x01};
        asm_ok("cpu avx512vl\nvpalignr xmm0{k1}{z}, xmm1, xmm2, 1\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xF5, 0x48, 0xF3, 0xC2};
        asm_ok("cpu avx512f\nvpsllq zmm0, zmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xF5, 0x48, 0xD3, 0xC4};
        asm_ok("cpu avx512f\nvpsrlq zmm0, zmm1, xmm4\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xF5, 0x48, 0xE2, 0xC3};
        asm_ok("cpu avx512f\nvpsraq zmm0, zmm1, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xF5, 0x28, 0xE2, 0xC2};
        asm_ok("cpu avx512vl\nvpsraq ymm0, ymm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFD, 0x08, 0xE2, 0xC1};
        LangAsmOptions aopt;
        memset(&aopt, 0, sizeof aopt);
        aopt.nasm = 1;
        asm_ok_opt("cpu avx512vl\nvpsraq xmm0, xmm1\n", &aopt, w, sizeof w);
        asm_fail("cpu avx512vl\nvpsraq xmm0, xmm1\n"); /* tatum 方言要三操作数 */
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xF5, 0x48, 0xF3, 0x40, 0x01};
        asm_ok("cpu avx512f\nvpsllq zmm0, zmm1, [rax+16]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xF5, 0x89, 0xE2, 0xC2};
        asm_ok("cpu avx512vl\nvpsraq xmm0{k1}{z}, xmm1, xmm2\n", w, sizeof w);
    }
    /* 负例：计数源必须 xmm/m128、宽度一致、能力键 */
    asm_fail("cpu avx512f\nvpsllq zmm0, zmm1, zmm2\n");
    asm_fail("cpu avx512f\nvpalignr zmm0, zmm1, ymm2, 1\n");
    asm_fail("cpu avx512f\nvmovdqa32 zmm0, xmm1\n");
    asm_fail("cpu avx512f\nvmovdqu8 zmm0, zmm1\n");
    asm_fail("cpu avx2\nvpalignr zmm0, zmm1, zmm2, 1\n");

    /* ---------------- AVX-512 B1.2：移位与旋转（P8） ----------------
     * 全部期望字节经本机 NASM 2.16+ 与 iced-x86 双重核对。
     * qword 形式为 EVEX.W1；旋转含 imm8 与变量计数两种形式。 */
    /* 移位立即数（EVEX.NDD.W + imm8：dest 在 vvvv、src 在 rm） */
    {
        const unsigned char w[] = {0x62, 0xF1, 0xF5, 0x48, 0x73, 0xF2, 0x04};
        asm_ok("cpu avx512f\nvpsllq zmm1, zmm2, 4\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xE5, 0x4F, 0x73, 0xD4, 0x01};
        asm_ok("cpu avx512f\nvpsrlq zmm3{k7}, zmm4, 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xD5, 0x48, 0x72, 0xE6, 0x3F};
        asm_ok("cpu avx512f\nvpsraq zmm5, zmm6, 63\n", w, sizeof w);
    }
    /* 变量计数移位（EVEX.NDS.W，m512 源）：disp8×64 边界 */
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0x47, 0xCB};
        asm_ok("cpu avx512f\nvpsllvq zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0xC9, 0x45, 0x48, 0x01};
        asm_ok("cpu avx512f\nvpsrlvq zmm1{k1}{z}, zmm2, [rax+0x40]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0x47, 0x48, 0xFF};
        asm_ok("cpu avx512f\nvpsllvq zmm1, zmm2, [rax-64]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xF5, 0x48, 0x46, 0x80,
                                   0x3F, 0x00, 0x00, 0x00};
        asm_ok("cpu avx512f\nvpsravq zmm0, zmm1, [rax+63]\n", w, sizeof w);
    }
    /* 旋转立即数（EVEX.NDD + imm8：dword W0、qword W1） */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x75, 0x48, 0x72, 0xCA, 0x05};
        asm_ok("cpu avx512f\nvprold zmm1, zmm2, 5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x75, 0x48, 0x72, 0xC2, 0x05};
        asm_ok("cpu avx512f\nvprord zmm1, zmm2, 5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xF5, 0x48, 0x72, 0xCA, 0x05};
        asm_ok("cpu avx512f\nvprolq zmm1, zmm2, 5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xF5, 0x48, 0x72, 0xC2, 0x05};
        asm_ok("cpu avx512f\nvprorq zmm1, zmm2, 5\n", w, sizeof w);
    }
    /* 旋转变量计数（EVEX.NDS） */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0x15, 0xCB};
        asm_ok("cpu avx512f\nvprolvd zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x4B, 0x14, 0x08};
        asm_ok("cpu avx512f\nvprorvd zmm1{k3}, zmm2, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0x15, 0xCB};
        asm_ok("cpu avx512f\nvprolvq zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0x14, 0xCB};
        asm_ok("cpu avx512f\nvprorvq zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    /* 广播形式（m64bcst：qword {1to8}；m32bcst：dword {1to16}） */
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0x47, 0x08};
        asm_ok("cpu avx512f\nvpsllvq zmm1, zmm2, [rax]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0x45, 0x08};
        asm_ok("cpu avx512f\nvpsrlvq zmm1, zmm2, [rax]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0x46, 0x08};
        asm_ok("cpu avx512f\nvpsravq zmm1, zmm2, [rax]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0x15, 0x08};
        asm_ok("cpu avx512f\nvprolvd zmm1, zmm2, [rax]{1to16}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0x14, 0x08};
        asm_ok("cpu avx512f\nvprorvd zmm1, zmm2, [rax]{1to16}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0x15, 0x08};
        asm_ok("cpu avx512f\nvprolvq zmm1, zmm2, [rax]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0x14, 0x08};
        asm_ok("cpu avx512f\nvprorvq zmm1, zmm2, [rax]{1to8}\n", w, sizeof w);
    }
    /* VEX/EVEX 自动选择：xmm/ymm 无装饰符 → VEX（WIG，无 W 位）；
     * 装饰符或 zmm → EVEX */
    {
        const unsigned char w[] = {0xC5, 0xF1, 0x73, 0xF2, 0x04};
        asm_ok("cpu avx2\nvpsllq xmm1, xmm2, 4\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xF5, 0x09, 0x73, 0xF2, 0x04};
        asm_ok("cpu avx512vl\nvpsllq xmm1{k1}, xmm2, 4\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xF5, 0x29, 0x73, 0xF2, 0x04};
        asm_ok("cpu avx512vl\nvpsllq ymm1{k1}, ymm2, 4\n", w, sizeof w);
    }
    /* 错误路径 */
    asm_fail("cpu avx512f\nvpsllq zmm1, zmm2, 256\n");         /* imm8 越界 */
    asm_fail("cpu avx512f\nvpsllq zmm0, zmm1, zmm2\n");        /* 计数源须 xmm/m128 */
    asm_fail("cpu avx512f\nvpsllvq zmm0, ymm1, zmm2\n");       /* 宽度不一致 */
    asm_fail("cpu avx512f\nvpsllq zmm0, zmm1{k1}, 4\n");       /* 装饰符仅目的 */
    asm_fail("cpu avx512f\nvpsllq xmm0, xmm1{k1}, xmm2\n");   /* 装饰符+无 EVEX
                                                               形式：不得静默
                                                               产出零字节 */
    asm_fail("cpu avx512f\nvpsllvq zmm1, zmm2, [rax]{1to4}\n");/* 广播 N 不符 */
    asm_fail("cpu avx2\nvpsraq zmm1, zmm2, 3\n");              /* 未启用 avx512f */

    /* ---------------- AVX-512 B5：标量转换的 EVEX 形式 ----------------
     * 期望字节由 NASM 3.02 对拍得出（temp/gs/cmp_b5cv.py，87 例）。
     * 五条实测结论：
     *   1. 同一族的舍入权限**不一致**，只能逐条查 SDM：`vcvtss2sd`
     *      （结果精度不降）与截断版 `vcvttss2si`/`vcvttsd2si` 属 **SAE
     *      族**（只收裸 `{sae}`）；`vcvtsd2ss`（精度下降）与不截断的
     *      `vcvtss2si`/`vcvtsd2si`、`vcvtsi2ss`/`vcvtsi2sd` 属 **ER 族**
     *      （只收 `{rn,rd,ru,rz}-sae`）。同族混写一律拒绝。
     *   2. 舍入/SAE 要求**寄存器源**：内存源写 `{rn-sae}` 报
     *      "embedded rounding ... only with a register source"，与 B4 一致。
     *   3. 掩码只在 ss2sd/sd2ss 的目的上成立；`*2si`（GPR 目的）与
     *      `si2ss`（SDM 无 `{k1}{z}`）都不接受掩码，数据行标 NM。
     *   4. 标量 `.LIG.`：P2 的 LL 恒 00，xmm 档次豁免 `avx512vl`。
     *   5. 低编号寄存器 + 无装饰符时仍走 VEX，字节不变；内存宽度随助记符
     *      的**源**元素宽度（ss→m32、sd→m64，与 W 位无关：`vcvtss2si r64,
     *      dword [rax]` 合法）。
     * 附：`{sae}`/`{rn-sae}` 挂目的与尾部独立式字节相同，tatum 两者都收，
     * NASM 只收尾部独立式（既有语法超集）。NASM 还收 NDS 的两操作数简写
     * （`vcvtss2sd xmm1, xmm2`），tatum 要求写全三操作数，属既有设计。 */
    /* VEX 回退：低编号寄存器无装饰符，字节与旧版本一致 */
    {
        const unsigned char w[] = {0xC5, 0xEA, 0x5A, 0xCB};
        asm_ok("cpu skylake-avx512\nvcvtss2sd xmm1, xmm2, xmm3\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xEB, 0x5A, 0xCB};
        asm_ok("cpu skylake-avx512\nvcvtsd2ss xmm1, xmm2, xmm3\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFA, 0x2D, 0xC2};
        asm_ok("cpu skylake-avx512\nvcvtss2si eax, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xFA, 0x2D, 0xC2};
        asm_ok("cpu skylake-avx512\nvcvtss2si rax, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFA, 0x2C, 0xC2};
        asm_ok("cpu skylake-avx512\nvcvttss2si eax, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFB, 0x2D, 0xC2};
        asm_ok("cpu skylake-avx512\nvcvtsd2si eax, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xFB, 0x2C, 0xC2};
        asm_ok("cpu skylake-avx512\nvcvttsd2si rax, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xEA, 0x2A, 0xC8};
        asm_ok("cpu skylake-avx512\nvcvtsi2ss xmm1, xmm2, eax\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xEA, 0x2A, 0xC8};
        asm_ok("cpu skylake-avx512\nvcvtsi2ss xmm1, xmm2, rax\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xEB, 0x2A, 0xC8};
        asm_ok("cpu skylake-avx512\nvcvtsi2sd xmm1, xmm2, eax\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xEB, 0x2A, 0xC8};
        asm_ok("cpu skylake-avx512\nvcvtsi2sd xmm1, xmm2, rax\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xEA, 0x5A, 0x08};
        asm_ok("cpu skylake-avx512\nvcvtss2sd xmm1, xmm2, dword [rax]\n",
               w, sizeof w);
    }
    /* 高编号寄存器强制 EVEX；LIG → P2 的 LL 恒 00 */
    {
        const unsigned char w[] = {0x62, 0xE1, 0x6E, 0x08, 0x5A, 0xC3};
        asm_ok("cpu skylake-avx512\nvcvtss2sd xmm16, xmm2, xmm3\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xB1, 0x6E, 0x08, 0x5A, 0xC8};
        asm_ok("cpu skylake-avx512\nvcvtss2sd xmm1, xmm2, xmm16\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE1, 0xEF, 0x08, 0x5A, 0xC3};
        asm_ok("cpu skylake-avx512\nvcvtsd2ss xmm16, xmm2, xmm3\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0x91, 0xEF, 0x08, 0x5A, 0xCE};
        asm_ok("cpu skylake-avx512\nvcvtsd2ss xmm1, xmm2, xmm30\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0x31, 0x7E, 0x08, 0x2D, 0xC0};
        asm_ok("cpu skylake-avx512\nvcvtss2si r8d, xmm16\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0x11, 0xFE, 0x08, 0x2D, 0xCE};
        asm_ok("cpu skylake-avx512\nvcvtss2si r9, xmm30\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0x31, 0x7E, 0x08, 0x2C, 0xC0};
        asm_ok("cpu skylake-avx512\nvcvttss2si r8d, xmm16\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0x31, 0x7F, 0x08, 0x2D, 0xC0};
        asm_ok("cpu skylake-avx512\nvcvtsd2si r8d, xmm16\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0x11, 0xFF, 0x08, 0x2C, 0xCE};
        asm_ok("cpu skylake-avx512\nvcvttsd2si r9, xmm30\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xC1, 0x6E, 0x08, 0x2A, 0xC1};
        asm_ok("cpu skylake-avx512\nvcvtsi2ss xmm16, xmm2, r9d\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xC1, 0xEB, 0x2A, 0xC9};
        asm_ok("cpu skylake-avx512\nvcvtsi2sd xmm1, xmm2, r9\n", w, sizeof w);
    }
    /* 掩码：只有 ss2sd/sd2ss 的目的可掩码 */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6E, 0x0B, 0x5A, 0xCB};
        asm_ok("cpu skylake-avx512\nvcvtss2sd xmm1{k3}, xmm2, xmm3\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6E, 0x8B, 0x5A, 0xCB};
        asm_ok("cpu skylake-avx512\nvcvtss2sd xmm1{k3}{z}, xmm2, xmm3\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xEF, 0x8D, 0x5A, 0xCB};
        asm_ok("cpu skylake-avx512\nvcvtsd2ss xmm1{k5}{z}, xmm2, xmm3\n",
               w, sizeof w);
    }
    /* SAE 族：ss2sd 与截断版 *2si（EVEX.b=1，LL 仍是舍入字段） */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6E, 0x18, 0x5A, 0xCB};
        asm_ok("cpu skylake-avx512\nvcvtss2sd xmm1, xmm2, xmm3, {sae}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6E, 0x9B, 0x5A, 0xCB};
        asm_ok("cpu skylake-avx512\nvcvtss2sd xmm1{k3}{z}, xmm2, xmm3, {sae}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE1, 0x6E, 0x18, 0x5A, 0xC3};
        asm_ok("cpu skylake-avx512\nvcvtss2sd xmm16, xmm2, xmm3, {sae}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7E, 0x18, 0x2C, 0xC2};
        asm_ok("cpu skylake-avx512\nvcvttss2si eax, xmm2, {sae}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0x31, 0x7E, 0x18, 0x2C, 0xC0};
        asm_ok("cpu skylake-avx512\nvcvttss2si r8d, xmm16, {sae}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFF, 0x18, 0x2C, 0xC2};
        asm_ok("cpu skylake-avx512\nvcvttsd2si rax, xmm2, {sae}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0x11, 0xFF, 0x18, 0x2C, 0xCE};
        asm_ok("cpu skylake-avx512\nvcvttsd2si r9, xmm30, {sae}\n",
               w, sizeof w);
    }
    /* ER 族：sd2ss 与不截断的 *2si、si2ss，四种舍入模式 */
    {
        const unsigned char w[] = {0x62, 0xF1, 0xEF, 0x18, 0x5A, 0xCB};
        asm_ok("cpu skylake-avx512\nvcvtsd2ss xmm1, xmm2, xmm3, {rn-sae}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xEF, 0x78, 0x5A, 0xCB};
        asm_ok("cpu skylake-avx512\nvcvtsd2ss xmm1, xmm2, xmm3, {rz-sae}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE1, 0xEF, 0x58, 0x5A, 0xC3};
        asm_ok("cpu skylake-avx512\nvcvtsd2ss xmm16, xmm2, xmm3, {ru-sae}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xEF, 0x38, 0x5A, 0xCB};
        asm_ok("cpu skylake-avx512\nvcvtsd2ss xmm1, xmm2, xmm3, {rd-sae}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7E, 0x18, 0x2D, 0xC2};
        asm_ok("cpu skylake-avx512\nvcvtss2si eax, xmm2, {rn-sae}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFE, 0x78, 0x2D, 0xC2};
        asm_ok("cpu skylake-avx512\nvcvtss2si rax, xmm2, {rz-sae}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0x31, 0x7E, 0x38, 0x2D, 0xC0};
        asm_ok("cpu skylake-avx512\nvcvtss2si r8d, xmm16, {rd-sae}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7F, 0x78, 0x2D, 0xC2};
        asm_ok("cpu skylake-avx512\nvcvtsd2si eax, xmm2, {rz-sae}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0x11, 0xFF, 0x58, 0x2D, 0xCE};
        asm_ok("cpu skylake-avx512\nvcvtsd2si r9, xmm30, {ru-sae}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6E, 0x18, 0x2A, 0xC8};
        asm_ok("cpu skylake-avx512\nvcvtsi2ss xmm1, xmm2, eax, {rn-sae}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xD1, 0x6E, 0x78, 0x2A, 0xC9};
        asm_ok("cpu skylake-avx512\nvcvtsi2ss xmm1, xmm2, r9d, {rz-sae}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xEF, 0x58, 0x2A, 0xC8};
        asm_ok("cpu skylake-avx512\nvcvtsi2sd xmm1, xmm2, rax, {ru-sae}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xD1, 0xEF, 0x38, 0x2A, 0xC9};
        asm_ok("cpu skylake-avx512\nvcvtsi2sd xmm1, xmm2, r9, {rd-sae}\n",
               w, sizeof w);
    }
    /* 内存源：disp8 按 T4（m32）/T8（m64）压缩，VEX 侧不压缩 */
    {
        const unsigned char w[] = {0x62, 0xE1, 0x6E, 0x08, 0x5A, 0x40, 0x01};
        asm_ok("cpu skylake-avx512\nvcvtss2sd xmm16, xmm2, dword [rax+4]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE1, 0x6E, 0x08, 0x5A, 0x40, 0x04};
        asm_ok("cpu skylake-avx512\nvcvtss2sd xmm16, xmm2, [rax+16]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE1, 0xEF, 0x08, 0x5A, 0x40, 0x01};
        asm_ok("cpu skylake-avx512\nvcvtsd2ss xmm16, xmm2, qword [rax+8]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE1, 0xEF, 0x08, 0x5A, 0x40, 0x04};
        asm_ok("cpu skylake-avx512\nvcvtsd2ss xmm16, xmm2, [rax+32]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0x7A, 0x2D, 0x40, 0x04};
        asm_ok("cpu skylake-avx512\nvcvtss2si r8d, [rax+4]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0x7A, 0x2D, 0x40, 0x08};
        asm_ok("cpu skylake-avx512\nvcvtss2si r8d, dword [rax+8]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0x7B, 0x2D, 0x40, 0x10};
        asm_ok("cpu skylake-avx512\nvcvtsd2si r8d, qword [rax+16]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0x61, 0xFB, 0x2C, 0x48, 0xF8};
        asm_ok("cpu skylake-avx512\nvcvttsd2si r9, [rax-8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE1, 0x6E, 0x08, 0x2A, 0x40, 0x01};
        asm_ok("cpu skylake-avx512\nvcvtsi2ss xmm16, xmm2, dword [rax+4]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xEB, 0x2A, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvcvtsi2sd xmm1, xmm2, qword [rax+8]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xEA, 0x2A, 0x48, 0x07};
        asm_ok("cpu skylake-avx512\nvcvtsi2ss xmm1, xmm2, dword [rax+7]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xEA, 0x5A, 0x48, 0x07};
        asm_ok("cpu skylake-avx512\nvcvtss2sd xmm1, xmm2, [rax+7]\n",
               w, sizeof w);
    }
    /* 等价写法：装饰符挂目的（NASM 拒绝此写法，tatum 有意收） */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6E, 0x18, 0x5A, 0xCB};
        asm_ok("cpu skylake-avx512\nvcvtss2sd xmm1{sae}, xmm2, xmm3", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE1, 0xEF, 0x18, 0x5A, 0xC3};
        asm_ok("cpu skylake-avx512\nvcvtsd2ss xmm16{rn-sae}, xmm2, xmm3", w, sizeof w);
    }
    /* 错误路径 */
    asm_fail("cpu skylake-avx512\nvcvtss2si eax{k1}, xmm2\n");          /* NM */
    asm_fail("cpu skylake-avx512\nvcvtss2si r8{k1}{z}, xmm2\n");       /* NM */
    asm_fail("cpu skylake-avx512\nvcvtsi2ss xmm1{k2}{z}, xmm2, eax\n"); /* NM */
    asm_fail("cpu skylake-avx512\nvcvtsi2sd xmm1{k4}, xmm2, rax\n");    /* NM */
    asm_fail("cpu skylake-avx512\nvcvtss2sd xmm1, xmm2, xmm3, {rn-sae}\n");
    asm_fail("cpu skylake-avx512\nvcvtsd2ss xmm1, xmm2, xmm3, {sae}\n");
    asm_fail("cpu skylake-avx512\nvcvtss2si eax, xmm2, {sae}\n");
    asm_fail("cpu skylake-avx512\nvcvtsi2ss xmm1, xmm2, eax, {sae}\n");
    asm_fail("cpu skylake-avx512\nvcvttss2si eax, xmm2, {rn-sae}\n");
    asm_fail("cpu skylake-avx512\nvcvttsd2si rax, xmm2, {rz-sae}\n");
    /* 舍入/SAE 要求寄存器源 */
    asm_fail("cpu skylake-avx512\nvcvtss2si eax, dword [rax], {rn-sae}\n");
    asm_fail("cpu skylake-avx512\nvcvtsd2ss xmm1, xmm2, qword [rax], {rn-sae}\n");
    asm_fail("cpu skylake-avx512\nvcvtss2sd xmm1, xmm2, dword [rax], {sae}\n");
    /* 内存宽度随源元素宽度 */
    asm_fail("cpu skylake-avx512\nvcvtss2sd xmm1, xmm2, qword [rax]\n");
    asm_fail("cpu skylake-avx512\nvcvtsd2ss xmm1, xmm2, dword [rax]\n");
    asm_fail("cpu skylake-avx512\nvcvtss2si eax, qword [rax]\n");
    asm_fail("cpu skylake-avx512\nvcvtsd2si eax, dword [rax]\n");
    /* 标量形式不收 ymm/zmm，参数个数固定 */
    asm_fail("cpu skylake-avx512\nvcvtss2sd ymm1, ymm2, xmm3\n");
    asm_fail("cpu skylake-avx512\nvcvtsd2ss zmm1, zmm2, xmm3\n");
    asm_fail("cpu skylake-avx512\nvcvtsi2ss zmm1, zmm2, eax\n");
    asm_fail("cpu skylake-avx512\nvcvtss2sd xmm1, xmm2, xmm3, xmm4\n");
    asm_fail("cpu skylake-avx512\nvcvtss2si\n");
    /* cpu 门控：LIG 标量豁免 VL，但没有 F 就编不出 EVEX */
    asm_fail("cpu avx2\nvcvtss2sd xmm16, xmm2, xmm3\n");
    asm_fail("cpu avx2\nvcvtss2si r8d, xmm16\n");

    /* ---------------- AVX-512 B5：vcmpps/vcmppd/vcmpss/vcmpsd 的 k 目的形态 ----------------
     * 期望字节由 NASM 3.02 对拍得出（temp/gs/cmp_b5k.py，101 例）。
     * 六条实测结论：
     *   1. EVEX 版把结果写进**掩码寄存器**，与 VEX 形式仅靠目的类型区分
     *      （k vs xmm），同助记符共存不歧义；`{k2}` 是**合并掩码**（写进
     *      EVEX.aaa，被屏蔽的位保留旧值），故 `{z}` 一律拒绝（NASM 报
     *      unsupported mode decorator）。
     *   2. 谓词仍是 `imm8`（低 5 位有效），**没有**换成操作码扩展；位 5-7
     *      保留但 NASM 与本实现都不校验（`255` 照收）。
     *   3. 打包形式有广播（ps→`m32bcst`/T4、pd→`m64bcst`/T8），标量形式
     *      **没有**（`{1to1}` 两侧都拒）；full 向量按 64/32/16 取 T*，
     *      `[rax+0x40]` 三个宽度都落在 disp8=1。
     *   4. `{sae}` 只在 512 位打包形式与 LIG 标量上成立（`!lig && l != 2`
     *      的既有规则），且**要求寄存器源**——广播与 SAE 抢 EVEX.b。
     *   5. NASM 把 `{sae}` 写在 **imm8 之前**（`vcmpps k1, zmm2, zmm3,
     *      {sae}, 0`），这是本片对解析器的唯一改动：独立装饰符组不再限定
     *      最后一段，可出现在任意操作数之后。tatum 仍额外接受尾部独立式
     *      与「挂目的」两种等价写法（见下方超集段）。
     *   6. 源宽度必须与形式一致，标量只收 xmm；zmm 只要 `avx512f`，
     *      xmm/ymm 额外要 `avx512vl`，标量 LIG 豁免 VL。 */
    /* 基本形态：三宽度寄存器源（EVEX 目的为掩码寄存器） */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x08, 0xC2, 0xCB, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpps k1, xmm2, xmm3, 0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x28, 0xC2, 0xCB, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpps k1, ymm2, ymm3, 0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x48, 0xC2, 0xCB, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpps k1, zmm2, zmm3, 0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x08, 0xC2, 0xCB, 0x00};
        asm_ok("cpu skylake-avx512\nvcmppd k1, xmm2, xmm3, 0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x28, 0xC2, 0xCB, 0x00};
        asm_ok("cpu skylake-avx512\nvcmppd k1, ymm2, ymm3, 0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x48, 0xC2, 0xCB, 0x00};
        asm_ok("cpu skylake-avx512\nvcmppd k1, zmm2, zmm3, 0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6E, 0x08, 0xC2, 0xCB, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpss k1, xmm2, xmm3, 0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xEF, 0x08, 0xC2, 0xCB, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpsd k1, xmm2, xmm3, 0\n", w, sizeof w);
    }
    /* VEX 形式仍在：xmm 目的 + 低编号寄存器，字节不变 */
    {
        const unsigned char w[] = {0xC5, 0xE8, 0xC2, 0xCB, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpps xmm1, xmm2, xmm3, 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xEC, 0xC2, 0xCB, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpps ymm1, ymm2, ymm3, 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xE9, 0xC2, 0xCB, 0x00};
        asm_ok("cpu skylake-avx512\nvcmppd xmm1, xmm2, xmm3, 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xEA, 0xC2, 0xCB, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpss xmm1, xmm2, xmm3, 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xEB, 0xC2, 0xCB, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpsd xmm1, xmm2, xmm3, 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xE8, 0xC2, 0x08, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpps xmm1, xmm2, [rax], 0\n",
               w, sizeof w);
    }
    /* 内存源：full 向量按自身宽度取元组，标量按 T4/T8；不整除退 disp32 */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x48, 0xC2, 0x08, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpps k1, zmm2, [rax], 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x48, 0xC2, 0x48, 0x01, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpps k1, zmm2, [rax+0x40], 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x28, 0xC2, 0x48, 0x01, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpps k1, ymm2, [rax+32], 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x08, 0xC2, 0x48, 0x01, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpps k1, xmm2, [rax+16], 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x48, 0xC2, 0x48, 0x01, 0x00};
        asm_ok("cpu skylake-avx512\nvcmppd k1, zmm2, [rax+0x40], 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x48, 0xC2, 0x88, 0x3F, 0x00, 0x00, 0x00, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpps k1, zmm2, [rax+63], 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6E, 0x08, 0xC2, 0x48, 0x01, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpss k1, xmm2, [rax+4], 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xEF, 0x08, 0xC2, 0x48, 0x01, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpsd k1, xmm2, [rax+8], 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6E, 0x08, 0xC2, 0x48, 0x01, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpss k1, xmm2, dword [rax+4], 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xEF, 0x08, 0xC2, 0x48, 0x02, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpsd k1, xmm2, qword [rax+16], 0\n",
               w, sizeof w);
    }
    /* 广播：ps→m32bcst（T4）、pd→m64bcst（T8），标量无广播 */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x58, 0xC2, 0x08, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpps k1, zmm2, dword [rax]{1to16}, 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x38, 0xC2, 0x08, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpps k1, ymm2, dword [rax]{1to8}, 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x18, 0xC2, 0x08, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpps k1, xmm2, dword [rax]{1to4}, 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x58, 0xC2, 0x08, 0x00};
        asm_ok("cpu skylake-avx512\nvcmppd k1, zmm2, qword [rax]{1to8}, 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x38, 0xC2, 0x08, 0x00};
        asm_ok("cpu skylake-avx512\nvcmppd k1, ymm2, qword [rax]{1to4}, 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x18, 0xC2, 0x08, 0x00};
        asm_ok("cpu skylake-avx512\nvcmppd k1, xmm2, qword [rax]{1to2}, 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x58, 0xC2, 0x48, 0x10, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpps k1, zmm2, dword [rax+0x40]{1to16}, 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x58, 0xC2, 0x48, 0x08, 0x00};
        asm_ok("cpu skylake-avx512\nvcmppd k1, zmm2, qword [rax+0x40]{1to8}, 0\n",
               w, sizeof w);
    }
    /* 写掩码：{k2} 是合并掩码（EVEX.aaa），不是零化 */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x4A, 0xC2, 0xCB, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpps k1{k2}, zmm2, zmm3, 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x2A, 0xC2, 0xCB, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpps k1{k2}, ymm2, ymm3, 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x0A, 0xC2, 0xCB, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpps k1{k2}, xmm2, xmm3, 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x4F, 0xC2, 0xCB, 0x00};
        asm_ok("cpu skylake-avx512\nvcmppd k1{k7}, zmm2, zmm3, 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6E, 0x0A, 0xC2, 0xCB, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpss k1{k2}, xmm2, xmm3, 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xEF, 0x0A, 0xC2, 0xCB, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpsd k1{k2}, xmm2, xmm3, 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x49, 0xC2, 0xC3, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpps k0{k1}, zmm2, zmm3, 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x4E, 0xC2, 0xFB, 0x1F};
        asm_ok("cpu skylake-avx512\nvcmpps k7{k6}, zmm2, zmm3, 31\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x5C, 0xC2, 0x18, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpps k3{k4}, zmm2, dword [rax]{1to16}, 0\n",
               w, sizeof w);
    }
    /* 谓词：0..31 全合法，>31 的保留位两侧都不校验 */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x48, 0xC2, 0xCB, 0x01};
        asm_ok("cpu skylake-avx512\nvcmpps k1, zmm2, zmm3, 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x48, 0xC2, 0xCB, 0x07};
        asm_ok("cpu skylake-avx512\nvcmpps k1, zmm2, zmm3, 7\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x48, 0xC2, 0xCB, 0x08};
        asm_ok("cpu skylake-avx512\nvcmpps k1, zmm2, zmm3, 8\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x48, 0xC2, 0xCB, 0x0F};
        asm_ok("cpu skylake-avx512\nvcmpps k1, zmm2, zmm3, 15\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x48, 0xC2, 0xCB, 0x10};
        asm_ok("cpu skylake-avx512\nvcmpps k1, zmm2, zmm3, 16\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x48, 0xC2, 0xCB, 0x1F};
        asm_ok("cpu skylake-avx512\nvcmpps k1, zmm2, zmm3, 31\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x48, 0xC2, 0xCB, 0x20};
        asm_ok("cpu skylake-avx512\nvcmpps k1, zmm2, zmm3, 32\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x48, 0xC2, 0xCB, 0xFF};
        asm_ok("cpu skylake-avx512\nvcmpps k1, zmm2, zmm3, 255\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x48, 0xC2, 0xCB, 0x1F};
        asm_ok("cpu skylake-avx512\nvcmppd k1, zmm2, zmm3, 0x1F\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6E, 0x08, 0xC2, 0xCB, 0x02};
        asm_ok("cpu skylake-avx512\nvcmpss k1, xmm2, xmm3, 2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xEF, 0x08, 0xC2, 0xCB, 0x04};
        asm_ok("cpu skylake-avx512\nvcmpsd k1, xmm2, xmm3, 4\n", w, sizeof w);
    }
    /* {sae}：仅 512 位打包与 LIG 标量；NASM 写法在 imm8 之前 */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x18, 0xC2, 0xCB, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpps k1, zmm2, zmm3, {sae}, 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x18, 0xC2, 0xCB, 0x00};
        asm_ok("cpu skylake-avx512\nvcmppd k1, zmm2, zmm3, {sae}, 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6E, 0x18, 0xC2, 0xCB, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpss k1, xmm2, xmm3, {sae}, 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xEF, 0x18, 0xC2, 0xCB, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpsd k1, xmm2, xmm3, {sae}, 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x1A, 0xC2, 0xCB, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpps k1{k2}, zmm2, zmm3, {sae}, 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x1A, 0xC2, 0xCB, 0x1F};
        asm_ok("cpu skylake-avx512\nvcmpps k1{k2}, zmm2, zmm3, {sae}, 0x1F\n",
               w, sizeof w);
    }
    /* 高编号向量源：EVEX 扩展位 */
    {
        const unsigned char w[] = {0x62, 0x91, 0x7C, 0x40, 0xC2, 0xCF, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpps k1, zmm16, zmm31, 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xB1, 0x0C, 0x40, 0xC2, 0xC9, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpps k1, zmm30, zmm17, 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0x91, 0xFD, 0x40, 0xC2, 0xCF, 0x00};
        asm_ok("cpu skylake-avx512\nvcmppd k1, zmm16, zmm31, 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0x91, 0x7C, 0x20, 0xC2, 0xCF, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpps k1, ymm16, ymm31, 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0x91, 0x7C, 0x00, 0xC2, 0xCF, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpps k1, xmm16, xmm31, 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0x91, 0x7E, 0x00, 0xC2, 0xCF, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpss k1, xmm16, xmm31, 0\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0x91, 0xFF, 0x00, 0xC2, 0xCF, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpsd k1, xmm16, xmm31, 0\n",
               w, sizeof w);
    }
    /* 等价写法：尾部独立 {sae} 与挂目的（NASM 只收 imm8 之前的那种） */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x18, 0xC2, 0xCB, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpps k1, zmm2, zmm3, 0, {sae}", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x18, 0xC2, 0xCB, 0x00};
        asm_ok("cpu skylake-avx512\nvcmpps k1{sae}, zmm2, zmm3, 0", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x1A, 0xC2, 0xCB, 0x00};
        asm_ok("cpu skylake-avx512\nvcmppd k1{k2}, zmm2, zmm3, 0, {sae}", w, sizeof w);
    }
    /* 错误路径 */
    asm_fail("cpu skylake-avx512\nvcmpps k1{k2}{z}, zmm2, zmm3, 0\n");   /* 掩码目的不能零化 */
    asm_fail("cpu skylake-avx512\nvcmpss k1{k2}{z}, xmm2, xmm3, 0\n");
    asm_fail("cpu skylake-avx512\nvcmpps xmm1, zmm2, zmm3, 0\n");       /* 目的须为 k */
    asm_fail("cpu skylake-avx512\nvcmpps k1, xmm2, zmm3, 0\n");         /* 源宽度一致 */
    asm_fail("cpu skylake-avx512\nvcmppd k1, ymm2, xmm3, 0\n");
    asm_fail("cpu skylake-avx512\nvcmpss k1, ymm2, ymm3, 0\n");         /* 标量只收 xmm */
    asm_fail("cpu skylake-avx512\nvcmpsd k1, zmm2, zmm3, 0\n");
    asm_fail("cpu skylake-avx512\nvcmpps k1, zmm2, zmm3\n");            /* 缺 imm8 */
    asm_fail("cpu skylake-avx512\nvcmpps k1, zmm2, zmm3, 0, 1\n");      /* 参数过多 */
    asm_fail("cpu skylake-avx512\nvcmpps k1\n");
    asm_fail("cpu skylake-avx512\nvcmpss k1, xmm2, dword [rax]{1to4}, 0\n"); /* 标量无广播 */
    asm_fail("cpu skylake-avx512\nvcmpsd k1, xmm2, qword [rax]{1to2}, 0\n");
    asm_fail("cpu skylake-avx512\nvcmpps k1, zmm2, dword [rax]{1to8}, 0\n");  /* 广播数量 */
    asm_fail("cpu skylake-avx512\nvcmpps k1, ymm2, dword [rax]{1to16}, 0\n");
    asm_fail("cpu skylake-avx512\nvcmppd k1, zmm2, qword [rax]{1to4}, 0\n");
    asm_fail("cpu skylake-avx512\nvcmpps k1, zmm2, qword [rax+8], 0\n");      /* 内存宽度 */
    asm_fail("cpu skylake-avx512\nvcmppd k1, zmm2, dword [rax+4], 0\n");
    /* {sae}：只在 512 位打包形式，且要求寄存器源 */
    asm_fail("cpu skylake-avx512\nvcmpps k1, ymm2, ymm3, {sae}, 0\n");
    asm_fail("cpu skylake-avx512\nvcmpps k1, xmm2, xmm3, {sae}, 0\n");
    asm_fail("cpu skylake-avx512\nvcmpps k1, zmm2, [rax], {sae}, 0\n");
    asm_fail("cpu skylake-avx512\nvcmpps k1, zmm2, dword [rax]{1to16}, {sae}, 0\n");
    /* 本族只接受裸 {sae} */
    asm_fail("cpu skylake-avx512\nvcmpps k1, zmm2, zmm3, {rn-sae}, 0\n");
    asm_fail("cpu skylake-avx512\nvcmpsd k1, xmm2, xmm3, {rz-sae}, 0\n");
    asm_fail("cpu skylake-avx512\nvcmpps k1{k0}, zmm2, zmm3, 0\n");     /* {k0} 非法 */
    /* cpu 门控：zmm 只要 F，xmm/ymm 额外要 VL，标量 LIG 豁免 VL */
    asm_fail("cpu avx2\nvcmpps k1, zmm2, zmm3, 0\n");
    asm_fail("cpu avx512f\nvcmpps k1, xmm2, xmm3, 0\n");
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x08, 0xC2, 0xCB, 0x00};
        asm_ok("cpu avx512vl\nvcmpps k1, xmm2, xmm3, 0\n", w, sizeof w);
    }

    /* ---------------- D1 FMA3：vfmadd/vfmsub/vfnmadd/vfnmsub 的
     * 132/213/231 三种累加顺序 ----------------
     * 期望字节由 NASM 3.02 对拍得出（temp/gs/cmp_fma.py，461 例）。
     * 六条实测结论：
     *   1. 编码是三维坐标：族（fmadd/fmsub/fnmadd/fnmsub/fmaddsub/
     *      fmsubadd）x 变体（132→`9x`/213→`Ax`/231→`Bx`）x 元素。
     *      ps 与 pd 同操作码只差 W 位；**ss/sd 是 ps/pd 的操作码 +1**
     *      （`vfmadd132ps:98` 对 `vfmadd132ss:99`），addsub 两族无标量。
     *   2. 复用 VEX 与 EVEX 两条既有路径，没有新增匹配或发射代码：
     *      12 个 `$group` 宏把 60 个助记符压成 62 行模板数据。
     *   3. FMA 属 **ER 族**：`{rn-sae}` 一族只在 512 位打包形式与 LIG
     *      标量上成立，且要求寄存器源（广播与舍入抢 EVEX.b）；裸 `{sae}`
     *      一律拒绝——与 `vaddps` 权限完全同构。
     *   4. 打包形式有广播（ps→`m32bcst`/T4、pd→`m64bcst`/T8），标量
     *      **没有**（`{1to1}`/`{1to2}` 两侧都拒）。
     *   5. 本片顺带修掉一个**跨片门控缺陷**：`dispatch_insn` 曾按助记符
     *      首个形式的 `feat` 前置拦截，而 FMA 的 VEX 行要 `fma`、EVEX 行
     *      只要 `avx512f`，偏偏 `avx512f` 的能力闭包父级是 `avx2`、**不含
     *      `fma`**，于是 `cpu avx512f` 编不出任何 EVEX FMA。改为逐形式
     *      检查并记缺口继续试（见块尾门控段）。
     *   6. 同一操作数上两个舍入装饰符：NASM 静默接受（给出无意义字节），
     *      tatum 报重复——更严，属正确行为，单列 STRICT 段。 */
    /* vfmadd132ps */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0x98, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd132ps xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x6D, 0x98, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd132ps ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0x98, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd132ps zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0xCC, 0x98, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd132ps zmm1{k4}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0x98, 0x48, 0x10};
        asm_ok("cpu skylake-avx512\nvfmadd132ps zmm1, zmm2, dword [rax+0x40]{1to16}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0x98, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvfmadd132ps zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x18, 0x98, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd132ps zmm1, zmm2, zmm3, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x6D, 0x28, 0x98, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmadd132ps ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    /* vfmadd132pd */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0x98, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd132pd xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xED, 0x98, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd132pd ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0x98, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd132pd zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0xCC, 0x98, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd132pd zmm1{k4}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0x98, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfmadd132pd zmm1, zmm2, qword [rax+0x40]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0x98, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvfmadd132pd zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x18, 0x98, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd132pd zmm1, zmm2, zmm3, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0xED, 0x28, 0x98, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmadd132pd ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    /* vfmadd132ss */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0x99, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd132ss xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x6D, 0x08, 0x99, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmadd132ss xmm16, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x8A, 0x99, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd132ss xmm1{k2}{z}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0x99, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfmadd132ss xmm1, xmm2, dword [rax+8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0x99, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd132ss xmm1, xmm2, xmm3, {ru-sae}\n", w, sizeof w);
    }
    /* vfmadd132sd */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0x99, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd132sd xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0xED, 0x08, 0x99, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmadd132sd xmm16, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x8A, 0x99, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd132sd xmm1{k2}{z}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0x99, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfmadd132sd xmm1, xmm2, qword [rax+8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0x99, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd132sd xmm1, xmm2, xmm3, {ru-sae}\n", w, sizeof w);
    }
    /* vfmadd213ps */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0xA8, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd213ps xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x6D, 0xA8, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd213ps ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0xA8, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd213ps zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0xCC, 0xA8, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd213ps zmm1{k4}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0xA8, 0x48, 0x10};
        asm_ok("cpu skylake-avx512\nvfmadd213ps zmm1, zmm2, dword [rax+0x40]{1to16}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0xA8, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvfmadd213ps zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x18, 0xA8, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd213ps zmm1, zmm2, zmm3, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x6D, 0x28, 0xA8, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmadd213ps ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    /* vfmadd213pd */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0xA8, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd213pd xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xED, 0xA8, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd213pd ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0xA8, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd213pd zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0xCC, 0xA8, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd213pd zmm1{k4}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0xA8, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfmadd213pd zmm1, zmm2, qword [rax+0x40]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0xA8, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvfmadd213pd zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x18, 0xA8, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd213pd zmm1, zmm2, zmm3, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0xED, 0x28, 0xA8, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmadd213pd ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    /* vfmadd213ss */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0xA9, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd213ss xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x6D, 0x08, 0xA9, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmadd213ss xmm16, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x8A, 0xA9, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd213ss xmm1{k2}{z}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0xA9, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfmadd213ss xmm1, xmm2, dword [rax+8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0xA9, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd213ss xmm1, xmm2, xmm3, {ru-sae}\n", w, sizeof w);
    }
    /* vfmadd213sd */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0xA9, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd213sd xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0xED, 0x08, 0xA9, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmadd213sd xmm16, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x8A, 0xA9, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd213sd xmm1{k2}{z}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0xA9, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfmadd213sd xmm1, xmm2, qword [rax+8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0xA9, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd213sd xmm1, xmm2, xmm3, {ru-sae}\n", w, sizeof w);
    }
    /* vfmadd231ps */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0xB8, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd231ps xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x6D, 0xB8, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd231ps ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0xB8, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd231ps zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0xCC, 0xB8, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd231ps zmm1{k4}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0xB8, 0x48, 0x10};
        asm_ok("cpu skylake-avx512\nvfmadd231ps zmm1, zmm2, dword [rax+0x40]{1to16}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0xB8, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvfmadd231ps zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x18, 0xB8, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd231ps zmm1, zmm2, zmm3, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x6D, 0x28, 0xB8, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmadd231ps ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    /* vfmadd231pd */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0xB8, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd231pd xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xED, 0xB8, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd231pd ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0xB8, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd231pd zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0xCC, 0xB8, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd231pd zmm1{k4}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0xB8, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfmadd231pd zmm1, zmm2, qword [rax+0x40]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0xB8, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvfmadd231pd zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x18, 0xB8, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd231pd zmm1, zmm2, zmm3, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0xED, 0x28, 0xB8, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmadd231pd ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    /* vfmadd231ss */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0xB9, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd231ss xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x6D, 0x08, 0xB9, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmadd231ss xmm16, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x8A, 0xB9, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd231ss xmm1{k2}{z}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0xB9, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfmadd231ss xmm1, xmm2, dword [rax+8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0xB9, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd231ss xmm1, xmm2, xmm3, {ru-sae}\n", w, sizeof w);
    }
    /* vfmadd231sd */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0xB9, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd231sd xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0xED, 0x08, 0xB9, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmadd231sd xmm16, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x8A, 0xB9, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd231sd xmm1{k2}{z}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0xB9, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfmadd231sd xmm1, xmm2, qword [rax+8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0xB9, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd231sd xmm1, xmm2, xmm3, {ru-sae}\n", w, sizeof w);
    }
    /* vfmsub132ps */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0x9A, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub132ps xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x6D, 0x9A, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub132ps ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0x9A, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub132ps zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0xCC, 0x9A, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub132ps zmm1{k4}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0x9A, 0x48, 0x10};
        asm_ok("cpu skylake-avx512\nvfmsub132ps zmm1, zmm2, dword [rax+0x40]{1to16}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0x9A, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvfmsub132ps zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x18, 0x9A, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub132ps zmm1, zmm2, zmm3, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x6D, 0x28, 0x9A, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmsub132ps ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    /* vfmsub132pd */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0x9A, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub132pd xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xED, 0x9A, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub132pd ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0x9A, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub132pd zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0xCC, 0x9A, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub132pd zmm1{k4}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0x9A, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfmsub132pd zmm1, zmm2, qword [rax+0x40]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0x9A, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvfmsub132pd zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x18, 0x9A, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub132pd zmm1, zmm2, zmm3, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0xED, 0x28, 0x9A, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmsub132pd ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    /* vfmsub132ss */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0x9B, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub132ss xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x6D, 0x08, 0x9B, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmsub132ss xmm16, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x8A, 0x9B, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub132ss xmm1{k2}{z}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0x9B, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfmsub132ss xmm1, xmm2, dword [rax+8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0x9B, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub132ss xmm1, xmm2, xmm3, {ru-sae}\n", w, sizeof w);
    }
    /* vfmsub132sd */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0x9B, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub132sd xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0xED, 0x08, 0x9B, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmsub132sd xmm16, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x8A, 0x9B, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub132sd xmm1{k2}{z}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0x9B, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfmsub132sd xmm1, xmm2, qword [rax+8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0x9B, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub132sd xmm1, xmm2, xmm3, {ru-sae}\n", w, sizeof w);
    }
    /* vfmsub213ps */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0xAA, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub213ps xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x6D, 0xAA, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub213ps ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0xAA, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub213ps zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0xCC, 0xAA, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub213ps zmm1{k4}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0xAA, 0x48, 0x10};
        asm_ok("cpu skylake-avx512\nvfmsub213ps zmm1, zmm2, dword [rax+0x40]{1to16}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0xAA, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvfmsub213ps zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x18, 0xAA, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub213ps zmm1, zmm2, zmm3, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x6D, 0x28, 0xAA, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmsub213ps ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    /* vfmsub213pd */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0xAA, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub213pd xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xED, 0xAA, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub213pd ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0xAA, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub213pd zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0xCC, 0xAA, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub213pd zmm1{k4}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0xAA, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfmsub213pd zmm1, zmm2, qword [rax+0x40]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0xAA, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvfmsub213pd zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x18, 0xAA, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub213pd zmm1, zmm2, zmm3, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0xED, 0x28, 0xAA, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmsub213pd ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    /* vfmsub213ss */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0xAB, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub213ss xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x6D, 0x08, 0xAB, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmsub213ss xmm16, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x8A, 0xAB, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub213ss xmm1{k2}{z}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0xAB, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfmsub213ss xmm1, xmm2, dword [rax+8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0xAB, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub213ss xmm1, xmm2, xmm3, {ru-sae}\n", w, sizeof w);
    }
    /* vfmsub213sd */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0xAB, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub213sd xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0xED, 0x08, 0xAB, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmsub213sd xmm16, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x8A, 0xAB, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub213sd xmm1{k2}{z}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0xAB, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfmsub213sd xmm1, xmm2, qword [rax+8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0xAB, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub213sd xmm1, xmm2, xmm3, {ru-sae}\n", w, sizeof w);
    }
    /* vfmsub231ps */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0xBA, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub231ps xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x6D, 0xBA, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub231ps ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0xBA, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub231ps zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0xCC, 0xBA, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub231ps zmm1{k4}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0xBA, 0x48, 0x10};
        asm_ok("cpu skylake-avx512\nvfmsub231ps zmm1, zmm2, dword [rax+0x40]{1to16}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0xBA, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvfmsub231ps zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x18, 0xBA, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub231ps zmm1, zmm2, zmm3, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x6D, 0x28, 0xBA, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmsub231ps ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    /* vfmsub231pd */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0xBA, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub231pd xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xED, 0xBA, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub231pd ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0xBA, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub231pd zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0xCC, 0xBA, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub231pd zmm1{k4}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0xBA, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfmsub231pd zmm1, zmm2, qword [rax+0x40]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0xBA, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvfmsub231pd zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x18, 0xBA, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub231pd zmm1, zmm2, zmm3, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0xED, 0x28, 0xBA, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmsub231pd ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    /* vfmsub231ss */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0xBB, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub231ss xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x6D, 0x08, 0xBB, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmsub231ss xmm16, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x8A, 0xBB, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub231ss xmm1{k2}{z}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0xBB, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfmsub231ss xmm1, xmm2, dword [rax+8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0xBB, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub231ss xmm1, xmm2, xmm3, {ru-sae}\n", w, sizeof w);
    }
    /* vfmsub231sd */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0xBB, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub231sd xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0xED, 0x08, 0xBB, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmsub231sd xmm16, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x8A, 0xBB, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub231sd xmm1{k2}{z}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0xBB, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfmsub231sd xmm1, xmm2, qword [rax+8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0xBB, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsub231sd xmm1, xmm2, xmm3, {ru-sae}\n", w, sizeof w);
    }
    /* vfnmadd132ps */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0x9C, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd132ps xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x6D, 0x9C, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd132ps ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0x9C, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd132ps zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0xCC, 0x9C, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd132ps zmm1{k4}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0x9C, 0x48, 0x10};
        asm_ok("cpu skylake-avx512\nvfnmadd132ps zmm1, zmm2, dword [rax+0x40]{1to16}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0x9C, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvfnmadd132ps zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x18, 0x9C, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd132ps zmm1, zmm2, zmm3, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x6D, 0x28, 0x9C, 0xC3};
        asm_ok("cpu skylake-avx512\nvfnmadd132ps ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    /* vfnmadd132pd */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0x9C, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd132pd xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xED, 0x9C, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd132pd ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0x9C, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd132pd zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0xCC, 0x9C, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd132pd zmm1{k4}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0x9C, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfnmadd132pd zmm1, zmm2, qword [rax+0x40]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0x9C, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvfnmadd132pd zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x18, 0x9C, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd132pd zmm1, zmm2, zmm3, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0xED, 0x28, 0x9C, 0xC3};
        asm_ok("cpu skylake-avx512\nvfnmadd132pd ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    /* vfnmadd132ss */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0x9D, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd132ss xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x6D, 0x08, 0x9D, 0xC3};
        asm_ok("cpu skylake-avx512\nvfnmadd132ss xmm16, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x8A, 0x9D, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd132ss xmm1{k2}{z}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0x9D, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfnmadd132ss xmm1, xmm2, dword [rax+8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0x9D, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd132ss xmm1, xmm2, xmm3, {ru-sae}\n", w, sizeof w);
    }
    /* vfnmadd132sd */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0x9D, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd132sd xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0xED, 0x08, 0x9D, 0xC3};
        asm_ok("cpu skylake-avx512\nvfnmadd132sd xmm16, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x8A, 0x9D, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd132sd xmm1{k2}{z}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0x9D, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfnmadd132sd xmm1, xmm2, qword [rax+8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0x9D, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd132sd xmm1, xmm2, xmm3, {ru-sae}\n", w, sizeof w);
    }
    /* vfnmadd213ps */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0xAC, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd213ps xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x6D, 0xAC, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd213ps ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0xAC, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd213ps zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0xCC, 0xAC, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd213ps zmm1{k4}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0xAC, 0x48, 0x10};
        asm_ok("cpu skylake-avx512\nvfnmadd213ps zmm1, zmm2, dword [rax+0x40]{1to16}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0xAC, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvfnmadd213ps zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x18, 0xAC, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd213ps zmm1, zmm2, zmm3, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x6D, 0x28, 0xAC, 0xC3};
        asm_ok("cpu skylake-avx512\nvfnmadd213ps ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    /* vfnmadd213pd */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0xAC, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd213pd xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xED, 0xAC, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd213pd ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0xAC, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd213pd zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0xCC, 0xAC, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd213pd zmm1{k4}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0xAC, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfnmadd213pd zmm1, zmm2, qword [rax+0x40]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0xAC, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvfnmadd213pd zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x18, 0xAC, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd213pd zmm1, zmm2, zmm3, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0xED, 0x28, 0xAC, 0xC3};
        asm_ok("cpu skylake-avx512\nvfnmadd213pd ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    /* vfnmadd213ss */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0xAD, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd213ss xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x6D, 0x08, 0xAD, 0xC3};
        asm_ok("cpu skylake-avx512\nvfnmadd213ss xmm16, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x8A, 0xAD, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd213ss xmm1{k2}{z}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0xAD, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfnmadd213ss xmm1, xmm2, dword [rax+8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0xAD, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd213ss xmm1, xmm2, xmm3, {ru-sae}\n", w, sizeof w);
    }
    /* vfnmadd213sd */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0xAD, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd213sd xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0xED, 0x08, 0xAD, 0xC3};
        asm_ok("cpu skylake-avx512\nvfnmadd213sd xmm16, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x8A, 0xAD, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd213sd xmm1{k2}{z}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0xAD, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfnmadd213sd xmm1, xmm2, qword [rax+8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0xAD, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd213sd xmm1, xmm2, xmm3, {ru-sae}\n", w, sizeof w);
    }
    /* vfnmadd231ps */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0xBC, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd231ps xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x6D, 0xBC, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd231ps ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0xBC, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd231ps zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0xCC, 0xBC, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd231ps zmm1{k4}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0xBC, 0x48, 0x10};
        asm_ok("cpu skylake-avx512\nvfnmadd231ps zmm1, zmm2, dword [rax+0x40]{1to16}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0xBC, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvfnmadd231ps zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x18, 0xBC, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd231ps zmm1, zmm2, zmm3, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x6D, 0x28, 0xBC, 0xC3};
        asm_ok("cpu skylake-avx512\nvfnmadd231ps ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    /* vfnmadd231pd */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0xBC, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd231pd xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xED, 0xBC, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd231pd ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0xBC, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd231pd zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0xCC, 0xBC, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd231pd zmm1{k4}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0xBC, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfnmadd231pd zmm1, zmm2, qword [rax+0x40]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0xBC, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvfnmadd231pd zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x18, 0xBC, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd231pd zmm1, zmm2, zmm3, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0xED, 0x28, 0xBC, 0xC3};
        asm_ok("cpu skylake-avx512\nvfnmadd231pd ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    /* vfnmadd231ss */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0xBD, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd231ss xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x6D, 0x08, 0xBD, 0xC3};
        asm_ok("cpu skylake-avx512\nvfnmadd231ss xmm16, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x8A, 0xBD, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd231ss xmm1{k2}{z}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0xBD, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfnmadd231ss xmm1, xmm2, dword [rax+8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0xBD, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd231ss xmm1, xmm2, xmm3, {ru-sae}\n", w, sizeof w);
    }
    /* vfnmadd231sd */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0xBD, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd231sd xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0xED, 0x08, 0xBD, 0xC3};
        asm_ok("cpu skylake-avx512\nvfnmadd231sd xmm16, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x8A, 0xBD, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd231sd xmm1{k2}{z}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0xBD, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfnmadd231sd xmm1, xmm2, qword [rax+8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0xBD, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmadd231sd xmm1, xmm2, xmm3, {ru-sae}\n", w, sizeof w);
    }
    /* vfnmsub132ps */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0x9E, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub132ps xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x6D, 0x9E, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub132ps ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0x9E, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub132ps zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0xCC, 0x9E, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub132ps zmm1{k4}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0x9E, 0x48, 0x10};
        asm_ok("cpu skylake-avx512\nvfnmsub132ps zmm1, zmm2, dword [rax+0x40]{1to16}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0x9E, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvfnmsub132ps zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x18, 0x9E, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub132ps zmm1, zmm2, zmm3, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x6D, 0x28, 0x9E, 0xC3};
        asm_ok("cpu skylake-avx512\nvfnmsub132ps ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    /* vfnmsub132pd */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0x9E, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub132pd xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xED, 0x9E, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub132pd ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0x9E, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub132pd zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0xCC, 0x9E, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub132pd zmm1{k4}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0x9E, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfnmsub132pd zmm1, zmm2, qword [rax+0x40]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0x9E, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvfnmsub132pd zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x18, 0x9E, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub132pd zmm1, zmm2, zmm3, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0xED, 0x28, 0x9E, 0xC3};
        asm_ok("cpu skylake-avx512\nvfnmsub132pd ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    /* vfnmsub132ss */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0x9F, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub132ss xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x6D, 0x08, 0x9F, 0xC3};
        asm_ok("cpu skylake-avx512\nvfnmsub132ss xmm16, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x8A, 0x9F, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub132ss xmm1{k2}{z}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0x9F, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfnmsub132ss xmm1, xmm2, dword [rax+8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0x9F, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub132ss xmm1, xmm2, xmm3, {ru-sae}\n", w, sizeof w);
    }
    /* vfnmsub132sd */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0x9F, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub132sd xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0xED, 0x08, 0x9F, 0xC3};
        asm_ok("cpu skylake-avx512\nvfnmsub132sd xmm16, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x8A, 0x9F, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub132sd xmm1{k2}{z}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0x9F, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfnmsub132sd xmm1, xmm2, qword [rax+8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0x9F, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub132sd xmm1, xmm2, xmm3, {ru-sae}\n", w, sizeof w);
    }
    /* vfnmsub213ps */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0xAE, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub213ps xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x6D, 0xAE, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub213ps ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0xAE, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub213ps zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0xCC, 0xAE, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub213ps zmm1{k4}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0xAE, 0x48, 0x10};
        asm_ok("cpu skylake-avx512\nvfnmsub213ps zmm1, zmm2, dword [rax+0x40]{1to16}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0xAE, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvfnmsub213ps zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x18, 0xAE, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub213ps zmm1, zmm2, zmm3, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x6D, 0x28, 0xAE, 0xC3};
        asm_ok("cpu skylake-avx512\nvfnmsub213ps ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    /* vfnmsub213pd */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0xAE, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub213pd xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xED, 0xAE, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub213pd ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0xAE, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub213pd zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0xCC, 0xAE, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub213pd zmm1{k4}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0xAE, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfnmsub213pd zmm1, zmm2, qword [rax+0x40]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0xAE, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvfnmsub213pd zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x18, 0xAE, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub213pd zmm1, zmm2, zmm3, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0xED, 0x28, 0xAE, 0xC3};
        asm_ok("cpu skylake-avx512\nvfnmsub213pd ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    /* vfnmsub213ss */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0xAF, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub213ss xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x6D, 0x08, 0xAF, 0xC3};
        asm_ok("cpu skylake-avx512\nvfnmsub213ss xmm16, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x8A, 0xAF, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub213ss xmm1{k2}{z}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0xAF, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfnmsub213ss xmm1, xmm2, dword [rax+8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0xAF, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub213ss xmm1, xmm2, xmm3, {ru-sae}\n", w, sizeof w);
    }
    /* vfnmsub213sd */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0xAF, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub213sd xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0xED, 0x08, 0xAF, 0xC3};
        asm_ok("cpu skylake-avx512\nvfnmsub213sd xmm16, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x8A, 0xAF, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub213sd xmm1{k2}{z}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0xAF, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfnmsub213sd xmm1, xmm2, qword [rax+8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0xAF, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub213sd xmm1, xmm2, xmm3, {ru-sae}\n", w, sizeof w);
    }
    /* vfnmsub231ps */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0xBE, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub231ps xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x6D, 0xBE, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub231ps ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0xBE, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub231ps zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0xCC, 0xBE, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub231ps zmm1{k4}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0xBE, 0x48, 0x10};
        asm_ok("cpu skylake-avx512\nvfnmsub231ps zmm1, zmm2, dword [rax+0x40]{1to16}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0xBE, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvfnmsub231ps zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x18, 0xBE, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub231ps zmm1, zmm2, zmm3, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x6D, 0x28, 0xBE, 0xC3};
        asm_ok("cpu skylake-avx512\nvfnmsub231ps ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    /* vfnmsub231pd */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0xBE, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub231pd xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xED, 0xBE, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub231pd ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0xBE, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub231pd zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0xCC, 0xBE, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub231pd zmm1{k4}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0xBE, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfnmsub231pd zmm1, zmm2, qword [rax+0x40]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0xBE, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvfnmsub231pd zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x18, 0xBE, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub231pd zmm1, zmm2, zmm3, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0xED, 0x28, 0xBE, 0xC3};
        asm_ok("cpu skylake-avx512\nvfnmsub231pd ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    /* vfnmsub231ss */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0xBF, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub231ss xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x6D, 0x08, 0xBF, 0xC3};
        asm_ok("cpu skylake-avx512\nvfnmsub231ss xmm16, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x8A, 0xBF, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub231ss xmm1{k2}{z}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0xBF, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfnmsub231ss xmm1, xmm2, dword [rax+8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0xBF, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub231ss xmm1, xmm2, xmm3, {ru-sae}\n", w, sizeof w);
    }
    /* vfnmsub231sd */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0xBF, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub231sd xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0xED, 0x08, 0xBF, 0xC3};
        asm_ok("cpu skylake-avx512\nvfnmsub231sd xmm16, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x8A, 0xBF, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub231sd xmm1{k2}{z}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0xBF, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfnmsub231sd xmm1, xmm2, qword [rax+8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0xBF, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub231sd xmm1, xmm2, xmm3, {ru-sae}\n", w, sizeof w);
    }
    /* vfmaddsub132ps */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0x96, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmaddsub132ps xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x6D, 0x96, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmaddsub132ps ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0x96, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmaddsub132ps zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0xCC, 0x96, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmaddsub132ps zmm1{k4}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0x96, 0x48, 0x10};
        asm_ok("cpu skylake-avx512\nvfmaddsub132ps zmm1, zmm2, dword [rax+0x40]{1to16}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0x96, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvfmaddsub132ps zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x18, 0x96, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmaddsub132ps zmm1, zmm2, zmm3, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x6D, 0x28, 0x96, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmaddsub132ps ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    /* vfmaddsub132pd */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0x96, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmaddsub132pd xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xED, 0x96, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmaddsub132pd ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0x96, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmaddsub132pd zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0xCC, 0x96, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmaddsub132pd zmm1{k4}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0x96, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfmaddsub132pd zmm1, zmm2, qword [rax+0x40]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0x96, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvfmaddsub132pd zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x18, 0x96, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmaddsub132pd zmm1, zmm2, zmm3, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0xED, 0x28, 0x96, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmaddsub132pd ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    /* vfmaddsub213ps */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0xA6, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmaddsub213ps xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x6D, 0xA6, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmaddsub213ps ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0xA6, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmaddsub213ps zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0xCC, 0xA6, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmaddsub213ps zmm1{k4}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0xA6, 0x48, 0x10};
        asm_ok("cpu skylake-avx512\nvfmaddsub213ps zmm1, zmm2, dword [rax+0x40]{1to16}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0xA6, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvfmaddsub213ps zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x18, 0xA6, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmaddsub213ps zmm1, zmm2, zmm3, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x6D, 0x28, 0xA6, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmaddsub213ps ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    /* vfmaddsub213pd */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0xA6, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmaddsub213pd xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xED, 0xA6, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmaddsub213pd ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0xA6, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmaddsub213pd zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0xCC, 0xA6, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmaddsub213pd zmm1{k4}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0xA6, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfmaddsub213pd zmm1, zmm2, qword [rax+0x40]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0xA6, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvfmaddsub213pd zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x18, 0xA6, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmaddsub213pd zmm1, zmm2, zmm3, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0xED, 0x28, 0xA6, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmaddsub213pd ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    /* vfmaddsub231ps */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0xB6, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmaddsub231ps xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x6D, 0xB6, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmaddsub231ps ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0xB6, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmaddsub231ps zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0xCC, 0xB6, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmaddsub231ps zmm1{k4}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0xB6, 0x48, 0x10};
        asm_ok("cpu skylake-avx512\nvfmaddsub231ps zmm1, zmm2, dword [rax+0x40]{1to16}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0xB6, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvfmaddsub231ps zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x18, 0xB6, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmaddsub231ps zmm1, zmm2, zmm3, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x6D, 0x28, 0xB6, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmaddsub231ps ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    /* vfmaddsub231pd */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0xB6, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmaddsub231pd xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xED, 0xB6, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmaddsub231pd ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0xB6, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmaddsub231pd zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0xCC, 0xB6, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmaddsub231pd zmm1{k4}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0xB6, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfmaddsub231pd zmm1, zmm2, qword [rax+0x40]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0xB6, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvfmaddsub231pd zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x18, 0xB6, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmaddsub231pd zmm1, zmm2, zmm3, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0xED, 0x28, 0xB6, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmaddsub231pd ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    /* vfmsubadd132ps */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0x97, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsubadd132ps xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x6D, 0x97, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsubadd132ps ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0x97, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsubadd132ps zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0xCC, 0x97, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsubadd132ps zmm1{k4}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0x97, 0x48, 0x10};
        asm_ok("cpu skylake-avx512\nvfmsubadd132ps zmm1, zmm2, dword [rax+0x40]{1to16}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0x97, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvfmsubadd132ps zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x18, 0x97, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsubadd132ps zmm1, zmm2, zmm3, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x6D, 0x28, 0x97, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmsubadd132ps ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    /* vfmsubadd132pd */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0x97, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsubadd132pd xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xED, 0x97, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsubadd132pd ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0x97, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsubadd132pd zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0xCC, 0x97, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsubadd132pd zmm1{k4}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0x97, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfmsubadd132pd zmm1, zmm2, qword [rax+0x40]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0x97, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvfmsubadd132pd zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x18, 0x97, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsubadd132pd zmm1, zmm2, zmm3, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0xED, 0x28, 0x97, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmsubadd132pd ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    /* vfmsubadd213ps */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0xA7, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsubadd213ps xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x6D, 0xA7, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsubadd213ps ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0xA7, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsubadd213ps zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0xCC, 0xA7, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsubadd213ps zmm1{k4}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0xA7, 0x48, 0x10};
        asm_ok("cpu skylake-avx512\nvfmsubadd213ps zmm1, zmm2, dword [rax+0x40]{1to16}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0xA7, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvfmsubadd213ps zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x18, 0xA7, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsubadd213ps zmm1, zmm2, zmm3, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x6D, 0x28, 0xA7, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmsubadd213ps ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    /* vfmsubadd213pd */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0xA7, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsubadd213pd xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xED, 0xA7, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsubadd213pd ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0xA7, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsubadd213pd zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0xCC, 0xA7, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsubadd213pd zmm1{k4}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0xA7, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfmsubadd213pd zmm1, zmm2, qword [rax+0x40]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0xA7, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvfmsubadd213pd zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x18, 0xA7, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsubadd213pd zmm1, zmm2, zmm3, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0xED, 0x28, 0xA7, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmsubadd213pd ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    /* vfmsubadd231ps */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0xB7, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsubadd231ps xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x6D, 0xB7, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsubadd231ps ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0xB7, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsubadd231ps zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0xCC, 0xB7, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsubadd231ps zmm1{k4}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0xB7, 0x48, 0x10};
        asm_ok("cpu skylake-avx512\nvfmsubadd231ps zmm1, zmm2, dword [rax+0x40]{1to16}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0xB7, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvfmsubadd231ps zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x18, 0xB7, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsubadd231ps zmm1, zmm2, zmm3, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x6D, 0x28, 0xB7, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmsubadd231ps ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    /* vfmsubadd231pd */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0xB7, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsubadd231pd xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xED, 0xB7, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsubadd231pd ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0xB7, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsubadd231pd zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0xCC, 0xB7, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsubadd231pd zmm1{k4}{z}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0xB7, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfmsubadd231pd zmm1, zmm2, qword [rax+0x40]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0xB7, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvfmsubadd231pd zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x18, 0xB7, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmsubadd231pd zmm1, zmm2, zmm3, {rn-sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0xED, 0x28, 0xB7, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmsubadd231pd ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    /* vfmadd132ps */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x38, 0x98, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd132ps zmm1, zmm2, zmm3, {rd-sae}\n", w, sizeof w);
    }
    /* vfmadd132pd */
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x78, 0x98, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd132pd zmm1, zmm2, zmm3, {rz-sae}\n", w, sizeof w);
    }
    /* vfmaddsub231ps */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x59, 0xB6, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmaddsub231ps zmm1{k1}, zmm2, zmm3, {ru-sae}\n", w, sizeof w);
    }
    /* vfnmsub132sd */
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x18, 0x9F, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub132sd xmm1, xmm2, xmm3, {rn-sae}\n", w, sizeof w);
    }
    /* vfnmsub231ss */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0xBF, 0xBF, 0xCB};
        asm_ok("cpu skylake-avx512\nvfnmsub231ss xmm1{k7}{z}, xmm2, xmm3, {rd-sae}\n", w, sizeof w);
    }
    /* vfmadd132ps */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x38, 0x98, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfmadd132ps ymm1, ymm2, dword [rax+32]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x18, 0x98, 0x48, 0x04};
        asm_ok("cpu skylake-avx512\nvfmadd132ps xmm1, xmm2, dword [rax+16]{1to4}\n", w, sizeof w);
    }
    /* vfmadd132pd */
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x38, 0x98, 0x48, 0x04};
        asm_ok("cpu skylake-avx512\nvfmadd132pd ymm1, ymm2, qword [rax+32]{1to4}\n", w, sizeof w);
    }
    /* vfmadd132ps */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x6D, 0x98, 0x48, 0x20};
        asm_ok("cpu skylake-avx512\nvfmadd132ps ymm1, ymm2, [rax+32]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0x98, 0x48, 0x10};
        asm_ok("cpu skylake-avx512\nvfmadd132ps xmm1, xmm2, [rax+16]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0x98, 0x88, 0x3F, 0x00, 0x00, 0x00};
        asm_ok("cpu skylake-avx512\nvfmadd132ps zmm1, zmm2, [rax+63]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0x98, 0x48, 0x10};
        asm_ok("cpu skylake-avx512\nvfmadd132ps zmm1, zmm2, dword [rax+0x40]{1to16}\n", w, sizeof w);
    }
    /* vfmadd132pd */
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0x98, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfmadd132pd zmm1, zmm2, qword [rax+0x40]{1to8}\n", w, sizeof w);
    }
    /* vfmadd132ss */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0x99, 0x48, 0x04};
        asm_ok("cpu skylake-avx512\nvfmadd132ss xmm1, xmm2, [rax+4]\n", w, sizeof w);
    }
    /* vfmadd132sd */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE9, 0x99, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvfmadd132sd xmm1, xmm2, [rax+8]\n", w, sizeof w);
    }
    /* vfmadd132ps */
    {
        const unsigned char w[] = {0x62, 0x82, 0x6D, 0x48, 0x98, 0xC7};
        asm_ok("cpu skylake-avx512\nvfmadd132ps zmm16, zmm2, zmm31\n", w, sizeof w);
    }
    /* vfmadd132ss */
    {
        const unsigned char w[] = {0x62, 0x82, 0x6D, 0x08, 0x99, 0xC7};
        asm_ok("cpu skylake-avx512\nvfmadd132ss xmm16, xmm2, xmm31\n", w, sizeof w);
    }
    /* vfmsub213pd */
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0xDB, 0xAA, 0x08};
        asm_ok("cpu skylake-avx512\nvfmsub213pd zmm1{k3}{z}, zmm2, qword [rax]{1to8}\n", w, sizeof w);
    }
    /* vfmadd231sd */
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x09, 0xB9, 0x48, 0x02};
        asm_ok("cpu skylake-avx512\nvfmadd231sd xmm1{k1}, xmm2, qword [rax+16]\n", w, sizeof w);
    }
    /* vfmaddsub132pd */
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x78, 0x96, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmaddsub132pd zmm1, zmm2, zmm3, {rz-sae}\n", w, sizeof w);
    }
    /* 错误路径：裸 {sae}、打包舍入越界、舍入配内存源、标量广播、
     * 广播尺寸/数量不符、内存宽度不符、标量收 ymm、参数个数、
     * 掩码挂源、addsub 标量 */
    asm_fail("cpu skylake-avx512\nvfmadd132ps zmm1, zmm2, zmm3, {sae}\n");
    asm_fail("cpu skylake-avx512\nvfmadd132ss xmm1, xmm2, xmm3, {sae}\n");
    asm_fail("cpu skylake-avx512\nvfmadd132ps ymm1, ymm2, ymm3, {rn-sae}\n");
    asm_fail("cpu skylake-avx512\nvfmadd132ps xmm1, xmm2, xmm3, {rn-sae}\n");
    asm_fail("cpu skylake-avx512\nvfmadd132ps zmm1, zmm2, [rax], {rn-sae}\n");
    asm_fail("cpu skylake-avx512\nvfmadd132ps zmm1, zmm2, dword [rax]{1to16}, {rn-sae}\n");
    asm_fail("cpu skylake-avx512\nvfmadd132ss xmm1, xmm2, dword [rax]{1to1}\n");
    asm_fail("cpu skylake-avx512\nvfmadd132sd xmm1, xmm2, qword [rax]{1to2}\n");
    asm_fail("cpu skylake-avx512\nvfmadd132ps zmm1, zmm2, dword [rax]\n");
    asm_fail("cpu skylake-avx512\nvfmadd132ps zmm1, zmm2, qword [rax]{1to8}\n");
    asm_fail("cpu skylake-avx512\nvfmadd132pd zmm1, zmm2, dword [rax]{1to16}\n");
    asm_fail("cpu skylake-avx512\nvfmadd132ps zmm1, zmm2, dword [rax]{1to8}\n");
    asm_fail("cpu skylake-avx512\nvfmadd132ps ymm1, ymm2, dword [rax]{1to16}\n");
    asm_fail("cpu skylake-avx512\nvfmadd132ps zmm1, zmm2, qword [rax]\n");
    asm_fail("cpu skylake-avx512\nvfmadd132ss ymm1, ymm2, ymm3\n");
    asm_fail("cpu skylake-avx512\nvfmadd132sd xmm1, ymm2, xmm3\n");
    asm_fail("cpu skylake-avx512\nvfmadd132ps zmm1, zmm2\n");
    asm_fail("cpu skylake-avx512\nvfmadd132ps zmm1\n");
    asm_fail("cpu skylake-avx512\nvfmadd132ps zmm1, zmm2, zmm3, zmm4\n");
    asm_fail("cpu skylake-avx512\nvfmadd132ps zmm1, zmm2{k1}, zmm3\n");
    asm_fail("cpu skylake-avx512\nvfmaddsub132ss xmm1, xmm2, xmm3\n");
    /* tatum 比 NASM 严：同一操作数上两个舍入装饰符，NASM 静默接受并
     * 给出无意义字节，tatum 报重复。属正确行为，单侧断言。 */
    asm_fail("cpu skylake-avx512\nvfmadd132ps zmm1, zmm2, zmm3, {rn-sae}, {rd-sae}\n");
    asm_fail("cpu skylake-avx512\nvfmadd132ps zmm1{rn-sae}{rd-sae}, zmm2, zmm3\n");
    /* 超集：装饰符挂目的（NASM 只认尾部独立式），tatum 两种都收 */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x18, 0x98, 0xCB};
        asm_ok("cpu skylake-avx512\nvfmadd132ps zmm1{rn-sae}, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0xED, 0x78, 0xB6, 0xC3};
        asm_ok("cpu skylake-avx512\nvfmaddsub231pd zmm16{rz-sae}, zmm2, zmm3\n", w, sizeof w);
    }
    /* cpu 门控（本片修复的能力检查路径）：VEX 形式要 fma，EVEX 打包
     * 形式要 avx512f、128/256 位额外要 VL，标量 LIG 豁免 VL。
     * 128 位打包在 avx512f 下被拒是**语义正确**：VEX 形式要 fma 而
     * avx512f 的闭包父级是 avx2、不含 fma，EVEX 形式要 VL——两条都
     * 走不通。注意 avx512f 下标量选中的是 EVEX 形式（`62 ..`），不是
     * 日志里同 ins 的 VEX 那一条。 */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0x98, 0xCB};
        asm_ok("cpu fma\nvfmadd132ps xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0x98, 0xCB};
        asm_ok("cpu avx512f\nvfmadd132ps zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x08, 0x99, 0xCB};
        asm_ok("cpu avx512f\nvfmadd132ss xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x6D, 0x28, 0x98, 0xC3};
        asm_ok("cpu avx512vl\nvfmadd132ps ymm16, ymm2, ymm3\n", w, sizeof w);
    }
    asm_fail("cpu avx2\nvfmadd132ps xmm1, xmm2, xmm3\n");
    asm_fail("cpu avx512f\nvfmadd132ps xmm1, xmm2, xmm3\n");

    /* ---------------- AVX-512 B5：vcomiss/vucomiss/vcomisd/vucomisd 的 EVEX 形式 ----------------
     * 期望字节由 NASM 3.02 对拍得出（temp/gs/cmp_b5c.py，46 例）。
     * 四条实测结论：
     *   1. 结果写 EFLAGS，EVEX 形式仍**没有掩码**（数据行标 NM）；但新增
     *      了 `{sae}`，且属 SAE 族（只抑制异常、不带舍入模式），`{rn-sae}`
     *      一族一律拒绝。
     *   2. `{sae}` 要求**寄存器源**：`vcomisd xmm16, [rax+8], {sae}` 被
     *      NASM 拒绝，与 B4 记录的「舍入/SAE 需寄存器源」一致。
     *   3. 标量 LIG：P2 的 LL 恒 00，xmm 档次不受 AVX-512VL 门控——
     *      `cpu avx512f` 下 `vcomiss xmm16, xmm2` 即可编。
     *   4. 内存宽度必须与助记符元素宽度一致（ss 只收 dword、sd 只收
     *      qword），且没有广播。VEX 行优先：低编号寄存器无装饰符时仍走
     *      VEX，字节不变。
     * 附：tatum 既收 NASM 的尾部独立式也收「挂目的」写法（两者字节相同，
     * `vcomiss xmm1{sae}, xmm2` 即等价形式），属既有语法超集。 */
    /* VEX 回退：低编号寄存器无装饰符，字节与旧版本完全一致 */
    {
        const unsigned char w[] = {0xC5, 0xF8, 0x2F, 0xCA};
        asm_ok("cpu skylake-avx512\nvcomiss xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF8, 0x2E, 0xCA};
        asm_ok("cpu skylake-avx512\nvucomiss xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF9, 0x2F, 0xCA};
        asm_ok("cpu skylake-avx512\nvcomisd xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF9, 0x2E, 0xCA};
        asm_ok("cpu skylake-avx512\nvucomisd xmm1, xmm2\n", w, sizeof w);
    }
    /* 高编号寄存器强制 EVEX；LIG → P2 的 LL 恒 00 */
    {
        const unsigned char w[] = {0x62, 0xE1, 0x7C, 0x08, 0x2F, 0xC2};
        asm_ok("cpu skylake-avx512\nvcomiss xmm16, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xB1, 0x7C, 0x08, 0x2F, 0xC8};
        asm_ok("cpu skylake-avx512\nvcomiss xmm1, xmm16\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE1, 0x7C, 0x08, 0x2E, 0xC2};
        asm_ok("cpu skylake-avx512\nvucomiss xmm16, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE1, 0xFD, 0x08, 0x2F, 0xC2};
        asm_ok("cpu skylake-avx512\nvcomisd xmm16, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xB1, 0xFD, 0x08, 0x2F, 0xC8};
        asm_ok("cpu skylake-avx512\nvcomisd xmm1, xmm16\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE1, 0xFD, 0x08, 0x2E, 0xC2};
        asm_ok("cpu skylake-avx512\nvucomisd xmm16, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0x91, 0x7C, 0x08, 0x2E, 0xCE};
        asm_ok("cpu skylake-avx512\nvucomiss xmm1, xmm30\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0x21, 0xFD, 0x08, 0x2F, 0xEA};
        asm_ok("cpu skylake-avx512\nvcomisd xmm29, xmm18\n", w, sizeof w);
    }
    /* 内存源：disp8 按 T4（ss）/T8（sd）压缩，不整除退 disp32 */
    {
        const unsigned char w[] = {0x62, 0xE1, 0x7C, 0x08, 0x2F, 0x00};
        asm_ok("cpu skylake-avx512\nvcomiss xmm16, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE1, 0x7C, 0x08, 0x2F, 0x40, 0x01};
        asm_ok("cpu skylake-avx512\nvcomiss xmm16, [rax+4]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE1, 0x7C, 0x08, 0x2F, 0x40, 0x02};
        asm_ok("cpu skylake-avx512\nvcomiss xmm16, dword [rax+8]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE1, 0xFD, 0x08, 0x2F, 0x40, 0x01};
        asm_ok("cpu skylake-avx512\nvcomisd xmm16, [rax+8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE1, 0xFD, 0x08, 0x2F, 0x40, 0x02};
        asm_ok("cpu skylake-avx512\nvcomisd xmm16, qword [rax+16]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE1, 0x7C, 0x08, 0x2E, 0x40, 0xFF};
        asm_ok("cpu skylake-avx512\nvucomiss xmm16, [rax-4]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE1, 0xFD, 0x08, 0x2E, 0x80, 0x07, 0x00, 0x00, 0x00};
        asm_ok("cpu skylake-avx512\nvucomisd xmm16, [rax+7]\n", w, sizeof w);
    }
    /* 尾部独立 {sae}：置 EVEX.b（P2 bit4），LL 保持 00 */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7C, 0x18, 0x2F, 0xCA};
        asm_ok("cpu skylake-avx512\nvcomiss xmm1, xmm2, {sae}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7C, 0x18, 0x2E, 0xCA};
        asm_ok("cpu skylake-avx512\nvucomiss xmm1, xmm2, {sae}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFD, 0x18, 0x2F, 0xCA};
        asm_ok("cpu skylake-avx512\nvcomisd xmm1, xmm2, {sae}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFD, 0x18, 0x2E, 0xCA};
        asm_ok("cpu skylake-avx512\nvucomisd xmm1, xmm2, {sae}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE1, 0x7C, 0x18, 0x2F, 0xC2};
        asm_ok("cpu skylake-avx512\nvcomiss xmm16, xmm2, {sae}\n",
               w, sizeof w);
    }
    /* 等价写法：{sae} 挂目的（NASM 拒绝此写法，tatum 有意收） */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7C, 0x18, 0x2F, 0xCA};
        asm_ok("cpu skylake-avx512\nvcomiss xmm1{sae}, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE1, 0xFD, 0x18, 0x2E, 0xC2};
        asm_ok("cpu skylake-avx512\nvucomisd xmm16{sae}, xmm2\n",
               w, sizeof w);
    }
    /* 错误路径 */
    asm_fail("cpu skylake-avx512\nvcomiss xmm1{k1}, xmm2\n");        /* 无掩码 */
    asm_fail("cpu skylake-avx512\nvcomiss xmm1{k1}{z}, xmm2\n");     /* 无掩码 */
    asm_fail("cpu skylake-avx512\nvcomisd xmm16{k3}, xmm2\n");      /* 无掩码 */
    asm_fail("cpu skylake-avx512\nvcomiss xmm1, dword [rax]{1to4}\n"); /* 无广播 */
    asm_fail("cpu skylake-avx512\nvcomisd xmm1, qword [rax]{1to2}\n");
    asm_fail("cpu skylake-avx512\nvcomiss xmm1, xmm2, {rn-sae}\n"); /* 只有 SAE */
    asm_fail("cpu skylake-avx512\nvcomisd xmm1, xmm2, {rz-sae}\n");
    asm_fail("cpu skylake-avx512\nvcomiss xmm1{rn-sae}, xmm2\n");
    asm_fail("cpu skylake-avx512\nvcomiss ymm1, ymm2\n");            /* 标量 */
    asm_fail("cpu skylake-avx512\nvcomiss zmm1, zmm2\n");
    asm_fail("cpu skylake-avx512\nvcomiss xmm1, qword [rax]\n");     /* 宽度 */
    asm_fail("cpu skylake-avx512\nvcomisd xmm1, dword [rax]\n");
    asm_fail("cpu skylake-avx512\nvcomiss xmm1, xmm2, xmm3\n");      /* 参数 */
    asm_fail("cpu skylake-avx512\nvcomiss xmm1\n");
    asm_fail("cpu avx2\nvcomiss xmm16, xmm2\n");                     /* 无 F */

    /* ---------------- AVX-512 B5：vpmovsx/zx 符号/零扩展传送 ----------------
     * 期望字节由 NASM 3.02 对拍得出（temp/gs/cmp_b5x.py，141 例）。
     * 形态整齐：源是目的元素宽度的一半，故 128/256/512 三档的源寄存器
     * 依次是 xmm/xmm/ymm（bw、wd、dq 系）或 xmm/xmm/xmm（bd、bq、wq 系）；
     * 写成「全宽配全宽」一律拒绝。**没有广播**——源元素宽度与目的不同，
     * 广播一份元素填不满目的，SDM 也未给 m32bcst/m64bcst 形式。
     * 元组按**源元素宽度**选：bw/wd/dq 系为 T8/T16/T32，bd/wq 系为
     * T4/T8/T16，bq 系为 T2/T4/T8，同一 [rax+0x40] 因此落在不同 disp8 上。
     * ISA 归属不能按「同族同权限」推：VPMOVSXBW/VPMOVZXBW 要 AVX512BW，
     * 其余十个（含 VPMOVSXWD/VPMOVSXDQ）只要 AVX512F。 */
    /* 三宽度寄存器源：bw/wd/dq 系源为 xmm/xmm/ymm，其余为 xmm/xmm/xmm */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x79, 0x20, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovsxbw xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x7D, 0x20, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovsxbw ymm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x48, 0x20, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovsxbw zmm1, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x79, 0x21, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovsxbd xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x7D, 0x21, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovsxbd ymm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x48, 0x21, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovsxbd zmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x79, 0x22, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovsxbq xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x7D, 0x22, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovsxbq ymm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x48, 0x22, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovsxbq zmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x79, 0x23, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovsxwd xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x7D, 0x23, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovsxwd ymm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x48, 0x23, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovsxwd zmm1, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x79, 0x24, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovsxwq xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x7D, 0x24, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovsxwq ymm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x48, 0x24, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovsxwq zmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x79, 0x25, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovsxdq xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x7D, 0x25, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovsxdq ymm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x48, 0x25, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovsxdq zmm1, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x79, 0x30, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovzxbw xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x7D, 0x30, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovzxbw ymm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x48, 0x30, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovzxbw zmm1, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x79, 0x31, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovzxbd xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x7D, 0x31, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovzxbd ymm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x48, 0x31, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovzxbd zmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x79, 0x32, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovzxbq xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x7D, 0x32, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovzxbq ymm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x48, 0x32, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovzxbq zmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x79, 0x33, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovzxwd xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x7D, 0x33, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovzxwd ymm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x48, 0x33, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovzxwd zmm1, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x79, 0x34, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovzxwq xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x7D, 0x34, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovzxwq ymm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x48, 0x34, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovzxwq zmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x79, 0x35, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovzxdq xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x7D, 0x35, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovzxdq ymm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x48, 0x35, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovzxdq zmm1, ymm2\n", w, sizeof w);
    }
    /* 掩码只作用于目的：数据行是 NDD 式的两操作数形态 */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0xCB, 0x20, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovsxbw zmm1{k3}{z}, ymm2\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x49, 0x35, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovzxdq zmm1{k1}, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x2F, 0x21, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovsxbd ymm1{k7}, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x8A, 0x34, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovzxwq xmm1{k2}{z}, xmm2\n",
               w, sizeof w);
    }
    /* 内存源：disp8 按源元素宽度缩放（bw/wd/dq T32、bd/wq T16、bq T8） */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0xCB, 0x20, 0x48, 0x04};
        asm_ok("cpu skylake-avx512\nvpmovsxbw zmm1{k3}{z}, [rax+128]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0xCB, 0x21, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvpmovsxbd zmm1{k3}{z}, [rax+128]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0xCB, 0x22, 0x48, 0x10};
        asm_ok("cpu skylake-avx512\nvpmovsxbq zmm1{k3}{z}, [rax+128]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0xCB, 0x23, 0x48, 0x04};
        asm_ok("cpu skylake-avx512\nvpmovsxwd zmm1{k3}{z}, [rax+128]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0xCB, 0x34, 0x48, 0x08};
        asm_ok("cpu skylake-avx512\nvpmovzxwq zmm1{k3}{z}, [rax+128]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0xCB, 0x35, 0x48, 0x04};
        asm_ok("cpu skylake-avx512\nvpmovzxdq zmm1{k3}{z}, [rax+128]\n",
               w, sizeof w);
    }
    /* 刻度不整除时退化成完整 disp32 */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x48, 0x20, 0x88, 0x07, 0x00, 0x00,
                0x00};
        asm_ok("cpu skylake-avx512\nvpmovsxbw zmm1, [rax+7]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x48, 0x22, 0x88, 0x03, 0x00, 0x00,
                0x00};
        asm_ok("cpu skylake-avx512\nvpmovsxbq zmm1, [rax+3]\n", w, sizeof w);
    }
    /* 高编号寄存器：目的 16 号起走 EVEX.R'，源走 EVEX.X/V' */
    {
        const unsigned char w[] = {0x62, 0xE2, 0x7D, 0x08, 0x20, 0xC2};
        asm_ok("cpu skylake-avx512\nvpmovsxbw xmm16, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x7D, 0x28, 0x20, 0xC2};
        asm_ok("cpu skylake-avx512\nvpmovsxbw ymm16, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x7D, 0x48, 0x20, 0xC2};
        asm_ok("cpu skylake-avx512\nvpmovsxbw zmm16, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0x82, 0x7D, 0x48, 0x20, 0xC6};
        asm_ok("cpu skylake-avx512\nvpmovsxbw zmm16, ymm30\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0x22, 0x7D, 0x4F, 0x35, 0xF0};
        asm_ok("cpu skylake-avx512\nvpmovzxdq zmm30{k7}, ymm16\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x7D, 0x28, 0x31, 0x40, 0x04};
        asm_ok("cpu skylake-avx512\nvpmovzxbd ymm16, qword [rax+32]\n",
               w, sizeof w);
    }
    /* 错误路径：源必须是半宽、无广播、内存宽度按源元素宽度 */
    asm_fail("cpu skylake-avx512\nvpmovsxbw zmm1, zmm2");                /* 源应 ymm */
    asm_fail("cpu skylake-avx512\nvpmovsxbw ymm1, ymm2");                /* 源应 xmm */
    asm_fail("cpu skylake-avx512\nvpmovsxbd zmm1, ymm2");                /* 源应 xmm */
    asm_fail("cpu skylake-avx512\nvpmovsxbq zmm1, ymm2");                /* 源应 xmm */
    asm_fail("cpu skylake-avx512\nvpmovzxdq xmm1, ymm2");                /* 源应 xmm */
    asm_fail("cpu skylake-avx512\nvpmovsxbw zmm1, qword [rax]{1to8}");   /* 无广播 */
    asm_fail("cpu skylake-avx512\nvpmovsxbd zmm1, dword [rax]{1to16}");  /* 无广播 */
    asm_fail("cpu skylake-avx512\nvpmovsxbw zmm1, oword [rax]");         /* 内存宽度应为 yword */
    asm_fail("cpu skylake-avx512\nvpmovsxbq zmm1, dword [rax]");         /* 内存宽度应为 word */
    asm_fail("cpu skylake-avx512\nvpmovsxbw zmm1, ymm2, 4");             /* 参数个数 */
    /* ISA 门控：BW 只覆盖 byte->word 与零扩展的对应项，其余要 F */
    asm_fail("cpu avx512f\nvpmovsxbw zmm1, ymm2\n");   /* 要 BW */
    asm_fail("cpu avx2\nvpmovsxbw zmm1, ymm2\n");       /* 连 F 都没有 */

    /* ---------------- AVX-512 B1.3：三目逻辑与洗牌（P8） ----------------
     * 全部期望字节经本机 NASM 3.02 与 iced-x86 双重核对。
     * vpermd/vpermq/vpermps/vpermpd 与 vshufi* 的 EVEX 形式为全向量
     * 元组（TFV），广播按元素宽度
     * 压缩（T4/T8）；qword 形式 EVEX.W1。 */
    /* vpternlogd/q（NDS + imm8，W0/W1） */
    {
        const unsigned char w[] = {0x62, 0xF3, 0x6D, 0x48, 0x25, 0xCB, 0x96};
        asm_ok("cpu avx512f\nvpternlogd zmm1, zmm2, zmm3, 0x96\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0xED, 0xCA, 0x25, 0x48, 0x01,
                                   0x3C};
        asm_ok("cpu avx512f\nvpternlogq zmm1{k2}{z}, zmm2, [rax+0x40], 0x3c\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0x6D, 0x39, 0x25, 0x08, 0xFF};
        asm_ok("cpu avx512vl\nvpternlogd ymm1{k1}, ymm2, [rax]{1to8}, 0xff\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0xED, 0x08, 0x25, 0xCB, 0x12};
        asm_ok("cpu avx512vl\nvpternlogq xmm1, xmm2, xmm3, 0x12\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0x6D, 0x48, 0x25, 0x88, 0x3F,
                                   0x00, 0x00, 0x00, 0x96};
        asm_ok("cpu avx512f\nvpternlogd zmm1, zmm2, [rax+63], 0x96\n",
               w, sizeof w); /* disp 非 64 倍数 → disp32 */
    }
    /* vshufi32x4/vshufi64x2（仅 ymm/zmm，NDS + imm8） */
    {
        const unsigned char w[] = {0x62, 0xF3, 0x6D, 0x48, 0x43, 0xCB, 0x4B};
        asm_ok("cpu avx512f\nvshufi32x4 zmm1, zmm2, zmm3, 0x4b\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0x6D, 0x2A, 0x43, 0x48, 0x01,
                                   0x1B};
        asm_ok("cpu avx512vl\nvshufi32x4 ymm1{k2}, ymm2, [rax+32], 0x1b\n",
               w, sizeof w); /* disp8×32 边界 */
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0xED, 0xD9, 0x43, 0x08, 0x88};
        asm_ok("cpu avx512f\nvshufi64x2 zmm1{k1}{z}, zmm2, [rax]{1to8}, "
               "0x88\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0x6D, 0x58, 0x43, 0x08, 0x11};
        asm_ok("cpu avx512f\nvshufi32x4 zmm1, zmm2, [rax]{1to16}, 0x11\n",
               w, sizeof w);
    }
    /* vpermd/vpermq（变量计数 EVEX.NDS 形式，仅 ymm/zmm） */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0x36, 0xCB};
        asm_ok("cpu avx512f\nvpermd zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x2B, 0x36, 0x48, 0xFF};
        asm_ok("cpu avx512vl\nvpermd ymm1{k3}, ymm2, [rax-32]\n",
               w, sizeof w); /* disp8×32 负边界 */
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0x36, 0x08};
        asm_ok("cpu avx512f\nvpermd zmm1, zmm2, [rax]{1to16}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0x36, 0xCB};
        asm_ok("cpu avx512f\nvpermq zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0xFD, 0x48, 0x00, 0x48, 0x01,
                                   0x11};
        asm_ok("cpu avx512f\nvpermq zmm1, [rax+0x40], 0x11\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0xFD, 0x29, 0x00, 0xCA, 0x22};
        asm_ok("cpu avx512vl\nvpermq ymm1{k1}, ymm2, 0x22\n", w, sizeof w);
    }
    /* vpermps/vpermpd（NDS 变量 + imm8 两形式） */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0x16, 0xCB};
        asm_ok("cpu avx512f\nvpermps zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x3A, 0x16, 0x08};
        asm_ok("cpu avx512vl\nvpermps ymm1{k2}, ymm2, [rax]{1to8}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0x16, 0xCB};
        asm_ok("cpu avx512f\nvpermpd zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0xFD, 0xCA, 0x01, 0x48, 0x01,
                                   0x33};
        asm_ok("cpu avx512f\nvpermpd zmm1{k2}{z}, [rax+0x40], 0x33\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0xFD, 0x01, 0xCA, 0x33};
        asm_ok("cpu avx512vl\nvpermpd ymm1, ymm2, 0x33\n", w, sizeof w);
        /* 无装饰符 → VEX 形式（avx2 随 avx512f 启用） */
    }
    /* vpermi2d/q/ps/pd（EVEX.NDS，xmm/ymm/zmm） */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0x76, 0xCB};
        asm_ok("cpu avx512f\nvpermi2d zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x49, 0x77, 0x48, 0x01};
        asm_ok("cpu avx512f\nvpermi2pd zmm1{k1}, zmm2, [rax+0x40]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0xBA, 0x77, 0x08};
        asm_ok("cpu avx512vl\nvpermi2ps ymm1{k2}{z}, ymm2, [rax]{1to8}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x08, 0x76, 0xCB};
        asm_ok("cpu avx512vl\nvpermi2q xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    /* vpermt2d/q/ps/pd */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0x7E, 0xCB};
        asm_ok("cpu avx512f\nvpermt2d zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x4B, 0x7E, 0x48, 0xFF};
        asm_ok("cpu avx512f\nvpermt2q zmm1{k3}, zmm2, [rax-64]\n",
               w, sizeof w); /* disp8×64 负边界 */
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0x7F, 0x08};
        asm_ok("cpu avx512f\nvpermt2ps zmm1, zmm2, [rax]{1to16}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x28, 0x7F, 0xCB};
        asm_ok("cpu avx512vl\nvpermt2pd ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    /* VEX/EVEX 自动选择：无装饰符 → VEX，装饰符 → EVEX */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x6D, 0x16, 0xCB};
        asm_ok("cpu avx2\nvpermps ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x29, 0x16, 0xCB};
        asm_ok("cpu avx512vl\nvpermps ymm1{k1}, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0xFD, 0x00, 0xCA, 0x04};
        asm_ok("cpu avx2\nvpermq ymm1, ymm2, 4\n", w, sizeof w);
    }
    /* 错误路径 */
    asm_fail("cpu avx512f\nvpternlogd zmm1, zmm2, zmm3\n");   /* 缺 imm8 */
    asm_fail("cpu avx512f\nvshufi64x2 zmm1, zmm2, zmm3\n");   /* 缺 imm8 */
    asm_fail("cpu avx512f\nvpternlogd zmm1, zmm2, zmm3, 256\n"); /* imm8 越界 */
    asm_fail("cpu avx512f\nvpermd xmm1, xmm2, xmm3\n");       /* 无 xmm 形式 */
    asm_fail("cpu avx512f\nvshufi32x4 xmm1, xmm2, xmm3, 4\n");/* 无 xmm 形式 */
    asm_fail("cpu avx512f\nvpermi2d zmm1{k1}, zmm2, [rax]{1to8}\n");
    /* 广播 N 不符（dword 元素 zmm 需 1to16） */
    asm_fail("cpu avx2\nvpternlogd zmm1, zmm2, zmm3, 0x96\n");/* 未启用
                                                               avx512f */
    asm_fail("cpu avx512f\nvpermq zmm1, zmm2, zmm3, 4\n");    /* 操作数个数 */

    /* ---------------- AVX-512 B1.5：算术扩展（P8） ----------------
     * 全部期望字节经本机 NASM 3.02 与 iced-x86 双重核对。
     * 两操作数形式 vvvv 保留；全向量 TFV 元组 + 广播 T4/T8。 */
    /* vscalefps/pd（NDS，W0/W1） */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0x2C, 0xCB};
        asm_ok("cpu avx512f\nvscalefps zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0xC9, 0x2C, 0x48, 0x01};
        asm_ok("cpu avx512f\nvscalefpd zmm1{k1}{z}, zmm2, [rax+0x40]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x3A, 0x2C, 0x08};
        asm_ok("cpu avx512vl\nvscalefps ymm1{k2}, ymm2, [rax]{1to8}\n",
               w, sizeof w);
    }
    /* vgetexpps/pd（两操作数，W0/W1） */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x48, 0x42, 0xCA};
        asm_ok("cpu avx512f\nvgetexpps zmm1, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xFD, 0x2B, 0x42, 0xCA};
        asm_ok("cpu avx512vl\nvgetexppd ymm1{k3}, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x48, 0x42, 0x48, 0x01};
        asm_ok("cpu avx512f\nvgetexpps zmm1, [rax+0x40]\n", w, sizeof w);
    }
    /* vgetmantps/pd（两操作数 + imm8，W0/W1） */
    {
        const unsigned char w[] = {0x62, 0xF3, 0x7D, 0xC9, 0x26, 0xCA, 0x1B};
        asm_ok("cpu avx512f\nvgetmantps zmm1{k1}{z}, zmm2, 0x1b\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0xFD, 0x08, 0x26, 0xCA, 0x03};
        asm_ok("cpu avx512vl\nvgetmantpd xmm1, xmm2, 0x03\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0x7D, 0x58, 0x26, 0x08, 0x08};
        asm_ok("cpu avx512f\nvgetmantps zmm1, [rax]{1to16}, 0x08\n",
               w, sizeof w);
    }
    /* vrcp14ps/pd（两操作数，W0/W1） */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x48, 0x4C, 0xCA};
        asm_ok("cpu avx512f\nvrcp14ps zmm1, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xFD, 0x4A, 0x4C, 0x48, 0x01};
        asm_ok("cpu avx512f\nvrcp14pd zmm1{k2}, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x08, 0x4C, 0xCA};
        asm_ok("cpu avx512vl\nvrcp14ps xmm1, xmm2\n", w, sizeof w);
    }
    /* vrsqrt14ps/pd */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x48, 0x4E, 0xCA};
        asm_ok("cpu avx512f\nvrsqrt14ps zmm1, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xFD, 0x39, 0x4E, 0x08};
        asm_ok("cpu avx512vl\nvrsqrt14pd ymm1{k1}, [rax]{1to4}\n",
               w, sizeof w);
    }
    /* valignd/q（NDS + imm8，W0/W1） */
    {
        const unsigned char w[] = {0x62, 0xF3, 0x6D, 0x48, 0x03, 0xCB, 0x08};
        asm_ok("cpu avx512f\nvalignd zmm1, zmm2, zmm3, 0x08\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0xED, 0xC9, 0x03, 0x48, 0x01,
                                   0x03};
        asm_ok("cpu avx512f\nvalignq zmm1{k1}{z}, zmm2, [rax+0x40], 0x03\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0x6D, 0x1A, 0x03, 0x08, 0x0F};
        asm_ok("cpu avx512vl\nvalignd xmm1{k2}, xmm2, [rax]{1to4}, 0x0f\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0xED, 0x38, 0x03, 0x08, 0x05};
        asm_ok("cpu avx512vl\nvalignq ymm1, ymm2, [rax]{1to4}, 0x05\n",
               w, sizeof w);
    }
    /* 错误路径 */
    asm_fail("cpu avx512f\nvgetmantps zmm1, zmm2\n");         /* 缺 imm8 */
    asm_fail("cpu avx512f\nvalignd zmm1, zmm2, zmm3\n");      /* 缺 imm8 */
    asm_fail("cpu avx512f\nvgetmantps zmm1, zmm2, 256\n");    /* imm8 越界 */
    asm_fail("cpu avx512f\nvscalefps zmm1, zmm2, [rax]{1to8}\n");
    /* 广播 N 不符（dword 元素 zmm 需 1to16） */
    asm_fail("cpu avx2\nvrcp14ps zmm1, zmm2\n");              /* 未启用
                                                               avx512f */
    asm_fail("cpu avx512f\nvgetexpps zmm1, zmm2, zmm3\n");    /* 操作数个数 */

    /* ---------------- AVX-512 B1.6：CD 计数/冲突检测（P8） ----------------
     * 全部期望字节经本机 NASM 3.02 与 iced-x86 双重核对。
     * 两操作数形式（vvvv 保留）；要求 avx512cd。 */
    /* vplzcntd/q（W0/W1） */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x48, 0x44, 0xCA};
        asm_ok("cpu avx512cd\nvplzcntd zmm1, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xFD, 0x49, 0x44, 0xCA};
        asm_ok("cpu avx512cd\nvplzcntq zmm1{k1}, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0xAA, 0x44, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvplzcntd ymm1{k2}{z}, [rax+32]\n",
               w, sizeof w); /* disp8×32 边界 */
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x58, 0x44, 0x08};
        asm_ok("cpu avx512cd\nvplzcntd zmm1, [rax]{1to16}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xFD, 0x08, 0x44, 0xCA};
        asm_ok("cpu skylake-avx512\nvplzcntq xmm1, xmm2\n", w, sizeof w);
    }
    /* vpconflictd/q（W0/W1） */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x48, 0xC4, 0xCA};
        asm_ok("cpu avx512cd\nvpconflictd zmm1, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xFD, 0xC9, 0xC4, 0x48, 0x01};
        asm_ok("cpu avx512cd\nvpconflictq zmm1{k1}{z}, [rax+0x40]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x58, 0xC4, 0x08};
        asm_ok("cpu avx512cd\nvpconflictd zmm1, [rax]{1to16}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xFD, 0x28, 0xC4, 0xCA};
        asm_ok("cpu skylake-avx512\nvpconflictq ymm1, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x0B, 0xC4, 0xCA};
        asm_ok("cpu skylake-avx512\nvpconflictd xmm1{k3}, xmm2\n", w, sizeof w);
    }
    /* 错误路径 */
    asm_fail("cpu avx512f\nvplzcntd zmm1, zmm2\n");           /* 未启用
                                                               avx512cd */
    asm_fail("cpu avx512cd\nvpconflictd zmm1, zmm2, zmm3\n"); /* 操作数个数 */
    asm_fail("cpu avx512cd\nvplzcntd zmm1, [rax]{1to8}\n");   /* 广播 N 不符 */
    asm_fail("cpu avx2\nvplzcntq zmm1, zmm2\n");              /* 未启用 */
    /* ---------------- AVX-512 C2 + B1.1/B1.4：元组、掩码存储与
     * 窄化存储（P8） ----------------
     * 全部期望字节经本机 NASM 3.02 与 iced-x86 双重核对。C2 提供：
     * T2 元组（OV，xmm→mem16 的 disp8×2）、m256 纯内存操作数、
     * /s 形式的掩码挂在 rm 目的操作数上；QV/HV/T1S 由既有字面元组
     * T4/T8/T16/T32 精确表达（每行宽度固定，无需宽度共享元组词）。 */
    /* B1.1：传送（FVM 全向量元组 = TFV）与广播（T1S = T4/T8） */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7D, 0x48, 0x6F, 0x48, 0x01};
        asm_ok("cpu avx512f\nvmovdqa32 zmm1, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7D, 0x49, 0x7F, 0x48, 0x01};
        asm_ok("cpu avx512f\nvmovdqa32 [rax+0x40]{k1}, zmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFD, 0x48, 0x6F, 0x48, 0x01};
        asm_ok("cpu avx512f\nvmovdqa64 zmm1, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFF, 0x48, 0x6F, 0x48, 0x01};
        asm_ok("cpu avx512bw\nvmovdqu16 zmm1, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFF, 0x49, 0x7F, 0x48, 0x01};
        asm_ok("cpu avx512bw\nvmovdqu16 [rax+0x40]{k1}, zmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFE, 0x49, 0x7F, 0x48, 0x01};
        asm_ok("cpu avx512f\nvmovdqu64 [rax+0x40]{k1}, zmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7E, 0x49, 0x7F, 0x48, 0x01};
        asm_ok("cpu avx512f\nvmovdqu32 [rax+0x40]{k1}, zmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7E, 0xC9, 0x6F, 0x48, 0x01};
        asm_ok("cpu avx512f\nvmovdqu32 zmm1{k1}{z}, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7D, 0x28, 0x6F, 0x48, 0x01};
        asm_ok("cpu avx512vl\nvmovdqa32 ymm1, [rax+32]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFE, 0x08, 0x6F, 0x48, 0x01};
        asm_ok("cpu avx512vl\nvmovdqu64 xmm1, [rax+16]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x48, 0x58, 0x48, 0x01};
        asm_ok("cpu avx512f\nvpbroadcastd zmm1, [rax+4]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x48, 0x58, 0xCA};
        asm_ok("cpu avx512f\nvpbroadcastd zmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x48, 0x7C, 0xC8};
        asm_ok("cpu avx512f\nvpbroadcastd zmm1, eax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xFD, 0x48, 0x59, 0x48, 0x01};
        asm_ok("cpu avx512f\nvpbroadcastq zmm1, [rax+8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xFD, 0x28, 0x7C, 0xC8};
        asm_ok("cpu avx512vl\nvpbroadcastq ymm1, rax\n", w, sizeof w);
    }
    /* B1.4：压缩/扩展（T1S = 元素宽度 T4/T8） */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0xC9, 0x8A, 0xD1};
        asm_ok("cpu avx512f\nvcompressps zmm1{k1}{z}, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x49, 0x8A, 0x50, 0x01};
        asm_ok("cpu avx512f\nvcompressps [rax+4]{k1}, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xFD, 0x49, 0x8A, 0x50, 0x01};
        asm_ok("cpu avx512f\nvcompresspd [rax+8]{k1}, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0xC9, 0x88, 0x48, 0x01};
        asm_ok("cpu avx512f\nvexpandps zmm1{k1}{z}, [rax+4]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xFD, 0x29, 0x88, 0x48, 0x01};
        asm_ok("cpu avx512vl\nvexpandpd ymm1{k1}, [rax+8]\n", w, sizeof w);
    }
    /* B1.4：窄化存储（QV/HV/OV 元组；目的可为寄存器或内存） */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7E, 0xC9, 0x31, 0xD1};
        asm_ok("cpu avx512f\nvpmovdb xmm1{k1}{z}, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7E, 0x49, 0x31, 0x50, 0x01};
        asm_ok("cpu avx512f\nvpmovdb [rax+16]{k1}, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7E, 0x29, 0x31, 0x50, 0x01};
        asm_ok("cpu avx512vl\nvpmovdb [rax+8]{k1}, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7E, 0x09, 0x31, 0x50, 0x01};
        asm_ok("cpu avx512vl\nvpmovdb [rax+4]{k1}, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7E, 0x08, 0x33, 0xD1};
        asm_ok("cpu avx512vl\nvpmovdw xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7E, 0x48, 0x33, 0xD1};
        asm_ok("cpu avx512f\nvpmovdw ymm1, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7E, 0x49, 0x33, 0x50, 0x01};
        asm_ok("cpu avx512f\nvpmovdw [rax+32]{k1}, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7E, 0x28, 0x33, 0x50, 0x01};
        asm_ok("cpu avx512vl\nvpmovdw [rax+16], ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7E, 0x08, 0x33, 0x50, 0x01};
        asm_ok("cpu avx512vl\nvpmovdw [rax+8], xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7E, 0x48, 0x32, 0xD1};
        asm_ok("cpu avx512f\nvpmovqb xmm1, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7E, 0x49, 0x32, 0x50, 0x01};
        asm_ok("cpu avx512f\nvpmovqb [rax+8]{k1}, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7E, 0x28, 0x32, 0x50, 0x01};
        asm_ok("cpu avx512vl\nvpmovqb [rax+4], ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7E, 0x08, 0x32, 0x50, 0x01};
        asm_ok("cpu avx512vl\nvpmovqb [rax+2], xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7E, 0x48, 0x35, 0xD1};
        asm_ok("cpu avx512f\nvpmovqd ymm1, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7E, 0x48, 0x35, 0x50, 0x01};
        asm_ok("cpu avx512f\nvpmovqd [rax+32], zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7E, 0x48, 0x34, 0x50, 0x01};
        asm_ok("cpu avx512f\nvpmovqw [rax+16], zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7E, 0x48, 0x30, 0x50, 0x01};
        asm_ok("cpu avx512bw\nvpmovwb [rax+32], zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7E, 0x48, 0x21, 0x50, 0x01};
        asm_ok("cpu avx512f\nvpmovsdb [rax+16], zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7E, 0x48, 0x13, 0x50, 0x01};
        asm_ok("cpu avx512f\nvpmovusdw [rax+32], zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7E, 0x48, 0x20, 0x50, 0x01};
        asm_ok("cpu avx512bw\nvpmovswb [rax+32], zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7E, 0x48, 0x12, 0x50, 0x01};
        asm_ok("cpu avx512f\nvpmovusqb [rax+8], zmm2\n", w, sizeof w);
    }
    /* disp8 压缩边界：非 N 倍数改用 disp32 */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x7E, 0x48, 0x6F, 0x88,
                                   0x41, 0x00, 0x00, 0x00};
        asm_ok("cpu avx512f\nvmovdqu32 zmm1, [rax+65]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7E, 0x48, 0x31, 0x90,
                                   0x11, 0x00, 0x00, 0x00};
        asm_ok("cpu avx512f\nvpmovdb [rax+17], zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x48, 0x58, 0x88,
                                   0x03, 0x00, 0x00, 0x00};
        asm_ok("cpu avx512f\nvpbroadcastd zmm1, [rax+3]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7E, 0x08, 0x32, 0x90,
                                   0x03, 0x00, 0x00, 0x00};
        asm_ok("cpu avx512vl\nvpmovqb [rax+3], xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7E, 0x48, 0x33, 0x90,
                                   0x21, 0x00, 0x00, 0x00};
        asm_ok("cpu avx512f\nvpmovdw [rax+33], zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7E, 0x48, 0x33, 0x90,
                                   0x1F, 0x00, 0x00, 0x00};
        asm_ok("cpu avx512f\nvpmovdw [rax+31], zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7E, 0x48, 0x34, 0x90,
                                   0x11, 0x00, 0x00, 0x00};
        asm_ok("cpu avx512f\nvpmovqw [rax+17], zmm2\n", w, sizeof w);
    }
    /* C2：标量 EVEX 的 T1S 元组（ss→T4、sd→T8；此前恒 disp32） */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6E, 0x09, 0x58, 0x48, 0x01};
        asm_ok("cpu avx512f\nvaddss xmm1{k1}, xmm2, [rax+4]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6E, 0x09, 0x58, 0x88,
                                   0x05, 0x00, 0x00, 0x00};
        asm_ok("cpu avx512f\nvaddss xmm1{k1}, xmm2, [rax+5]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xEF, 0x09, 0x58, 0x48, 0x01};
        asm_ok("cpu avx512f\nvaddsd xmm1{k1}, xmm2, [rax+8]\n", w, sizeof w);
    }
    /* 错误路径 */
    asm_fail("cpu avx512f\nvcompressps [rax]{k1}{z}, zmm2\n"); /* {z} 不
                                                                 允许内存
                                                                 目的 */
    asm_fail("cpu avx512f\nvpmovdb qword [rax]{k1}, xmm2\n"); /* 目的宽度
                                                                 不匹配 */
    asm_fail("cpu avx512f\nvmovdqu16 zmm1, [rax]\n");   /* 未启用 avx512bw */
    asm_fail("cpu avx512f\nvpmovwb [rax], zmm2\n");     /* 未启用 avx512bw */
    asm_fail("cpu avx512f\nvmovdqu32 qword [rax], zmm1\n"); /* 显式宽度与
                                                               向量宽度
                                                               不符 */
    asm_fail("cpu avx512f\nvpbroadcastd zmm1, rax\n");  /* d 广播取 r32 */
    asm_fail("cpu avx512f\nvpmovdb [rax], zmm2{k1}\n"); /* 掩码仅目的 */
    asm_fail("cpu avx512f\nvmovdqu32 [rax]{k1}{z}, zmm1\n"); /* 内存目的
                                                                 无 {z} */
    asm_fail("cpu avx512f\nvcompressps [rax]{1to16}, zmm2\n"); /* 非广播
                                                                  内存 */

    /* ---------------- AVX-512 C1：掩码寄存器指令（P8） ----------------
     * 全部期望字节经本机 NASM 3.02 与 iced-x86 1.22.0 双重核对。
     * 掩码指令使用 VEX 编码（L0/L1 固定，B/W/D/Q 由 pp/W 位区分），
     * k 可作 ModRM.reg、ModRM.rm 与 vvvv 源；KMOV 另允许 m8..m64
     * 与 r32/r64 传送。扩展要求按指令宽度不同：B→avx512dq、
     * W→avx512f（KADD/KTEST/KORTEST/KSHIFT 的 B/W 与 D/Q 分组见
     * 各段注释）。 */
    /* kmovb（avx512dq）：k↔k、k↔m8、k↔r32 */
    {
        const unsigned char w[] = {0xC5, 0xF9, 0x90, 0xCA};
        asm_ok("cpu avx512dq\nkmovb k1, k2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF9, 0x90, 0x08};
        asm_ok("cpu avx512dq\nkmovb k1, byte [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF9, 0x90, 0x08};
        asm_ok("cpu avx512dq\nkmovb k1, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF9, 0x91, 0x50, 0x03};
        asm_ok("cpu avx512dq\nkmovb byte [rax+3], k2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF9, 0x92, 0xC8};
        asm_ok("cpu avx512dq\nkmovb k1, eax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF9, 0x93, 0xC1};
        asm_ok("cpu avx512dq\nkmovb eax, k1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF9, 0x92, 0xF8};
        asm_ok("cpu avx512dq\nkmovb k7, eax\n", w, sizeof w);
    }
    /* kmovw（avx512f） */
    {
        const unsigned char w[] = {0xC5, 0xF8, 0x90, 0xCA};
        asm_ok("cpu avx512f\nkmovw k1, k2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF8, 0x90, 0x08};
        asm_ok("cpu avx512f\nkmovw k1, word [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF8, 0x90, 0x08};
        asm_ok("cpu avx512f\nkmovw k1, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF8, 0x91, 0x08};
        asm_ok("cpu avx512f\nkmovw word [rax], k1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF8, 0x92, 0xC8};
        asm_ok("cpu avx512f\nkmovw k1, eax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF8, 0x93, 0xC1};
        asm_ok("cpu avx512f\nkmovw eax, k1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xC1, 0x78, 0x92, 0xCD};
        asm_ok("cpu avx512f\nkmovw k1, r13d\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0x78, 0x93, 0xE1};
        asm_ok("cpu avx512f\nkmovw r12d, k1\n", w, sizeof w);
    }
    /* kmovd（avx512bw）：k↔k/m32 用 66.W1，k↔r32 用 F2.W0 */
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xF9, 0x90, 0xCA};
        asm_ok("cpu avx512bw\nkmovd k1, k2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xF9, 0x90, 0x58, 0xFC};
        asm_ok("cpu avx512bw\nkmovd k3, [rax-4]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xF9, 0x90, 0x08};
        asm_ok("cpu avx512bw\nkmovd k1, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xF9, 0x91, 0x48, 0x04};
        asm_ok("cpu avx512bw\nkmovd [rax+4], k1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFB, 0x92, 0xC8};
        asm_ok("cpu avx512bw\nkmovd k1, eax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFB, 0x93, 0xC1};
        asm_ok("cpu avx512bw\nkmovd eax, k1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xC1, 0x7B, 0x92, 0xC8};
        asm_ok("cpu avx512bw\nkmovd k1, r8d\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0x7B, 0x93, 0xC1};
        asm_ok("cpu avx512bw\nkmovd r8d, k1\n", w, sizeof w);
    }
    /* kmovq（avx512bw）：k↔k/m64 用 NP.W1，k↔r64 用 F2.W1 */
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xF8, 0x90, 0xCA};
        asm_ok("cpu avx512bw\nkmovq k1, k2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xF8, 0x90, 0x08};
        asm_ok("cpu avx512bw\nkmovq k1, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xF8, 0x91, 0x78, 0xF8};
        asm_ok("cpu avx512bw\nkmovq qword [rax-8], k7\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xFB, 0x92, 0xC8};
        asm_ok("cpu avx512bw\nkmovq k1, rax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xFB, 0x93, 0xC1};
        asm_ok("cpu avx512bw\nkmovq rax, k1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xC1, 0xFB, 0x92, 0xD1};
        asm_ok("cpu avx512bw\nkmovq k2, r9\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0x61, 0xFB, 0x93, 0xD2};
        asm_ok("cpu avx512bw\nkmovq r10, k2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF8, 0x90, 0xF8};
        asm_ok("cpu avx512f\nkmovw k7, k0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF8, 0x90, 0xC1};
        asm_ok("cpu avx512f\nkmovw k0, k1\n", w, sizeof w);
    }
    /* kand/kandn（B→avx512dq、W→avx512f、D/Q→avx512bw，L1） */
    {
        const unsigned char w[] = {0xC5, 0xED, 0x41, 0xCB};
        asm_ok("cpu avx512dq\nkandb k1, k2, k3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xEC, 0x41, 0xCB};
        asm_ok("cpu avx512f\nkandw k1, k2, k3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xED, 0x41, 0xCB};
        asm_ok("cpu avx512bw\nkandd k1, k2, k3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xEC, 0x41, 0xCB};
        asm_ok("cpu avx512bw\nkandq k1, k2, k3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xED, 0x42, 0xCB};
        asm_ok("cpu avx512dq\nkandnb k1, k2, k3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xEC, 0x42, 0xCB};
        asm_ok("cpu avx512f\nkandnw k1, k2, k3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xED, 0x42, 0xCB};
        asm_ok("cpu avx512bw\nkandnd k1, k2, k3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xEC, 0x42, 0xCB};
        asm_ok("cpu avx512bw\nkandnq k1, k2, k3\n", w, sizeof w);
    }
    /* kor（B→dq、W→f、D/Q→bw） */
    {
        const unsigned char w[] = {0xC5, 0xED, 0x45, 0xCB};
        asm_ok("cpu avx512dq\nkorb k1, k2, k3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xEC, 0x45, 0xCB};
        asm_ok("cpu avx512f\nkorw k1, k2, k3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xED, 0x45, 0xCB};
        asm_ok("cpu avx512bw\nkord k1, k2, k3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xEC, 0x45, 0xCB};
        asm_ok("cpu avx512bw\nkorq k1, k2, k3\n", w, sizeof w);
    }
    /* kxor（B→dq、W→f、D/Q→bw） */
    {
        const unsigned char w[] = {0xC5, 0xED, 0x47, 0xCB};
        asm_ok("cpu avx512dq\nkxorb k1, k2, k3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xEC, 0x47, 0xCB};
        asm_ok("cpu avx512f\nkxorw k1, k2, k3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xED, 0x47, 0xCB};
        asm_ok("cpu avx512bw\nkxord k1, k2, k3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xEC, 0x47, 0xCB};
        asm_ok("cpu avx512bw\nkxorq k1, k2, k3\n", w, sizeof w);
    }
    /* kxnor（B→dq、W→f、D/Q→bw） */
    {
        const unsigned char w[] = {0xC5, 0xED, 0x46, 0xCB};
        asm_ok("cpu avx512dq\nkxnorb k1, k2, k3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xEC, 0x46, 0xCB};
        asm_ok("cpu avx512f\nkxnorw k1, k2, k3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xED, 0x46, 0xCB};
        asm_ok("cpu avx512bw\nkxnord k1, k2, k3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xEC, 0x46, 0xCB};
        asm_ok("cpu avx512bw\nkxnorq k1, k2, k3\n", w, sizeof w);
    }
    /* k 作为 vvvv 源与 rm 的 k0/k7 边界 */
    {
        const unsigned char w[] = {0xC5, 0xFC, 0x41, 0xF9};
        asm_ok("cpu avx512f\nkandw k7, k0, k1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xC4, 0x41, 0xC8};
        asm_ok("cpu avx512f\nkandw k1, k7, k0\n", w, sizeof w);
    }
    /* knot（L0：B→dq、W→f、D/Q→bw） */
    {
        const unsigned char w[] = {0xC5, 0xF9, 0x44, 0xCA};
        asm_ok("cpu avx512dq\nknotb k1, k2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF8, 0x44, 0xCA};
        asm_ok("cpu avx512f\nknotw k1, k2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xF9, 0x44, 0xCA};
        asm_ok("cpu avx512bw\nknotd k1, k2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xF8, 0x44, 0xCA};
        asm_ok("cpu avx512bw\nknotq k1, k2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xF8, 0x44, 0xC7};
        asm_ok("cpu avx512bw\nknotq k0, k7\n", w, sizeof w);
    }
    /* kadd（B/W→dq、D/Q→bw，L1） */
    {
        const unsigned char w[] = {0xC5, 0xED, 0x4A, 0xCB};
        asm_ok("cpu avx512dq\nkaddb k1, k2, k3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xEC, 0x4A, 0xCB};
        asm_ok("cpu avx512dq\nkaddw k1, k2, k3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xED, 0x4A, 0xCB};
        asm_ok("cpu avx512bw\nkaddd k1, k2, k3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xEC, 0x4A, 0xCB};
        asm_ok("cpu avx512bw\nkaddq k1, k2, k3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xFC, 0x4A, 0xF9};
        asm_ok("cpu avx512bw\nkaddq k7, k0, k1\n", w, sizeof w);
    }
    /* kshiftl/kshiftr（L0.66.0F3A；W 位区分 b/w 与 d/q） */
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x79, 0x32, 0xCA, 0x03};
        asm_ok("cpu avx512dq\nkshiftlb k1, k2, 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0xF9, 0x32, 0xCA, 0x03};
        asm_ok("cpu avx512f\nkshiftlw k1, k2, 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x79, 0x33, 0xCA, 0x03};
        asm_ok("cpu avx512bw\nkshiftld k1, k2, 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0xF9, 0x33, 0xCA, 0x03};
        asm_ok("cpu avx512bw\nkshiftlq k1, k2, 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x79, 0x30, 0xCA, 0x03};
        asm_ok("cpu avx512dq\nkshiftrb k1, k2, 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0xF9, 0x30, 0xCA, 0x03};
        asm_ok("cpu avx512f\nkshiftrw k1, k2, 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x79, 0x31, 0xCA, 0x03};
        asm_ok("cpu avx512bw\nkshiftrd k1, k2, 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0xF9, 0x31, 0xCA, 0x03};
        asm_ok("cpu avx512bw\nkshiftrq k1, k2, 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0xF9, 0x32, 0xCA, 0x00};
        asm_ok("cpu avx512f\nkshiftlw k1, k2, 0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0xF9, 0x31, 0xF8, 0x3F};
        asm_ok("cpu avx512bw\nkshiftrq k7, k0, 63\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0xF9, 0x32, 0xCA, 0xFF};
        asm_ok("cpu avx512f\nkshiftlw k1, k2, 255\n", w, sizeof w);
    }
    /* kunpck（bw→f、wd/dq→bw，L1.NDS） */
    {
        const unsigned char w[] = {0xC5, 0xED, 0x4B, 0xCB};
        asm_ok("cpu avx512f\nkunpckbw k1, k2, k3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xEC, 0x4B, 0xCB};
        asm_ok("cpu avx512bw\nkunpckwd k1, k2, k3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xEC, 0x4B, 0xCB};
        asm_ok("cpu avx512bw\nkunpckdq k1, k2, k3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xFC, 0x4B, 0xF9};
        asm_ok("cpu avx512bw\nkunpckwd k7, k0, k1\n", w, sizeof w);
    }
    /* ktest（B/W→dq、D/Q→bw，L0） */
    {
        const unsigned char w[] = {0xC5, 0xF9, 0x99, 0xCA};
        asm_ok("cpu avx512dq\nktestb k1, k2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF8, 0x99, 0xCA};
        asm_ok("cpu avx512f\nktestw k1, k2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xF9, 0x99, 0xCA};
        asm_ok("cpu avx512bw\nktestd k1, k2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xF8, 0x99, 0xCA};
        asm_ok("cpu avx512bw\nktestq k1, k2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xF8, 0x99, 0xC7};
        asm_ok("cpu avx512bw\nktestq k0, k7\n", w, sizeof w);
    }
    /* kortest（B→dq、W→f、D/Q→bw，L0） */
    {
        const unsigned char w[] = {0xC5, 0xF9, 0x98, 0xCA};
        asm_ok("cpu avx512dq\nkortestb k1, k2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF8, 0x98, 0xCA};
        asm_ok("cpu avx512f\nkortestw k1, k2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xF9, 0x98, 0xCA};
        asm_ok("cpu avx512bw\nkortestd k1, k2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE1, 0xF8, 0x98, 0xCA};
        asm_ok("cpu avx512bw\nkortestq k1, k2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC5, 0xF9, 0x98, 0xC7};
        asm_ok("cpu avx512dq\nkortestb k0, k7\n", w, sizeof w);
    }
    /* 错误路径：扩展门控、宽度/种类不匹配、装饰符、地址寄存器 */
    asm_fail("cpu avx512f\nkmovb k1, k2\n");          /* kmovb 需 avx512dq */
    asm_fail("cpu avx512f\nkmovd k1, k2\n");          /* kmovd 需 avx512bw */
    asm_fail("cpu avx512f\nkandb k1, k2, k3\n");      /* kandb 需 avx512dq */
    asm_fail("cpu avx512f\nkandd k1, k2, k3\n");      /* kandd 需 avx512bw */
    asm_fail("cpu avx512f\nkaddw k1, k2, k3\n");      /* kaddw 需 avx512dq */
    asm_fail("cpu avx512f\nkunpckwd k1, k2, k3\n");   /* kunpckwd 需
                                                         avx512bw */
    asm_fail("cpu avx512f\nktestb k1, k2\n");         /* ktestb 需 avx512dq */
    asm_fail("cpu avx512bw\nkmovb k1, ax\n");         /* kmovb 源为 r32 */
    asm_fail("cpu avx512bw\nkmovq k1, eax\n");        /* kmovq 源为 r64 */
    asm_fail("cpu avx512bw\nkmovw k1, dword [rax]\n");/* 内存宽度不符 */
    asm_fail("cpu avx512bw\nkmovd k1, qword [rax]\n");/* 内存宽度不符 */
    asm_fail("cpu avx512bw\nkmovb k1, xmm2\n");       /* 种类不符 */
    asm_fail("cpu avx512f\nkandw k1, k2\n");          /* 操作数个数 */
    asm_fail("cpu avx512f\nkandw k1, k2, k3, k4\n");  /* 操作数个数 */
    asm_fail("cpu avx512f\nkshiftlw k1, k2\n");       /* 缺 imm8 */
    asm_fail("cpu avx512f\nkshiftlw k1, k2, 256\n");  /* imm8 越界 */
    asm_fail("cpu avx512f\nktestw k1, eax\n");        /* 种类不符 */
    asm_fail("cpu avx512f\nkmovw k1{k2}, k2\n");      /* VEX 形式无装饰符 */
    asm_fail("cpu avx512f\nkandw k1{k2}, k2, k3\n");  /* VEX 形式无装饰符 */
    asm_fail("cpu avx512f\nkmovw k1, [rax]{1to4}\n"); /* VEX 形式无广播 */
    asm_fail("cpu avx512f\nknotw k1, [rax]\n");       /* k 仅寄存器 */
    asm_fail("cpu avx512f\nkandq [rax], k2, k3\n");   /* k 仅寄存器 */
    asm_fail("cpu avx512f\nkmovw ax, k1\n");          /* 目的为 r32 */
    asm_fail("cpu avx512f\nkmovw [rax], k1, k2\n");   /* 操作数个数 */
    asm_fail("cpu avx512f\nmov rax, [k1]\n");         /* k 不可作地址
                                                         寄存器 */
    /* ---------------- P8 B1.7：掩码↔向量传送 ----------------
     * VPMOVM2D/Q（k→向量）的 k 在 ModRM.rm；VPMOVD2M/Q2M（向量→k）
     * 的 k 在 ModRM.reg。两者均为 EVEX，且不支持装饰符（aaa 必须为 0）。
     * 全部期望字节经本机 NASM 3.02 与 iced-x86 1.22.0 双重核对。 */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7E, 0x08, 0x38, 0xC1};
        asm_ok("cpu skylake-avx512\nvpmovm2d xmm0, k1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7E, 0x28, 0x38, 0xD3};
        asm_ok("cpu skylake-avx512\nvpmovm2d ymm2, k3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7E, 0x48, 0x38, 0xE7};
        asm_ok("cpu avx512dq\nvpmovm2d zmm4, k7\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x7E, 0x48, 0x38, 0xC1};
        asm_ok("cpu avx512dq\nvpmovm2d zmm16, k1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0x62, 0x7E, 0x48, 0x38, 0xFF};
        asm_ok("cpu avx512dq\nvpmovm2d zmm31, k7\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xFE, 0x28, 0x38, 0xD3};
        asm_ok("cpu skylake-avx512\nvpmovm2q ymm2, k3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0x62, 0xFE, 0x48, 0x38, 0xFF};
        asm_ok("cpu avx512dq\nvpmovm2q zmm31, k7\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7E, 0x08, 0x39, 0xD3};
        asm_ok("cpu skylake-avx512\nvpmovd2m k2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7E, 0x28, 0x39, 0xE5};
        asm_ok("cpu skylake-avx512\nvpmovd2m k4, ymm5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7E, 0x48, 0x39, 0xF7};
        asm_ok("cpu avx512dq\nvpmovd2m k6, zmm7\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0x92, 0x7E, 0x48, 0x39, 0xCF};
        asm_ok("cpu avx512dq\nvpmovd2m k1, zmm31\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xFE, 0x48, 0x39, 0xEE};
        asm_ok("cpu avx512dq\nvpmovq2m k5, zmm6\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xB2, 0xFE, 0x48, 0x39, 0xF8};
        asm_ok("cpu avx512dq\nvpmovq2m k7, zmm16\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xFE, 0x08, 0x39, 0xCA};
        asm_ok("cpu skylake-avx512\nvpmovq2m k1, xmm2\n", w, sizeof w);
    }
    /* 错误路径：扩展门控、操作数种类/数量、无内存形式、装饰符 */
    asm_fail("cpu avx512f\nvpmovm2d xmm0, k1\n");   /* 需 avx512dq */
    asm_fail("cpu avx512f\nvpmovd2m k1, xmm2\n");   /* 需 avx512dq */
    asm_fail("cpu avx512dq\nvpmovm2d xmm0, xmm1\n"); /* 源必须是 k */
    asm_fail("cpu avx512dq\nvpmovm2d k1, k2\n");     /* 目的必须是向量 */
    asm_fail("cpu avx512dq\nvpmovd2m xmm0, xmm1\n"); /* 目的必须是 k */
    asm_fail("cpu avx512dq\nvpmovd2m k1, k2\n");     /* 源必须是向量 */
    asm_fail("cpu avx512dq\nvpmovm2d xmm0, [rax]\n"); /* 无内存源 */
    asm_fail("cpu avx512dq\nvpmovd2m k1, [rax]\n");  /* 无内存源 */
    asm_fail("cpu avx512dq\nvpmovm2d zmm1{k2}{z}, k3\n"); /* 不支持装饰符 */
    asm_fail("cpu avx512dq\nvpmovd2m k1{k2}, zmm3\n");    /* 不支持装饰符 */
    asm_fail("cpu avx512dq\nvpmovm2d xmm0, k1, k2\n"); /* 操作数数量 */
    /* ---------------- P8 B2.1：AVX-512BW 整数算术/比较/打包 ----------------
     * 全部期望字节经本机 NASM 3.02 与 iced-x86 1.22.0 双重核对。
     * xmm/ymm 的 EVEX 形式需装饰符强制选择（无装饰符时优先 VEX）。
     * vpunpckl/h dq/qdq 属 AVX512F（dword/qword 元素），不是 BW。 */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0xFC, 0xCB};
        asm_ok("cpu avx512bw\nvpaddb zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0xFD, 0xCB};
        asm_ok("cpu avx512bw\nvpaddw zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0xF8, 0xCB};
        asm_ok("cpu avx512bw\nvpsubb zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0xF9, 0xCB};
        asm_ok("cpu avx512bw\nvpsubw zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0xEC, 0xCB};
        asm_ok("cpu avx512bw\nvpaddsb zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0xED, 0xCB};
        asm_ok("cpu avx512bw\nvpaddsw zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0xDC, 0xCB};
        asm_ok("cpu avx512bw\nvpaddusb zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0xDD, 0xCB};
        asm_ok("cpu avx512bw\nvpaddusw zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0xE8, 0xCB};
        asm_ok("cpu avx512bw\nvpsubsb zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0xE9, 0xCB};
        asm_ok("cpu avx512bw\nvpsubsw zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0xD8, 0xCB};
        asm_ok("cpu avx512bw\nvpsubusb zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0xD9, 0xCB};
        asm_ok("cpu avx512bw\nvpsubusw zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0xE0, 0xCB};
        asm_ok("cpu avx512bw\nvpavgb zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0xE3, 0xCB};
        asm_ok("cpu avx512bw\nvpavgw zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x09, 0xFC, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvpaddb xmm1{k1}, xmm2, [rax+16]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x09, 0xFC, 0x88, 0x0F, 0x00, 0x00, 0x00};
        asm_ok("cpu skylake-avx512\nvpaddb xmm1{k1}, xmm2, [rax+15]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x29, 0xFC, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvpaddb ymm1{k1}, ymm2, [rax+32]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x29, 0xFC, 0x88, 0x1F, 0x00, 0x00, 0x00};
        asm_ok("cpu skylake-avx512\nvpaddb ymm1{k1}, ymm2, [rax+31]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0xFC, 0x48, 0x01};
        asm_ok("cpu avx512bw\nvpaddb zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0xFC, 0x88, 0x3F, 0x00, 0x00, 0x00};
        asm_ok("cpu avx512bw\nvpaddb zmm1, zmm2, [rax+63]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0xFC, 0x48, 0xFF};
        asm_ok("cpu avx512bw\nvpaddb zmm1, zmm2, [rax-64]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0xFC, 0x88, 0xBF, 0xFF, 0xFF, 0xFF};
        asm_ok("cpu avx512bw\nvpaddb zmm1, zmm2, [rax-65]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x89, 0xF8, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvpsubb xmm1{k1}{z}, xmm2, [rax+16]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x4A, 0xED, 0x48, 0xFF};
        asm_ok("cpu avx512bw\nvpaddsw zmm1{k2}, zmm2, [rax-64]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0xE9, 0x88, 0xBF, 0xFF, 0xFF, 0xFF};
        asm_ok("cpu avx512bw\nvpsubsw zmm1, zmm2, [rax-65]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0x74, 0xCB};
        asm_ok("cpu avx512bw\nvpcmpeqb k1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x65, 0x29, 0x75, 0x50, 0x01};
        asm_ok("cpu skylake-avx512\nvpcmpeqw k2{k1}, ymm3, [rax+32]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x5D, 0x48, 0x64, 0xDD};
        asm_ok("cpu avx512bw\nvpcmpgtb k3, zmm4, zmm5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x55, 0x08, 0x65, 0xE6};
        asm_ok("cpu skylake-avx512\nvpcmpgtw k4, xmm5, xmm6\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0xDA, 0xCB};
        asm_ok("cpu avx512bw\nvpminub zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0x38, 0xCB};
        asm_ok("cpu avx512bw\nvpminsb zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0x3A, 0xCB};
        asm_ok("cpu avx512bw\nvpminuw zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0xEA, 0xCB};
        asm_ok("cpu avx512bw\nvpminsw zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0xDE, 0xCB};
        asm_ok("cpu avx512bw\nvpmaxub zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0x3C, 0xCB};
        asm_ok("cpu avx512bw\nvpmaxsb zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0x3E, 0xCB};
        asm_ok("cpu avx512bw\nvpmaxuw zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0xEE, 0xCB};
        asm_ok("cpu avx512bw\nvpmaxsw zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0x60, 0xCB};
        asm_ok("cpu avx512bw\nvpunpcklbw zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0x61, 0xCB};
        asm_ok("cpu avx512bw\nvpunpcklwd zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0x62, 0xCB};
        asm_ok("cpu avx512f\nvpunpckldq zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x48, 0x6C, 0xCB};
        asm_ok("cpu avx512f\nvpunpcklqdq zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0x68, 0xCB};
        asm_ok("cpu avx512bw\nvpunpckhbw zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0x69, 0xCB};
        asm_ok("cpu avx512bw\nvpunpckhwd zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0x6A, 0xCB};
        asm_ok("cpu avx512f\nvpunpckhdq zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x48, 0x6D, 0xCB};
        asm_ok("cpu avx512f\nvpunpckhqdq zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0x63, 0xCB};
        asm_ok("cpu avx512bw\nvpacksswb zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0x6B, 0xCB};
        asm_ok("cpu avx512bw\nvpackssdw zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0x67, 0xCB};
        asm_ok("cpu avx512bw\nvpackuswb zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0x2B, 0xCB};
        asm_ok("cpu avx512bw\nvpackusdw zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0x04, 0xCB};
        asm_ok("cpu avx512bw\nvpmaddubsw zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0x0B, 0xCB};
        asm_ok("cpu avx512bw\nvpmulhrsw zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0xAB, 0x00, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvpshufb ymm1{k3}{z}, ymm2, [rax+32]\n", w, sizeof w);
    }
    /* 错误路径：扩展门控、宽度/种类、操作数数量、装饰符/广播 */
    asm_fail("cpu avx512f\nvpaddb zmm1, zmm2, zmm3\n");       /* 需 avx512bw */
    asm_fail("cpu avx2\nvpaddb zmm1, zmm2, zmm3\n");          /* 未启用 AVX-512 */
    asm_fail("cpu avx512bw\nvpaddb zmm1, zmm2, ymm3\n");      /* 宽度不一致 */
    asm_fail("cpu avx512bw\nvpaddb zmm1, zmm2, zmm3, zmm4\n");/* 操作数数量 */
    asm_fail("cpu avx512bw\nvpaddb zmm1, zmm2{k1}, zmm3\n");  /* 装饰符仅目的 */
    asm_fail("cpu avx512bw\nvpaddb zmm1, zmm2, dword [rax]{1to16}\n");
    asm_fail("cpu avx512bw\nvpcmpeqb zmm1, zmm2, zmm3\n");    /* 目的必须是 k */
    asm_fail("cpu avx512bw\nvpcmpeqb k1, zmm2, ymm3\n");      /* 宽度不一致 */
    asm_fail("cpu avx512bw\nvpcmpeqb k1{k2}{z}, zmm2, zmm3\n"); /* k 目的无 {z} */
    asm_fail("cpu avx512f\nvpacksswb zmm1, zmm2, zmm3\n");    /* 需 avx512bw */
    asm_fail("cpu avx512f\nvpminsb zmm1, zmm2, zmm3\n");      /* 需 avx512bw */
    asm_fail("cpu avx2\nvpunpckldq zmm1, zmm2, zmm3\n");      /* 需 AVX-512F */
    /* ---------------- P8 B2.2：AVX-512BW 移位与掩码传送 ----------------
     * 立即数移位为 EVEX.NDD（dest 在 vvvv）；xmm/m128 计数形式与
     * 变量计数（vpsllvw 等，W1）。vpmovm2b/w 与 vpmovb2m/w2m 使用
     * opcode 28/29、W0/W1，且不支持装饰符（NM）。全部期望字节经
     * 本机 NASM 3.02 与 iced-x86 1.22.0 双重核对。 */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x75, 0x48, 0x71, 0xF2, 0x03};
        asm_ok("cpu avx512bw\nvpsllw zmm1, zmm2, 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x65, 0x49, 0x71, 0xD4, 0x07};
        asm_ok("cpu avx512bw\nvpsrlw zmm3{k1}, zmm4, 7\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x55, 0x8A, 0x71, 0xE6, 0x01};
        asm_ok("cpu skylake-avx512\nvpsraw xmm5{k2}{z}, xmm6, 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x29, 0xF1, 0xCB};
        asm_ok("cpu skylake-avx512\nvpsllw ymm1{k1}, ymm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x09, 0xD1, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvpsrlw xmm1{k1}, xmm2, [rax+16]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0xE1, 0xCB};
        asm_ok("cpu avx512bw\nvpsraw zmm1, zmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0x12, 0xCB};
        asm_ok("cpu avx512bw\nvpsllvw zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x29, 0x10, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvpsrlvw ymm1{k1}, ymm2, [rax+32]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x08, 0x11, 0x88, 0x0F, 0x00, 0x00, 0x00};
        asm_ok("cpu skylake-avx512\nvpsravw xmm1, xmm2, [rax+15]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0xCA, 0x11, 0x48, 0xFF};
        asm_ok("cpu avx512bw\nvpsravw zmm1{k2}{z}, zmm2, [rax-64]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0x12, 0x48, 0x01};
        asm_ok("cpu avx512bw\nvpsllvw zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0x12, 0x88, 0x3F, 0x00, 0x00, 0x00};
        asm_ok("cpu avx512bw\nvpsllvw zmm1, zmm2, [rax+63]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0x12, 0x48, 0xFF};
        asm_ok("cpu avx512bw\nvpsllvw zmm1, zmm2, [rax-64]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0x12, 0x88, 0xBF, 0xFF, 0xFF, 0xFF};
        asm_ok("cpu avx512bw\nvpsllvw zmm1, zmm2, [rax-65]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x29, 0x12, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvpsllvw ymm1{k1}, ymm2, [rax+32]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x09, 0x12, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvpsllvw xmm1{k1}, xmm2, [rax+16]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x09, 0x12, 0x88, 0x0F, 0x00, 0x00, 0x00};
        asm_ok("cpu skylake-avx512\nvpsllvw xmm1{k1}, xmm2, [rax+15]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7E, 0x48, 0x28, 0xC9};
        asm_ok("cpu avx512bw\nvpmovm2b zmm1, k1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xFE, 0x48, 0x28, 0xD7};
        asm_ok("cpu avx512bw\nvpmovm2w zmm2, k7\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7E, 0x08, 0x28, 0xC1};
        asm_ok("cpu skylake-avx512\nvpmovm2b xmm0, k1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xFE, 0x28, 0x28, 0xDA};
        asm_ok("cpu skylake-avx512\nvpmovm2w ymm3, k2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7E, 0x48, 0x29, 0xCA};
        asm_ok("cpu avx512bw\nvpmovb2m k1, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xFE, 0x28, 0x29, 0xDC};
        asm_ok("cpu skylake-avx512\nvpmovw2m k3, ymm4\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7E, 0x08, 0x29, 0xD1};
        asm_ok("cpu skylake-avx512\nvpmovb2m k2, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0x92, 0xFE, 0x48, 0x29, 0xFF};
        asm_ok("cpu avx512bw\nvpmovw2m k7, zmm31\n", w, sizeof w);
    }
    /* 错误路径：扩展门控、移位形式/宽度、装饰符与操作数种类 */
    asm_fail("cpu avx512f\nvpsllw zmm1, zmm2, 3\n");          /* 需 avx512bw */
    asm_fail("cpu avx512f\nvpsllvw zmm1, zmm2, zmm3\n");      /* 需 avx512bw */
    asm_fail("cpu avx512f\nvpmovm2b zmm1, k1\n");             /* 需 avx512bw */
    asm_fail("cpu avx512f\nvpmovb2m k1, zmm1\n");             /* 需 avx512bw */
    asm_fail("cpu avx512bw\nvpsllw zmm1, zmm2, 256\n");       /* imm8 越界 */
    asm_fail("cpu avx512bw\nvpsllw zmm1, zmm2, zmm3\n");      /* 应为 vpsllvw */
    asm_fail("cpu avx512bw\nvpsllvw zmm1, zmm2, 3\n");        /* 计数须为向量 */
    asm_fail("cpu avx512bw\nvpsllvw zmm1, zmm2, ymm3\n");     /* 宽度不一致 */
    asm_fail("cpu avx512bw\nvpsllvw zmm1, zmm2, [rax]{1to16}\n"); /* 无广播 */
    asm_fail("cpu avx512bw\nvpmovm2b zmm1{k2}, k3\n");        /* 不支持装饰符 */
    asm_fail("cpu avx512bw\nvpmovb2m k1{k2}, zmm2\n");        /* 不支持装饰符 */
    asm_fail("cpu avx512bw\nvpmovm2b k1, k2\n");              /* 目的须为向量 */
    asm_fail("cpu avx512bw\nvpmovb2m zmm1, zmm2\n");          /* 目的须为 k */
    asm_fail("cpu avx512bw\nvpmovm2b zmm1, [rax]\n");         /* 源须为 k */
    /* ---------------- P8 B2.3：AVX-512DQ 位逻辑/分类/抽取插入/范围 ----
     * 全部期望字节经本机 NASM 3.02 与 iced-x86 1.22.0 双重核对。
     * ps 形式 W0/NP，pd 形式 W1/66；EVEX 位逻辑属 DQ（不是 F）。
     * vextract/insert f64x2 使用 T2 元组（×16），源/目的宽度固定。 */
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x48, 0x40, 0xCB};
        asm_ok("cpu avx512dq\nvpmullq zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0xC9, 0x40, 0x48, 0x01};
        asm_ok("cpu avx512dq\nvpmullq zmm1{k1}{z}, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0x40, 0x08};
        asm_ok("cpu avx512dq\nvpmullq zmm1, zmm2, qword [rax]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x2A, 0x40, 0xCB};
        asm_ok("cpu skylake-avx512\nvpmullq ymm1{k2}, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x0B, 0x40, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvpmullq xmm1{k3}, xmm2, [rax+16]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x48, 0x54, 0xCB};
        asm_ok("cpu avx512dq\nvandps zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0xD9, 0x54, 0x08};
        asm_ok("cpu avx512dq\nvandps zmm1{k1}{z}, zmm2, [rax]{1to16}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x48, 0x54, 0xCB};
        asm_ok("cpu avx512dq\nvandpd zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x49, 0x55, 0x48, 0x01};
        asm_ok("cpu avx512dq\nvandnpd zmm1{k1}, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x2A, 0x56, 0xCB};
        asm_ok("cpu skylake-avx512\nvorpd ymm1{k2}, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x8B, 0x57, 0xCB};
        asm_ok("cpu skylake-avx512\nvxorpd xmm1{k3}{z}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x58, 0x55, 0x08};
        asm_ok("cpu avx512dq\nvandnps zmm1, zmm2, [rax]{1to16}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x48, 0x56, 0xCB};
        asm_ok("cpu avx512dq\nvorps zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x4C, 0x57, 0x48, 0x01};
        asm_ok("cpu avx512dq\nvxorps zmm1{k4}, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0x7D, 0x48, 0x66, 0xCA, 0x12};
        asm_ok("cpu avx512dq\nvfpclassps k1, zmm2, 0x12\n", w, sizeof w);
    }
    {
        /* 128 位（LL=0）内存形式，故目标须同时具备 avx512vl */
        const unsigned char w[] = {0x62, 0xF3, 0x7D, 0x08, 0x66, 0x58, 0x02, 0xFF};
        asm_ok("cpu skylake-avx512\nvfpclassps k3, [rax+32], 0xFF\n", w,
               sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0xFD, 0x08, 0x66, 0xE5, 0x00};
        asm_ok("cpu skylake-avx512\nvfpclasspd k4, xmm5, 0x00\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0x7D, 0x28, 0x66, 0xF7, 0x55};
        asm_ok("cpu skylake-avx512\nvfpclassps k6, ymm7, 0x55\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0xFD, 0x48, 0x66, 0xEE, 0x81};
        asm_ok("cpu avx512dq\nvfpclasspd k5, zmm6, 0x81\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0xFD, 0x48, 0x19, 0xD1, 0x03};
        asm_ok("cpu avx512dq\nvextractf64x2 xmm1, zmm2, 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0xFD, 0x49, 0x19, 0x50, 0x01, 0x01};
        asm_ok("cpu avx512dq\nvextractf64x2 [rax+16]{k1}, zmm2, 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0xFD, 0xAA, 0x19, 0xE3, 0x02};
        asm_ok("cpu skylake-avx512\nvextractf64x2 xmm3{k2}{z}, ymm4, 2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0xFD, 0x28, 0x19, 0xA0, 0x0F, 0x00, 0x00, 0x00, 0x00};
        asm_ok("cpu skylake-avx512\nvextractf64x2 [rax+15], ymm4, 0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0xED, 0x48, 0x18, 0xCB, 0x03};
        asm_ok("cpu avx512dq\nvinsertf64x2 zmm1, zmm2, xmm3, 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0xED, 0xC9, 0x18, 0x48, 0x01, 0x01};
        asm_ok("cpu avx512dq\nvinsertf64x2 zmm1{k1}{z}, zmm2, [rax+16], 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0xDD, 0x2A, 0x18, 0xDD, 0x02};
        asm_ok("cpu skylake-avx512\nvinsertf64x2 ymm3{k2}, ymm4, xmm5, 2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0xDD, 0x28, 0x18, 0x98, 0x0F, 0x00, 0x00, 0x00, 0x00};
        asm_ok("cpu skylake-avx512\nvinsertf64x2 ymm3, ymm4, [rax+15], 0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0x6D, 0x48, 0x50, 0xCB, 0x03};
        asm_ok("cpu avx512dq\nvrangeps zmm1, zmm2, zmm3, 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0x6D, 0xD9, 0x50, 0x08, 0x0F};
        asm_ok("cpu avx512dq\nvrangeps zmm1{k1}{z}, zmm2, [rax]{1to16}, 0x0F\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0xED, 0x48, 0x50, 0x48, 0x01, 0x05};
        asm_ok("cpu avx512dq\nvrangepd zmm1, zmm2, [rax+0x40], 0x05\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0xED, 0x2A, 0x50, 0xCB, 0x0A};
        asm_ok("cpu skylake-avx512\nvrangepd ymm1{k2}, ymm2, ymm3, 0x0A\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0x6D, 0x0B, 0x50, 0xCB, 0x01};
        asm_ok("cpu skylake-avx512\nvrangeps xmm1{k3}, xmm2, xmm3, 0x01\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0xED, 0x5C, 0x50, 0x08, 0x03};
        asm_ok("cpu avx512dq\nvrangepd zmm1{k4}, zmm2, [rax]{1to8}, 0x03\n", w, sizeof w);
    }
    /* 错误路径：DQ 门控、操作数种类/宽度、广播 N、imm8 范围 */
    asm_fail("cpu avx512f\nvpmullq zmm1, zmm2, zmm3\n");      /* 需 avx512dq */
    asm_fail("cpu avx512f\nvandpd zmm1, zmm2, zmm3\n");       /* EVEX 位逻辑需 DQ */
    asm_fail("cpu avx512f\nvfpclassps k1, zmm2, 0\n");        /* 需 avx512dq */
    asm_fail("cpu avx512f\nvextractf64x2 xmm1, zmm2, 0\n");   /* 需 avx512dq */
    asm_fail("cpu avx512f\nvinsertf64x2 zmm1, zmm2, xmm3, 0\n"); /* 需 avx512dq */
    asm_fail("cpu avx512f\nvrangeps zmm1, zmm2, zmm3, 0\n");  /* 需 avx512dq */
    asm_fail("cpu avx512dq\nvfpclassps zmm1, zmm2, 0\n");     /* 目的须为 k */
    asm_fail("cpu avx512dq\nvfpclassps k1{k2}{z}, zmm2, 0\n");/* k 目的无 {z} */
    asm_fail("cpu avx512dq\nvextractf64x2 xmm1, xmm2, 0\n");  /* 源须为 ymm/zmm */
    asm_fail("cpu avx512dq\nvextractf64x2 zmm1, zmm2, 0\n");  /* 目的须为 xmm/m128 */
    asm_fail("cpu avx512dq\nvextractf64x2 [rax]{k1}{z}, zmm2, 0\n"); /* 内存目的无 {z} */
    asm_fail("cpu avx512dq\nvinsertf64x2 xmm1, xmm2, xmm3, 0\n"); /* 目的须为 ymm/zmm */
    asm_fail("cpu avx512dq\nvinsertf64x2 zmm1, zmm2, ymm3, 0\n"); /* 源须为 xmm/m128 */
    asm_fail("cpu avx512dq\nvpmullq zmm1, zmm2, qword [rax]{1to4}\n"); /* N 不符 */
    asm_fail("cpu avx512dq\nvandps zmm1, zmm2, qword [rax]{1to8}\n");  /* 元素宽度不符 */
    asm_fail("cpu avx512dq\nvpmullq zmm1, zmm2, zmm3, 4\n");  /* 操作数数量 */
    asm_fail("cpu avx512dq\nvextractf64x2 xmm1, zmm2, 256\n");/* imm8 越界 */
    asm_fail("cpu avx512dq\nvrangeps zmm1, zmm2, dword [rax]{1to8}, 0\n"); /* N 不符 */
    /* ---------------- P8 B2.4：AVX-512DQ 全宽 W1 转换 ----------------
     * pd/qword 与 qword 之间的全宽转换（vcvttpd2qq/uqq、vcvtpd2qq/uqq、
     * vcvtqq2pd、vcvtuqq2pd）。全部为 AVX512DQ、W1；内存源使用
     * TFV，广播使用 m64bcst/T8。期望字节经本机 NASM 3.02 与
     * iced-x86 1.22.0 双重核对。
     * 半宽目的的转换（vcvttpd2udq 等）因 xmm 目的无法区分 L0/L1
     * 内存宽度，本批不登记（见 development-status 未完成事项）。 */
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFD, 0x48, 0x7A, 0xCA};
        asm_ok("cpu avx512dq\nvcvttpd2qq zmm1, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFD, 0x48, 0x78, 0xCA};
        asm_ok("cpu avx512dq\nvcvttpd2uqq zmm1, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFD, 0x48, 0x7B, 0xCA};
        asm_ok("cpu avx512dq\nvcvtpd2qq zmm1, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFD, 0x48, 0x79, 0xCA};
        asm_ok("cpu avx512dq\nvcvtpd2uqq zmm1, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFE, 0x48, 0xE6, 0xCA};
        asm_ok("cpu avx512dq\nvcvtqq2pd zmm1, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFE, 0x48, 0x7A, 0xCA};
        asm_ok("cpu avx512dq\nvcvtuqq2pd zmm1, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFD, 0x58, 0x7A, 0x08};
        asm_ok("cpu avx512dq\nvcvttpd2qq zmm1, qword [rax]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFD, 0x58, 0x78, 0x08};
        asm_ok("cpu avx512dq\nvcvttpd2uqq zmm1, qword [rax]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFD, 0x48, 0x7B, 0x48, 0x01};
        asm_ok("cpu avx512dq\nvcvtpd2qq zmm1, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFD, 0x48, 0x7B, 0x88, 0x3F, 0x00, 0x00, 0x00};
        asm_ok("cpu avx512dq\nvcvtpd2qq zmm1, [rax+63]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFD, 0x48, 0x7B, 0x48, 0xFF};
        asm_ok("cpu avx512dq\nvcvtpd2qq zmm1, [rax-64]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFD, 0x48, 0x7B, 0x88, 0xBF, 0xFF, 0xFF, 0xFF};
        asm_ok("cpu avx512dq\nvcvtpd2qq zmm1, [rax-65]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFD, 0xC9, 0x79, 0x48, 0x01};
        asm_ok("cpu avx512dq\nvcvtpd2uqq zmm1{k1}{z}, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFE, 0x2A, 0xE6, 0xCB};
        asm_ok("cpu skylake-avx512\nvcvtqq2pd ymm1{k2}, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFE, 0x0B, 0x7A, 0xCB};
        asm_ok("cpu skylake-avx512\nvcvtuqq2pd xmm1{k3}, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFE, 0x4C, 0x7A, 0x48, 0xFF};
        asm_ok("cpu avx512dq\nvcvtuqq2pd zmm1{k4}, [rax-64]\n", w, sizeof w);
    }
    /* 错误路径：DQ 门控、宽度、操作数数量、广播 N/元素宽度 */
    asm_fail("cpu avx512f\nvcvttpd2qq zmm1, zmm2\n");         /* 需 avx512dq */
    asm_fail("cpu avx512f\nvcvtuqq2pd zmm1, zmm2\n");         /* 需 avx512dq */
    asm_fail("cpu avx512dq\nvcvttpd2qq ymm1, zmm2\n");        /* 宽度不一致 */
    asm_fail("cpu avx512dq\nvcvttpd2qq zmm1, zmm2, zmm3\n");  /* 操作数数量 */
    asm_fail("cpu avx512dq\nvcvttpd2qq zmm1, qword [rax]{1to4}\n"); /* N 不符 */
    asm_fail("cpu avx512dq\nvcvttpd2qq zmm1, dword [rax]{1to16}\n"); /* 元素宽度不符 */
    asm_fail("cpu avx512dq\nvcvtpd2qq zmm1{k1}, zmm2{k2}\n"); /* 装饰符仅目的 */
    asm_fail("cpu avx512dq\nvcvtpd2qq zmm1{z}, zmm2\n");      /* {z} 须与掩码共存 */
    asm_fail("cpu avx512dq\nvcvtqq2pd ymm1, zmm2\n");         /* 宽度不一致 */
    asm_fail("cpu avx512dq\nvcvttpd2qq zmm1, qword [rax]\n"); /* 广播词缺装饰符 */
    /* ---------------- P8 B2 复核补测：广播形式与边界 ----------------
     * 复核发现的原缺口：vpackssdw/usdw、vpunpckl/h dq/qdq 的广播
     * 形式未登记；部分已有广播行缺少直接正例；T8 广播 disp8 边界
     * 与 count-memory 的 LL2 未覆盖。期望字节经本机 NASM 3.02 与
     * iced-x86 1.22.0 双重核对。 */
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x58, 0x6B, 0x08};
        asm_ok("cpu avx512bw\nvpackssdw zmm1, zmm2, dword [rax]{1to16}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x58, 0x6B, 0x48, 0x01};
        asm_ok("cpu avx512bw\nvpackssdw zmm1, zmm2, dword [rax+4]{1to16}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x58, 0x6B, 0x88, 0x03, 0x00, 0x00, 0x00};
        asm_ok("cpu avx512bw\nvpackssdw zmm1, zmm2, dword [rax+3]{1to16}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x58, 0x2B, 0x08};
        asm_ok("cpu avx512bw\nvpackusdw zmm1, zmm2, dword [rax]{1to16}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x58, 0x62, 0x08};
        asm_ok("cpu avx512f\nvpunpckldq zmm1, zmm2, dword [rax]{1to16}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x58, 0x6A, 0x08};
        asm_ok("cpu avx512f\nvpunpckhdq zmm1, zmm2, dword [rax]{1to16}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x58, 0x6C, 0x08};
        asm_ok("cpu avx512f\nvpunpcklqdq zmm1, zmm2, qword [rax]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x58, 0x6C, 0x48, 0x01};
        asm_ok("cpu avx512f\nvpunpcklqdq zmm1, zmm2, qword [rax+8]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x58, 0x6C, 0x88, 0x07, 0x00, 0x00, 0x00};
        asm_ok("cpu avx512f\nvpunpcklqdq zmm1, zmm2, qword [rax+7]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x58, 0x6D, 0x08};
        asm_ok("cpu avx512f\nvpunpckhqdq zmm1, zmm2, qword [rax]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x58, 0x54, 0x08};
        asm_ok("cpu avx512dq\nvandpd zmm1, zmm2, qword [rax]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x59, 0x55, 0x08};
        asm_ok("cpu avx512dq\nvandnpd zmm1{k1}, zmm2, qword [rax]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0x58, 0x56, 0x08};
        asm_ok("cpu avx512dq\nvorpd zmm1, zmm2, qword [rax]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xED, 0xDA, 0x57, 0x08};
        asm_ok("cpu avx512dq\nvxorpd zmm1{k2}{z}, zmm2, qword [rax]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x48, 0x55, 0xCB};
        asm_ok("cpu avx512dq\nvandnps zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x58, 0x56, 0x08};
        asm_ok("cpu avx512dq\nvorps zmm1, zmm2, dword [rax]{1to16}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6C, 0x58, 0x57, 0x08};
        asm_ok("cpu avx512dq\nvxorps zmm1, zmm2, dword [rax]{1to16}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFD, 0x58, 0x7B, 0x08};
        asm_ok("cpu avx512dq\nvcvtpd2qq zmm1, qword [rax]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFD, 0x59, 0x79, 0x08};
        asm_ok("cpu avx512dq\nvcvtpd2uqq zmm1{k1}, qword [rax]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFE, 0x58, 0xE6, 0x08};
        asm_ok("cpu avx512dq\nvcvtqq2pd zmm1, qword [rax]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFE, 0xDA, 0x7A, 0x08};
        asm_ok("cpu avx512dq\nvcvtuqq2pd zmm1{k2}{z}, qword [rax]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x49, 0xF1, 0x48, 0x01};
        asm_ok("cpu avx512bw\nvpsllw zmm1{k1}, zmm2, [rax+16]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0xD1, 0x48, 0x01};
        asm_ok("cpu avx512bw\nvpsrlw zmm1, zmm2, [rax+16]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0x6D, 0xCA, 0xE1, 0x48, 0x01};
        asm_ok("cpu avx512bw\nvpsraw zmm1{k2}{z}, zmm2, [rax+16]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0x40, 0x48, 0x01};
        asm_ok("cpu avx512dq\nvpmullq zmm1, zmm2, qword [rax+8]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xED, 0x58, 0x40, 0x88, 0x07, 0x00, 0x00, 0x00};
        asm_ok("cpu avx512dq\nvpmullq zmm1, zmm2, qword [rax+7]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFD, 0x58, 0x7A, 0x48, 0x01};
        asm_ok("cpu avx512dq\nvcvttpd2qq zmm1, qword [rax+8]{1to8}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF1, 0xFD, 0x58, 0x7A, 0x88, 0x07, 0x00, 0x00, 0x00};
        asm_ok("cpu avx512dq\nvcvttpd2qq zmm1, qword [rax+7]{1to8}\n", w, sizeof w);
    }
    /* 错误路径：广播元素宽度/N、计数形式无广播 */
    asm_fail("cpu avx512bw\nvpackssdw zmm1, zmm2, qword [rax]{1to8}\n");
    asm_fail("cpu avx512f\nvpunpckldq zmm1, zmm2, qword [rax]{1to8}\n");
    asm_fail("cpu avx512f\nvpunpcklqdq zmm1, zmm2, dword [rax]{1to16}\n");
    asm_fail("cpu avx512dq\nvandpd zmm1, zmm2, dword [rax]{1to16}\n");
    asm_fail("cpu avx512bw\nvpsllw zmm1, zmm2, [rax]{1to16}\n");
    asm_fail("cpu avx512dq\nvcvtpd2qq zmm1, dword [rax]{1to16}\n");
    asm_fail("cpu avx512dq\nvpmullq zmm1, zmm2, qword [rax]\n");

    /* ---------------- AMD FMA4：无数字名（ADR-0197 / TC-280） ----------------
     * 四操作数：VEX 0F3A + /is4；W 只选内存位置（W0 第 3、W1 第 4）。
     * 三操作数：NDD，vvvv=dst，是 src1=dst 的糖衣。全部字节来自 NASM 3.02。 */
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x71, 0x68, 0xC2, 0x30};
        asm_ok("vfmaddps xmm0, xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x75, 0x68, 0xC2, 0x30};
        asm_ok("vfmaddps ymm0, ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x67, 0xC4, 0xE3, 0x71, 0x68, 0x00, 0x30};
        asm_ok("bits 64\nvfmaddps xmm0, xmm1, [eax], xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x67, 0xC4, 0xE3, 0xF1, 0x68, 0x00, 0x20};
        asm_ok("bits 64\nvfmaddps xmm0, xmm1, xmm2, [eax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x79, 0x68, 0xC1, 0x20};
        asm_ok("vfmaddps xmm0, xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x67, 0xC4, 0xE3, 0x79, 0x68, 0x00, 0x20};
        asm_ok("bits 64\nvfmaddps xmm0, [eax], xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x67, 0xC4, 0xE3, 0xF9, 0x68, 0x00, 0x10};
        asm_ok("bits 64\nvfmaddps xmm0, xmm1, [eax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x71, 0x6A, 0xC2, 0x30};
        asm_ok("vfmaddss xmm0, xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x71, 0x6B, 0xC2, 0x30};
        asm_ok("vfmaddsd xmm0, xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x67, 0xC4, 0xE3, 0x71, 0x6B, 0x00, 0x30};
        asm_ok("bits 64\nvfmaddsd xmm0, xmm1, qword [eax], xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x75, 0x5C, 0xC2, 0x30};
        asm_ok("vfmaddsubps ymm0, ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x75, 0x5F, 0xC2, 0x30};
        asm_ok("vfmsubaddpd ymm0, ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    /* 门控：Bulldozer 家族可用；Intel/Zen 拒绝。 */
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x71, 0x68, 0xC2, 0x30};
        asm_ok("cpu bulldozer\nvfmaddps xmm0, xmm1, xmm2, xmm3\n",
               w, sizeof w);
    }
    asm_fail_msg("cpu haswell\nvfmaddps xmm0, xmm1, xmm2, xmm3\n", "FMA4");
    asm_fail_msg("cpu zen\nvfmaddps xmm0, xmm1, xmm2, xmm3\n", "FMA4");
    /* 错误路径：最后两个操作数不能同时访存；标量不得用 256 位。 */
    asm_fail("vfmaddps xmm0, xmm1, [eax], [ebx]\n");
    asm_fail("vfmaddss xmm0, xmm1, ymm2, xmm3\n");
    asm_fail("vfmaddss ymm0, ymm1, ymm2, ymm3\n");
    asm_fail("vfmaddps xmm0, xmm1, xmm2, xmm3, xmm4\n");

    /* ---------------- D2 F16C：vcvtph2ps / vcvtps2ph ----------------
     * 全部期望字节来自 NASM 3.02（用例表与对拍脚本见
     * temp/gs/cmp_d2.py）。要点：源/目的宽度恒差一档；元组按窄的一侧
     * 取（载入看源、存储看目的）；存储形式的 /s + imm8 让 {sae} 只能
     * 挂尾随组，编码期要能从目的位上取到它。 */
    /* 载入 VEX：xmm←m64、ymm←m128 */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x79, 0x13, 0xCA};
        asm_ok("cpu f16c\nvcvtph2ps xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x79, 0x13, 0x08};
        asm_ok("cpu f16c\nvcvtph2ps xmm1, qword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x7D, 0x13, 0xCA};
        asm_ok("cpu haswell\nvcvtph2ps ymm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x7D, 0x13, 0x08};
        asm_ok("cpu f16c\nvcvtph2ps ymm1, [rax]\n", w, sizeof w);
    }
    /* 载入 EVEX：512 位不需要 VL */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x48, 0x13, 0xCA};
        asm_ok("cpu avx512f\nvcvtph2ps zmm1, ymm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x48, 0x13, 0x08};
        asm_ok("cpu avx512f\nvcvtph2ps zmm1, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x89, 0x13, 0xCA};
        asm_ok("cpu skylake-avx512\nvcvtph2ps xmm1{k1}{z}, xmm2\n", w, sizeof w);
    }
    /* 元组按源宽度：128/256/512 位目的分别是 T8/T16/T32 */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0xA9, 0x13, 0x48, 0x01};
        asm_ok("cpu skylake-avx512\nvcvtph2ps ymm1{k1}{z}, [rax+16]\n", w,
               sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0xA9, 0x13, 0x88, 0x0F,
                                   0x00, 0x00, 0x00};
        asm_ok("cpu skylake-avx512\nvcvtph2ps ymm1{k1}{z}, [rax+15]\n", w,
               sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x89, 0x13, 0x48, 0x02};
        asm_ok("cpu skylake-avx512\nvcvtph2ps xmm1{k1}{z}, qword [rax+16]\n", w,
               sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0xC9, 0x13, 0x48, 0x01};
        asm_ok("cpu avx512f\nvcvtph2ps zmm1{k1}{z}, [rax+32]\n", w,
               sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0xCF, 0x13, 0x48, 0x01};
        asm_ok("cpu avx512f\nvcvtph2ps zmm1{k7}{z}, [rax+32]\n", w,
               sizeof w);
    }
    /* 载入 SAE：只属 512 位，可与掩码并存，要求寄存器源 */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x18, 0x13, 0xCA};
        asm_ok("cpu avx512f\nvcvtph2ps zmm1, ymm2, {sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x19, 0x13, 0xCA};
        asm_ok("cpu avx512f\nvcvtph2ps zmm1{k1}, ymm2, {sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x99, 0x13, 0xCA};
        asm_ok("cpu avx512f\nvcvtph2ps zmm1{k1}{z}, ymm2, {sae}\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xA2, 0x7D, 0x0A, 0x13, 0xCA};
        asm_ok("cpu skylake-avx512\nvcvtph2ps xmm17{k2}, xmm18\n", w, sizeof w);
    }
    /* 存储 VEX：/s 形式，目的先写 */
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x79, 0x1D, 0xD1, 0x03};
        asm_ok("cpu f16c\nvcvtps2ph xmm1, xmm2, 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x79, 0x1D, 0x08, 0x03};
        asm_ok("cpu f16c\nvcvtps2ph qword [rax], xmm1, 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x79, 0x1D, 0x08, 0x81};
        asm_ok("cpu f16c\nvcvtps2ph qword [rax], xmm1, 0x81\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x7D, 0x1D, 0xD1, 0x03};
        asm_ok("cpu f16c\nvcvtps2ph xmm1, ymm2, 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x7D, 0x1D, 0x08, 0x03};
        asm_ok("cpu f16c\nvcvtps2ph [rax], ymm1, 3\n", w, sizeof w);
    }
    /* 存储 EVEX：寄存器目的可 {k}{z}，内存目的只可 {k} */
    {
        const unsigned char w[] = {0x62, 0xF3, 0x7D, 0xA9, 0x1D, 0xD1, 0x03};
        asm_ok("cpu skylake-avx512\nvcvtps2ph xmm1{k1}{z}, ymm2, 3\n", w,
               sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0x7D, 0x89, 0x1D, 0xD1, 0xFD};
        asm_ok("cpu skylake-avx512\nvcvtps2ph xmm1{k1}{z}, xmm2, 0xFD\n", w,
               sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0x7D, 0x09, 0x1D, 0x08, 0x03};
        asm_ok("cpu skylake-avx512\nvcvtps2ph qword [rax]{k1}, xmm1, 3\n", w,
               sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0x7D, 0x29, 0x1D, 0x48, 0x01,
                                   0x03};
        asm_ok("cpu skylake-avx512\nvcvtps2ph [rax+16]{k1}, ymm1, 3\n", w,
               sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0x7D, 0x49, 0x1D, 0x08, 0x03};
        asm_ok("cpu avx512f\nvcvtps2ph [rax]{k1}, zmm1, 3\n", w,
               sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE3, 0x7D, 0x4A, 0x1D, 0x08, 0x03};
        asm_ok("cpu avx512f\nvcvtps2ph [rax]{k2}, zmm17, 3\n", w,
               sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xA3, 0x7D, 0x2A, 0x1D, 0xD1, 0x03};
        asm_ok("cpu skylake-avx512\nvcvtps2ph xmm17{k2}, ymm18, 3\n", w,
               sizeof w);
    }
    /* 存储 SAE：尾随 {sae} 挂在目的位上，但取值要落到 ModRM.reg 的源；
     * 只支持寄存器目的——内存目的 + EVEX.b 在两侧都没有可信字节
     * （NASM 的 disp8 刻度取自未处理分支、iced 判非法），故明确拒绝。 */
    {
        const unsigned char w[] = {0x62, 0xF3, 0x7D, 0x18, 0x1D, 0xD1, 0x03};
        asm_ok("cpu avx512f\nvcvtps2ph ymm1, zmm2, {sae}, 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0x7D, 0x19, 0x1D, 0xD1, 0x03};
        asm_ok("cpu avx512f\nvcvtps2ph ymm1{k1}, zmm2, {sae}, 3\n", w,
               sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0x7D, 0x99, 0x1D, 0xD1, 0x03};
        asm_ok("cpu avx512f\nvcvtps2ph ymm1{k1}{z}, zmm2, {sae}, 3\n", w,
               sizeof w);
    }
    /* 错误路径：门控（f16c / avx512f / avx512vl 三档各测一次） */
    asm_fail("cpu avx2\nvcvtph2ps xmm1, xmm2\n");            /* 需 f16c */
    asm_fail("cpu avx2\nvcvtps2ph xmm1, xmm2, 3\n");         /* 需 f16c */
    asm_fail("cpu f16c\nvcvtph2ps zmm1, ymm2\n");            /* 需 avx512f */
    asm_fail("cpu f16c\nvcvtps2ph ymm1, zmm2, 3\n");         /* 需 avx512f */
    asm_fail("cpu avx512f\nvcvtph2ps xmm1{k1}, xmm2\n");     /* 需 avx512vl */
    asm_fail("cpu avx512f\nvcvtph2ps ymm1{k1}, [rax]\n"); /* 需 avx512vl */
    asm_fail("cpu avx512f\nvcvtps2ph xmm1{k1}, xmm2, 3\n");  /* 需 avx512vl */
    /* 错误路径：宽度必须差一档 */
    asm_fail("cpu f16c\nvcvtph2ps ymm1, ymm2\n");
    asm_fail("cpu f16c\nvcvtph2ps ymm1, qword [rax]\n");
    asm_fail("cpu avx512f\nvcvtph2ps zmm1, xmm2\n");
    asm_fail("cpu f16c\nvcvtps2ph qword [rax], ymm1, 3\n");
    asm_fail("cpu f16c\nvcvtps2ph qword [rax], zmm1, 3\n");
    asm_fail("cpu avx512f\nvcvtps2ph qword [rax], ymm1, 3\n");
    /* 错误路径：装饰符位置与权限 */
    asm_fail("cpu avx512f\nvcvtph2ps zmm1, word [rax]{1to32}\n"); /* 无广播 */
    asm_fail("cpu avx512f\nvcvtph2ps zmm1, [rax], {sae}\n"); /* 需寄存器源 */
    asm_fail("cpu avx512f\nvcvtph2ps ymm1, xmm2, {sae}\n");  /* SAE 只属 512 位 */
    asm_fail("cpu avx512f\nvcvtps2ph xmm1, xmm2, {sae}, 3\n");
    asm_fail("cpu avx512f\nvcvtps2ph ymm1, zmm2, {rn-sae}, 3\n"); /* 只收裸 sae */
    asm_fail("cpu avx512f\nvcvtps2ph [rax]{k1}{z}, zmm1, 3\n");
    /* 内存目的与舍入/SAE 不相容（本实现比 NASM 严格，见指南陷阱 38） */
    asm_fail("cpu avx512f\nvcvtps2ph [rax]{k1}, zmm1, {sae}, 3\n");
    asm_fail("cpu avx512f\nvcvtps2ph [rax], zmm1, {sae}, 0\n");
    asm_fail("cpu skylake-avx512\nvcvtps2ph qword [rax], xmm1{k1}, 3\n");
    asm_fail("cpu avx512f\nvcvtph2ps zmm1, ymm2{k1}\n");
    /* 错误路径：参数个数 */
    asm_fail("cpu f16c\nvcvtps2ph qword [rax], xmm1\n");
    asm_fail("cpu f16c\nvcvtph2ps xmm1\n");

    /* ---------------- D3 AES-NI 与 VAES ----------------
     * 期望字节来自 NASM 3.02（用例表与对拍脚本见 temp/gs/cmp_d3.py）。
     * 三组事实：传统 AES-NI 是 66 0F38/0F3A 的 SSE 形式；VAES 的
     * VEXIMC/VAESKEYGENASSIST 只有 VEX.128（无 256 版）；EVEX VAES
     * 虽然占 4 字节前缀，但硬件不支持任何装饰符（无 {k}/{z}/广播/
     * SAE——NASM 报 mask not permitted、iced 报 doesn't support
     * opmask），故 EVEX 行一律带 NM，且 512 位内存源按 TFV 压缩
     * disp8（64 字节刻度）。 */
    /* 传统 AES-NI：六条，`cpu aes` 即启用 */
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0xDC, 0xCA};
        asm_ok("cpu aes\naesenc xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0xDC, 0x08};
        asm_ok("cpu aes\naesenc xmm1, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x45, 0x0F, 0x38, 0xDC, 0xCA};
        asm_ok("cpu aes\naesenc xmm9, xmm10\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0xDD, 0xCA};
        asm_ok("cpu aes\naesenclast xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0xDE, 0xCA};
        asm_ok("cpu aes\naesdec xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0xDF, 0xCA};
        asm_ok("cpu aes\naesdeclast xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0xDB, 0xCA};
        asm_ok("cpu aes\naesimc xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0xDB, 0x48, 0x10};
        asm_ok("cpu aes\naesimc xmm1, [rax+16]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x45, 0x0F, 0x38, 0xDB, 0xCA};
        asm_ok("cpu aes\naesimc xmm9, xmm10\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0xDF, 0xCA, 0x01};
        asm_ok("cpu aes\naeskeygenassist xmm1, xmm2, 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0xDF, 0x08, 0x81};
        asm_ok("cpu aes\naeskeygenassist xmm1, [rax], 0x81\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x45, 0x0F, 0x3A, 0xDF, 0xCA, 0xFF};
        asm_ok("cpu aes\naeskeygenassist xmm9, xmm10, 0xFF\n", w, sizeof w);
    }
    /* 型号行补齐 `aes` 后可编；`vaes` 键按 `avx,aes` 求闭包，因此
     * `cpu vaes` 也能编传统 AES-NI */
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0xDC, 0xCA};
        asm_ok("cpu westmere\naesenc xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0xDC, 0xCA};
        asm_ok("cpu haswell\naesenc xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0xDC, 0xCA};
        asm_ok("cpu vaes\naesenc xmm1, xmm2\n", w, sizeof w);
    }
    /* VEX VAES：128/256 两档，NDS 三操作数 */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0xDC, 0xCB};
        asm_ok("cpu vaes\nvaesenc xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0xDC, 0x08};
        asm_ok("cpu vaes\nvaesenc xmm1, xmm2, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0x42, 0x29, 0xDC, 0xCB};
        asm_ok("cpu vaes\nvaesenc xmm9, xmm10, xmm11\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x6D, 0xDC, 0xCB};
        asm_ok("cpu vaes\nvaesenc ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x6D, 0xDC, 0x48, 0x20};
        asm_ok("cpu vaes\nvaesenc ymm1, ymm2, [rax+32]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0x42, 0x2D, 0xDC, 0x48, 0x40};
        asm_ok("cpu vaes\nvaesenc ymm9, ymm10, [r8+64]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0xDD, 0xCB};
        asm_ok("cpu vaes\nvaesenclast xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x6D, 0xDD, 0xCB};
        asm_ok("cpu vaes\nvaesenclast ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0xDE, 0xCB};
        asm_ok("cpu vaes\nvaesdec xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x6D, 0xDE, 0xCB};
        asm_ok("cpu vaes\nvaesdec ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0xDF, 0xCB};
        asm_ok("cpu vaes\nvaesdeclast xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x6D, 0xDF, 0xCB};
        asm_ok("cpu vaes\nvaesdeclast ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    /* VAESIMC / VAESKEYGENASSIST：只有 VEX.128，vvvv 为保留值 */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x79, 0xDB, 0xCA};
        asm_ok("cpu vaes\nvaesimc xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x79, 0xDB, 0x08};
        asm_ok("cpu vaes\nvaesimc xmm1, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0x42, 0x79, 0xDB, 0xCA};
        asm_ok("cpu vaes\nvaesimc xmm9, xmm10\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x79, 0xDF, 0xCA, 0x03};
        asm_ok("cpu vaes\nvaeskeygenassist xmm1, xmm2, 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x79, 0xDF, 0x08, 0xFD};
        asm_ok("cpu vaes\nvaeskeygenassist xmm1, [rax], 0xFD\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0x43, 0x79, 0xDF, 0xCA, 0x7F};
        asm_ok("cpu vaes\nvaeskeygenassist xmm9, xmm10, 0x7F\n", w, sizeof w);
    }
    /* PCLMULQDQ / SHA / ADX / BMI1（TC-045）：四条族的字节全部取自
     * NASM 3.02 实测。PCLMUL 与 AES 同代；SHA 全是 NP 前缀；ADX 只有
     * 32/64 位两种宽度；BMI1 的三种 vvvv 角色各出现一次。 */
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x44, 0xC1, 0x00};
        asm_ok("cpu pclmul\npclmulqdq xmm0, xmm1, 0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0x44, 0x00, 0x03};
        asm_ok("cpu pclmul\npclmulqdq xmm0, [rax], 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x45, 0x0F, 0x3A, 0x44, 0xC1, 0x01};
        asm_ok("cpu pclmul\npclmulqdq xmm8, xmm9, 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x71, 0x44, 0xC2, 0x00};
        asm_ok("vpclmulqdq xmm0, xmm1, xmm2, 0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x75, 0x44, 0x00, 0x01};
        asm_ok("vpclmulqdq ymm0, ymm1, [rax], 1\n", w, sizeof w);
    }
    /* TC-257 / ADR-0194：EVEX 覆盖 128/256/512；默认 xmm/ymm 仍走 VEX，
     * `{evex}` 选 EVEX。字节取自 NASM 3.02。 */
    {
        const unsigned char w[] = {0x62, 0xF3, 0x75, 0x08, 0x44, 0xC2, 0x03};
        asm_ok("{evex} vpclmulqdq xmm0, xmm1, xmm2, 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0x75, 0x28, 0x44, 0xC2, 0x03};
        asm_ok("{evex} vpclmulqdq ymm0, ymm1, ymm2, 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0x75, 0x08, 0x44, 0x00, 0x03};
        asm_ok("{evex} vpclmulqdq xmm0, xmm1, [rax], 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0x75, 0x48, 0x44, 0xC2, 0x03};
        asm_ok("vpclmulqdq zmm0, zmm1, zmm2, 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x38, 0xC9, 0xC1};
        asm_ok("cpu sha\nsha1msg1 xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x44, 0x0F, 0x38, 0xC9, 0x08};
        asm_ok("cpu sha\nsha1msg1 xmm9, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x3A, 0xCC, 0xC1, 0x03};
        asm_ok("cpu sha\nsha1rnds4 xmm0, xmm1, 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x38, 0xCB, 0xC1};
        asm_ok("cpu sha\nsha256rnds2 xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0xF6, 0xC3};
        asm_ok("cpu adx\nadcx eax, ebx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x48, 0x0F, 0x38, 0xF6, 0xC3};
        asm_ok("cpu adx\nadcx rax, rbx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x0F, 0x38, 0xF6, 0xC3};
        asm_ok("cpu adx\nadox eax, ebx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x60, 0xF2, 0xC1};
        asm_ok("cpu bmi1\nandn eax, ebx, ecx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE0, 0xF2, 0xC1};
        asm_ok("cpu bmi1\nandn rax, rbx, rcx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x70, 0xF7, 0xC3};
        asm_ok("cpu bmi1\nbextr eax, ebx, ecx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x78, 0xF3, 0xDB};
        asm_ok("cpu bmi1\nblsi eax, ebx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x78, 0xF3, 0xD3};
        asm_ok("cpu bmi1\nblsmsk eax, ebx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x78, 0xF3, 0xCB};
        asm_ok("cpu bmi1\nblsr eax, ebx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x38, 0xF3, 0x18};
        asm_ok("cpu bmi1\nblsi r8d, [rax]\n", w, sizeof w);
    }
    /* 缺口侧的边界：ADX 没有 r16 形式；能力门控按型号闭包走 */
    asm_fail("cpu adx\nadcx ax, bx\n");
    asm_fail_msg("cpu nehalem\nandn eax, ebx, ecx\n", "BMI1");
    /* 内存目的：blsi 的 rm 是源，`blsi [rax], ebx` 不成立 */
    asm_fail("cpu bmi1\nblsi [rax], ebx\n");
    /* 系统/特权与虚拟化 + CET（TC-046）：字节全部取自 NASM 3.02 实测。
     * 多字节 FIXED（`F3 0F 1E FA` 一类）、`/N` 单操作数、REX.W 变体
     * （xsave64）三处是本批新用到的组合。 */
    {
        const unsigned char w[] = {0x0F, 0x07};
        asm_ok("sysret\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x0F, 0x1E, 0xFA};
        asm_ok("cpu cet\nendbr64\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x01, 0xCA};
        asm_ok("cpu x86-64\nclac\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x01, 0xC1};
        asm_ok("cpu vmx\nvmcall\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xAE, 0x20};
        asm_ok("xsave [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x0F, 0xAE, 0x20};
        asm_ok("xsave64 [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xC7, 0x28};
        asm_ok("xsaves [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xC7, 0x18};
        asm_ok("xrstors [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x48, 0x0F, 0xAE, 0xC0};
        asm_ok("rdfsbase rax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x48, 0x0F, 0xAE, 0xD8};
        asm_ok("wrgsbase rax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xAE, 0x38};
        asm_ok("clflushopt [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0xAE, 0x30};
        asm_ok("clwb [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x0D, 0x08};
        asm_ok("prefetchw [rax]\n", w, sizeof w);
    }
    /* vmread 的目的在 rm（/s）、vmwrite 的目的在 reg（/r）——写反了字节
     * 仍合法、只是读写方向相反，所以这两条要成对钉住。 */
    {
        const unsigned char w[] = {0x0F, 0x78, 0xD8};
        asm_ok("cpu vmx\nvmread rax, rbx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x79, 0xD8};
        asm_ok("cpu vmx\nvmwrite rbx, rax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0x80, 0x03};
        asm_ok("cpu vmx\ninvept rax, [rbx]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x48, 0x0F, 0x1E, 0xC8};
        asm_ok("cpu cet\nrdsspq rax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x0F, 0xAE, 0xE8};
        asm_ok("cpu cet\nincsspd eax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x0F, 0x38, 0xF6, 0x18};
        asm_ok("cpu cet\nwrssq [rax], rbx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0xF5, 0x18};
        asm_ok("bits 32\ncpu cet\nwrussd [eax], ebx\n", w, sizeof w);
    }
    /* `sysretq` 刻意不登记：助记符名以 SDM 为准（SYSRET 只有 `sysret`，
     * `sysretq` 是 GAS/AT&T 侧的自造名），同 `tr0`/`cr1` 的判据——NASM 只是
     * 逐字节对拍的基线，不是命名标准。它在本实现里会被当作**标签定义**
     * 接受（裸名后不跟操作数即标签），故不写成负例断言。 */
    /* x87 环境/状态块、FCMOVcc 与 FXSAVE/MXCSR（TC-047）：字节全部取自
     * NASM 3.02 实测。三处新组合：X87 /m 的内存操作数首次用不限宽的
     * `m`（块尺寸随操作数尺寸变，源码不写宽度前缀）、WAIT 形式
     * （9B）用在环境块上、`SSE.W` 在非 64 位模式必须报错而不是静默丢
     * REX.W。 */
    {
        const unsigned char w[] = {0x0F, 0xAE, 0x00};
        asm_ok("fxsave [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xAE, 0x08};
        asm_ok("fxrstor [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x0F, 0xAE, 0x00};
        asm_ok("fxsave64 [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x0F, 0xAE, 0x08};
        asm_ok("fxrstor64 [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xAE, 0x10};
        asm_ok("ldmxcsr [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xAE, 0x18};
        asm_ok("stmxcsr [rax]\n", w, sizeof w);
    }
    {
        /* r12 走 REX.B（41），SIB 的 index=4 表示无变址 */
        const unsigned char w[] = {0x41, 0x0F, 0xAE, 0x1C, 0x24};
        asm_ok("stmxcsr [r12]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0x20};
        asm_ok("fldenv [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x9B, 0xD9, 0x30};
        asm_ok("fstenv [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xD9, 0x30};
        asm_ok("fnstenv [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x9B, 0xDD, 0x30};
        asm_ok("fsave [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDD, 0x30};
        asm_ok("fnsave [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDD, 0x20};
        asm_ok("frstor [rax]\n", w, sizeof w);
    }
    {
        /* FCMOVcc 的条件码在 ModRM 低 3 位：C1=st1、C8=cc1(ne)、DF=st7 */
        const unsigned char w[] = {0xDA, 0xC1};
        asm_ok("fcmovb st0, st1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDA, 0xD1};
        asm_ok("fcmovbe st0, st1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDB, 0xC9};
        asm_ok("fcmovne st0, st1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xDB, 0xDF};
        asm_ok("fcmovnu st0, st7\n", w, sizeof w);
    }
    /* 三种模式下环境块的字节一致（块尺寸不进编码） */
    {
        const unsigned char w[] = {0xD9, 0x20};
        asm_ok("bits 32\nfldenv [eax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x9B, 0xDD, 0x37};
        asm_ok("bits 16\nfsave [bx]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xAE, 0x58, 0x04};
        asm_ok("bits 32\nstmxcsr [eax+4]\n", w, sizeof w);
    }
    /* `fxsr` 是独立能力键：K6 一代没有，Athlon 有（两者都无 SSE） */
    {
        const unsigned char w[] = {0x0F, 0xAE, 0x00};
        asm_ok("bits 32\ncpu athlon\nfxsave [eax]\n", w, sizeof w);
    }
    asm_fail_msg("bits 32\ncpu k6-2\nfxsave [eax]\n", "FXSR");
    /* 传统 SSE 的 `.W.` 就是 REX.W，非 64 位模式没有 REX：必须在匹配阶段
     * 排除，否则 build_rex 静默丢 W 位、`fxsave64 [eax]` 编出与
     * `fxsave [eax]` 相同的字节（TC-047 实测到的静默错码）。 */
    asm_fail_msg("bits 32\nfxsave64 [eax]\n",
                 "not available in 32-bit mode");
    asm_fail_msg("bits 16\nfxrstor64 [bx]\n",
                 "not available in 16-bit mode");
    asm_fail_msg("bits 32\nxsave64 [eax]\n", "not available in 32-bit mode");
    /* FCMOVcc 的第一操作数恒为 st(0)（条件码在操作码里，不是可写位置） */
    asm_fail_msg("fcmovb st1, st0\n", "st(0)");
    /* AVX-512 补口（TC-048）：24 个助记符，字节取自 NASM 3.02 实测。
     * 三处新结论：广播族 xmm/ymm 必须**先走 VEX**（否则比 NASM 长 1
     * 字节）；VPCOMPRESS 的目的在 ModRM.rm（与 VPEXPAND 相反）；
     * 标量组的 vscalef、vgetexp 与 vreduce/vrndscale 都是 NDS（后两组
     * 由 TC-255/ADR-0192 与 TC-256/ADR-0193 修正为三操作数）。 */
    {
        /* AVX2 的 VEX 形式优先：5 字节 vs EVEX 的 6 字节 */
        const unsigned char w[] = {0xC4, 0xE2, 0x79, 0x78, 0xC1};
        asm_ok("cpu haswell\nvpbroadcastb xmm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x7D, 0x79, 0xC1};
        asm_ok("cpu haswell\nvpbroadcastw ymm0, xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x48, 0x78, 0xC1};
        asm_ok("cpu icelake\nvpbroadcastb zmm0, xmm1\n", w, sizeof w);
    }
    {
        /* m8 的 disp8 压缩系数是 1：`+2` 就编成 0x02 */
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x48, 0x78, 0x40, 0x02};
        asm_ok("cpu icelake\nvpbroadcastb zmm0, byte [rax+2]\n", w, sizeof w);
    }
    {
        /* GPR 源只有 EVEX 形式；zmm17/r9d 走 P0 的扩展位 */
        const unsigned char w[] = {0x62, 0xC2, 0x7D, 0x48, 0x7A, 0xC9};
        asm_ok("cpu icelake\nvpbroadcastb zmm17, r9d\n", w, sizeof w);
    }
    {
        /* VPCOMPRESS 目的在 rm：`8B C8` 是 zmm0←zmm1，写成 `8B C1` 就反了 */
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x48, 0x8B, 0xC8};
        asm_ok("vpcompressd zmm0, zmm1\n", w, sizeof w);
    }
    {
        /* 存储形式的 disp8 按 dword 缩放：64/4 = 0x10 */
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x48, 0x8B, 0x48, 0x10};
        asm_ok("vpcompressd [rax+0x40], zmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xFD, 0x4A, 0x8B, 0x08};
        asm_ok("vpcompressq [rax]{k2}, zmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x7D, 0x48, 0x89, 0x40, 0x10};
        asm_ok("vpexpandd zmm0, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xA2, 0x7D, 0xC9, 0x89, 0xCA};
        asm_ok("vpexpandd zmm17{k1}{z}, zmm18\n", w, sizeof w);
    }
    {
        /* NDS：vvvv=op1（zmm2 → P1 的 0x6F） */
        const unsigned char w[] = {0x62, 0xF2, 0x6F, 0x48, 0x68, 0xCB};
        asm_ok("cpu icelake\nvp2intersectd k1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        /* 广播装饰符：EVEX.b=1，元组按 qword 缩放 */
        const unsigned char w[] = {0x62, 0xF2, 0xF5, 0x58, 0xB4, 0x00};
        asm_ok("cpu icelake\nvpmadd52luq zmm0, zmm1, qword [rax]{1to8}\n", w,
               sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xF5, 0x48, 0xB5, 0xC2};
        asm_ok("cpu icelake\nvpmadd52huq zmm0, zmm1, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0x75, 0x48, 0x42, 0xC2, 0x05};
        asm_ok("cpu icelake\nvdbpsadbw zmm0, zmm1, zmm2, 5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xF5, 0x48, 0x83, 0xC2};
        asm_ok("cpu icelake\nvpmultishiftqb zmm0, zmm1, zmm2\n", w, sizeof w);
    }
    {
        /* 标量三操作数 NDS：vvvv=xmm1（0x75） */
        const unsigned char w[] = {0x62, 0xF2, 0x75, 0x08, 0x2D, 0xC2};
        asm_ok("vscalefss xmm0, xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xF5, 0x08, 0x2D, 0x00};
        asm_ok("vscalefsd xmm0, xmm1, qword [rax]\n", w, sizeof w);
    }
    /* vgetexpss/sd 与 vgetexpsh 同构：SDM/NASM 都是三操作数 NDS
     * （vvvv=op1）。TC-255 / ADR-0192 把旧的两操作数口径（vvvv 保留）
     * 修正为三操作数，两操作数写法改为拒收；字节取自 NASM 3.02 实测。 */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x75, 0x08, 0x43, 0xC2};
        asm_ok("vgetexpss xmm0, xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x75, 0x08, 0x43, 0x00};
        asm_ok("vgetexpss xmm0, xmm1, dword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xDD, 0x08, 0x43, 0xDD};
        asm_ok("vgetexpsd xmm3, xmm4, xmm5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0xDD, 0x08, 0x43, 0x18};
        asm_ok("vgetexpsd xmm3, xmm4, qword [rax]\n", w, sizeof w);
    }
    {
        /* VREDUCE 在 0F3A 不在 0F38（有 imm8），组号 56/57；标量是
         * 四操作数 NDS（TC-256 / ADR-0193），vvvv=op1。 */
        const unsigned char w[] = {0x62, 0xF3, 0x7D, 0x58, 0x56, 0x00, 0x01};
        asm_ok("vreduceps zmm0, [rax]{1to16}, 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0x75, 0x08, 0x57, 0xC2, 0x03};
        asm_ok("vreducess xmm0, xmm1, xmm2, 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0x75, 0x08, 0x57, 0x00, 0x03};
        asm_ok("vreducess xmm0, xmm1, dword [rax], 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0xDD, 0x08, 0x57, 0xDD, 0x02};
        asm_ok("vreducesd xmm3, xmm4, xmm5, 2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0xFD, 0x58, 0x09, 0x00, 0x02};
        asm_ok("vrndscalepd zmm0, [rax]{1to8}, 2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0x75, 0x08, 0x0A, 0xC2, 0x01};
        asm_ok("vrndscaless xmm0, xmm1, xmm2, 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0xDD, 0x08, 0x0B, 0xDD, 0x04};
        asm_ok("vrndscalesd xmm3, xmm4, xmm5, 4\n", w, sizeof w);
    }
    /* EVEX 只在长模式存在：32 位模式下 0x62 是 BOUND 的操作码。
     * 这条门控是本批新加的（此前 `bits 32` 下 AVX-512 会静默编出 `62 …`）。 */
    asm_fail_msg("bits 32\nvpcompressd zmm0, zmm1\n",
                 "not available in 32-bit mode");
    /* 能力门控：三个新键各自的型号 */
    asm_fail_msg("cpu haswell\nvpbroadcastb zmm0, xmm1\n", "AVX-512BW");
    asm_fail_msg("cpu skylake\nvp2intersectd k1, zmm2, zmm3\n",
                 "AVX-512VP2INTERSECT");
    asm_fail_msg("cpu haswell\nvpmadd52luq zmm0, zmm1, zmm2\n",
                 "AVX-512IFMA");
    asm_fail_msg("cpu skylake-avx512\nvpmultishiftqb zmm0, zmm1, zmm2\n",
                 "AVX-512VBMI");
    /* 两操作数是旧口径（vvvv 保留），SDM/NASM 都不收（ADR-0192） */
    asm_fail_msg("vgetexpss xmm0, xmm1\n", "expects 3 operands");
    asm_fail_msg("vgetexpsd xmm0, xmm1\n", "expects 3 operands");
    /* 归约/舍入的旧三操作数写法同样拒收（ADR-0193） */
    asm_fail_msg("vreducess xmm0, xmm1, 1\n", "expects 4 operands");
    asm_fail_msg("vrndscaless xmm0, xmm1, 1\n", "expects 4 operands");

    /* 3DNow!（TC-049 / ADR-0043）：`0F 0F /r` 之后跟一个**固定后缀字节**，
     * 它决定这条指令是 pfadd 还是 pfmul，排在 ModRM/SIB/disp **之后**。
     * 24 条后缀全部取自 NASM 3.02 实测（每条独立组装逐字节比对）；
     * `pmulhrw` 例外——NASM 3.02 已不认这个助记符，字节由 iced-x86
     * 回读确认（ADR-0043 D6）。寄存器形式的 ModRM 恒为 C0+reg*8+rm。 */
    {
        const unsigned char w[] = {0x0F, 0x0F, 0xCA, 0x9E};
        asm_ok("pfadd mm1, mm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x0F, 0xCA, 0x9A};
        asm_ok("pfsub mm1, mm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x0F, 0xCA, 0xAA};
        asm_ok("pfsubr mm1, mm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x0F, 0xCA, 0xB4};
        asm_ok("pfmul mm1, mm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x0F, 0xCA, 0x96};
        asm_ok("pfrcp mm1, mm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x0F, 0xCA, 0xA6};
        asm_ok("pfrcpit1 mm1, mm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x0F, 0xCA, 0xB6};
        asm_ok("pfrcpit2 mm1, mm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x0F, 0xCA, 0x97};
        asm_ok("pfrsqrt mm1, mm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x0F, 0xCA, 0xA7};
        asm_ok("pfrsqit1 mm1, mm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x0F, 0xCA, 0xAE};
        asm_ok("pfacc mm1, mm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x0F, 0xCA, 0x90};
        asm_ok("pfcmpge mm1, mm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x0F, 0xCA, 0xB0};
        asm_ok("pfcmpeq mm1, mm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x0F, 0xCA, 0xA0};
        asm_ok("pfcmpgt mm1, mm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x0F, 0xCA, 0xA4};
        asm_ok("pfmax mm1, mm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x0F, 0xCA, 0x94};
        asm_ok("pfmin mm1, mm2\n", w, sizeof w);
    }
    {
        /* 8A 是 pfnacc、8E 是 pfpnacc——两个数字挨着，容易写反 */
        const unsigned char w[] = {0x0F, 0x0F, 0xCA, 0x8A};
        asm_ok("pfnacc mm1, mm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x0F, 0xCA, 0x8E};
        asm_ok("pfpnacc mm1, mm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x0F, 0xCA, 0xBF};
        asm_ok("pavgusb mm1, mm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x0F, 0xCA, 0x0D};
        asm_ok("pi2fd mm1, mm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x0F, 0xCA, 0x0C};
        asm_ok("pi2fw mm1, mm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x0F, 0xCA, 0x1D};
        asm_ok("pf2id mm1, mm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x0F, 0xCA, 0x1C};
        asm_ok("pf2iw mm1, mm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x0F, 0xCA, 0xBB};
        asm_ok("pswapd mm1, mm2\n", w, sizeof w);
    }
    {
        /* 唯一没有 NASM 对拍的一条：NASM 3.02 不认这个助记符，
         * 字节（0F 0F /r B7）由 iced-x86 回读确认。 */
        const unsigned char w[] = {0x0F, 0x0F, 0xCA, 0xB7};
        asm_ok("pmulhrw mm1, mm2\n", w, sizeof w);
    }
    /* 后缀排在 disp **之后**：`[rax+8]` 是 `0F 0F 48 08 9E`，不是 `… 9E 08` */
    {
        const unsigned char w[] = {0x0F, 0x0F, 0x48, 0x08, 0x9E};
        asm_ok("pfadd mm1, qword [rax+8]\n", w, sizeof w);
    }
    {
        /* 位移不压缩（3DNow! 没有 disp8 元组），128 就是 disp32 */
        const unsigned char w[] = {0x0F, 0x0F, 0x88, 0x80, 0x00, 0x00, 0x00,
                                   0x9E};
        asm_ok("pfadd mm1, qword [rax+128]\n", w, sizeof w);
    }
    {
        /* 内存基址可以是 r8-r15：REX.B 照常发射，mm 自身不产生 REX */
        const unsigned char w[] = {0x41, 0x0F, 0x0F, 0x38, 0x9A};
        asm_ok("pfsub mm7, qword [r8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x0F, 0x44, 0x98, 0x10, 0xB4};
        asm_ok("pfmul mm0, qword [rax+rbx*4+16]\n", w, sizeof w);
    }
    /* 三种模式编码一致（3DNow! 没有模式相关的编码位） */
    {
        const unsigned char w[] = {0x0F, 0x0F, 0x08, 0x9E};
        asm_ok("bits 32\npfadd mm1, [eax]\n", w, sizeof w);
    }
    {
        /* 这里 ModRM(0x1F) 与后缀(0x1C) 恰好长得像同一个字节，不是重复 */
        const unsigned char w[] = {0x0F, 0x0F, 0x1F, 0x1C};
        asm_ok("bits 16\npf2iw mm3, [bx]\n", w, sizeof w);
    }
    /* femms 不是后缀族：`0F 0E` 两字节，走 FIXED */
    {
        const unsigned char w[] = {0x0F, 0x0E};
        asm_ok("femms\n", w, sizeof w);
    }
    /* prefetch 是 AMD 的 `0F 0D /0`（不是 SSE），门控在 amd3dnow 上 */
    {
        const unsigned char w[] = {0x0F, 0x0D, 0x00};
        asm_ok("prefetch [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x0F, 0xC1, 0x9E};
        asm_ok("bits 32\ncpu athlon\npfadd mm0, mm1\n", w, sizeof w);
    }
    /* 能力门控：K6-2 起才有 3DNow!，Pentium II 没有 */
    asm_fail_msg("bits 32\ncpu pentium2\npfadd mm0, mm1\n", "3DNow!");
    asm_fail_msg("bits 32\ncpu pentium2\nprefetch [eax]\n", "3DNow!");

    /* prefetchw/prefetchwt1 自 ADR-0044 起各挂独立特征位（不再借用 sse） */
    {
        const unsigned char w[] = {0x0F, 0x0D, 0x08};
        asm_ok("bits 32\ncpu k6-2\nprefetchw [eax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x0D, 0x08};
        asm_ok("cpu broadwell\nprefetchw [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x0D, 0x10};
        asm_ok("cpu knl\nprefetchwt1 [rax]\n", w, sizeof w);
    }
    {
        /* KNL 同时支持 PREFETCHW：它是 Intel 侧 Broadwell 之后的共同项 */
        const unsigned char w[] = {0x0F, 0x0D, 0x08};
        asm_ok("cpu knl\nprefetchw [rax]\n", w, sizeof w);
    }
    /* 收紧是故意的：SSE 与 Haswell 都没有 PREFETCHW 的 CPUID 位 */
    asm_fail_msg("bits 32\ncpu sse\nprefetchw [eax]\n", "PREFETCHW");
    asm_fail_msg("cpu haswell\nprefetchw [rax]\n", "PREFETCHW");
    /* PREFETCHWT1 只有 KNL：连 Ice Lake 都不该放行 */
    asm_fail_msg("cpu icelake\nprefetchwt1 [rax]\n", "PREFETCHWT1");
    /* GFNI（TC-051）：传统 SSE 三条 + VEX/EVEX 各三条，共 9 条形式 */
    {
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0xCF, 0xCA};
        asm_ok("gf2p8mulb xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0xCE, 0xCA, 0x30};
        asm_ok("gf2p8affineqb xmm1, xmm2, 0x30\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x3A, 0xCF, 0xCA, 0x30};
        asm_ok("gf2p8affineinvqb xmm1, xmm2, 0x30\n", w, sizeof w);
    }
    {
        /* 传统形式没有 W 字段：bits 32 下同样可用，且不发 REX */
        const unsigned char w[] = {0x66, 0x0F, 0x38, 0xCF, 0xCA};
        asm_ok("bits 32\ngf2p8mulb xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x44, 0x0F, 0x38, 0xCF, 0x40, 0x10};
        asm_ok("gf2p8mulb xmm8, [rax+16]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0xCF, 0xCB};
        asm_ok("vgf2p8mulb xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x6D, 0xCF, 0xCB};
        asm_ok("vgf2p8mulb ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    {
        /* affine* 的 VEX.W 恒为 1（操作码的一部分，不是 REX.W） */
        const unsigned char w[] = {0xC4, 0xE3, 0xE9, 0xCE, 0xCB, 0x30};
        asm_ok("vgf2p8affineqb xmm1, xmm2, xmm3, 0x30\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0xED, 0xCE, 0xCB, 0x30};
        asm_ok("vgf2p8affineqb ymm1, ymm2, ymm3, 0x30\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0xE9, 0xCF, 0xCB, 0x30};
        asm_ok("vgf2p8affineinvqb xmm1, xmm2, xmm3, 0x30\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0xCF, 0xCB};
        asm_ok("vgf2p8mulb zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        /* 高编号寄存器只能走 EVEX；掩码与 z 均接受（不是 NM） */
        const unsigned char w[] = {0x62, 0xE2, 0x6D, 0x08, 0xCF, 0xC3};
        asm_ok("vgf2p8mulb xmm16, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x89, 0xCF, 0xCB};
        asm_ok("vgf2p8mulb xmm1{k1}{z}, xmm2, xmm3\n", w, sizeof w);
    }
    {
        /* TFV 元组：64 字节刻度，disp8 只收整数倍 */
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0xCF, 0x48, 0x01};
        asm_ok("vgf2p8mulb zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0xCF,
                                   0x88, 0x41, 0x00, 0x00, 0x00};
        asm_ok("vgf2p8mulb zmm1, zmm2, [rax+65]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE3, 0xED, 0x28, 0xCE, 0xC3, 0x30};
        asm_ok("vgf2p8affineqb ymm16, ymm2, ymm3, 0x30\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF3, 0xED, 0x4A, 0xCF, 0xCB, 0x7F};
        asm_ok("vgf2p8affineinvqb zmm1{k2}, zmm2, zmm3, 0x7f\n", w, sizeof w);
    }
    /* GFNI 是独立特征位：SSE4.2 / AVX2 都不能替代它 */
    asm_fail_msg("cpu sse42\ngf2p8mulb xmm1, xmm2\n", "GFNI");
    asm_fail_msg("cpu avx2\nvgf2p8mulb ymm1, ymm2, ymm3\n", "GFNI");
    asm_fail_msg("cpu avx512f\nvgf2p8mulb zmm1, zmm2, zmm3\n", "GFNI");
    /* cpu gfni 点亮 GFNI 与父级 avx：VEX 可编，512 位仍需 AVX-512F */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x69, 0xCF, 0xCB};
        asm_ok("cpu gfni\nvgf2p8mulb xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    asm_fail_msg("cpu gfni\nvgf2p8mulb zmm1, zmm2, zmm3\n", "AVX-512F");
    /* 128 位 EVEX 需要 avx512vl（icelake 有，故这一条能过） */
    {
        const unsigned char w[] = {0x62, 0xE2, 0x6D, 0x08, 0xCF, 0xC3};
        asm_ok("cpu icelake\nvgf2p8mulb xmm16, xmm2, xmm3\n", w, sizeof w);
    }
    /* 操作数形状：目的恒为 mm，源必须是 mm 或 8 字节内存 */
    asm_fail_msg("pfadd mm1, xmm2\n", "mm register");
    asm_fail_msg("pfadd mm1\n", "expects 2 operands");

    /* AMD 侧：Zen 3 有 VAES 但无 AVX-512 */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x6D, 0xDC, 0xCB};
        asm_ok("cpu zen3\nvaesenc ymm1, ymm2, ymm3\n", w, sizeof w);
    }
    /* EVEX VAES：128/256 只能靠高编号寄存器触发（低编号会命中 VEX） */
    {
        const unsigned char w[] = {0x62, 0xA2, 0x6D, 0x00, 0xDC, 0xCB};
        asm_ok("cpu icelake\nvaesenc xmm17, xmm18, xmm19\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xE2, 0x6D, 0x20, 0xDC, 0x08};
        asm_ok("cpu icelake\nvaesenc ymm17, ymm18, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0xDC, 0xCB};
        asm_ok("cpu icelake\nvaesenc zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0xDC, 0x08};
        asm_ok("cpu icelake\nvaesenc zmm1, zmm2, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xA2, 0x6D, 0x40, 0xDC, 0xCB};
        asm_ok("cpu icelake\nvaesenc zmm17, zmm18, zmm19\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0xDD, 0xCB};
        asm_ok("cpu icelake\nvaesenclast zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    /* disp8 按 64 字节压缩：±64 走 disp8，±63/±65 退 disp32 */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0xDE, 0x48, 0x01};
        asm_ok("cpu icelake\nvaesdec zmm1, zmm2, [rax+0x40]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0xDE, 0x48, 0xFF};
        asm_ok("cpu icelake\nvaesdec zmm1, zmm2, [rax-64]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0xDE, 0x88, 0x3F,
                                   0x00, 0x00, 0x00};
        asm_ok("cpu icelake\nvaesdec zmm1, zmm2, [rax+63]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0xDE, 0x88, 0xBF,
                                   0xFF, 0xFF, 0xFF};
        asm_ok("cpu icelake\nvaesdec zmm1, zmm2, [rax-65]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0xDF, 0xCB};
        asm_ok("cpu icelake\nvaesdeclast zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    /* Zen 4：AVX-512 与 VAES 同时具备 */
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6D, 0x48, 0xDC, 0xCB};
        asm_ok("cpu zen4\nvaesenc zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    /* 错误路径：门控（aes / vaes / avx512f 三把钥匙各测一次） */
    asm_fail("cpu sse42\naesenc xmm1, xmm2\n");              /* 需 aes */
    asm_fail("cpu avx\naesenc xmm1, xmm2\n");                /* 需 aes */
    asm_fail("cpu avx\nvaesenc xmm1, xmm2, xmm3\n");         /* 需 vaes */
    asm_fail("cpu aes\nvaesenc xmm1, xmm2, xmm3\n");         /* 需 vaes */
    asm_fail("cpu haswell\nvaesenc ymm1, ymm2, ymm3\n"); /* 需 vaes */
    asm_fail("cpu vaes\nvaesenc zmm1, zmm2, zmm3\n");  /* 需 avx512f */
    asm_fail("cpu avx512f\nvaesenc zmm1, zmm2, zmm3\n"); /* 需 vaes */
    asm_fail("cpu avx512f\nvaesenc xmm17, xmm18, xmm19\n"); /* 需 vaes */
    asm_fail("cpu skylake-avx512\nvaesenc zmm1, zmm2, zmm3\n"); /* 无vaes */
    asm_fail("cpu zen3\nvaesenc zmm1, zmm2, zmm3\n");  /* Zen 3 无 AVX-512 */
    asm_fail("cpu cascadelake\nvaesenc ymm1, ymm2, ymm3\n");
    /* 错误路径：无 256 位 VAESIMC / 无同宽混用 */
    asm_fail("cpu vaes\nvaesimc ymm1, ymm2\n");
    asm_fail("cpu vaes\nvaeskeygenassist ymm1, ymm2, 3\n");
    asm_fail("cpu aes\naesenc ymm1, ymm2\n");
    asm_fail("cpu aes\naesenc xmm1, ymm2\n");
    asm_fail("cpu aes\naesimc xmm1, ymm2, 3\n");
    asm_fail("cpu vaes\nvaesenc xmm1, xmm2, ymm3\n");
    asm_fail("cpu vaes\nvaesenc ymm1, xmm2, ymm3\n");
    /* 错误路径：参数个数与立即数 */
    asm_fail("cpu aes\naeskeygenassist xmm1, xmm2\n");
    asm_fail("cpu aes\naeskeygenassist xmm1, xmm2, 256\n");
    asm_fail("cpu vaes\nvaesenc xmm1, xmm2\n");
    asm_fail("cpu vaes\nvaeskeygenassist xmm1, xmm2\n");
    /* 错误路径：EVEX VAES 不接受任何装饰符（NM） */
    asm_fail("cpu icelake\nvaesenc zmm1{k1}, zmm2, zmm3\n");
    asm_fail("cpu icelake\nvaesenc zmm1{k1}{z}, zmm2, zmm3\n");
    asm_fail("cpu icelake\nvaesenc xmm17{k1}, xmm18, xmm19\n");
    asm_fail("cpu icelake\nvaesenc zmm1, zmm2, zmm3, {sae}\n");
    asm_fail("cpu icelake\nvaesenc zmm1, zmm2, dword [rax]{1to16}\n");
    /* 能力缺口的文案：单键与组合两种。组合按位序用 " and " 连接，
     * 顺序见 cpus.dat 的 [isa] 声明序（avx512f 在 vaes 之前）。 */
    asm_fail_msg("cpu sse42\naesenc xmm1, xmm2\n", "requires AES-NI");
    asm_fail_msg("cpu avx512f\nvaesenc ymm1, ymm2, ymm3\n",
                 "requires VAES");
    asm_fail_msg("cpu vaes\nvaesenc zmm1, zmm2, zmm3\n",
                 "requires AVX-512F and VAES");
    asm_fail_msg("cpu haswell\nvaesdec zmm1, zmm2, zmm3\n",
                 "requires VAES");

    /* ---------------- D4 BMI2：两种操作数顺序 ----------------
     * 全部期望字节来自 NASM 3.02（对拍脚本 temp/gs/cmp_d4.py）。
     * 要点：PDEP/PEXT/MULX 是 `dest, vvvv源, rm源`（NDS），
     * BZHI/SARX/SHLX/SHRX 是 `dest, rm源, vvvv源`（NDS3，第三操作数
     * 进 vvvv 且 rm 前移一位）。两种顺序的字节差异只在 VEX.vvvv 与
     * ModRM.rm 的取值上，写错角色仍能编出「看着像」的错字节。 */
    /* PDEP：W0/W1、寄存器源与内存源、高编号寄存器 */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x63, 0xF5, 0xC1};
        asm_ok("cpu bmi2\npdep eax, ebx, ecx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x63, 0xF5, 0x00};
        asm_ok("cpu bmi2\npdep eax, ebx, dword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x63, 0xF5, 0x40, 0x04};
        asm_ok("cpu bmi2\npdep eax, ebx, dword [rax+4]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x63, 0xF5, 0x80, 0x80, 0x00,
                                   0x00, 0x00};
        asm_ok("cpu bmi2\npdep eax, ebx, dword [rax+128]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0x42, 0x33, 0xF5, 0xC2};
        asm_ok("cpu bmi2\npdep r8d, r9d, r10d\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE3, 0xF5, 0xC1};
        asm_ok("cpu bmi2\npdep rax, rbx, rcx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE3, 0xF5, 0x00};
        asm_ok("cpu bmi2\npdep rax, rbx, qword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0x42, 0xB3, 0xF5, 0xC2};
        asm_ok("cpu bmi2\npdep r8, r9, r10\n", w, sizeof w);
    }
    /* PEXT：pp 从 F2 换成 F3 */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x62, 0xF5, 0xC1};
        asm_ok("cpu bmi2\npext eax, ebx, ecx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x62, 0xF5, 0x00};
        asm_ok("cpu bmi2\npext eax, ebx, dword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0x42, 0x32, 0xF5, 0xC2};
        asm_ok("cpu bmi2\npext r8d, r9d, r10d\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE2, 0xF5, 0xC1};
        asm_ok("cpu bmi2\npext rax, rbx, rcx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0x42, 0xB2, 0xF5, 0xC2};
        asm_ok("cpu bmi2\npext r8, r9, r10\n", w, sizeof w);
    }
    /* MULX：两个目的，第二个进 vvvv */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x63, 0xF6, 0xC1};
        asm_ok("cpu bmi2\nmulx eax, ebx, ecx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x63, 0xF6, 0x00};
        asm_ok("cpu bmi2\nmulx eax, ebx, dword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0x42, 0x33, 0xF6, 0xC2};
        asm_ok("cpu bmi2\nmulx r8d, r9d, r10d\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE3, 0xF6, 0xC1};
        asm_ok("cpu bmi2\nmulx rax, rbx, rcx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xE3, 0xF6, 0x00};
        asm_ok("cpu bmi2\nmulx rax, rbx, qword [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0x42, 0xB3, 0xF6, 0xC2};
        asm_ok("cpu bmi2\nmulx r8, r9, r10\n", w, sizeof w);
    }
    /* RORX：无 vvvv（保留值 1111），imm8 是真值不是计数掩码 */
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x7B, 0xF0, 0xC3, 0x05};
        asm_ok("cpu bmi2\nrorx eax, ebx, 5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x7B, 0xF0, 0xC3, 0x00};
        asm_ok("cpu bmi2\nrorx eax, ebx, 0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x7B, 0xF0, 0xC3, 0xFF};
        asm_ok("cpu bmi2\nrorx eax, ebx, 255\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x7B, 0xF0, 0x00, 0x07};
        asm_ok("cpu bmi2\nrorx eax, dword [rax], 7\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0x43, 0x7B, 0xF0, 0xC1, 0x1F};
        asm_ok("cpu bmi2\nrorx r8d, r9d, 31\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0xFB, 0xF0, 0xC3, 0x3F};
        asm_ok("cpu bmi2\nrorx rax, rbx, 63\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE3, 0xFB, 0xF0, 0x00, 0x01};
        asm_ok("cpu bmi2\nrorx rax, qword [rax], 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0x43, 0xFB, 0xF0, 0xC1, 0x20};
        asm_ok("cpu bmi2\nrorx r8, r9, 32\n", w, sizeof w);
    }
    /* BZHI：NDS3 形状（rm 在第二、vvvv 在第三） */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x70, 0xF5, 0xC3};
        asm_ok("cpu bmi2\nbzhi eax, ebx, ecx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x70, 0xF5, 0x00};
        asm_ok("cpu bmi2\nbzhi eax, dword [rax], ecx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0x42, 0x28, 0xF5, 0xC1};
        asm_ok("cpu bmi2\nbzhi r8d, r9d, r10d\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xF0, 0xF5, 0xC3};
        asm_ok("cpu bmi2\nbzhi rax, rbx, rcx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xF0, 0xF5, 0x00};
        asm_ok("cpu bmi2\nbzhi rax, qword [rax], rcx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0x42, 0xA8, 0xF5, 0xC1};
        asm_ok("cpu bmi2\nbzhi r8, r9, r10\n", w, sizeof w);
    }
    /* SARX / SHLX / SHRX：同形状，只差 pp */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x72, 0xF7, 0xC3};
        asm_ok("cpu bmi2\nsarx eax, ebx, ecx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x72, 0xF7, 0x00};
        asm_ok("cpu bmi2\nsarx eax, dword [rax], ecx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0x42, 0x2A, 0xF7, 0xC1};
        asm_ok("cpu bmi2\nsarx r8d, r9d, r10d\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xF2, 0xF7, 0xC3};
        asm_ok("cpu bmi2\nsarx rax, rbx, rcx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0x42, 0xAA, 0xF7, 0xC1};
        asm_ok("cpu bmi2\nsarx r8, r9, r10\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x71, 0xF7, 0xC3};
        asm_ok("cpu bmi2\nshlx eax, ebx, ecx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x71, 0xF7, 0x00};
        asm_ok("cpu bmi2\nshlx eax, dword [rax], ecx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0x42, 0x29, 0xF7, 0xC1};
        asm_ok("cpu bmi2\nshlx r8d, r9d, r10d\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xF1, 0xF7, 0xC3};
        asm_ok("cpu bmi2\nshlx rax, rbx, rcx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0x42, 0xA9, 0xF7, 0xC1};
        asm_ok("cpu bmi2\nshlx r8, r9, r10\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x73, 0xF7, 0xC3};
        asm_ok("cpu bmi2\nshrx eax, ebx, ecx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x73, 0xF7, 0x00};
        asm_ok("cpu bmi2\nshrx eax, dword [rax], ecx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0x42, 0x2B, 0xF7, 0xC1};
        asm_ok("cpu bmi2\nshrx r8d, r9d, r10d\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xF3, 0xF7, 0xC3};
        asm_ok("cpu bmi2\nshrx rax, rbx, rcx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0x42, 0xAB, 0xF7, 0xC1};
        asm_ok("cpu bmi2\nshrx r8, r9, r10\n", w, sizeof w);
    }
    /* disp8 边界：VEX 无 disp8×N，±127/-128 走 disp8、±128/-129 退 disp32 */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x70, 0xF5, 0x40, 0x7F};
        asm_ok("cpu bmi2\nbzhi eax, dword [rax+127], ecx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x70, 0xF5, 0x40, 0x80};
        asm_ok("cpu bmi2\nbzhi eax, dword [rax-128], ecx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x70, 0xF5, 0x80, 0x80, 0x00,
                                   0x00, 0x00};
        asm_ok("cpu bmi2\nbzhi eax, dword [rax+128], ecx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x70, 0xF5, 0x80, 0x7F, 0xFF,
                                   0xFF, 0xFF};
        asm_ok("cpu bmi2\nbzhi eax, dword [rax-129], ecx\n", w, sizeof w);
    }
    /* 内存尺寸可省略：宽度由其它操作数唯一确定时沿用相同形式 */
    {
        const unsigned char w[] = {0xC4, 0xE2, 0x63, 0xF5, 0x00};
        asm_ok("cpu bmi2\npdep eax, ebx, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xC4, 0xE2, 0xF1, 0xF7, 0x00};
        asm_ok("cpu bmi2\nshlx rax, [rax], rcx\n", w, sizeof w);
    }
    /* 错误路径：门控（bmi1 是 bmi2 的父级，具 bmi1 不等具 bmi2） */
    asm_fail("cpu bmi1\npdep eax, ebx, ecx\n");
    asm_fail("cpu bmi1\npext eax, ebx, ecx\n");
    asm_fail("cpu bmi1\nmulx eax, ebx, ecx\n");
    asm_fail("cpu bmi1\nrorx eax, ebx, 5\n");
    asm_fail("cpu bmi1\nbzhi eax, ebx, ecx\n");
    asm_fail("cpu bmi1\nsarx eax, ebx, ecx\n");
    asm_fail("cpu bmi1\nshlx eax, ebx, ecx\n");
    asm_fail("cpu bmi1\nshrx eax, ebx, ecx\n");
    asm_fail("cpu sse42\npdep eax, ebx, ecx\n");
    asm_fail_msg("cpu bmi1\npdep eax, ebx, ecx\n", "requires BMI2");
    /* 错误路径：没有 16 位形式 */
    asm_fail("cpu bmi2\nbzhi ax, bx, cx\n");
    asm_fail("cpu bmi2\nrorx ax, bx, 3\n");
    asm_fail("cpu bmi2\npdep ax, bx, cx\n");
    /* 错误路径：三操作数必须等宽 */
    asm_fail("cpu bmi2\npdep eax, ebx, rcx\n");
    asm_fail("cpu bmi2\npdep rax, rbx, ecx\n");
    asm_fail("cpu bmi2\nbzhi eax, rbx, ecx\n");
    /* 错误路径：vvvv 位置只能是寄存器（内存只能落在 rm） */
    asm_fail("cpu bmi2\npdep eax, dword [rax], ecx\n");
    asm_fail("cpu bmi2\nmulx eax, dword [rax], ecx\n");
    asm_fail("cpu bmi2\nbzhi eax, ebx, dword [rax]\n");
    asm_fail("cpu bmi2\nsarx eax, ebx, dword [rax]\n");
    asm_fail("cpu bmi2\nshlx eax, ebx, dword [rax]\n");
    asm_fail("cpu bmi2\nshrx eax, ebx, dword [rax]\n");
    /* 错误路径：立即数越界与操作数个数。
     * 注意 -1 是合法 imm8（与 NASM 一致编成 0xFF），不在此列。 */
    asm_fail("cpu bmi2\nrorx eax, ebx, 256\n");
    asm_fail("cpu bmi2\npdep eax, ebx\n");
    asm_fail("cpu bmi2\npdep eax, ebx, ecx, edx\n");
    asm_fail("cpu bmi2\nbzhi eax, ebx\n");
    {
        const unsigned char w[] = {0xC4, 0xE3, 0x7B, 0xF0, 0xC3, 0xFF};
        asm_ok("cpu bmi2\nrorx eax, ebx, -1\n", w, sizeof w);
    }

    /* ---------------- D5 SSE4a：双立即数与连续存储 ----------------
     * 全部期望字节来自 NASM 3.02（探测记录见 scripts 生成顺序：
     * temp/d5/p1.asm、temp/gs/cmp_d5.py）。四条助记符都是传统 SSE
     * 编码：没有 VEX/EVEX、没有 16 位形式、没有内存源形式。要点：
     * EXTRQ 的立即数形式是 `66 0F 78 /0 ib ib`——ModRM.reg 是固定
     * /0 扩展位，唯一的 xmm 操作数在 rm；INSERTQ 的立即数形式是
     * `F2 0F 78 /r ib ib`（reg=目的、rm=源）。两个 imm8 紧跟 ModRM、
     * 按操作数书写顺序发出，因此新增 +ib2 后缀。 */
    /* MOVNTSS：F3 0F 2B /s（目的内存在 rm、源 xmm 在 reg） */
    {
        const unsigned char w[] = {0xF3, 0x0F, 0x2B, 0x08};
        asm_ok("cpu sse4a\nmovntss dword [rax], xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x44, 0x0F, 0x2B, 0x48, 0x08};
        asm_ok("cpu sse4a\nmovntss dword [rax+8], xmm9\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x0F, 0x2B, 0x88, 0x80, 0x00, 0x00,
                                   0x00};
        asm_ok("cpu sse4a\nmovntss dword [rax+128], xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x0F, 0x2B, 0x5C, 0x8B, 0x10};
        asm_ok("cpu sse4a\nmovntss dword [rbx+rcx*4+16], xmm3\n", w,
               sizeof w);
    }
    /* MOVNTSD：F2 0F 2B /s，只有 64 位内存形式 */
    {
        const unsigned char w[] = {0xF2, 0x0F, 0x2B, 0x08};
        asm_ok("cpu sse4a\nmovntsd qword [rax], xmm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0x44, 0x0F, 0x2B, 0x48, 0x08};
        asm_ok("cpu sse4a\nmovntsd qword [rax+8], xmm9\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0x0F, 0x2B, 0x90, 0x7F, 0xFF, 0xFF,
                                   0xFF};
        asm_ok("cpu sse4a\nmovntsd qword [rax-129], xmm2\n", w, sizeof w);
    }
    /* EXTRQ 立即数形式：/0 固定，xmm 在 rm；两个 imm8 顺序发出 */
    {
        const unsigned char w[] = {0x66, 0x0F, 0x78, 0xC3, 0x05, 0x06};
        asm_ok("cpu sse4a\nextrq xmm3, 5, 6\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x78, 0xC3, 0x00, 0x00};
        asm_ok("cpu sse4a\nextrq xmm3, 0, 0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x78, 0xC3, 0xFF, 0x40};
        asm_ok("cpu sse4a\nextrq xmm3, 255, 64\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x41, 0x0F, 0x78, 0xC1, 0x05, 0x06};
        asm_ok("cpu sse4a\nextrq xmm9, 5, 6\n", w, sizeof w);
    }
    /* EXTRQ 寄存器形式：66 0F 79 /r */
    {
        const unsigned char w[] = {0x66, 0x0F, 0x79, 0xDC};
        asm_ok("cpu sse4a\nextrq xmm3, xmm4\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x45, 0x0F, 0x79, 0xCE};
        asm_ok("cpu sse4a\nextrq xmm9, xmm14\n", w, sizeof w);
    }
    /* INSERTQ 立即数形式：F2 0F 78 /r，reg=目的、rm=源 */
    {
        const unsigned char w[] = {0xF2, 0x0F, 0x78, 0xDC, 0x05, 0x06};
        asm_ok("cpu sse4a\ninsertq xmm3, xmm4, 5, 6\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0x0F, 0x78, 0xC9, 0x00, 0x00};
        asm_ok("cpu sse4a\ninsertq xmm1, xmm1, 0, 0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0x45, 0x0F, 0x78, 0xCE, 0x05, 0x06};
        asm_ok("cpu sse4a\ninsertq xmm9, xmm14, 5, 6\n", w, sizeof w);
    }
    /* INSERTQ 寄存器形式：F2 0F 79 /r */
    {
        const unsigned char w[] = {0xF2, 0x0F, 0x79, 0xCA};
        asm_ok("cpu sse4a\ninsertq xmm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0x45, 0x0F, 0x79, 0xCE};
        asm_ok("cpu sse4a\ninsertq xmm9, xmm14\n", w, sizeof w);
    }
    /* 内存尺寸可省略（两个助记符各自只有一种内存宽度） */
    {
        const unsigned char w[] = {0xF3, 0x0F, 0x2B, 0x08};
        asm_ok("cpu sse4a\nmovntss [rax], xmm1\n", w, sizeof w);
    }
    /* strict byte 修饰的两个立即数都走同一形式（两个 imm8 逐个检查） */
    {
        const unsigned char w[] = {0x66, 0x0F, 0x78, 0xC3, 0x05, 0x06};
        asm_ok("cpu sse4a\nextrq xmm3, strict byte 5, strict byte 6\n", w,
               sizeof w);
    }
    /* 错误路径：门控（sse4a 的父级是 sse3，具 sse3 不等具 sse4a） */
    asm_fail("cpu sse3\nmovntss dword [rax], xmm1\n");
    asm_fail("cpu sse3\nmovntsd qword [rax], xmm1\n");
    asm_fail("cpu sse3\nextrq xmm3, 5, 6\n");
    asm_fail("cpu sse3\nextrq xmm3, xmm4\n");
    asm_fail("cpu sse3\ninsertq xmm3, xmm4, 5, 6\n");
    asm_fail("cpu sse3\ninsertq xmm3, xmm4\n");
    asm_fail("cpu sse41\nmovntss dword [rax], xmm1\n");
    asm_fail_msg("cpu sse3\nextrq xmm3, 5, 6\n", "requires SSE4a");
    /* 错误路径：没有 EVEX 形式，xmm16 起无回退 */
    asm_fail("cpu sse4a\nextrq xmm16, 5, 6\n");
    asm_fail("cpu sse4a\ninsertq xmm16, xmm2\n");
    asm_fail("cpu sse4a\nmovntss dword [rax], xmm16\n");
    /* 错误路径：操作数个数（两个立即数缺一不可，也不能多给） */
    asm_fail("cpu sse4a\nextrq xmm3, 5\n");
    asm_fail("cpu sse4a\nextrq xmm3, 5, 6, 7\n");
    asm_fail("cpu sse4a\ninsertq xmm3, xmm4, 5\n");
    asm_fail("cpu sse4a\ninsertq xmm3, 5, 6\n");
    /* 错误路径：立即数越界（NASM 静默截断，tatum 报错） */
    asm_fail("cpu sse4a\nextrq xmm3, 256, 0\n");
    asm_fail("cpu sse4a\nextrq xmm3, 0, 256\n");
    asm_fail("cpu sse4a\ninsertq xmm3, xmm4, 256, 0\n");
    /* 错误路径：没有内存源形式（只有 MOVNTSS/MOVNTSD 收内存） */
    asm_fail("cpu sse4a\nextrq xmm3, [rax]\n");
    asm_fail("cpu sse4a\ninsertq xmm3, [rax], 5, 6\n");
    /* 错误路径：存储形式的内存宽度 */
    asm_fail("cpu sse4a\nmovntss qword [rax], xmm1\n");
    asm_fail("cpu sse4a\nmovntsd dword [rax], xmm1\n");
    /* 错误路径：strict 宽度与 imm8 冲突（第一、第二个都要查） */
    asm_fail("cpu sse4a\nextrq xmm3, strict dword 5, 6\n");
    asm_fail("cpu sse4a\nextrq xmm3, 5, strict dword 6\n");

    /* ---------------- D6 MMX：mm0-mm7 与 NP 0F 编码 ----------------
     * 期望字节全部来自 NASM 3.02（对拍脚本 temp/gs/cmp_d6.py，188 例）。
     * 要点：MMX 没有强制前缀（NP）、没有 REX 扩展位，但内存基址可用
     * r8-r15（REX.B）；MOVD/MOVQ 的 GPR 方向是 /s 存储形式；PEXTRW/
     * PMOVMSKB 的 GPR 在 ModRM.reg、mm 在 rm，PINSRW 相反。 */
    {
        const unsigned char w[] = {0x0F, 0xFC, 0xC1};
        asm_ok("cpu haswell\npaddb mm0, mm1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x41, 0x0F, 0xFC, 0x38};
        asm_ok("cpu haswell\npaddb mm7, [r8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xFC, 0x98, 0x80, 0x00, 0x00, 0x00};
        asm_ok("cpu haswell\npaddb mm3, [rax+128]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xFC, 0x5D, 0x80};
        asm_ok("cpu haswell\npaddb mm3, [rbp-128]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xF5, 0xEE};
        asm_ok("cpu haswell\npmaddwd mm5, mm6\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xF6, 0x08};
        asm_ok("cpu haswell\npsadbw mm1, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xDF, 0xE2};
        asm_ok("cpu haswell\npandn mm4, mm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xEF, 0xC0};
        asm_ok("cpu haswell\npxor mm0, mm0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x76, 0xD3};
        asm_ok("cpu haswell\npcmpeqd mm2, mm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x60, 0xCF};
        asm_ok("cpu haswell\npunpcklbw mm1, mm7\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x6B, 0xF5};
        asm_ok("cpu haswell\npackssdw mm6, mm5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x71, 0xF3, 0x03};
        asm_ok("cpu haswell\npsllw mm3, 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x71, 0xE5, 0x07};
        asm_ok("cpu haswell\npsraw mm5, 7\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x73, 0xD2, 0x3F};
        asm_ok("cpu haswell\npsrlq mm2, 63\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xF3, 0xCA};
        asm_ok("cpu haswell\npsllq mm1, mm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x6E, 0xD8};
        asm_ok("cpu haswell\nmovd mm3, eax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x7E, 0xD8};
        asm_ok("cpu haswell\nmovd eax, mm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x6E, 0x58, 0x08};
        asm_ok("cpu haswell\nmovd mm3, [rax+8]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x0F, 0x6E, 0xD8};
        asm_ok("cpu haswell\nmovq mm3, rax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x0F, 0x7E, 0xD8};
        asm_ok("cpu haswell\nmovq rax, mm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x6F, 0xDD};
        asm_ok("cpu haswell\nmovq mm3, mm5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x7F, 0x78, 0x10};
        asm_ok("cpu haswell\nmovq [rax+16], mm7\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xE7, 0x00};
        asm_ok("cpu haswell\nmovntq [rax], mm0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xF7, 0xDD};
        asm_ok("cpu haswell\nmaskmovq mm3, mm5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x77};
        asm_ok("cpu haswell\nemms\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x70, 0xDD, 0x01};
        asm_ok("cpu haswell\npshufw mm3, mm5, 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xC5, 0xC3, 0x03};
        asm_ok("cpu haswell\npextrw eax, mm3, 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xC4, 0x18, 0x03};
        asm_ok("cpu haswell\npinsrw mm3, [rax], 3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0xD7, 0xCE};
        asm_ok("cpu haswell\npmovmskb ecx, mm6\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x2A, 0xDD};
        asm_ok("cpu haswell\ncvtpi2ps xmm3, mm5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x0F, 0x2D, 0x18};
        asm_ok("cpu haswell\ncvtps2pi mm3, [rax]\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x2A, 0xC7};
        asm_ok("cpu haswell\ncvtpi2pd xmm0, mm7\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x66, 0x0F, 0x2D, 0xCA};
        asm_ok("cpu haswell\ncvtpd2pi mm1, xmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF3, 0x0F, 0xD6, 0xDD};
        asm_ok("cpu haswell\nmovq2dq xmm3, mm5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xF2, 0x0F, 0xD6, 0xDD};
        asm_ok("cpu haswell\nmovdq2q mm3, xmm5\n", w, sizeof w);
    }
    /* 错误路径：操作数类不可互换（mm 与 xmm 是两个宽度） */
    asm_fail("cpu haswell\npaddb mm0, xmm1\n");
    asm_fail("cpu haswell\npaddb xmm0, mm1\n");
    asm_fail("cpu haswell\nmovq2dq xmm3, xmm5\n");
    asm_fail("cpu haswell\nmovdq2q mm3, mm5\n");
    /* 错误路径：没有 mm8（只有 mm0-mm7） */
    asm_fail("cpu haswell\npaddb mm8, mm0\n");
    /* 错误路径：MMX 内存操作数固定 64 位 */
    asm_fail("cpu haswell\npaddb mm0, dword [rax]\n");
    asm_fail("cpu haswell\nmovntq dword [rax], mm0\n");
    /* 错误路径：MOVD 只有 32 位 GPR（64 位要写 MOVQ） */
    asm_fail("cpu haswell\nmovd mm0, rax\n");
    asm_fail("cpu haswell\nmovq mm0, eax\n");
    /* 错误路径：PEXTRW 的目的必须是 r32 */
    asm_fail("cpu haswell\npextrw ax, mm0, 3\n");
    /* 错误路径：操作数个数与立即数范围 */
    asm_fail("cpu haswell\npshufw mm0, mm1\n");
    asm_fail("cpu haswell\npshufw mm0, mm1, 3, 4\n");
    asm_fail("cpu haswell\npsllw mm0, 256\n");
    /* 错误路径：MASKMOVQ 的源必须是寄存器、MOVNTQ 的目的必须是内存 */
    asm_fail("cpu haswell\nmaskmovq mm3, [rax]\n");
    asm_fail("cpu haswell\nmovntq rax, mm0\n");
    /* mm 与 k 同处「宽度 0 / code 0..7」的编码域：掩码指令不得收 mm，
     * 反之亦然（靠 RegDef.mmx 区分，漏掉就是静默错配） */
    asm_fail("cpu haswell\nkmovb k1, mm0\n");
    asm_fail("cpu haswell\nkmovb mm0, k1\n");
    asm_fail("cpu haswell\nkandb k1, mm0, k2\n");
    /* 错误路径：门控——MMX 原始集要 mmx，psadbw/pshufw/pmuludq 等
     * 分别要 sse/sse2；cpu sse3 的闭包不含 mmx */
    asm_fail_msg("cpu sse3\npaddb mm0, mm1\n", "requires MMX");
    asm_fail("cpu mmx\npsadbw mm0, mm1\n");
    asm_fail("cpu mmx\npshufw mm0, mm1, 3\n");
    asm_fail("cpu mmx\npmuludq mm0, mm1\n");
    asm_fail("cpu sse\npmuludq mm0, mm1\n");
    asm_fail("cpu sse\nmovq2dq xmm0, mm1\n");

    /* ---------------- G1：16 位模式（8086） ----------------
     *
     * 期望值来源：NASM 3.02（`nasm -f bin`，[BITS 16]）逐字节对拍；
     * 例外两处已在注释中标注（tatum 用通用 ModRM 形式、分支自动松弛）。
     * 下面每个块都可用 tools/insns.dat 的数据行与 SDM 手工推导复核。 */

    /* 默认操作数为 16 位：不发射 0x66；64 位模式下同一句仍要 0x66 */
    {
        static const unsigned char w[] = {
            0xB8, 0x34, 0x12, /* mov ax, 0x1234 */
            0x89, 0xC3,       /* mov bx, ax */
            0x01, 0xD8,       /* add ax, bx */
            0x89, 0xD8        /* mov ax, bx */
        };
        asm_ok("bits 16\nmov ax, 0x1234\nmov bx, ax\nadd ax, bx\n"
               "mov ax, bx\n",
               w, sizeof w);
    }
    {
        static const unsigned char w[] = {0x66, 0xB8, 0x34, 0x12};
        asm_ok("mov ax, 0x1234\n", w, sizeof w);
    }
    {
        static const unsigned char w[] = {0xB0, 0x12};
        asm_ok("bits 16\nmov al, 0x12\n", w, sizeof w);
    }

    /* 16 位寻址：SDM 表 2-2 的 8 种 rm 形态；[bp] 必须用 mod=01+disp8=0；
     * 绝对地址（无基址/变址）走 A1 的 moffs 短形式，与 NASM 一致。 */
    {
        static const unsigned char w[] = {
            0x8B, 0x00,             /* [bx+si] */
            0x8B, 0x01,             /* [bx+di] */
            0x8B, 0x02,             /* [bp+si] */
            0x8B, 0x03,             /* [bp+di] */
            0x8B, 0x04,             /* [si] */
            0x8B, 0x05,             /* [di] */
            0x8B, 0x46, 0x00,       /* [bp] */
            0x8B, 0x07,             /* [bx] */
            0x8B, 0x40, 0x04,       /* [bx+si+4] */
            0x8B, 0x46, 0xFC,       /* [bp-4] */
            0xA1, 0x34, 0x12        /* [0x1234] */
        };
        asm_ok("bits 16\n"
               "mov ax, [bx+si]\nmov ax, [bx+di]\nmov ax, [bp+si]\n"
               "mov ax, [bp+di]\nmov ax, [si]\nmov ax, [di]\n"
               "mov ax, [bp]\nmov ax, [bx]\nmov ax, [bx+si+4]\n"
               "mov ax, [bp-4]\nmov ax, [0x1234]\n",
               w, sizeof w);
    }
    /* disp8/disp16 边界（0x7F 用 disp8，0x80 用 disp16） */
    {
        static const unsigned char w[] = {
            0x8B, 0x44, 0x7F,       /* [si+0x7f] */
            0x8B, 0x84, 0x80, 0x00, /* [si+0x80] */
            0x8B, 0x40, 0xFF        /* [bx+si-1] */
        };
        asm_ok("bits 16\nmov ax, [si+0x7f]\nmov ax, [si+0x80]\n"
               "mov ax, [bx+si-1]\n",
               w, sizeof w);
    }
    {
        static const unsigned char w[] = {0xC7, 0x46, 0x00, 0x01, 0x00};
        asm_ok("bits 16\nmov word [bp], 1\n", w, sizeof w);
    }

    /* 位移取值域（TC-011 / BUG-016）：disp16 是**无符号** 16 位字段，
       0x8000-0xFFFF 全部合法。此前按有符号校验会拒收，进而逼出
       「表-0xE000」这类把地址算错的绕法。
       期望字节来源：SDM Vol.2 的 ModRM 表 + NASM 3.02 同字节 + iced 解码回读。 */
    {
        static const unsigned char w[] = {
            0x2E, 0x8A, 0x84, 0x76, 0xE8,   /* mov al, cs:[si+0xE876] */
            0x8A, 0x85, 0x8A, 0xE8,         /* mov al, [di-0x1776] */
            0x8B, 0x84, 0x00, 0x80          /* mov ax, [si+0x8000] 无符号下界 */
        };
        asm_ok("bits 16\n"
               "mov al, cs:[si+0xE876]\n"
               "mov al, [di-0x1776]\n"
               "mov ax, [si+0x8000]\n",
               w, sizeof w);
    }
    /* 放宽取值域不等于不校验：超出 16 位仍须报错，不能被静默截断 */
    asm_fail("bits 16\nmov al, [si+0x10000]\n");

    /* 栈：16 位模式的 push imm 是 iw（68 iw），不是 64 位的 is（68 id） */
    {
        static const unsigned char w[] = {
            0x68, 0x34, 0x12, /* push 0x1234 */
            0x6A, 0x05,       /* push 5（符号扩展 imm8） */
            0x50,             /* push ax */
            0x5B,             /* pop bx */
            0x8F, 0x07        /* pop word [bx] */
        };
        asm_ok("bits 16\npush 0x1234\npush 5\npush ax\npop bx\n"
               "pop word [bx]\n",
               w, sizeof w);
    }

    /* 分支：近分支/调用为 rel16；短分支由自动松弛选中（NASM 需显式
     * short 才能得到同样字节） */
    asm_ok("bits 16\ncall 0x0100\n", (const unsigned char *)"\xE8\xFD\x00", 3);
    asm_ok("bits 16\njmp 0x0100\n", (const unsigned char *)"\xE9\xFD\x00", 3);
    asm_ok("bits 16\njmp 0x0004\n", (const unsigned char *)"\xEB\x02", 2);
    asm_ok("bits 16\njz 0x0004\n", (const unsigned char *)"\x74\x02", 2);
    /* jcxz/loop 只有 rel8 形式，不参与松弛 */
    asm_ok("bits 16\nloop 0x0000\n", (const unsigned char *)"\xE2\xFE", 2);
    asm_ok("bits 16\njcxz 0x0002\n", (const unsigned char *)"\xE3\x00", 2);
    asm_ok("bits 16\nret 4\n", (const unsigned char *)"\xC2\x04\x00", 3);

    {
        static const unsigned char w[] = {
            0xC3,             /* ret */
            0xC2, 0x04, 0x00, /* ret 4 */
            0xCB,             /* retf */
            0xCF,             /* iret */
            0xCD, 0x21,       /* int 0x21 */
            0xCC              /* int3 */
        };
        asm_ok("bits 16\nret\nret 4\nretf\niret\nint 0x21\nint3\n",
               w, sizeof w);
    }

    /* 字符串指令：16 位默认宽度不发 0x66；movsd 在 16 位模式要 0x66 */
    {
        static const unsigned char w[] = {
            0xA4,       /* movsb */
            0xA5,       /* movsw */
            0xAB,       /* stosw */
            0xAC,       /* lodsb */
            0xF3, 0xA4  /* rep movsb */
        };
        asm_ok("bits 16\nmovsb\nmovsw\nstosw\nlodsb\nrep movsb\n",
               w, sizeof w);
    }
    asm_ok("bits 16\nmovsd\n", (const unsigned char *)"\x66\xA5", 2);
    asm_ok("bits 16\ncmpsw\n", (const unsigned char *)"\xA7", 1);

    /* 端口指令：16 位累加器在 16 位模式不需要 0x66 */
    {
        static const unsigned char w[] = {
            0xEC,       /* in al, dx */
            0xED,       /* in ax, dx */
            0xE6, 0x60, /* out 0x60, al */
            0x6C,       /* insb */
            0x6E        /* outsb */
        };
        asm_ok("bits 16\nin al, dx\nin ax, dx\nout 0x60, al\ninsb\noutsb\n",
               w, sizeof w);
    }

    /* 段寄存器：bits 16 下 8C/8E 都是 16 位操作数、不发 66；push/pop 段 */
    {
        static const unsigned char w[] = {
            0x8C, 0xC0, /* mov ax, es */
            0x8E, 0xC0, /* mov es, ax */
            0x8C, 0x07, /* mov word [bx], es */
            0x06,       /* push es */
            0x1F        /* pop ds */
        };
        asm_ok("bits 16\nmov ax, es\nmov es, ax\nmov word [bx], es\n"
               "push es\npop ds\n",
               w, sizeof w);
    }
    asm_ok("bits 16\nmov ax, es\n", (const unsigned char *)"\x8C\xC0", 2);
    asm_ok("bits 16\npush cs\npop es\n",
           (const unsigned char *)"\x0E\x07", 2);

    /* 8086 无操作数指令（o16 形式在 64 位模式下仍是 16 位操作数） */
    {
        static const unsigned char w[] = {
            0x98, 0x99, 0x9F, 0x9E, 0xD7, 0x37, 0xD4, 0x0A,
            0x9C, 0x9D, 0x60, 0x61, 0x9B, 0xF4, 0x90
        };
        asm_ok("bits 16\ncbw\ncwd\nlahf\nsahf\nxlat\naaa\naam\npushf\n"
               "popf\npusha\npopa\nwait\nhlt\nnop\n",
               w, sizeof w);
    }
    asm_ok("bits 16\naam 0x0a\naad 0x0a\n",
           (const unsigned char *)"\xD4\x0A\xD5\x0A", 4);
    asm_ok("bits 16\ninto\n", (const unsigned char *)"\xCE", 1);

    /* 移位/循环移位计数为常量 1：8086 上唯一的合法编码是 D0/D1（无
     * 立即数字节，C0/C1 属 80186）。期望字节经 NASM 3.02 `[BITS 16]`
     * 逐条对拍。 */
    asm_ok("bits 16\nshl al, 1\n", (const unsigned char *)"\xD0\xE0", 2);
    asm_ok("bits 16\nshl ax, 1\n", (const unsigned char *)"\xD1\xE0", 2);
    asm_ok("bits 16\nshr byte [bx], 1\n", (const unsigned char *)"\xD0\x2F", 2);
    asm_ok("bits 16\nshr word [bx], 1\n", (const unsigned char *)"\xD1\x2F", 2);
    asm_ok("bits 16\nsar al, 1\n", (const unsigned char *)"\xD0\xF8", 2);
    asm_ok("bits 16\nsar ax, 1\n", (const unsigned char *)"\xD1\xF8", 2);
    asm_ok("bits 16\nrol ax, 1\n", (const unsigned char *)"\xD1\xC0", 2);
    asm_ok("bits 16\nror word [bx], 1\n", (const unsigned char *)"\xD1\x0F", 2);

    /* 8086 缺失助记符与别名（TC-005）：rcl/rcr 走 rot 组（/2、/3）、
     * sal 与 shl 同编码（/4）、xlatb 是 xlat 的别名、repz/repnz 是
     * repe/repne 的别名。期望字节经 NASM 3.02 `[BITS 16]` 逐条对拍。 */
    asm_ok("bits 16\nrcl ax, 1\n", (const unsigned char *)"\xD1\xD0", 2);
    asm_ok("bits 16\nrcr byte [bx], 1\n",
           (const unsigned char *)"\xD0\x1F", 2);
    asm_ok("bits 16\nrcl al, cl\nrcr ax, cl\n",
           (const unsigned char *)"\xD2\xD0\xD3\xD8", 4);
    asm_ok("bits 16\nsal ax, 3\n", (const unsigned char *)"\xC1\xE0\x03", 3);
    asm_ok("bits 16\nsal byte [bx], 1\n",
           (const unsigned char *)"\xD0\x27", 2);
    asm_ok("bits 16\nxlatb\n", (const unsigned char *)"\xD7", 1);
    asm_ok("bits 16\nrepz cmpsb\n", (const unsigned char *)"\xF3\xA6", 2);
    asm_ok("bits 16\nrepnz scasb\n", (const unsigned char *)"\xF2\xAE", 2);
    /* 别名不改变前缀合法性判断：repz 只能配条件串指令（cmps/scas），
     * 配 mov 仍须报错，文案用规范名 repe。 */
    asm_fail_msg("bits 16\nrepz movsb\n",
                 "'repe' cannot be used with instruction 'movsb'");
    asm_fail_msg("bits 16\nrepnz lodsb\n",
                 "'repne' cannot be used with instruction 'lodsb'");

    /* 段前缀词（TC-012 / ADR-0013）：`xlat`/`lods*`/`movs*`/`cmps*` 的内存
     * 操作数由指令隐含，没有方括号可挂段超越，故允许把段寄存器写成与
     * `rep`/`lock` 同层的**语句首词**。期望字节经 NASM 3.02 `[BITS 16]`
     * 逐条对拍：段前缀发在 `0x66` 之前（`cs movsd` → 2E 66 A5）。 */
    {
        static const unsigned char w[] = {
            0x2E, 0xD7,             /* cs xlatb  */
            0x26, 0xD7,             /* es xlatb  */
            0x36, 0xAC,             /* ss lodsb  */
            0x2E, 0xA4,             /* cs movsb  */
            0x2E, 0x66, 0xA5,       /* cs movsd  */
            0x3E, 0xA6              /* ds cmpsb  */
        };
        asm_ok("bits 16\ncs xlatb\nes xlatb\nss lodsb\ncs movsb\n"
               "cs movsd\nds cmpsb\n", w, sizeof w);
    }
    /* 标签不影响：前缀词仍紧跟同一语句内的指令 */
    asm_ok("bits 16\nl1: cs xlatb\n", (const unsigned char *)"\x2E\xD7", 2);
    /* `stos`/`scas` 唯一的隐含访问是 ES:[DI]，ES 段不可超越
     * （SDM Vol.1 3.7.1.1）：NASM 静默编 2E AA，tatum 拒绝。 */
    asm_fail_msg("bits 16\ncs stosb\n", "cannot be overridden");
    asm_fail_msg("bits 16\nds scasw\n", "cannot be overridden");
    /* 没有隐含内存访问的指令不受理前缀词 */
    asm_fail_msg("bits 16\ncs add ax, bx\n", "no implicit memory access");
    asm_fail_msg("bits 16\nds nop\n", "no implicit memory access");
    /* 有显式操作数时仍写 `cs:[bx]`，不接受前缀词（ADR-0009 §2(4)） */
    asm_fail_msg("bits 16\ncs mov ax, [bx]\n", "cs:[");
    /* 前缀不叠加、不跨行（沿用 rep/lock 的既有语义；NASM 是字节级模型） */
    asm_fail_msg("bits 16\nrep cs movsb\n", "cannot follow instruction prefix");
    asm_fail_msg("bits 16\ncs rep movsb\n", "cannot follow instruction prefix");
    asm_fail_msg("bits 16\ncs\nxlatb\n", "must be followed by an instruction");
    /* 段前缀只在 16/32 位模式可用（与 es:[bx] 同一门控） */
    asm_fail_msg("bits 64\ncs xlatb\n", "16- and 32-bit modes");

    /* 计数不是常量 1 时不走 D0/D1：cl 用 D2/D3；其他常量、strict 宽度
     * 约束与无法证明为 1 的符号计数落回 C0/C1（两趟长度稳定）。 */
    asm_ok("bits 16\nshl ax, cl\n", (const unsigned char *)"\xD3\xE0", 2);
    asm_ok("bits 16\nshl ax, 4\n", (const unsigned char *)"\xC1\xE0\x04", 3);
    asm_ok("bits 16\nshl al, 0\n", (const unsigned char *)"\xC0\xE0\x00", 3);
    asm_ok("bits 16\nshl ax, strict byte 1\n",
           (const unsigned char *)"\xC1\xE0\x01", 3);
    asm_ok("bits 16\ndb 0\none:\nshl ax, one\n",
           (const unsigned char *)"\x00\xC1\xE0\x01", 4);

    /* 模式可切换：两条语句各按自己的位宽编码 */
    {
        static const unsigned char w[] = {0x89, 0xD8, 0x66, 0x89, 0xD8};
        asm_ok("bits 16\nmov ax, bx\nbits 64\nmov ax, bx\n", w, sizeof w);
    }

    /* cpu 门控按当前位宽：8086 只能在 16 位模式下使用 */
    asm_ok("bits 16\ncpu 8086\nmov ax, bx\n",
           (const unsigned char *)"\x89\xD8", 2);
    asm_fail_msg("cpu 8086\nmov ax, bx\n", "cannot execute 64-bit code");
    /* 32 位操作数现在是 386 起的能力（ADR-0020）：0x66 在 8086/286 上
     * 不是前缀，静默发出去就是错码，故按能力位报缺口。 */
    asm_fail_msg("bits 16\ncpu 8086\nmov eax, ebx\n",
                 "32-bit operand of 'mov' requires 80386 or later");
    asm_fail_msg("bits 16\ncpu 8086\nmov rax, rbx\n",
                 "64-bit operand is not available in 16-bit mode");

    /* 186 专有形式的能力门控：cpu 8086 下报缺口，cpu 80186/286 正常
     * 编码（286 兼容 186），未设 cpu 时不受限。期望字节经 NASM 3.02
     * `[BITS 16]` + `cpu 186` 核对。 */
    asm_fail_msg("bits 16\ncpu 8086\npusha\n", "requires 80186");
    asm_fail_msg("bits 16\ncpu 8086\npopa\n", "requires 80186");
    asm_fail_msg("bits 16\ncpu 8086\ninsb\n", "requires 80186");
    asm_fail_msg("bits 16\ncpu 8086\noutsb\n", "requires 80186");
    asm_fail_msg("bits 16\ncpu 8086\nleave\n", "requires 80186");
    asm_fail_msg("bits 16\ncpu 8086\npush 0x10\n", "requires 80186");
    asm_fail_msg("bits 16\ncpu 8086\nimul bx, 3\n", "requires 80186");
    asm_fail_msg("bits 16\ncpu 8086\nshl ax, 3\n", "requires 80186");
    asm_fail_msg("bits 16\ncpu 8086\nrcr ax, 3\n", "requires 80186");
    asm_fail_msg("bits 16\ncpu 8086\nsal ax, 3\n", "requires 80186");
    {
        static const unsigned char w[] = {
            0x60, 0x61, 0x6C, 0x6E, 0xC9 /* pusha popa insb outsb leave */
        };
        asm_ok("bits 16\ncpu 80186\npusha\npopa\ninsb\noutsb\nleave\n",
               w, sizeof w);
    }
    asm_ok("bits 16\ncpu 80186\npush 0x10\n",
           (const unsigned char *)"\x6A\x10", 2);
    asm_ok("bits 16\ncpu 286\npush 0x10\n",
           (const unsigned char *)"\x6A\x10", 2);
    asm_ok("bits 16\ncpu 286\npusha\n", (const unsigned char *)"\x60", 1);
    /* 8086 指令不受影响：cl 计数与隐式 1（D0/D1）都属 8086 */
    asm_ok("bits 16\ncpu 8086\nshl ax, cl\nshl ax, 1\n",
           (const unsigned char *)"\xD3\xE0\xD1\xE0", 4);
    /* 0F 映射自 80286 引入（ADR-0012 D2 / TC-010）：8086 与 80186 上没有
     * 双字节操作码空间，整段拒绝。数据行按引入层级标注了 feature，所以
     * 8086 侧统一报「0F 不存在」，286 及以上报更精确的能力位。 */
    asm_fail_msg("bits 16\ncpu 8086\nmovzx ax, al\n",
                 "requires 80286 or later");
    asm_fail_msg("bits 16\ncpu 8086\nmovsx ax, bl\n",
                 "requires 80286 or later");
    asm_fail_msg("bits 16\ncpu 8086\nlgdt [bx]\n", "requires 80286 or later");
    asm_fail_msg("bits 16\ncpu 8086\nsmsw ax\n", "requires 80286 or later");
    asm_fail_msg("bits 16\ncpu 8086\nsetz al\n", "requires 80286 or later");
    asm_fail_msg("bits 16\ncpu 8086\ncmovz ax, bx\n",
                 "requires 80286 or later");
    asm_fail_msg("bits 16\ncpu 8086\nbt ax, bx\n", "requires 80286 or later");
    /* FIXED 形式没有 map 字段，映射级门控抓不到，只能靠 feature 标注；
     * 因此 8086 侧对 FIXED 行报的是具体能力位，而不是 0F 空间缺失。 */
    asm_fail_msg("bits 16\ncpu 8086\ncpuid\n", "requires i486");
    /* 有 map 字段的行由映射级门控先拦，8086 侧因此统一报 0F 空间缺失 */
    asm_fail_msg("bits 16\ncpu 8086\nxadd [bx], ax\n",
                 "requires 80286 or later");
    asm_fail_msg("bits 16\ncpu 8086\nud2\n", "requires i386");
    /* 286 有 0F：0F 00/0F 01 族可用，386 专有形式仍拒 */
    asm_ok("bits 16\ncpu 286\nlgdt [bx]\n",
           (const unsigned char *)"\x0F\x01\x17", 3);
    asm_ok("bits 16\ncpu 286\nsmsw ax\n",
           (const unsigned char *)"\x0F\x01\xE0", 3);
    asm_fail_msg("bits 16\ncpu 286\nmovzx ax, al\n", "requires i386");
    asm_fail_msg("bits 16\ncpu 286\nsetz al\n", "requires i386");
    asm_fail_msg("bits 16\ncpu 286\ncpuid\n", "requires i486");
    asm_fail_msg("bits 16\ncpu 286\ncmovz ax, bx\n", "requires P6");
    /* 386 有 i386 族，仍缺 486/586/P6 */
    asm_ok("bits 16\ncpu 386\nmovzx ax, al\n",
           (const unsigned char *)"\x0F\xB6\xC0", 3);
    asm_ok("bits 16\ncpu 386\nsetz al\n",
           (const unsigned char *)"\x0F\x94\xC0", 3);
    asm_fail_msg("bits 16\ncpu 386\ncpuid\n", "requires i486");
    asm_fail_msg("bits 16\ncpu 386\nrdtsc\n", "requires Pentium");
    asm_fail_msg("bits 16\ncpu 386\ncmovz ax, bx\n", "requires P6");
    asm_fail_msg("bits 16\ncpu 486\nrdtsc\n", "requires Pentium");
    asm_ok("bits 16\ncpu 486\ncpuid\n", (const unsigned char *)"\x0F\xA2", 2);
    /* 未设 cpu 时不受限（既有行为） */
    asm_ok("bits 16\nmovzx ax, al\n", (const unsigned char *)"\x0F\xB6\xC0", 3);
    /* 8086 自身的指令不受门控影响 */
    asm_ok("bits 16\ncpu 8086\nmov ax, bx\npush ax\npop bx\nadd ax, 1\n",
           (const unsigned char *)"\x89\xD8\x50\x5B\x83\xC0\x01", 7);

    /* 长条件分支（TC-010）：cpu 没有 386 时 `0F 8x` 不存在，改为
     * 「取反的短跳 + jmp rel16」5 字节展开，与 NASM 3.02 一致。 */
    {
        unsigned char w[205];
        memset(w, 0, sizeof w);
        /* je far_l：0x7C00 起，目标在 0x7CCD（resb 200 之后） */
        w[0] = 0x75; /* jne +3（条件取反） */
        w[1] = 0x03;
        w[2] = 0xE9; /* jmp rel16 */
        w[3] = 0xC8;
        w[4] = 0x00;
        asm_ok("bits 16\ncpu 8086\norg 0x7C00\nje far_l\nresb 200\nfar_l:\n", w,
               sizeof w);
        asm_ok("bits 16\ncpu 286\norg 0x7C00\nje far_l\nresb 200\nfar_l:\n", w,
               sizeof w);
    }
    {
        unsigned char w[205];
        memset(w, 0, sizeof w);
        w[0] = 0x74; /* jne far_l → 取反成 je */
        w[1] = 0x03;
        w[2] = 0xE9;
        w[3] = 0xC8;
        w[4] = 0x00;
        asm_ok("bits 16\ncpu 8086\norg 0x7C00\njne far_l\nresb 200\nfar_l:\n",
               w, sizeof w);
    }
    {
        /* 386 及以上不展开：仍是 0F 8x（字节与改动前一致） */
        unsigned char w[204];
        memset(w, 0, sizeof w);
        w[0] = 0x0F;
        w[1] = 0x84;
        w[2] = 0xC8;
        w[3] = 0x00;
        asm_ok("bits 16\ncpu 386\norg 0x7C00\nje far_l\nresb 200\nfar_l:\n", w,
               sizeof w);
    }
    {
        /* 回跳：je back（+200 字节之后），位移 = 0x7C00 - 0x7CCD */
        unsigned char w[205];
        memset(w, 0, sizeof w);
        w[200] = 0x75;
        w[201] = 0x03;
        w[202] = 0xE9;
        w[203] = 0x33;
        w[204] = 0xFF;
        asm_ok("bits 16\ncpu 8086\norg 0x7C00\nback:\nresb 200\nje back\n", w,
               sizeof w);
    }
    /* rel8 内仍是短分支；jmp 的 rel16 是 8086 原生编码，不展开 */
    asm_ok("bits 16\ncpu 8086\norg 0x7C00\nje near_l\nnop\nnear_l:\n",
           (const unsigned char *)"\x74\x01\x90", 3);
    {
        unsigned char w[203];
        memset(w, 0, sizeof w);
        w[0] = 0xE9;
        w[1] = 0xC8;
        w[2] = 0x00;
        asm_ok("bits 16\ncpu 8086\norg 0x7C00\njmp far_l\nresb 200\nfar_l:\n",
               w, sizeof w);
    }
    /* loop/jcxz 只有 rel8，越界仍报错（不纳入展开） */
    asm_fail_msg(
        "bits 16\ncpu 8086\norg 0x7C00\nloop far_l\nresb 200\nfar_l:\n",
        "branch target out of range");

    /* 错误路径：bits 的取值与语法 */
    asm_ok("bits 32\n", NULL, 0);   /* 已由 ADR-0024 放行 */
    asm_fail_msg("bits 48\n", "unsupported bit width");
    asm_fail_msg("bits 128\n", "unsupported bit width");
    asm_fail("bits\n");
    asm_fail("bits 16 64\n");

    /* 错误路径：16 位模式下的非法寻址（32 位地址已由 ADR-0023 放行，
     * 见后面的 S4 段） */
    asm_fail_msg("bits 16\nmov ax, [ax]\n",
                 "address register must be bx, bp, si or di");
    asm_fail_msg("bits 16\nmov ax, [bx*2]\n",
                 "scaled index is not available");
    asm_fail_msg("bits 16\nmov ax, [bx+bp]\n",
                 "invalid 16-bit address combination");
    asm_fail_msg("bits 16\nmov ax, [si+di]\n",
                 "invalid 16-bit address combination");
    asm_fail_msg("bits 16\nmov ax, [rel 4]\n",
                 "'rel' is only available in 64-bit mode");

    /* ---------------- S4：32 位地址与 0x67（ADR-0023） ---------------- */

    /* bits 16 下的 32 位寻址：地址尺寸前缀 0x67 发在 0x66 之前，
     * 字节逐条取自 NASM 3.02 实测（ADR-0023 §1.1）。 */
    asm_ok("bits 16\ncpu 386\nmov eax, [eax]\n",
           (const unsigned char *)"\x67\x66\x8B\x00", 4);
    asm_ok("bits 16\ncpu 386\nmov eax, [ebx]\n",
           (const unsigned char *)"\x67\x66\x8B\x03", 4);
    asm_ok("bits 16\ncpu 386\nmov eax, [eax+4]\n",
           (const unsigned char *)"\x67\x66\x8B\x40\x04", 5);
    asm_ok("bits 16\ncpu 386\nmov eax, [eax+ecx]\n",
           (const unsigned char *)"\x67\x66\x8B\x04\x08", 5);
    asm_ok("bits 16\ncpu 386\nmov eax, [eax+ecx*4]\n",
           (const unsigned char *)"\x67\x66\x8B\x04\x88", 5);
    /* 无基址的比例变址：SIB base=101 + disp32（SDM 写法）。 */
    asm_ok("bits 16\ncpu 386\nmov eax, [ecx*4]\n",
           (const unsigned char *)"\x67\x66\x8B\x04\x8D\x00\x00\x00\x00", 9);
    /* esp 作基址：SIB 必需（rm=100）。 */
    asm_ok("bits 16\ncpu 386\nmov eax, [esp]\n",
           (const unsigned char *)"\x67\x66\x8B\x04\x24", 5);
    /* ebp 的 mod=00 被 disp32 占用，必须显式写 disp8=0。 */
    asm_ok("bits 16\ncpu 386\nmov eax, [ebp]\n",
           (const unsigned char *)"\x67\x66\x8B\x45\x00", 5);
    asm_ok("bits 16\ncpu 386\nmov eax, [eax+0x1234]\n",
           (const unsigned char *)"\x67\x66\x8B\x80\x34\x12\x00\x00", 8);
    /* 16 位操作数 + 32 位地址：只有 0x67，没有 0x66。 */
    asm_ok("bits 16\ncpu 386\nmov ax, [eax]\n",
           (const unsigned char *)"\x67\x8B\x00", 3);
    asm_ok("bits 16\ncpu 386\nmov byte [eax], 1\n",
           (const unsigned char *)"\x67\xC6\x00\x01", 4);
    asm_ok("bits 16\ncpu 386\nlea eax, [eax+ecx*2]\n",
           (const unsigned char *)"\x67\x66\x8D\x04\x48", 5);
    asm_ok("bits 16\ncpu 386\njmp [eax]\n",
           (const unsigned char *)"\x67\xFF\x20", 3);
    /* [reg*1] 与 [reg] 同义，按基址编（不拖 disp32）。 */
    asm_ok("bits 16\ncpu 386\nmov eax, [eax*1]\n",
           (const unsigned char *)"\x67\x66\x8B\x00", 4);
    /* 段前缀在最前，其次 0x67，再次 0x66（NASM：26 67 66 8B）。 */
    asm_ok("bits 16\ncpu 386\nmov eax, es:[eax]\n",
           (const unsigned char *)"\x26\x67\x66\x8B\x00", 5);
    /* [eax+esp]：esp 换到 base 位（SIB index=100 表示无变址）。 */
    asm_ok("bits 16\ncpu 386\nmov eax, [eax+esp]\n",
           (const unsigned char *)"\x67\x66\x8B\x04\x04", 5);
    asm_ok("bits 16\ncpu 386\nmov eax, [edi+esi*8+0x40]\n",
           (const unsigned char *)"\x67\x66\x8B\x44\xF7\x40", 6);
    /* 手写编码路径也要发段前缀（ADR-0023 §1.2 缺陷 3）。 */
    asm_ok("bits 16\ncpu 386\nsgdt fs:[bx]\n",
           (const unsigned char *)"\x64\x0F\x01\x07", 4);
    asm_ok("bits 16\ncpu 386\nsmsw word [eax]\n",
           (const unsigned char *)"\x67\x0F\x01\x20", 4);
    /* lock 与 0x67 的位次：本仓把语句级前缀放最前（NASM 是 67 F0）。 */
    asm_ok("bits 16\ncpu 386\nlock add dword [eax], 1\n",
           (const unsigned char *)"\xF0\x67\x66\x83\x00\x01", 6);

    /* 16 位寻址不受影响：同一条指令不出现 0x67。 */
    asm_ok("bits 16\nmov ax, [bx]\n", (const unsigned char *)"\x8B\x07", 2);
    asm_ok("bits 16\ncpu 386\nmov eax, [bx]\n",
           (const unsigned char *)"\x66\x8B\x07", 3);
    asm_ok("bits 16\nmov ax, [bp+si+8]\n",
           (const unsigned char *)"\x8B\x42\x08", 3);

    /* bits 64 下的 32 位寻址（长模式默认地址尺寸是 64）。 */
    asm_ok("bits 64\nmov rax, [eax]\n",
           (const unsigned char *)"\x67\x48\x8B\x00", 4);
    asm_ok("bits 64\nmov eax, [ebx+ecx*4]\n",
           (const unsigned char *)"\x67\x8B\x04\x8B", 4);
    asm_ok("bits 64\nmov rax, [eax+0x10]\n",
           (const unsigned char *)"\x67\x48\x8B\x40\x10", 5);
    asm_ok("bits 64\nmov rax, [eax+esp]\n",
           (const unsigned char *)"\x67\x48\x8B\x04\x04", 5);
    /* esp/rsp 作变址：换到 base 位（原来是静默错码 48 8B 04 20）。 */
    asm_ok("bits 64\nmov rax, [rax+rsp]\n",
           (const unsigned char *)"\x48\x8B\x04\x04", 4);
    /* r12 作变址合法（REX.X 给第 4 位），原来被误拒。 */
    asm_ok("bits 64\nmov rax, [rax+r12*2]\n",
           (const unsigned char *)"\x4A\x8B\x04\x60", 4);
    /* [reg*1] 按基址编：48 8B 00，不再拖 disp32。 */
    asm_ok("bits 64\nmov rax, [rax*1]\n",
           (const unsigned char *)"\x48\x8B\x00", 3);
    /* [reg*s]（s∈{2,3,5,9}）改写成 [reg + reg*(s-1)]（ADR-0032 D2）：
     * base 与 index 同寄存器、比例降到 s-1，省掉「无基址 + disp32」的
     * 4 字节。四个 s 的 SIB 分别落在比例 1/2/4/8 上。 */
    asm_ok("bits 64\nmov rax, [rax*2]\n",
           (const unsigned char *)"\x48\x8B\x04\x00", 4);
    asm_ok("bits 64\nmov rax, [rax*3]\n",
           (const unsigned char *)"\x48\x8B\x04\x40", 4);
    asm_ok("bits 64\nmov rax, [rax*5]\n",
           (const unsigned char *)"\x48\x8B\x04\x80", 4);
    asm_ok("bits 64\nmov rax, [rax*9]\n",
           (const unsigned char *)"\x48\x8B\x04\xC0", 4);
    /* 基址是 rbp/r13 时 mod 必须给 disp8=0（mod=00 表示 RIP 相对）。 */
    asm_ok("bits 64\nmov rax, [r13*2]\n",
           (const unsigned char *)"\x4B\x8B\x44\x2D\x00", 5);
    /* r12 作 index 合法（REX.X 补齐第 4 位），X 与 B 同发。 */
    asm_ok("bits 64\nmov rax, [r12*2]\n",
           (const unsigned char *)"\x4B\x8B\x04\x24", 4);
    /* 带位移：改写后走 mod=01 + disp8。 */
    asm_ok("bits 64\nmov rax, [rax*2+8]\n",
           (const unsigned char *)"\x48\x8B\x44\x00\x08", 5);
    /* 32 位地址同理，且不发 0x67。 */
    asm_ok("bits 32\nmov eax, [eax*2]\n",
           (const unsigned char *)"\x8B\x04\x00", 3);
    /* [reg*4]/[reg*8] 本身是合法的单变址编码，不改写。 */
    asm_ok("bits 64\nmov rax, [rax*4]\n",
           (const unsigned char *)"\x48\x8B\x04\x85\x00\x00\x00\x00", 8);
    /* 64 位地址默认，没有 0x67。 */
    asm_ok("bits 64\nmov rax, [rbx]\n",
           (const unsigned char *)"\x48\x8B\x03", 3);

    /* 错误路径：地址尺寸的组合约束 */
    asm_fail_msg("bits 16\nmov ax, [rax]\n",
                 "64-bit address register is not available in 16-bit mode");
    asm_fail_msg("bits 16\ncpu 386\nmov ax, [r8d]\n",
                 "register 'r8d' is not available in 16-bit mode");
    asm_fail_msg("bits 16\ncpu 386\nmov eax, [bx+eax]\n",
                 "address registers in a memory operand must have the same "
                 "size");
    asm_fail_msg("bits 64\nmov rax, [bx]\n",
                 "16-bit addressing is not available in 64-bit mode");
    asm_fail_msg("bits 16\ncpu 386\nmov eax, [esp*2]\n",
                 "rsp/r12 cannot be an index register");
    /* 有基址时 3/5/9 表达不了（一个 base + 一个带比例 index 的上限是
     * base + 8×index），6/7 任何情况下都表达不了（ADR-0032 D2）。 */
    asm_fail_msg("bits 64\nmov rax, [rsp*2]\n",
                 "rsp/r12 cannot be an index register");
    asm_fail_msg("bits 64\nmov rax, [rax+rbx*3]\n",
                 "address scale 3 cannot be encoded with a base register");
    asm_fail_msg("bits 64\nmov rax, [rbx*6]\n",
                 "address scale must be 1, 2, 3, 4, 5, 8 or 9");
    asm_fail_msg("bits 64\nmov rax, [rbx*7]\n",
                 "address scale must be 1, 2, 3, 4, 5, 8 or 9");
    asm_fail_msg("bits 16\ncpu 386\nmov eax, [esp+esp]\n",
                 "esp/rsp cannot appear twice in a memory operand");
    asm_fail_msg("bits 16\nmov ax, [ax]\n",
                 "address register must be bx, bp, si or di");
    /* 32 位地址是 386 起才有的：8086/286 必须拒绝，不能静默发 0x67。 */
    asm_fail_msg("bits 16\ncpu 8086\nmov ax, [eax]\n",
                 "32-bit addressing requires 80386 or later");
    asm_fail_msg("bits 16\ncpu 286\nmov ax, [eax]\n",
                 "32-bit addressing requires 80386 or later");

    /* 错误路径：16 位模式没有 REX / 64 位专属编码 */
    asm_fail_msg("bits 16\nmov al, spl\n", "not available in 16-bit mode");
    asm_fail_msg("bits 16\nmov r8w, ax\n", "not available in 16-bit mode");
    asm_fail_msg("bits 16\nmovsq\n", "64-bit string instruction");
    asm_fail_msg("bits 16\ncdqe\n", "only available in 64-bit mode");
    asm_fail_msg("bits 16\ncqo\n", "only available in 64-bit mode");
    asm_fail_msg("bits 16\nswapgs\n", "only available in 64-bit mode");

    /* 错误路径：段寄存器不是通用寄存器，也不能作地址寄存器 */
    asm_fail_msg("bits 16\nmov ax, [es]\n",
                 "segment registers cannot be used as address registers");

    /* ---------------- S5a：bits 32 模式地基（ADR-0024） ---------------- */

    /* 三个默认值一起变：操作数 32、地址 32、无 REX。字节逐条取自
     * NASM 3.02 `bits 32` + `-f bin` 实测（ADR-0024 §1.1）。 */
    asm_ok("bits 32\nmov eax, ebx\n", (const unsigned char *)"\x89\xD8", 2);
    asm_ok("bits 32\nmov ax, bx\n", (const unsigned char *)"\x66\x89\xD8", 3);
    asm_ok("bits 32\nmov [eax], ax\n",
           (const unsigned char *)"\x66\x89\x00", 3);
    asm_ok("bits 32\nadd eax, 1\n", (const unsigned char *)"\x83\xC0\x01", 3);
    asm_ok("bits 32\ninc eax\n", (const unsigned char *)"\x40", 1);
    asm_ok("bits 32\npush eax\n", (const unsigned char *)"\x50", 1);
    asm_ok("bits 32\nin eax, dx\n", (const unsigned char *)"\xED", 1);
    asm_ok("bits 32\nmov eax, cr0\n",
           (const unsigned char *)"\x0F\x20\xC0", 3);
    asm_ok("bits 32\nsmsw eax\n",
           (const unsigned char *)"\x0F\x01\xE0", 3);
    /* 串指令的宽度同样跟模式默认（movsd 是 32 位、movsw 要 0x66）。 */
    asm_ok("bits 32\nmovsd\n", (const unsigned char *)"\xA5", 1);
    asm_ok("bits 32\nmovsw\n", (const unsigned char *)"\x66\xA5", 2);
    /* 16 位地址在 bits 32 要 0x67；32 位地址是默认值，不发前缀。 */
    asm_ok("bits 32\nmov al, [bx]\n",
           (const unsigned char *)"\x67\x8A\x07", 3);
    asm_ok("bits 32\nmov ax, [bx+si]\n",
           (const unsigned char *)"\x67\x66\x8B\x00", 4);
    asm_ok("bits 32\nmov eax, [eax+ecx*4+8]\n",
           (const unsigned char *)"\x8B\x44\x88\x08", 4);
    asm_ok("bits 32\nmov eax, [esp+4]\n",
           (const unsigned char *)"\x8B\x44\x24\x04", 4);
    /* 段超越在 bits 32 合法（64 位模式才没有）。 */
    asm_ok("bits 32\nmov eax, es:[eax]\n",
           (const unsigned char *)"\x26\x8B\x00", 3);
    asm_ok("bits 32\nmov eax, fs:[eax+4]\n",
           (const unsigned char *)"\x64\x8B\x40\x04", 4);
    /* push imm 的立即数宽度 = 模式默认操作数尺寸（68 id）。 */
    asm_ok("bits 32\npush 1\n", (const unsigned char *)"\x6A\x01", 2);
    asm_ok("bits 32\npush 0x1234\n",
           (const unsigned char *)"\x68\x34\x12\x00\x00", 5);
    asm_ok("bits 32\npush 0xFFFF\n",
           (const unsigned char *)"\x68\xFF\xFF\x00\x00", 5);
    /* pusha/popa 压的是默认宽度（与 pushf 同一口径）；pushad 同字节。 */
    asm_ok("bits 32\npusha\n", (const unsigned char *)"\x60", 1);
    asm_ok("bits 32\npopa\n", (const unsigned char *)"\x61", 1);
    asm_ok("bits 32\npushad\n", (const unsigned char *)"\x60", 1);
    asm_ok("bits 16\npusha\n", (const unsigned char *)"\x60", 1);
    asm_ok("bits 32\npush fs\n", (const unsigned char *)"\x0F\xA0", 2);
    /* LES/LDS 的 32 位目的寄存器形式（64 位模式里 C4/C5 是 VEX）。 */
    asm_ok("bits 32\nles eax, [eax]\n",
           (const unsigned char *)"\xC4\x00", 2);
    asm_ok("bits 32\nlds eax, [eax]\n",
           (const unsigned char *)"\xC5\x00", 2);
    asm_ok("bits 32\nles ax, [eax]\n",
           (const unsigned char *)"\x66\xC4\x00", 3);
    asm_ok("bits 16\nles eax, [bx]\n",
           (const unsigned char *)"\x66\xC4\x07", 3);

    /* jcxz 一族的计数寄存器由**助记符**固定（ADR-0024 D5）：地址尺寸
     * 与模式默认值不一致时发 0x67，64 位模式只有 64/32 两种地址尺寸。 */
    asm_ok("bits 32\njecxz l\nnop\nl:\n",
           (const unsigned char *)"\xE3\x01\x90", 3);
    asm_ok("bits 32\njcxz l\nnop\nl:\n",
           (const unsigned char *)"\x67\xE3\x01\x90", 4);
    asm_ok("bits 16\njecxz l\nnop\nl:\n",
           (const unsigned char *)"\x67\xE3\x01\x90", 4);
    asm_ok("bits 64\njecxz l\nnop\nl:\n",
           (const unsigned char *)"\x67\xE3\x01\x90", 4);
    asm_ok("bits 64\njrcxz l\nnop\nl:\n",
           (const unsigned char *)"\xE3\x01\x90", 3);
    /* loop 一族数默认尺寸的寄存器，不带前缀。 */
    asm_ok("bits 32\nloop l\nnop\nl:\n",
           (const unsigned char *)"\xE2\x01\x90", 3);
    asm_fail_msg("bits 64\njcxz l\nl:\n",
                 "instruction 'jcxz' is not available in 64-bit mode");
    asm_fail_msg("bits 32\njrcxz l\nl:\n",
                 "instruction 'jrcxz' is only available in 64-bit mode");
    asm_fail_msg("bits 16\njrcxz l\nl:\n",
                 "instruction 'jrcxz' is only available in 64-bit mode");

    /* 回归：bits 16 与 bits 64 的 push imm / pusha 字节零变化。 */
    asm_ok("bits 16\npush 0x1234\n",
           (const unsigned char *)"\x68\x34\x12", 3);
    asm_ok("bits 64\npush 0x1234\n",
           (const unsigned char *)"\x68\x34\x12\x00\x00", 5);
    asm_ok("bits 16\njcxz l\nnop\nl:\n",
           (const unsigned char *)"\xE3\x01\x90", 3);
    asm_ok("bits 64\njrcxz l\nnop\nl:\n",
           (const unsigned char *)"\xE3\x01\x90", 3);

    /* 错误路径：32 位模式没有 64 位操作数、REX 寄存器与 RIP 相对 */
    asm_fail_msg("bits 32\nmov rax, rbx\n",
                 "64-bit operand is not available in 32-bit mode");
    asm_fail_msg("bits 32\nmov r8d, eax\n",
                 "register 'r8d' is not available in 32-bit mode");
    asm_fail_msg("bits 32\nmov rax, [rel 4]\n",
                 "'rel' is only available in 64-bit mode");
    asm_fail_msg("bits 32\nmovsq\n",
                 "64-bit string instruction 'movsq' is not available in "
                 "32-bit mode");
    asm_fail_msg("bits 32\nmov ax, [rax]\n",
                 "64-bit address register is not available in 32-bit mode");
    /* BUG-021：唯一形式被模式门控排除时不能静默零字节输出（原来
     * `bits 64` 的两条只发出一句 `67`/什么都不发且 rc=0）。 */
    asm_fail_msg("bits 64\nles ax, [rax]\n",
                 "instruction 'les' is not available in 64-bit mode");
    asm_fail_msg("bits 64\nlds ax, [rax]\n",
                 "instruction 'lds' is not available in 64-bit mode");
    /* bits 32 与 bits 16 一样只支持 flat binary（ADR-0024 D1）。 */
    {
        SBuf lst;
        CHECK(!asm_listing("bits 32\nmov eax, ebx\n", LANG_FMT_ELF64, &lst,
                           NULL));
        sbuf_free(&lst);
        CHECK(!asm_listing("bits 32\n", LANG_FMT_ELF64, &lst, NULL));
        sbuf_free(&lst);
    }

    /* ---------------- 80286 系统指令族：LAR/LSL/ARPL（ADR-0026 / TC-027） ----------------
     * 同族的另外 13 条（SLDT/STR/LLDT/LTR/VERR/VERW/SMSW/LMSW 与
     * SGDT/SIDT/LGDT/LIDT/INVLPG）由手写编码器承担（ADR-0011），本段
     * 只覆盖新走数据表的三条。字节取自 NASM 3.02 三模式实测；三处刻意
     * 偏离（r64 目的发 REX.W、源必须 16 位、`dword` 源报错）见 ADR-0026 D4。 */

    /* LAR：宽度由目的寄存器定，源恒 r/m16（`rm16s`——宽度词可省、
     * 且不参与共享宽度，故 `lar eax, word [eax]` 与 `lar eax, [eax]` 同字节）。 */
    asm_ok("bits 16\nlar ax, bx\n", (const unsigned char *)"\x0F\x02\xC3", 3);
    asm_ok("bits 32\nlar ax, bx\n",
           (const unsigned char *)"\x66\x0F\x02\xC3", 4);
    asm_ok("bits 64\nlar ax, bx\n",
           (const unsigned char *)"\x66\x0F\x02\xC3", 4);
    asm_ok("bits 32\nlar eax, bx\n",
           (const unsigned char *)"\x0F\x02\xC3", 3);
    /* r64 目的：SDM 的 LAR r64, r/m16 要 REX.W（NASM 3.02 漏发）。 */
    asm_ok("bits 64\nlar rax, bx\n",
           (const unsigned char *)"\x48\x0F\x02\xC3", 4);
    asm_ok("bits 16\nlar ax, word [bx]\n",
           (const unsigned char *)"\x0F\x02\x07", 3);
    asm_ok("bits 32\nlar eax, [eax]\n",
           (const unsigned char *)"\x0F\x02\x00", 3);
    asm_ok("bits 32\nlar eax, word [eax]\n",
           (const unsigned char *)"\x0F\x02\x00", 3);
    asm_ok("bits 64\nlar rax, word [rax]\n",
           (const unsigned char *)"\x48\x0F\x02\x00", 4);
    asm_ok("bits 16\nlsl ax, bx\n", (const unsigned char *)"\x0F\x03\xC3", 3);
    asm_ok("bits 32\nlsl eax, [eax]\n",
           (const unsigned char *)"\x0F\x03\x00", 3);
    /* 源恒 16 位：`dword` 源与 32 位寄存器源都拒（NASM 静默按 r/m16 编码）。 */
    asm_fail("bits 32\nlar eax, dword [eax]\n");
    asm_fail("bits 32\nlar ax, byte [bx]\n");
    asm_fail_msg("bits 32\nlar eax, ebx\n",
                 "operand 2 of 'lar' must be a 16-bit general register");
    asm_fail_msg("bits 64\nlsl rax, rbx\n",
                 "operand 2 of 'lsl' must be a 16-bit general register");

    /* ARPL：恒 16 位、恒不发 66；63 在长模式是 MOVSXD（N64）。 */
    asm_ok("bits 16\narpl bx, cx\n", (const unsigned char *)"\x63\xCB", 2);
    asm_ok("bits 32\narpl bx, cx\n", (const unsigned char *)"\x63\xCB", 2);
    asm_ok("bits 16\narpl word [bx], cx\n",
           (const unsigned char *)"\x63\x0F", 2);
    asm_ok("bits 32\narpl word [bx], cx\n",
           (const unsigned char *)"\x67\x63\x0F", 3);
    asm_ok("bits 32\narpl [eax], cx\n",
           (const unsigned char *)"\x63\x08", 2);
    asm_fail_msg("bits 64\narpl bx, cx\n",
                 "instruction 'arpl' is not available in 64-bit mode");
    asm_fail("bits 32\narpl dword [bx], cx\n");
    asm_fail_msg("bits 32\narpl ax, ecx\n",
                 "operand 2 of 'arpl' must be a 16-bit general register");

    /* CPU 门控：8086 上 0F 前缀根本不存在；invlpg 属 80386（手写路径，
     * 顺带钉住两个路径的门控文案一致）。 */
    asm_fail_msg("bits 16\ncpu 8086\nlar ax, bx\n", "requires 80286");
    asm_fail_msg("bits 16\ncpu 8086\narpl bx, cx\n", "requires 80286");
    asm_fail_msg("bits 16\ncpu 286\nlar eax, bx\n", "requires 80386");
    asm_fail_msg("bits 16\ncpu 286\ninvlpg [bx]\n", "requires i386");

    /* ---------------- 短形式与立即数宽度择优（ADR-0025 / TC-026） ----------------
     * 字节全部取自 NASM 3.02 的 bits 16/32/64 实测。三类根因见 ADR-0025 §1：
     * ①短形式被 B16 过度限定（D1）、②ibs 只认 -128..127（D2）、
     * ③push 的 68 靠三行模式旗标互斥（D3）。 */

    /* 累加器短形式：04/05 与 A8/A9 三个模式都可用。 */
    asm_ok("bits 32\nadd al, 1\n", (const unsigned char *)"\x04\x01", 2);
    asm_ok("bits 32\nadd ax, 0x1234\n",
           (const unsigned char *)"\x66\x05\x34\x12", 4);
    asm_ok("bits 32\ntest al, 1\n", (const unsigned char *)"\xA8\x01", 2);
    asm_ok("bits 32\ntest ax, 0x1234\n",
           (const unsigned char *)"\x66\xA9\x34\x12", 4);
    /* bits 16 的既有字节不变（这两行本来就该走短形式）。 */
    asm_ok("bits 16\nadd al, 0x12\n", (const unsigned char *)"\x04\x12", 2);
    asm_ok("bits 16\ntest al, 0x12\n", (const unsigned char *)"\xA8\x12", 2);

    /* inc/dec 的 40+r：bits 32 可用（`66 40`），长模式回落 FF /0
     * （`40` 是 REX 前缀，数据行用 N64 而不是删掉旗标）。 */
    asm_ok("bits 32\ninc ax\n", (const unsigned char *)"\x66\x40", 2);
    asm_ok("bits 32\ndec ax\n", (const unsigned char *)"\x66\x48", 2);
    asm_ok("bits 32\ninc eax\n", (const unsigned char *)"\x40", 1);
    asm_ok("bits 16\ninc eax\n", (const unsigned char *)"\x66\x40", 2);
    asm_ok("bits 64\ninc ax\n", (const unsigned char *)"\x66\xFF\xC0", 3);
    asm_ok("bits 64\ninc eax\n", (const unsigned char *)"\xFF\xC0", 2);

    /* xchg 的 90+r：bits 16 是 90，32/64 是 66 9x。 */
    asm_ok("bits 16\nxchg ax, ax\n", (const unsigned char *)"\x90", 1);
    asm_ok("bits 32\nxchg ax, ax\n", (const unsigned char *)"\x66\x90", 2);
    asm_ok("bits 32\nxchg ax, cx\n", (const unsigned char *)"\x66\x91", 2);
    asm_ok("bits 64\nxchg ax, cx\n", (const unsigned char *)"\x66\x91", 2);

    /* 移位的隐式 1（D0/D1）：D0 是 8 位、D1 的宽度随模式。 */
    asm_ok("bits 32\nshl al, 1\n", (const unsigned char *)"\xD0\xE0", 2);
    asm_ok("bits 16\nshl ax, 1\n", (const unsigned char *)"\xD1\xE0", 2);
    asm_ok("bits 32\nshl ax, 1\n",
           (const unsigned char *)"\x66\xD1\xE0", 3);
    asm_ok("bits 32\nshl eax, 1\n", (const unsigned char *)"\xD1\xE0", 2);
    asm_ok("bits 64\nshl rax, 1\n",
           (const unsigned char *)"\x48\xD1\xE0", 3);
    /* 计数不是 1 时仍走 C0/C1 的 imm8 形式。 */
    asm_ok("bits 32\nshl eax, 2\n",
           (const unsigned char *)"\xC1\xE0\x02", 3);

    /* push 的立即数：imm8 符号扩展能还原就走 6A（`0xFFFF` = -1、
     * `0xFF80` = -128），否则 68 + 模式宽度。 */
    asm_ok("bits 16\npush 0xFFFF\n", (const unsigned char *)"\x6A\xFF", 2);
    asm_ok("bits 16\npush 0xFF80\n", (const unsigned char *)"\x6A\x80", 2);
    asm_ok("bits 16\npush 0x80\n",
           (const unsigned char *)"\x68\x80\x00", 3);
    asm_ok("bits 32\npush 0xFFFFFFFF\n",
           (const unsigned char *)"\x6A\xFF", 2);
    asm_ok("bits 64\npush 0xFFFFFFFF\n",
           (const unsigned char *)"\x6A\xFF", 2);
    asm_ok("bits 64\npush 0x80000000\n",
           (const unsigned char *)"\x68\x00\x00\x00\x80", 5);
    asm_ok("bits 32\npush 0x12345678\n",
           (const unsigned char *)"\x68\x78\x56\x34\x12", 5);
    /* 68 的宽度随模式：bits 16 两字节、bits 32/64 四字节。 */
    asm_ok("bits 16\npush 0x1234\n",
           (const unsigned char *)"\x68\x34\x12", 3);
    asm_ok("bits 32\npush 0x1234\n",
           (const unsigned char *)"\x68\x34\x12\x00\x00", 5);
    asm_ok("bits 64\npush 0x1234\n",
           (const unsigned char *)"\x68\x34\x12\x00\x00", 5);

    /* 超宽立即数仍报错：NASM 静默截断（`push 0x10000` → `6A 00`），
     * tatum 拒绝——ADR-0010 的既有判据，不因放宽 imm8 值域而松动。 */
    asm_fail("bits 16\npush 0x10000\n");
    asm_fail("bits 16\npush 0x12345678\n");

    /* `83` 的 ibs 与 `6B` 的 imul 走同一判据（D2）。 */
    asm_ok("bits 16\nadd ax, 0xFFFF\n",
           (const unsigned char *)"\x83\xC0\xFF", 3);
    asm_ok("bits 32\nadd ax, 0xFFFF\n",
           (const unsigned char *)"\x66\x83\xC0\xFF", 4);
    asm_ok("bits 16\nadd ax, 0x1234\n",
           (const unsigned char *)"\x05\x34\x12", 3);
    asm_ok("bits 16\nimul ax, bx, 0xFF80\n",
           (const unsigned char *)"\x6B\xC3\x80", 3);

    /* ---------------- S5b：bits 32 边角（ADR-0024 §8） ---------------- */

    /* moffs：偏移宽度随模式（bits 16 两字节、bits 32 四字节）。字节全部
     * 取自 NASM 3.02 `bits 32` 实测。0x66 由 want_size_prefix 决定，
     * `o32` 前缀已从数据行移除。 */
    asm_ok("bits 32\nmov eax, [0x1234]\n",
           (const unsigned char *)"\xA1\x34\x12\x00\x00", 5);
    asm_ok("bits 32\nmov ax, [0x1234]\n",
           (const unsigned char *)"\x66\xA1\x34\x12\x00\x00", 6);
    asm_ok("bits 32\nmov al, [0x1234]\n",
           (const unsigned char *)"\xA0\x34\x12\x00\x00", 5);
    asm_ok("bits 32\nmov [0x1234], eax\n",
           (const unsigned char *)"\xA3\x34\x12\x00\x00", 5);
    asm_ok("bits 32\nmov [0x1234], ax\n",
           (const unsigned char *)"\x66\xA3\x34\x12\x00\x00", 6);
    /* 段超越前缀发在 moffs 最前（`26` 在 `A3` 之前）。 */
    asm_ok("bits 32\nmov es:[0x1234], eax\n",
           (const unsigned char *)"\x26\xA3\x34\x12\x00\x00", 6);
    /* 长模式不走 A0–A3（n64 在匹配阶段排除）：回落 ModRM，字节不变。 */
    asm_ok("bits 64\nmov eax, [0x1234]\n",
           (const unsigned char *)"\x8B\x04\x25\x34\x12\x00\x00", 7);

    /* 远指针：偏移宽度随模式，段恒两字节，仍是「偏移在前、段在后」。 */
    asm_ok("bits 32\njmp 0x1234:0x56789ABC\n",
           (const unsigned char *)"\xEA\xBC\x9A\x78\x56\x34\x12", 7);
    asm_ok("bits 32\ncall 0x1234:0x56789ABC\n",
           (const unsigned char *)"\x9A\xBC\x9A\x78\x56\x34\x12", 7);
    asm_ok("bits 32\njmp 0xFFFF:0xFFFFFFFF\n",
           (const unsigned char *)"\xEA\xFF\xFF\xFF\xFF\xFF\xFF", 7);
    asm_fail_msg("bits 32\njmp 0x1234:0x100000000\n",
                 "far pointer offset out of 32-bit range");

    /* 远间接 m16:N：宽度随模式，显式宽度可覆盖。 */
    asm_ok("bits 32\njmp far [eax]\n",
           (const unsigned char *)"\xFF\x28", 2);
    asm_ok("bits 32\ncall far [eax]\n",
           (const unsigned char *)"\xFF\x18", 2);
    asm_ok("bits 32\njmp far word [eax]\n",
           (const unsigned char *)"\x66\xFF\x28", 3);
    asm_ok("bits 32\njmp far dword [eax]\n",
           (const unsigned char *)"\xFF\x28", 2);
    /* 长模式：缺省是 m16:64（`REX.W` + FF /5）；显式 dword 不发 REX.W，
     * 与 NASM 一致（SDM 无 m16:32 的 64 位形式，但编码字节相同）。 */
    asm_ok("bits 64\njmp far [rax]\n",
           (const unsigned char *)"\x48\xFF\x28", 3);
    asm_ok("bits 64\njmp far qword [rax]\n",
           (const unsigned char *)"\x48\xFF\x28", 3);
    asm_ok("bits 64\njmp far dword [rax]\n",
           (const unsigned char *)"\xFF\x28", 2);
    asm_ok("bits 64\ncall far [rax]\n",
           (const unsigned char *)"\x48\xFF\x18", 3);
    asm_fail_msg("bits 16\njmp far qword [bx]\n",
                 "far pointer operand 'qword' requires 64-bit mode");
    asm_fail_msg("bits 32\ncall far qword [eax]\n",
                 "far pointer operand 'qword' requires 64-bit mode");
    /* 清单的地址列宽按**文件末尾位宽**取：`bits 32` 是 8 位十六进制
     * （16 位是 4 位、64 位也是 8 位），复核结论见 ADR-0024 §8.4。 */
    {
        SBuf        lst;
        const char *t;
        const char *l;

        CHECK(asm_listing("bits 32\nmov eax, ebx\n", LANG_FMT_BIN, &lst,
                          NULL));
        t = lst.data ? lst.data : "";
        l = list_nth_line(t, 2);
        CHECK(l && strncmp(l, "    1  00000000", 15) == 0);
        CHECK(line_ends_with(l, "bits 32"));
        l = list_nth_line(t, 4);
        CHECK(l && strncmp(l, "    2  00000000  89 D8", 22) == 0);
        sbuf_free(&lst);
    }

    /* ---------------- G2：16 位段超越前缀与远指针（ADR-0009） ---------------- */

    /* 段超越：段前缀发在指令最前（26=es、2E=cs、36=ss、3E=ds），
     * 字节取自 ADR-0009 §6 的 NASM 3.02 实测表。 */
    asm_ok("bits 16\nmov ax, es:[bx]\n",
           (const unsigned char *)"\x26\x8B\x07", 3);
    asm_ok("bits 16\nmov ax, cs:[si]\n",
           (const unsigned char *)"\x2E\x8B\x04", 3);
    asm_ok("bits 16\nmov ax, ss:[bp]\n",
           (const unsigned char *)"\x36\x8B\x46\x00", 4);
    asm_ok("bits 16\nmov ax, ds:[di]\n",
           (const unsigned char *)"\x3E\x8B\x05", 3);
    asm_ok("bits 16\nmov ax, es:[bx+si+4]\n",
           (const unsigned char *)"\x26\x8B\x40\x04", 4);
    asm_ok("bits 16\nmov ax, ds:[bp]\n",
           (const unsigned char *)"\x3E\x8B\x46\x00", 4);
    /* `ds:` 与默认段相同，也照样显式发前缀（与 NASM 一致）。 */
    asm_ok("bits 16\nmov byte es:[bx], 1\n",
           (const unsigned char *)"\x26\xC6\x07\x01", 4);

    /* 远指针立即跳转：源码 <seg>:<off>，编码 off16 在前。 */
    asm_ok("bits 16\njmp 0x1234:0x5678\n",
           (const unsigned char *)"\xEA\x78\x56\x34\x12", 5);
    asm_ok("bits 16\njmp far 0x1234:0x5678\n",
           (const unsigned char *)"\xEA\x78\x56\x34\x12", 5);
    asm_ok("bits 16\ncall 0x1234:0x5678\n",
           (const unsigned char *)"\x9A\x78\x56\x34\x12", 5);
    asm_ok("bits 16\ncall 0xFFFF:0xFFFF\n",
           (const unsigned char *)"\x9A\xFF\xFF\xFF\xFF", 5);

    /* 远间接跳转（FF /5、FF /3）与远指针装载（C4、C5）。 */
    asm_ok("bits 16\njmp far [bx]\n", (const unsigned char *)"\xFF\x2F", 2);
    asm_ok("bits 16\ncall far [bx]\n", (const unsigned char *)"\xFF\x1F", 2);
    asm_ok("bits 16\njmp far es:[bx+si+8]\n",
           (const unsigned char *)"\x26\xFF\x68\x08", 4);
    asm_ok("bits 16\nles ax, [bx]\n", (const unsigned char *)"\xC4\x07", 2);
    asm_ok("bits 16\nlds ax, [bx]\n", (const unsigned char *)"\xC5\x07", 2);
    asm_ok("bits 16\nles dx, es:[di+0x10]\n",
           (const unsigned char *)"\x26\xC4\x55\x10", 4);
    asm_ok("bits 16\nlds si, [bp+4]\n",
           (const unsigned char *)"\xC5\x76\x04", 3);
    /* `les`/`lds` 的 far 是冗余修饰符（NASM 同样接受并忽略）。 */
    asm_ok("bits 16\nles ax, far [bx]\n", (const unsigned char *)"\xC4\x07", 2);
    /* 远指针在 16 位下只有 m16:16 一种，`word` 是冗余前缀：既能写
     * `far word [bx]` 也能写 `far [bx]`，两者都必须是 far 编码（FF /5、
     * FF /3、C4/C5），绝不能因宽度前缀落到近间接的 FF /4、FF /2 上。 */
    asm_ok("bits 16\njmp far word [bx]\n",
           (const unsigned char *)"\xFF\x2F", 2);
    asm_ok("bits 16\ncall far word [bx]\n",
           (const unsigned char *)"\xFF\x1F", 2);
    asm_ok("bits 16\nles ax, far word [bx]\n",
           (const unsigned char *)"\xC4\x07", 2);
    /* 远指针的宽度随模式（S5b）：`dword` 在 16 位模式是 m16:32，
     * 发 `66 FF 2F`（NASM 3.02 同）。 */
    asm_ok("bits 16\njmp far dword [bx]\n",
           (const unsigned char *)"\x66\xFF\x2F", 3);

    /* 段超越与既有段寄存器操作数互不影响：`mov ax, es` 仍是 8C C0。 */
    asm_ok("bits 16\nmov ax, es\n", (const unsigned char *)"\x8C\xC0", 2);

    /* 8086 边界：远指针与远间接都是 8086 指令，cpu 8086 下必须放行。 */
    asm_ok("bits 16\ncpu 8086\njmp 0x1234:0x5678\n",
           (const unsigned char *)"\xEA\x78\x56\x34\x12", 5);
    asm_ok("bits 16\ncpu 8086\nles ax, [bx]\n",
           (const unsigned char *)"\xC4\x07", 2);

    /* 错误路径：段超越的位置与模式 */
    asm_fail_msg("bits 16\nmov ax, [es:bx]\n",
                 "segment override must be written outside the brackets");
    asm_fail_msg("bits 16\nmov ax, es:0x10\n",
                 "segment override requires a memory operand");
    asm_fail_msg("bits 16\nmov es:[bx], ds:[si]\n",
                 "at most one segment override is allowed per instruction");
    /* 64 位模式只认 fs/gs（ADR-0031 D5）；其余四个报「无效果」 */
    asm_fail_msg("bits 64\nmov ax, es:[bx]\n",
                 "has no effect in 64-bit mode");
    asm_fail_msg("bits 64\nmov rax, ds:[rbx]\n",
                 "has no effect in 64-bit mode");
    /* fs/gs 在长模式是合法段超越（TLS / per-CPU 的唯一写法） */
    asm_ok("bits 64\nmov rax, fs:[0x28]\n",
           (const unsigned char *)"\x64\x48\x8B\x04\x25\x28\x00\x00\x00", 9);
    asm_ok("bits 64\nmov rax, gs:[rbx]\n",
           (const unsigned char *)"\x65\x48\x8B\x03", 4);
    asm_ok("bits 64\nmov eax, fs:[0]\n",
           (const unsigned char *)"\x64\x8B\x04\x25\x00\x00\x00\x00", 8);
    /* 前缀语句形式明确不支持（ADR-0009 §3） */
    asm_fail("bits 16\nes mov ax, bx\n");

    /* 错误路径：远指针的值域、模式与 far 修饰符的作用域 */
    asm_fail_msg("bits 16\njmp 0x10000:0x10\n",
                 "far pointer segment out of 16-bit range");
    asm_fail_msg("bits 16\njmp 0x10:0x10000\n",
                 "far pointer offset out of 16-bit range");
    asm_fail_msg("bits 64\njmp 0x1234:0x5678\n",
                 "far pointer is not available in 64-bit mode");

    /* ---------------- 远指针的符号求值（ADR-0027 / TC-028） ----------------
     * 偏移侧接受含符号的常量表达式，求值为**绝对地址**（org 参与），与
     * moffs/[disp] 同口径、与 NASM 3.02 同字节；段侧仍必须是常量（标签值
     * 是地址、不是选择子，ADR-0027 D2 的刻意偏离）。偏移宽度只随模式
     * （2/4 字节）、与值无关 → 两趟定长，值域在发射期判（D4）。 */
    asm_ok("bits 16\norg 0x7C00\njmp 0x1000:target\ntarget:\nnop\n",
           (const unsigned char *)"\xEA\x05\x7C\x00\x10\x90", 6);
    asm_ok("bits 16\norg 0x7C00\ncall 0x1000:target\ntarget:\nnop\n",
           (const unsigned char *)"\x9A\x05\x7C\x00\x10\x90", 6);
    asm_ok("bits 16\norg 0x7C00\njmp 0x1000:target+4\ntarget:\nnop\n",
           (const unsigned char *)"\xEA\x09\x7C\x00\x10\x90", 6);
    /* 无 org：符号值就是节内偏移。 */
    asm_ok("bits 16\njmp 0x1000:target\ntarget:\nnop\n",
           (const unsigned char *)"\xEA\x05\x00\x00\x10\x90", 6);
    /* bits 32 的偏移 4 字节（ADR-0024 §8.2）。 */
    asm_ok("bits 32\norg 0x10000\njmp 0x1000:target\ntarget:\nnop\n",
           (const unsigned char *)"\xEA\x07\x00\x01\x00\x00\x10\x90", 8);
    /* 段侧写符号：标签值是地址，差一个 /16 折算，拒绝（NASM 会编出字节）。 */
    asm_fail_msg("bits 16\nfar_sym:\njmp far_sym:0x10\n",
                 "far pointer segment must be a constant");
    /* 符号越界在第二趟报（org 把 target 推到 16 位之外）。 */
    asm_fail_msg("bits 16\norg 0x10000\njmp 0x1000:target\ntarget:\nnop\n",
                 "far pointer offset out of 16-bit range");
    asm_fail_msg("bits 16\njmp 0x1000:nosuch\n", "undefined symbol");
    asm_fail_msg("bits 16\njmp far ax\n",
                 "'far' requires a memory operand");
    asm_fail_msg("bits 16\nles ax, byte [bx]\n", "operand size mismatch");

    /* ---------------- 16 位近间接 jmp/call（FF /4、FF /2，TC-006） ---------------- */

    /* 寄存器形式：FF /4、FF /2 的 mod=11 形态。 */
    asm_ok("bits 16\njmp ax\n", (const unsigned char *)"\xFF\xE0", 2);
    asm_ok("bits 16\ncall ax\n", (const unsigned char *)"\xFF\xD0", 2);
    asm_ok("bits 16\njmp bx\n", (const unsigned char *)"\xFF\xE3", 2);
    asm_ok("bits 16\njmp si\n", (const unsigned char *)"\xFF\xE6", 2);
    asm_ok("bits 16\ncall bp\n", (const unsigned char *)"\xFF\xD5", 2);
    /* 内存形式：裸写法按 16 位默认宽度编码，写 word 等价——且绝不能
     * 静默落成 far 的 FF /5（2F）或 FF /3（1F）。 */
    asm_ok("bits 16\njmp [bx]\n", (const unsigned char *)"\xFF\x27", 2);
    asm_ok("bits 16\ncall [bx]\n", (const unsigned char *)"\xFF\x17", 2);
    asm_ok("bits 16\njmp word [bx]\n", (const unsigned char *)"\xFF\x27", 2);
    asm_ok("bits 16\ncall word [bx]\n", (const unsigned char *)"\xFF\x17", 2);
    asm_ok("bits 16\njmp [bx+si+4]\n",
           (const unsigned char *)"\xFF\x60\x04", 3);
    asm_ok("bits 16\njmp es:[bx]\n",
           (const unsigned char *)"\x26\xFF\x27", 3);
    asm_ok("bits 16\ncall ss:[bp]\n",
           (const unsigned char *)"\x36\xFF\x56\x00", 4);
    asm_ok("bits 16\njmp [0x1234]\n",
           (const unsigned char *)"\xFF\x26\x34\x12", 4);
    /* FF /4、FF /2 是 8086 指令：cpu 8086 下必须放行。 */
    asm_ok("bits 16\ncpu 8086\njmp [bx]\n",
           (const unsigned char *)"\xFF\x27", 2);
    asm_ok("bits 16\ncpu 8086\ncall ax\n",
           (const unsigned char *)"\xFF\xD0", 2);
    /* 64 位近间接字节零变化：新行带 B16，bits 64 下不可选。 */
    asm_ok("bits 64\njmp rax\n", (const unsigned char *)"\xFF\xE0", 2);
    asm_ok("bits 64\ncall rax\n", (const unsigned char *)"\xFF\xD0", 2);
    asm_ok("bits 64\njmp [rax]\n", (const unsigned char *)"\xFF\x20", 2);
    asm_ok("bits 64\ncall [rax]\n", (const unsigned char *)"\xFF\x10", 2);
    asm_ok("bits 64\njmp qword [rax+8]\n",
           (const unsigned char *)"\xFF\x60\x08", 3);
    /* 32 位近间接（`jmp eax`、`jmp dword [bx]`）自 ADR-0020 起在 bits 16
     * 可用（0x66 + FF /4），故这里由负例改为正例；64 位仍无 r/m16 近分支
     * （SDM 只给 r/m64）。 */
    asm_ok("bits 16\njmp eax\n",
           (const unsigned char *)"\x66\xFF\xE0", 3);
    asm_ok("bits 16\ncall dword [bx]\n",
           (const unsigned char *)"\x66\xFF\x17", 3);
    asm_fail("bits 64\njmp word [rax]\n");
    asm_fail_msg("bits 16\njmp far ax\n",
                 "'far' requires a memory operand");


    /* ---------------- 16 位 push/pop 裸内存（BUG-013 / TC-007） ---------------- */

    /* 操作数宽度由模式给（16 位），不写宽度前缀也不发射 0x66。 */
    asm_ok("bits 16\npush [bx]\n", (const unsigned char *)"\xFF\x37", 2);
    asm_ok("bits 16\npop [bx]\n", (const unsigned char *)"\x8F\x07", 2);
    asm_ok("bits 16\npush [0x1234]\n",
           (const unsigned char *)"\xFF\x36\x34\x12", 4);
    asm_ok("bits 16\npop [0x1234]\n",
           (const unsigned char *)"\x8F\x06\x34\x12", 4);
    asm_ok("bits 16\npush [bx+si+4]\n",
           (const unsigned char *)"\xFF\x70\x04", 3);
    asm_ok("bits 16\npush es:[bx]\n",
           (const unsigned char *)"\x26\xFF\x37", 3);
    asm_ok("bits 16\npop ss:[bp]\n",
           (const unsigned char *)"\x36\x8F\x46\x00", 4);
    asm_ok("bits 16\npush [bp+di]\n", (const unsigned char *)"\xFF\x33", 2);
    asm_ok("bits 16\npop [di]\n", (const unsigned char *)"\x8F\x05", 2);
    /* 显式 word 与裸写法同字节（都命中 B16 的 m16 行）。 */
    asm_ok("bits 16\npush word [bx]\n", (const unsigned char *)"\xFF\x37", 2);
    asm_ok("bits 16\npop word [bx]\n", (const unsigned char *)"\x8F\x07", 2);
    /* FF /6、8F /0 自 8086 起可用：cpu 8086 下必须放行。 */
    asm_ok("bits 16\ncpu 8086\npush [bx]\n",
           (const unsigned char *)"\xFF\x37", 2);
    asm_ok("bits 16\ncpu 8086\npop [bx]\n",
           (const unsigned char *)"\x8F\x07", 2);
    /* 16 位既有写法零变化：寄存器、立即数、段寄存器。 */
    asm_ok("bits 16\npush ax\n", (const unsigned char *)"\x50", 1);
    asm_ok("bits 16\npop ax\n", (const unsigned char *)"\x58", 1);
    asm_ok("bits 16\npush 0x12\n", (const unsigned char *)"\x6A\x12", 2);
    asm_ok("bits 16\npush es\n", (const unsigned char *)"\x06", 1);
    /* 64 位字节零变化：m64 行加 B64、m16 行保留给显式 word。 */
    asm_ok("bits 64\npush rax\n", (const unsigned char *)"\x50", 1);
    asm_ok("bits 64\npush [rax]\n", (const unsigned char *)"\xFF\x30", 2);
    asm_ok("bits 64\npush word [rax]\n",
           (const unsigned char *)"\x66\xFF\x30", 3);
    asm_ok("bits 64\npush qword [rax]\n",
           (const unsigned char *)"\xFF\x30", 2);
    asm_ok("bits 64\npop [rax]\n", (const unsigned char *)"\x8F\x00", 2);
    asm_ok("bits 64\npop word [rax]\n",
           (const unsigned char *)"\x66\x8F\x00", 3);
    asm_ok("bits 64\npush qword [rax+8]\n",
           (const unsigned char *)"\xFF\x70\x08", 3);
    /* 32 位内存目的自 ADR-0020 起可用（`66 FF /6`）；qword 在 bits 16、
     * byte 在任何模式都没有该形式。 */
    asm_ok("bits 16\npush dword [bx]\n",
           (const unsigned char *)"\x66\xFF\x37", 3);
    asm_ok("bits 16\npop dword [bx]\n",
           (const unsigned char *)"\x66\x8F\x07", 3);
    asm_fail("bits 16\npush qword [bx]\n");
    asm_fail("bits 16\npush byte [bx]\n");
    asm_fail("bits 16\npop byte [bx]\n");


    /* ---------------- 8086 短编码形式与别名（ADR-0012 / TC-009） ----------------
     * 期望字节取自 NASM 3.02，再用 iced-x86 按 16 位反汇编复核。
     * 全部是 8086 原生编码，不需要额外的 cpu 门控。 */

    /* moffs：A0–A3 是「操作码 + 16 位偏移」，比 88/8A/89/8B 少一个字节。
     * 只接受无基址/无变址的绝对地址；偏移可以是常量或符号。 */
    asm_ok("bits 16\nmov al, [0x1234]\n",
           (const unsigned char *)"\xA0\x34\x12", 3);
    asm_ok("bits 16\nmov ax, [0x1234]\n",
           (const unsigned char *)"\xA1\x34\x12", 3);
    asm_ok("bits 16\nmov [0x1234], al\n",
           (const unsigned char *)"\xA2\x34\x12", 3);
    asm_ok("bits 16\nmov [0x1234], ax\n",
           (const unsigned char *)"\xA3\x34\x12", 3);
    /* 段超越前缀发在操作码之前（26 A1 …），与 ModRM 形式同序。 */
    asm_ok("bits 16\nmov ax, es:[0x1234]\n",
           (const unsigned char *)"\x26\xA1\x34\x12", 4);
    asm_ok("bits 16\nmov ax, cs:[0x1234]\n",
           (const unsigned char *)"\x2E\xA1\x34\x12", 4);
    /* 显式宽度前缀与裸写法同字节。 */
    asm_ok("bits 16\nmov al, byte [0x1234]\n",
           (const unsigned char *)"\xA0\x34\x12", 3);
    asm_ok("bits 16\nmov ax, word [0x1234]\n",
           (const unsigned char *)"\xA1\x34\x12", 3);
    asm_ok("bits 16\ncpu 8086\nmov ax, [0x1234]\n",
           (const unsigned char *)"\xA1\x34\x12", 3);

    /* moffs 的符号偏移也走 A0–A3（ADR-0016 / TC-016）：16 位模式下偏移
     * 恒为 2 字节，第一趟未知取 0、第二趟求真值，两趟长度一致，
     * 因此不需要重定位。期望字节与 NASM 3.02 逐字节一致。 */
    asm_ok("bits 16\norg 0x100\nmsg: db 1\nmov al, [msg]\n",
           (const unsigned char *)"\x01\xA0\x00\x01", 4);
    asm_ok("bits 16\norg 0x100\nmsg: db 1\nmov ax, [msg]\n",
           (const unsigned char *)"\x01\xA1\x00\x01", 4);
    asm_ok("bits 16\norg 0x100\nmsg: db 1\nmov [msg], al\n",
           (const unsigned char *)"\x01\xA2\x00\x01", 4);
    asm_ok("bits 16\norg 0x100\nmsg: db 1\nmov [msg], ax\n",
           (const unsigned char *)"\x01\xA3\x00\x01", 4);
    /* 段超越前缀仍在操作码之前，且在符号偏移下同样生效。 */
    asm_ok("bits 16\norg 0x100\nmsg: db 1\nmov al, es:[msg]\n",
           (const unsigned char *)"\x01\x26\xA0\x00\x01", 5);
    /* 前向引用：`later` 在偏移 4（A0 + 2 字节偏移 + nop）。 */
    asm_ok("bits 16\nmov al, [later]\nnop\nlater: db 1\n",
           (const unsigned char *)"\xA0\x04\x00\x90\x01", 5);
    /* 无 org 时符号从 0 开始，偏移 0 与常量写法同字节。 */
    asm_ok("bits 16\nmsg: db 1\nmov ax, [msg]\n",
           (const unsigned char *)"\x01\xA1\x00\x00", 4);
    /* 表达式偏移（符号 + 常量）同样走 moffs。 */
    asm_ok("bits 16\nmsg: db 1\nmov al, [msg+2]\n",
           (const unsigned char *)"\x01\xA0\x02\x00", 4);
    /* 8086 原生的 A0–A3 不需要能力门控。 */
    asm_ok("bits 16\ncpu 8086\norg 0x100\nmsg: db 1\nmov al, [msg]\n",
           (const unsigned char *)"\x01\xA0\x00\x01", 4);
    /* 符号值超出 disp16：报错而不是回退 ModRM（ADR-0016 D3）。 */
    asm_fail_msg("bits 16\norg 0x10000\nmsg: db 1\nmov al, [msg]\n",
                 "out of range for the 16-bit absolute address form");
    asm_fail_msg("bits 16\nmov al, [nosuch]\n", "undefined symbol");
    /* bits 64 无 MOFFS 行，符号偏移仍走 ModRM + disp32（零变化）。 */
    asm_ok("bits 64\nmsg: db 1\nmov al, [msg]\n",
           (const unsigned char *)"\x01\x8A\x04\x25\x00\x00\x00\x00", 8);

    /* ---------------- fs/gs 段寄存器与寄存器级 CPU 层级（ADR-0017 / TC-017） ----------------
     * fs/gs 编码 4/5（es/cs/ss/ds 是 0..3），82386 起才有；期望字节取自
     * NASM 3.02。段前缀 64/65，push/pop 走 0F A0-A1 / 0F A8-A9。 */

    /* 寄存器形式：8C /s 是「读段寄存器」，8E /r 是「写段寄存器」。 */
    asm_ok("bits 16\ncpu 386\nmov ax, fs\n",
           (const unsigned char *)"\x8C\xE0", 2);
    asm_ok("bits 16\ncpu 386\nmov fs, ax\n",
           (const unsigned char *)"\x8E\xE0", 2);
    asm_ok("bits 16\ncpu 386\nmov ax, gs\n",
           (const unsigned char *)"\x8C\xE8", 2);
    asm_ok("bits 16\ncpu 386\nmov gs, ax\n",
           (const unsigned char *)"\x8E\xE8", 2);
    asm_ok("bits 16\ncpu 386\nmov word [bx], fs\n",
           (const unsigned char *)"\x8C\x27", 2);
    asm_ok("bits 16\ncpu 386\nmov fs, word [bx]\n",
           (const unsigned char *)"\x8E\x27", 2);
    /* 压栈：0F A0/A1/A8/A9，16 位与 64 位同字节（64 位模式仅存的段寄存器）。 */
    asm_ok("bits 16\ncpu 386\npush fs\n",
           (const unsigned char *)"\x0F\xA0", 2);
    asm_ok("bits 16\ncpu 386\npop fs\n",
           (const unsigned char *)"\x0F\xA1", 2);
    asm_ok("bits 16\ncpu 386\npush gs\n",
           (const unsigned char *)"\x0F\xA8", 2);
    asm_ok("bits 16\ncpu 386\npop gs\n",
           (const unsigned char *)"\x0F\xA9", 2);
    asm_ok("bits 64\npush fs\n", (const unsigned char *)"\x0F\xA0", 2);
    asm_ok("bits 64\npop gs\n", (const unsigned char *)"\x0F\xA9", 2);
    /* 段超越：fs/gs 的前缀是 64/65（不是 26/2E——ADR-0017 D4 修的就是这个）。 */
    asm_ok("bits 16\ncpu 386\nmov ax, fs:[bx]\n",
           (const unsigned char *)"\x64\x8B\x07", 3);
    asm_ok("bits 16\ncpu 386\nmov ax, gs:[bx]\n",
           (const unsigned char *)"\x65\x8B\x07", 3);
    asm_ok("bits 16\ncpu 386\nmov al, fs:[0x1234]\n",
           (const unsigned char *)"\x64\xA0\x34\x12", 4);
    /* 前缀词写法：movsb 的源是 DS:[SI]，可超越；stosb 的目的固定 ES，不可。 */
    asm_ok("bits 16\ncpu 386\nfs movsb\n",
           (const unsigned char *)"\x64\xA4", 2);
    asm_ok("bits 16\ncpu 386\ngs movsb\n",
           (const unsigned char *)"\x65\xA4", 2);
    asm_fail("bits 16\ncpu 386\ngs stosb\n"); /* ES 段不可超越 */
    /* 能力门控：fs/gs 在 8086/286 上不存在，报寄存器名而不是助记符。 */
    asm_fail_msg("bits 16\ncpu 8086\nmov ax, fs\n",
                 "register 'fs' requires 80386 or later");
    asm_fail_msg("bits 16\ncpu 8086\npush fs\n",
                 "register 'fs' requires 80386 or later");
    asm_fail_msg("bits 16\ncpu 286\npush gs\n",
                 "register 'gs' requires 80386 or later");
    asm_fail_msg("bits 16\ncpu 286\nmov ax, fs:[bx]\n",
                 "register 'fs' requires 80386 or later");
    asm_fail_msg("bits 16\ncpu 286\nfs movsb\n",
                 "register 'fs' requires 80386 or later");
    /* 默认 cpu（x86-64）含 i386，16 位下直接放行。 */
    asm_ok("bits 16\nmov ax, fs\n", (const unsigned char *)"\x8C\xE0", 2);
    /* 标签名连带（ADR-0015 的拒绝集合自动扩大）：裸名被拒，局部豁免。 */
    asm_fail_msg("bits 16\nfs: nop\n", "label name 'fs' is a register");
    asm_fail_msg("bits 16\ngs: nop\n", "label name 'gs' is a register");
    asm_ok("bits 16\nbase: nop\n.fs: nop\njmp .fs\n",
           (const unsigned char *)"\x90\x90\xEB\xFD", 4);
    asm_ok("bits 16\nfs1: nop\njmp fs1\n",
           (const unsigned char *)"\x90\xEB\xFD", 3);

    /* ---------------- 8C/8E 的操作数宽度语义（ADR-0018 / TC-018，BUG-019） ----------------
     * 8C 的方向是「把段选择子写出到 r/m」，位宽就是写宽度，是语义的一部分：
     * bits 64 默认操作数尺寸是 32，`8C C0` 实为 `mov eax, es`
     * （iced 判 MOV_rm32_Sreg），16 位写法必须发 66。
     * 8E 只取源操作数低 16 位，位宽不改变编码，两种模式都不发 66。 */
    /* bits 16：全部零变化——「bits 16 不发 66」由 emit_gpr_form 的模式守卫
     * 承担，与数据行的 N66 无关（ADR-0018 D1）。 */
    asm_ok("bits 16\nmov ax, es\n", (const unsigned char *)"\x8C\xC0", 2);
    asm_ok("bits 16\nmov ax, fs\n", (const unsigned char *)"\x8C\xE0", 2);
    asm_ok("bits 16\nmov word [bx], es\n",
           (const unsigned char *)"\x8C\x07", 2);
    /* bits 64：读段寄存器的 16 位写法补 66（六个段寄存器逐一核对）。 */
    asm_ok("bits 64\nmov ax, es\n", (const unsigned char *)"\x66\x8C\xC0", 3);
    asm_ok("bits 64\nmov ax, cs\n", (const unsigned char *)"\x66\x8C\xC8", 3);
    asm_ok("bits 64\nmov ax, ss\n", (const unsigned char *)"\x66\x8C\xD0", 3);
    asm_ok("bits 64\nmov ax, ds\n", (const unsigned char *)"\x66\x8C\xD8", 3);
    asm_ok("bits 64\nmov ax, fs\n", (const unsigned char *)"\x66\x8C\xE0", 3);
    asm_ok("bits 64\nmov ax, gs\n", (const unsigned char *)"\x66\x8C\xE8", 3);
    /* bits 64：内存目的同样补 66（寄存器目的与内存目的共用同一行的宽度推导）。 */
    asm_ok("bits 64\nmov word [rax], es\n",
           (const unsigned char *)"\x66\x8C\x00", 3);
    asm_ok("bits 64\nmov word [rax], fs\n",
           (const unsigned char *)"\x66\x8C\x20", 3);
    asm_ok("bits 64\nmov word [rbx+1], fs\n",
           (const unsigned char *)"\x66\x8C\x63\x01", 4);
    /* bits 64：裸内存按类型词的 m16 处理（与 `mov [rax], ax` = 66 89 00 同惯例）。
     * `8C 00` 在硬件上也只写 2 字节（TC-068 硬件实测），发 66 是为了让
     * 「16 位操作数尺寸」在字节层自描述，不是为了纠正宽度。 */
    asm_ok("bits 64\nmov [rax], es\n",
           (const unsigned char *)"\x66\x8C\x00", 3);
    /* bits 64：8E 方向零变化——位宽不改变编码，不发 66。 */
    asm_ok("bits 64\nmov es, ax\n", (const unsigned char *)"\x8E\xC0", 2);
    asm_ok("bits 64\nmov cs, ax\n", (const unsigned char *)"\x8E\xC8", 2);
    asm_ok("bits 64\nmov es, word [rax]\n",
           (const unsigned char *)"\x8E\x00", 2);
    asm_ok("bits 64\nmov fs, word [rax]\n",
           (const unsigned char *)"\x8E\x20", 2);
    /* ADR-0018 D3/D4（原推迟项，TC-067 落地）：32/64 位写出与 64 位源。
     * 8C 的写出宽度就是操作数尺寸，`mov rax, es` 的 REX.W 由宽度发；
     * 8E 只取低 16 位，`mov es, eax` 与 `mov es, rax` 都是 `8E C0`
     * （后者靠数据行的 D64 抑制 REX.W）。 */
    asm_ok("bits 64\nmov eax, es\n", (const unsigned char *)"\x8C\xC0", 2);
    asm_ok("bits 64\nmov rax, es\n",
           (const unsigned char *)"\x48\x8C\xC0", 3);
    /* TC-068：`8C` 的内存侧恒 m16（三种前缀在硬件上都只写 2 字节），
     * 显式 dword / qword 标注不再被接受——接受它等于让「写 4 字节」这句
     * 声称落空（BUG-023）。 */
    asm_fail_msg("bits 64\nmov dword [rax], es\n", "2-byte memory operand");
    asm_fail_msg("bits 64\nmov qword [rax], es\n", "2-byte memory operand");
    asm_ok("bits 64\nmov es, eax\n", (const unsigned char *)"\x8E\xC0", 2);
    asm_ok("bits 64\nmov es, rax\n", (const unsigned char *)"\x8E\xC0", 2);
    asm_ok("bits 32\nmov eax, es\n", (const unsigned char *)"\x8C\xC0", 2);
    asm_fail_msg("bits 32\nmov dword [eax], es\n", "2-byte memory operand");
    asm_ok("bits 32\nmov es, eax\n", (const unsigned char *)"\x8E\xC0", 2);
    /* bits 16 支持 32 位操作数（ADR-0020）：`mov r32, sreg` 要发 66。 */
    asm_ok("bits 16\nmov eax, es\n",
           (const unsigned char *)"\x66\x8C\xC0", 3);
    /* bits 64 没有 16 位地址（与本次改动无关的既有守卫）。 */
    asm_fail("bits 64\nmov word [bx], es\n");

    /* ---------------- 宽度默认的见证套件（ADR-0054 D2） ----------------
     * 这些形状**不写宽度**、由行序与类型词替用户选。行序是 ADR-0002 的
     * 唯一真相（没有第二份优先级数据），所以只能用字节把它们钉住：
     * 谁要按 NASM / MASM 的字节去「修正」tatum，这里必须红。
     * 三格是三家各不相同的实例——`mov word [rax], es` 是 `66 8C 00`
     * （MASM / NASM 都给 `8C 00`）、`mov eax, ebx` 是 `89 D8`
     * （MASM 给 `8B C3`）、`mov dword [rax], es` 是**报错**
     * （MASM `A2022`、NASM `invalid operand sizes`，tatum 原先接受）。 */
    asm_ok("bits 64\npush [rax]\n", (const unsigned char *)"\xFF\x30", 2);
    asm_ok("bits 64\npop [rax]\n", (const unsigned char *)"\x8F\x00", 2);
    asm_ok("bits 64\ncall [rax]\n", (const unsigned char *)"\xFF\x10", 2);
    asm_ok("bits 64\nmov word [rax], es\n",
           (const unsigned char *)"\x66\x8C\x00", 3);
    asm_ok("bits 64\nmov eax, ebx\n", (const unsigned char *)"\x89\xD8", 2);
    asm_ok("bits 64\nvpmovsxbw xmm0, [rax]\n",
           (const unsigned char *)"\xC4\xE2\x79\x20\x00", 5);
    asm_fail_msg("bits 64\nmov dword [rax], es\n", "2-byte memory operand");
    /* 反例同样是见证：GPR 族裸内存是**真多解**（`FE 00` / `FF 00` /
     * `48 FF 00` 都合法），必须报错；只有 NASM 悄悄取了最窄的 `FE 00`。 */
    asm_fail_msg("bits 64\ninc [rax]\n", "operand size required");

    /* ---------------- enter 的双立即数形式（ADR-0019 / TC-019） ----------------
     * C8 iw ib：帧大小 16 位 + 嵌套层数 8 位。编码与模式无关——bits 16
     * 与 bits 64 字节相同，不受 66 影响（enter 的操作数大小是固定的）。 */
    asm_ok("bits 16\nenter 16, 0\n",
           (const unsigned char *)"\xC8\x10\x00\x00", 4);
    asm_ok("bits 16\nenter 0, 0\n",
           (const unsigned char *)"\xC8\x00\x00\x00", 4);
    asm_ok("bits 16\nenter 16, 4\n",
           (const unsigned char *)"\xC8\x10\x00\x04", 4);
    asm_ok("bits 16\nenter 0x1000, 1\n",
           (const unsigned char *)"\xC8\x00\x10\x01", 4);
    asm_ok("bits 64\nenter 16, 0\n",
           (const unsigned char *)"\xC8\x10\x00\x00", 4);
    asm_ok("bits 64\nenter 0x1000, 1\n",
           (const unsigned char *)"\xC8\x00\x10\x01", 4);
    /* 两个立即数都按位模式写：帧大小允许负数（-16 -> FFF0）；层数的口径
     * 是 value_fits(v, 8, false)，即 -128..255，故 -1 合法。 */
    asm_ok("bits 16\nenter -16, 0\n",
           (const unsigned char *)"\xC8\xF0\xFF\x00", 4);
    asm_ok("bits 16\nenter 16, -1\n",
           (const unsigned char *)"\xC8\x10\x00\xFF", 4);
    /* 帧大小允许标签：两趟长度恒 4 字节（opc + imm16 + imm8），
     * 第二趟取真值——enter 占 4 字节，故 frame 的偏移是 4。 */
    asm_ok("bits 16\nenter frame, 4\nframe: resw 1\n",
           (const unsigned char *)"\xC8\x04\x00\x04\x00\x00", 6);
    /* CPU 门控：enter 与 leave 同为 80186 起（d->feat 的既有机制）。 */
    asm_fail_msg("bits 16\ncpu 8086\nenter 16, 0\n", "requires 80186");
    asm_ok("bits 16\ncpu 80186\nenter 16, 0\n",
           (const unsigned char *)"\xC8\x10\x00\x00", 4);
    /* 负例：必须两个操作数、必须都是立即数，两段值域各自报错。 */
    asm_fail_msg("bits 16\nenter 16\n", "expects 2 operands");
    asm_fail_msg("bits 16\nenter ax, 0\n",
                 "operand 1 of 'enter' must be an immediate");
    asm_fail_msg("bits 16\nenter 0x10000, 0\n",
                 "out of range for the 16-bit immediate");
    asm_fail_msg("bits 16\nenter 16, 256\n", "out of range for immediate");
    asm_fail_msg("bits 16\nenter 16, -129\n", "out of range for immediate");

    /* --- 80386 阶段一：32 位操作数尺寸（ADR-0020 / TC-020）---
     * bits 16 的默认操作数是 16 位，32 位形式一律先发 0x66。
     * 期望字节全部取自 NASM 3.02 实测（bits 16 + cpu 386）。 */
    asm_ok("bits 16\ncpu 386\nmov eax, ebx\n",
           (const unsigned char *)"\x66\x89\xD8", 3);
    asm_ok("bits 16\ncpu 386\nmov eax, 0x12345678\n",
           (const unsigned char *)"\x66\xB8\x78\x56\x34\x12", 6);
    asm_ok("bits 16\ncpu 386\nmov eax, [bx]\n",
           (const unsigned char *)"\x66\x8B\x07", 3);
    asm_ok("bits 16\ncpu 386\nmov eax, [bx+2]\n",
           (const unsigned char *)"\x66\x8B\x47\x02", 4);
    asm_ok("bits 16\ncpu 386\nmov eax, [bx+si+0x100]\n",
           (const unsigned char *)"\x66\x8B\x80\x00\x01", 5);
    /* 显式 dword 的内存目的：宽度由类型词给出，立即数是 id。 */
    asm_ok("bits 16\ncpu 386\nmov dword [bx], 5\n",
           (const unsigned char *)"\x66\xC7\x07\x05\x00\x00\x00", 7);
    asm_ok("bits 16\ncpu 386\nmov dword [bx], eax\n",
           (const unsigned char *)"\x66\x89\x07", 3);
    /* 83 /0+ibs 与累加器短形式 05+id 的分工：放得进 imm8 走 83。 */
    asm_ok("bits 16\ncpu 386\nadd eax, 1\n",
           (const unsigned char *)"\x66\x83\xC0\x01", 4);
    asm_ok("bits 16\ncpu 386\nadd eax, 0x12345678\n",
           (const unsigned char *)"\x66\x05\x78\x56\x34\x12", 6);
    asm_ok("bits 16\ncpu 386\nand eax, 0xff\n",
           (const unsigned char *)"\x66\x25\xFF\x00\x00\x00", 6);
    asm_ok("bits 16\ncpu 386\ntest eax, 1\n",
           (const unsigned char *)"\x66\xA9\x01\x00\x00\x00", 6);
    /* inc/dec 的 40+r 短形式（bits 16 要 66；64 位模式里 40 是 REX）。 */
    asm_ok("bits 16\ncpu 386\ninc eax\n",
           (const unsigned char *)"\x66\x40", 2);
    asm_ok("bits 16\ncpu 386\ndec eax\n",
           (const unsigned char *)"\x66\x48", 2);
    asm_ok("bits 16\ncpu 386\nneg eax\n",
           (const unsigned char *)"\x66\xF7\xD8", 3);
    /* 栈与流程：r32 的 push/pop/jmp/call 在 64 位模式不可编码（N64）。 */
    asm_ok("bits 16\ncpu 386\npush eax\n",
           (const unsigned char *)"\x66\x50", 2);
    asm_ok("bits 16\ncpu 386\npop eax\n",
           (const unsigned char *)"\x66\x58", 2);
    asm_ok("bits 16\ncpu 386\njmp eax\n",
           (const unsigned char *)"\x66\xFF\xE0", 3);
    asm_ok("bits 16\ncpu 386\ncall eax\n",
           (const unsigned char *)"\x66\xFF\xD0", 3);
    asm_ok("bits 16\ncpu 386\nshl eax, 1\n",
           (const unsigned char *)"\x66\xD1\xE0", 3);
    asm_ok("bits 16\ncpu 386\nshl eax, cl\n",
           (const unsigned char *)"\x66\xD3\xE0", 3);
    asm_ok("bits 16\ncpu 386\nmul ecx\n",
           (const unsigned char *)"\x66\xF7\xE1", 3);
    asm_ok("bits 16\ncpu 386\nimul eax, ebx, 3\n",
           (const unsigned char *)"\x66\x6B\xC3\x03", 4);
    asm_ok("bits 16\ncpu 386\nlea eax, [bx]\n",
           (const unsigned char *)"\x66\x8D\x07", 3);
    /* xchg 的 90+r 短形式：bits 16 是 66 93，bits 64 是 93（无 66）。 */
    asm_ok("bits 16\ncpu 386\nxchg eax, ebx\n",
           (const unsigned char *)"\x66\x93", 2);
    asm_ok("bits 64\nxchg eax, ebx\n", (const unsigned char *)"\x93", 1);
    /* 0F 族：目的寄存器 32 位同样只差一个 66。 */
    asm_ok("bits 16\ncpu 386\nmovzx eax, bl\n",
           (const unsigned char *)"\x66\x0F\xB6\xC3", 4);
    asm_ok("bits 16\ncpu 386\nmovsx eax, word [bx]\n",
           (const unsigned char *)"\x66\x0F\xBF\x07", 4);
    asm_ok("bits 16\ncpu 386\nbt eax, 3\n",
           (const unsigned char *)"\x66\x0F\xBA\xE0\x03", 5);
    /* in/out 的 32 位累加器（enc_in_out 的前缀判据）。 */
    asm_ok("bits 16\ncpu 386\nin eax, dx\n",
           (const unsigned char *)"\x66\xED", 2);
    asm_ok("bits 16\ncpu 386\nout dx, eax\n",
           (const unsigned char *)"\x66\xEF", 2);
    /* moffs 的 32 位累加器形式：偏移仍是 16 位，只有操作数尺寸被 66 改写。 */
    asm_ok("bits 16\ncpu 386\nmov eax, [0x1234]\n",
           (const unsigned char *)"\x66\xA1\x34\x12", 4);
    asm_ok("bits 16\ncpu 386\nmov [0x1234], eax\n",
           (const unsigned char *)"\x66\xA3\x34\x12", 4);
    /* 不变式：16 位与 64 位模式的既有字节零变化。 */
    asm_ok("bits 16\nmov ax, bx\n", (const unsigned char *)"\x89\xD8", 2);
    asm_ok("bits 64\nmov eax, ebx\n", (const unsigned char *)"\x89\xD8", 2);
    /* 门控：32 位操作数是 386 起的能力（0x66 在 8086/286 上不是前缀）。 */
    asm_fail_msg("bits 16\ncpu 8086\nmov eax, ebx\n",
                 "requires 80386 or later");
    asm_fail_msg("bits 16\ncpu 80286\npush eax\n", "requires i386");
    /* 手写编码路径也要门控：in/out 的累加器与 sldt/str/smsw 的寄存器
     * 操作数不经过数据表，逐行标 feature 抓不到（ADR-0020 D2）。 */
    asm_fail_msg("bits 16\ncpu 80286\nin eax, dx\n",
                 "32-bit operand of 'in' requires 80386 or later");
    asm_fail_msg("bits 16\ncpu 80286\nout dx, eax\n",
                 "32-bit operand of 'out' requires 80386 or later");
    asm_fail_msg("bits 16\ncpu 80286\nsmsw eax\n",
                 "32-bit operand of 'smsw' requires 80386 or later");
    asm_fail_msg("bits 16\ncpu 80286\nstr eax\n",
                 "32-bit operand of 'str' requires 80386 or later");
    asm_ok("bits 16\ncpu 386\nsmsw eax\n",
           (const unsigned char *)"\x66\x0F\x01\xE0", 4);
    asm_ok("bits 16\ncpu 386\nstr eax\n",
           (const unsigned char *)"\x66\x0F\x00\xC8", 4);
    asm_ok("bits 16\ncpu 386\nsldt eax\n",
           (const unsigned char *)"\x66\x0F\x00\xC0", 4);
    asm_ok("bits 16\ncpu 386\nmov eax, ebx\n",
           (const unsigned char *)"\x66\x89\xD8", 3);
    /* 负例：64 位操作数与 64 位模式下的 32 位寄存器形式。 */
    asm_ok("bits 16\ncpu 386\nmov eax, [eax]\n",
           (const unsigned char *)"\x67\x66\x8B\x00", 4);
    asm_fail_msg("bits 16\nmov rax, rbx\n",
                 "64-bit operand is not available in 16-bit mode");
    asm_fail_msg("bits 64\npush eax\n", "not available in 64-bit mode");
    asm_fail_msg("bits 64\npop eax\n", "not available in 64-bit mode");
    asm_fail_msg("bits 64\njmp eax\n", "not available in 64-bit mode");
    asm_fail_msg("bits 64\ncall eax\n", "not available in 64-bit mode");
    /* 32 位近间接内存（`jmp dword [bx]` = `66 FF 27`）。 */
    asm_ok("bits 16\njmp dword [bx]\n",
           (const unsigned char *)"\x66\xFF\x27", 3);
    asm_ok("bits 16\ncall dword [0x1234]\n",
           (const unsigned char *)"\x66\xFF\x16\x34\x12", 5);
    /* `far` 只能落在远指针操作数上：普通 r/m 词接了它会把它丢掉、
     * 静默编成近形式（ADR-0020 顺手收口）。 */
    asm_fail_msg("bits 16\nmov far word [bx], ax\n",
                 "'far' is only valid for far pointer operands");
    asm_fail_msg("bits 16\npush far word [bx]\n",
                 "'far' is only valid for far pointer operands");
    /* `jmp far dword [bx]` 在 S5b 之后是合法的 m16:32（`66 FF 2F`），
     * 不再用来验证这条文案——改用 `bits 64` 的 `word`（长模式没有
     * m16:16 形式）。 */
    asm_fail_msg("bits 64\njmp far word [rax]\n",
                 "far pointer operand 'word' is not available in 64-bit mode");
    asm_ok("bits 16\njmp far [bx]\n",
           (const unsigned char *)"\xFF\x2F", 2);
    asm_ok("bits 16\nles ax, far [bx]\n",
           (const unsigned char *)"\xC4\x07", 2);

    /* --- 80386 阶段二：386 新增指令（ADR-0021 / TC-021）--- */

    /* shld/shrd（0F A4/A5/AC/AD）：源是中间的 GPR，末位是 cl 或 imm8。
     * cl 与立即数一样不进 ModRM——发射端若把 cl 当成 reg 字段，
     * `shld ax, bx, cl` 会编成 `0F A5 C8`（reg=1）而不是 `0F A5 D8`。 */
    asm_ok("bits 16\ncpu 386\nshld ax, bx, 4\n",
           (const unsigned char *)"\x0F\xA4\xD8\x04", 4);
    asm_ok("bits 16\ncpu 386\nshld ax, bx, cl\n",
           (const unsigned char *)"\x0F\xA5\xD8", 3);
    asm_ok("bits 16\ncpu 386\nshld eax, ebx, 4\n",
           (const unsigned char *)"\x66\x0F\xA4\xD8\x04", 5);
    asm_ok("bits 16\ncpu 386\nshld eax, ebx, cl\n",
           (const unsigned char *)"\x66\x0F\xA5\xD8", 4);
    asm_ok("bits 16\ncpu 386\nshld word [bx], ax, 4\n",
           (const unsigned char *)"\x0F\xA4\x07\x04", 4);
    asm_ok("bits 16\ncpu 386\nshld dword [bx], eax, cl\n",
           (const unsigned char *)"\x66\x0F\xA5\x07", 4);
    /* imm8 的值域是 0..255（0F A4 不按符号扩展），200 合法。 */
    asm_ok("bits 16\ncpu 386\nshld ax, bx, 200\n",
           (const unsigned char *)"\x0F\xA4\xD8\xC8", 4);
    asm_ok("bits 16\ncpu 386\nshrd ax, bx, 4\n",
           (const unsigned char *)"\x0F\xAC\xD8\x04", 4);
    asm_ok("bits 16\ncpu 386\nshrd eax, ebx, cl\n",
           (const unsigned char *)"\x66\x0F\xAD\xD8", 4);
    asm_ok("bits 64\nshld rax, rbx, 4\n",
           (const unsigned char *)"\x48\x0F\xA4\xD8\x04", 5);
    asm_ok("bits 64\nshld rax, rbx, cl\n",
           (const unsigned char *)"\x48\x0F\xA5\xD8", 4);
    asm_ok("bits 64\nshrd rax, rbx, 8\n",
           (const unsigned char *)"\x48\x0F\xAC\xD8\x08", 5);
    asm_ok("bits 64\nshld eax, ebx, cl\n",
           (const unsigned char *)"\x0F\xA5\xD8", 3);
    asm_fail_msg("bits 16\ncpu 386\nshld ax, bx\n",
                 "expects 3 operands, got 2");
    asm_fail_msg("bits 16\ncpu 386\nshld ax, 4, bx\n",
                 "operand 2 of 'shld' must be a 16/32/64-bit general "
                 "register");
    asm_fail_msg("bits 16\ncpu 386\nshld ax, bx, dx\n",
                 "operand 3 of 'shld' must be 'cl'");

    /* lfs/lgs/lss（0F B2/B4/B5）：远指针装载，源是 mfarld（far 可省略）。
     * 与 les/lds 不同，这三条在 64 位模式合法，故不限模式。 */
    asm_ok("bits 16\ncpu 386\nlfs ax, [bx]\n",
           (const unsigned char *)"\x0F\xB4\x07", 3);
    asm_ok("bits 16\ncpu 386\nlfs eax, [bx]\n",
           (const unsigned char *)"\x66\x0F\xB4\x07", 4);
    asm_ok("bits 16\ncpu 386\nlgs ax, [bx]\n",
           (const unsigned char *)"\x0F\xB5\x07", 3);
    asm_ok("bits 16\ncpu 386\nlgs eax, [bx]\n",
           (const unsigned char *)"\x66\x0F\xB5\x07", 4);
    asm_ok("bits 16\ncpu 386\nlss ax, [bx]\n",
           (const unsigned char *)"\x0F\xB2\x07", 3);
    asm_ok("bits 16\ncpu 386\nlss eax, [bx]\n",
           (const unsigned char *)"\x66\x0F\xB2\x07", 4);
    asm_ok("bits 16\ncpu 386\nlfs ax, far [bx]\n",
           (const unsigned char *)"\x0F\xB4\x07", 3);
    asm_ok("bits 64\nlfs rax, [rbx]\n",
           (const unsigned char *)"\x48\x0F\xB4\x03", 4);
    asm_ok("bits 64\nlgs eax, [rbx]\n",
           (const unsigned char *)"\x0F\xB5\x03", 3);
    asm_ok("bits 64\nlss rax, [rbx]\n",
           (const unsigned char *)"\x48\x0F\xB2\x03", 4);
    asm_fail_msg("bits 16\ncpu 386\nlfs ax, bx\n",
                 "operand 2 of 'lfs' must be a memory operand");
    asm_fail_msg("bits 16\ncpu 386\nlfs al, [bx]\n",
                 "operand 1 of 'lfs' must be a 16/32/64-bit general "
                 "register");

    /* pushf/popf 压的是**模式默认宽度**的标志（ADR-0021 D3）：
     * bits 16 与 bits 64 都是 9C/9D。原来写 FIXED.o16 会让 bits 64
     * 发出 `66 9C`（压 16 位标志），是错码。16/32 位形式另立助记符。 */
    asm_ok("bits 16\npushf\npopf\n",
           (const unsigned char *)"\x9C\x9D", 2);
    asm_ok("bits 64\npushf\npopf\n",
           (const unsigned char *)"\x9C\x9D", 2);
    asm_ok("bits 16\npushfw\npopfw\n",
           (const unsigned char *)"\x9C\x9D", 2);
    asm_ok("bits 64\npushfw\npopfw\n",
           (const unsigned char *)"\x66\x9C\x66\x9D", 4);
    asm_ok("bits 16\ncpu 386\npushfd\npopfd\n",
           (const unsigned char *)"\x66\x9C\x66\x9D", 4);
    /* 不写 cpu：`bits 64` 与 `cpu 386` 本身冲突，会先报「386 不能执行
     * 64 位代码」，盖住 n64 那条判定。 */
    asm_fail_msg("bits 64\npushfd\n", "not available in 64-bit mode");
    asm_fail_msg("bits 64\npopfd\n", "not available in 64-bit mode");
    /* pushfq/popfq 是显式 64 位别名（ADR-0031 D4），与长模式的 pushf 同字节 */
    asm_ok("bits 64\npushfq\npopfq\n",
           (const unsigned char *)"\x9C\x9D", 2);
    asm_fail_msg("bits 32\npushfq\n", "only available in 64-bit mode");
    asm_fail_msg("bits 32\npopfq\n", "only available in 64-bit mode");

    /* pusha/popa 是 16 位压栈、pushad/popad 是 32 位压栈；64 位模式
     * 两者都不存在（n64）。pusha 在 bits 64 原本静默发 `66 60`。 */
    asm_ok("bits 16\ncpu 80186\npusha\npopa\n",
           (const unsigned char *)"\x60\x61", 2);
    asm_ok("bits 16\ncpu 386\npushad\npopad\n",
           (const unsigned char *)"\x66\x60\x66\x61", 4);
    asm_fail_msg("bits 64\npusha\n", "not available in 64-bit mode");
    asm_fail_msg("bits 64\npopa\n", "not available in 64-bit mode");
    asm_fail_msg("bits 64\npushad\n", "not available in 64-bit mode");
    asm_fail_msg("bits 64\npopad\n", "not available in 64-bit mode");

    /* insd/outsd（6D/6F）：64 位模式下仍是 32 位操作数，故不加 n64。 */
    asm_ok("bits 16\ncpu 386\ninsd\noutsd\n",
           (const unsigned char *)"\x66\x6D\x66\x6F", 4);
    asm_ok("bits 64\ninsd\noutsd\n",
           (const unsigned char *)"\x6D\x6F", 2);
    /* smsw/lmsw 的 32 位形式由 S1 的判据承载，这里钉住契约。 */
    asm_ok("bits 16\ncpu 386\nlmsw ax\n",
           (const unsigned char *)"\x0F\x01\xF0", 3);
    asm_ok("bits 16\ncpu 386\nsmsw ax\n",
           (const unsigned char *)"\x0F\x01\xE0", 3);

    /* 门控：386 新增指令在 286 上必须报 i386，不能静默发 0F 前缀。 */
    asm_fail_msg("bits 16\ncpu 80286\nshld ax, bx, 4\n", "requires i386");
    asm_fail_msg("bits 16\ncpu 80286\nshrd ax, bx, cl\n", "requires i386");
    asm_fail_msg("bits 16\ncpu 80286\nlfs ax, [bx]\n", "requires i386");
    asm_fail_msg("bits 16\ncpu 80286\nlgs ax, [bx]\n", "requires i386");
    asm_fail_msg("bits 16\ncpu 80286\nlss ax, [bx]\n", "requires i386");
    asm_fail_msg("bits 16\ncpu 80286\npushad\n", "requires i386");
    asm_fail_msg("bits 16\ncpu 80286\npushfd\n", "requires i386");
    asm_fail_msg("bits 16\ncpu 80286\ninsd\n", "requires i386");
    asm_fail_msg("bits 16\ncpu 80286\noutsd\n", "requires i386");

    /* --- 80386 阶段三：控制/调试/测试寄存器（ADR-0022 / TC-022）--- */

    /* CR/DR/TR 与 GPR 的传送（0F 20/21/22/23/24/26）。GPR 侧恒为「本模式
     * 最大的通用寄存器」：bits 16 的 `mov eax, cr0` **没有 0x66**（N66），
     * bits 64 的 `mov rax, cr0` **没有 REX.W**（D64）——位宽由指令隐含。 */
    asm_ok("bits 16\ncpu 386\nmov eax, cr0\n",
           (const unsigned char *)"\x0F\x20\xC0", 3);
    asm_ok("bits 16\ncpu 386\nmov ecx, cr3\n",
           (const unsigned char *)"\x0F\x20\xD9", 3);
    asm_ok("bits 16\ncpu 386\nmov eax, cr4\n",
           (const unsigned char *)"\x0F\x20\xE0", 3);
    asm_ok("bits 16\ncpu 386\nmov cr0, eax\n",
           (const unsigned char *)"\x0F\x22\xC0", 3);
    asm_ok("bits 16\ncpu 386\nmov cr3, ecx\n",
           (const unsigned char *)"\x0F\x22\xD9", 3);
    asm_ok("bits 16\ncpu 386\nmov eax, dr0\n",
           (const unsigned char *)"\x0F\x21\xC0", 3);
    asm_ok("bits 16\ncpu 386\nmov dr7, eax\n",
           (const unsigned char *)"\x0F\x23\xF8", 3);
    asm_ok("bits 16\ncpu 386\nmov eax, tr3\n",
           (const unsigned char *)"\x0F\x24\xD8", 3);
    asm_ok("bits 16\ncpu 386\nmov tr3, eax\n",
           (const unsigned char *)"\x0F\x26\xD8", 3);
    asm_ok("bits 64\nmov rax, cr0\n",
           (const unsigned char *)"\x0F\x20\xC0", 3);
    asm_ok("bits 64\nmov cr0, rax\n",
           (const unsigned char *)"\x0F\x22\xC0", 3);
    /* cr8 的编码号是 8，只能靠 REX.R 表达（44）。 */
    asm_ok("bits 64\nmov rax, cr8\n",
           (const unsigned char *)"\x44\x0F\x20\xC0", 4);
    asm_ok("bits 64\nmov cr8, rax\n",
           (const unsigned char *)"\x44\x0F\x22\xC0", 4);
    asm_ok("bits 64\nmov rax, dr0\n",
           (const unsigned char *)"\x0F\x21\xC0", 3);
    /* 没有 16 位形式：`mov ax, cr0` 两侧都拒。 */
    asm_fail_msg("bits 16\ncpu 386\nmov ax, cr0\n",
                 "operand 2 of 'mov' must be a memory operand");
    /* 没有内存形式：r32 的 mem_w 为 0，写了宽度也不匹配。 */
    asm_fail_msg("bits 16\ncpu 386\nmov dword [bx], cr0\n",
                 "operand 2 of 'mov' must be a 16/32/64-bit general "
                 "register");
    /* 名字集按 SDM：CR1/CR5-CR7、TR0-TR2 都不存在（NASM 会按编号编）。 */
    asm_fail_msg("bits 16\ncpu 386\nmov eax, cr5\n",
                 "undefined symbol 'cr5'");
    asm_fail_msg("bits 16\ncpu 386\nmov eax, tr0\n",
                 "undefined symbol 'tr0'");
    /* 长模式：GPR 侧必须是 r64（`mov eax, cr0` 实为 `mov rax, cr0`），
     * TR 这一族则整条不存在。 */
    asm_fail_msg("bits 64\nmov eax, cr0\n", "not available in 64-bit mode");
    asm_fail_msg("bits 64\nmov eax, tr3\n", "not available in 64-bit mode");
    /* cr8 是长模式扩展：16 位模式按能力层级报，不能都说成 80386。 */
    asm_fail_msg("bits 16\ncpu 386\nmov eax, cr8\n",
                 "register 'cr8' requires x86-64");
    /* 门控：CR/DR/TR 是 386 起的寄存器，寄存器级报错。 */
    asm_fail_msg("bits 16\ncpu 8086\nmov eax, cr0\n",
                 "register 'cr0' requires 80386 or later");
    asm_fail_msg("bits 16\ncpu 80286\nmov cr0, eax\n",
                 "register 'cr0' requires 80386 or later");
    /* 标签名拒绝集随之扩大（ADR-0015 的既定口径，与 fs/gs 同理）。 */
    asm_fail_msg("bits 16\ncr0:\njmp cr0\n",
                 "label name 'cr0' is a register");

    /* xchg ax, r16：90+r，1 字节；`xchg ax, ax` 就是 NOP（90）。 */
    asm_ok("bits 16\nxchg ax, bx\n", (const unsigned char *)"\x93", 1);
    asm_ok("bits 16\nxchg bx, ax\n", (const unsigned char *)"\x93", 1);
    asm_ok("bits 16\nxchg ax, ax\n", (const unsigned char *)"\x90", 1);
    asm_ok("bits 16\nxchg ax, di\n", (const unsigned char *)"\x97", 1);

    /* inc/dec r16：40+r / 48+r，1 字节。 */
    asm_ok("bits 16\ninc ax\n", (const unsigned char *)"\x40", 1);
    asm_ok("bits 16\ninc si\n", (const unsigned char *)"\x46", 1);
    asm_ok("bits 16\ndec ax\n", (const unsigned char *)"\x48", 1);
    asm_ok("bits 16\ndec si\n", (const unsigned char *)"\x4E", 1);

    /* ALU 累加器立即数：04/05、0C/0D、…、3C/3D；test 为 A8/A9。 */
    asm_ok("bits 16\nadd al, 0x12\n", (const unsigned char *)"\x04\x12", 2);
    asm_ok("bits 16\nadd ax, 0x1234\n",
           (const unsigned char *)"\x05\x34\x12", 3);
    asm_ok("bits 16\nadc al, 0x12\n", (const unsigned char *)"\x14\x12", 2);
    asm_ok("bits 16\nadc ax, 0x1234\n",
           (const unsigned char *)"\x15\x34\x12", 3);
    asm_ok("bits 16\nsub al, 0x12\n", (const unsigned char *)"\x2C\x12", 2);
    asm_ok("bits 16\nsub ax, 0x1234\n",
           (const unsigned char *)"\x2D\x34\x12", 3);
    asm_ok("bits 16\nsbb al, 0x12\n", (const unsigned char *)"\x1C\x12", 2);
    asm_ok("bits 16\nsbb ax, 0x1234\n",
           (const unsigned char *)"\x1D\x34\x12", 3);
    asm_ok("bits 16\ncmp al, 0x12\n", (const unsigned char *)"\x3C\x12", 2);
    asm_ok("bits 16\ncmp ax, 0x1234\n",
           (const unsigned char *)"\x3D\x34\x12", 3);
    asm_ok("bits 16\nand al, 0x12\n", (const unsigned char *)"\x24\x12", 2);
    asm_ok("bits 16\nand ax, 0x1234\n",
           (const unsigned char *)"\x25\x34\x12", 3);
    asm_ok("bits 16\nor al, 0x12\n", (const unsigned char *)"\x0C\x12", 2);
    asm_ok("bits 16\nor ax, 0x1234\n",
           (const unsigned char *)"\x0D\x34\x12", 3);
    asm_ok("bits 16\nxor al, 0x12\n", (const unsigned char *)"\x34\x12", 2);
    asm_ok("bits 16\nxor ax, 0x1234\n",
           (const unsigned char *)"\x35\x34\x12", 3);
    asm_ok("bits 16\ntest al, 0x12\n", (const unsigned char *)"\xA8\x12", 2);
    asm_ok("bits 16\ntest ax, 0x1234\n",
           (const unsigned char *)"\xA9\x34\x12", 3);
    /* 立即数放得进 imm8 时 ax 形式与 `83 /N+ib` 同长，NASM 选 83——05
     * 只在放不进 imm8 时出现，故 05 行排在 83 之后、81 之前。 */
    asm_ok("bits 16\nadd ax, 0x12\n",
           (const unsigned char *)"\x83\xC0\x12", 3);

    /* 别名：loopz/loopnz 与 loope/loopne 同编码；retn 与 ret 同编码。 */
    asm_ok("bits 16\nl:\nloopz l\n", (const unsigned char *)"\xE1\xFE", 2);
    asm_ok("bits 16\nl:\nloopnz l\n", (const unsigned char *)"\xE0\xFE", 2);
    asm_ok("bits 16\nretn\n", (const unsigned char *)"\xC3", 1);
    asm_ok("bits 16\nretn 4\n", (const unsigned char *)"\xC2\x04\x00", 3);

    /* 不改变：内存形式没有短编码，寄存器形式不是累加器。 */
    asm_ok("bits 16\nxchg ax, [bx]\n", (const unsigned char *)"\x87\x07", 2);
    asm_ok("bits 16\ninc word [bx]\n", (const unsigned char *)"\xFF\x07", 2);
    asm_ok("bits 16\ndec word [bx]\n", (const unsigned char *)"\xFF\x0F", 2);
    asm_ok("bits 16\nadd word [bx], 0x12\n",
           (const unsigned char *)"\x83\x07\x12", 3);
    asm_ok("bits 16\nadd byte [0x1234], 0x12\n",
           (const unsigned char *)"\x80\x06\x34\x12\x12", 5);
    asm_ok("bits 16\nmov al, [bx]\n", (const unsigned char *)"\x8A\x07", 2);
    /* 8 位 xchg 无短形式（NASM 编 86 C3，两者语义等价）。 */
    asm_ok("bits 16\nxchg al, bl\n", (const unsigned char *)"\x86\xD8", 2);
    /* 符号位移同样匹配 moffs（ADR-0016 / TC-016，原 ADR-0012 D5 已修订）。 */
    asm_ok("bits 16\nmov al, [msg]\nmsg: db 1\n",
           (const unsigned char *)"\xA0\x03\x00\x01", 4);

    /* bits 64：去 B16 后这几条改用短形式（ADR-0025 D1）；`inc` 仍回落
     * FF /0——`40` 在长模式是 REX 前缀，故 `$incdec gpr16` 用 N64。 */
    asm_ok("bits 64\ninc ax\n", (const unsigned char *)"\x66\xFF\xC0", 3);
    asm_ok("bits 64\nxchg ax, bx\n",
           (const unsigned char *)"\x66\x93", 2);
    asm_ok("bits 64\nadd al, 1\n", (const unsigned char *)"\x04\x01", 2);
    asm_ok("bits 64\nadd ax, 0x12\n",
           (const unsigned char *)"\x66\x83\xC0\x12", 4);
    asm_ok("bits 64\ntest al, 0x12\n",
           (const unsigned char *)"\xA8\x12", 2);
    /* 64 位下绝对地址走 ModRM + disp32，绝不编成 A0。 */
    asm_ok("bits 64\nmov al, [0x1234]\n",
           (const unsigned char *)"\x8A\x04\x25\x34\x12\x00\x00", 7);

    /* 负例：moffs 的偏移越界；宽度不符时回退 ModRM 并报宽度错。 */
    asm_fail("bits 16\nmov al, [0x10000]\n");
    asm_fail("bits 16\nmov al, word [0x1234]\n");


    /* ---------------- FIXED 的 n64 模式限定（ADR-0014 / TC-014） ----------------
     * 段寄存器 push/pop 的单字节形式（06/07/0E/16/17/1E/1F）自 8086 起
     * 可用，但 64 位模式整族被取消（只剩 fs/gs 的 0F A0/0F A8）。n64 是
     * only64 的镜像：判据是 bits == 64，不是「列出 16 与 32」。 */

    /* 64 位：七条全部报错。 */
    asm_fail_msg("bits 64\npush es\n", "is not available in 64-bit mode");
    asm_fail_msg("bits 64\npop es\n", "is not available in 64-bit mode");
    asm_fail_msg("bits 64\npush cs\n", "is not available in 64-bit mode");
    asm_fail_msg("bits 64\npush ss\n", "is not available in 64-bit mode");
    asm_fail_msg("bits 64\npop ss\n", "is not available in 64-bit mode");
    asm_fail_msg("bits 64\npush ds\n", "is not available in 64-bit mode");
    asm_fail_msg("bits 64\npop ds\n", "is not available in 64-bit mode");
    /* 16 位：七个单字节操作码零变化（此前的行为必须锁住）。 */
    asm_ok("bits 16\npush es\n", (const unsigned char *)"\x06", 1);
    asm_ok("bits 16\npop es\n", (const unsigned char *)"\x07", 1);
    asm_ok("bits 16\npush cs\n", (const unsigned char *)"\x0E", 1);
    asm_ok("bits 16\npush ss\n", (const unsigned char *)"\x16", 1);
    asm_ok("bits 16\npop ss\n", (const unsigned char *)"\x17", 1);
    asm_ok("bits 16\npush ds\n", (const unsigned char *)"\x1E", 1);
    asm_ok("bits 16\npop ds\n", (const unsigned char *)"\x1F", 1);
    /* n64 只挡段寄存器的单字节形式，同族的 gpr/mem 形式不受影响。 */
    asm_ok("bits 64\npush rax\n", (const unsigned char *)"\x50", 1);
    asm_ok("bits 64\npop rbx\n", (const unsigned char *)"\x5B", 1);
    asm_ok("bits 64\npush [rax]\n", (const unsigned char *)"\xFF\x30", 2);
    /* fs/gs 在 TC-017 已登记为段寄存器（ADR-0017）：64 位模式下它们是
     * 仅存的两个段寄存器，走 0F A0-A1 / 0F A8-A9（16 位与 64 位同字节）。 */
    asm_ok("bits 64\npush fs\n", (const unsigned char *)"\x0F\xA0", 2);
    asm_ok("bits 64\npop fs\n", (const unsigned char *)"\x0F\xA1", 2);
    asm_ok("bits 64\npush gs\n", (const unsigned char *)"\x0F\xA8", 2);
    asm_ok("bits 64\npop gs\n", (const unsigned char *)"\x0F\xA9", 2);


    /* ---------------- 标签名不得是寄存器或宽度词（ADR-0015 / TC-015） ----------------
     * 判据不是「保留字清单」，而是「这个名字在操作数位置会不会被优先
     * 解释成别的东西」：被吃掉的标签永远引用不到（`ax:` 之后 `jmp ax`
     * 编成 FF E0），所以拒绝；助记符、伪指令、修饰词、前缀词只占语句
     * 位置，定义后仍能 `jmp` 引用，一律放行。 */

    /* 寄存器类 9 条：通用、段、向量、64 位与 x87 栈寄存器。 */
    asm_fail_msg("bits 16\nax: nop\n", "label name 'ax' is a register");
    asm_fail_msg("bits 16\nal: nop\n", "label name 'al' is a register");
    asm_fail_msg("bits 16\nes: nop\n", "label name 'es' is a register");
    asm_fail_msg("bits 16\ncs: nop\n", "label name 'cs' is a register");
    asm_fail_msg("bits 16\nss: nop\n", "label name 'ss' is a register");
    asm_fail_msg("bits 16\nds: nop\n", "label name 'ds' is a register");
    asm_fail_msg("bits 16\nxmm0: nop\n", "label name 'xmm0' is a register");
    asm_fail_msg("bits 16\nrax: nop\n", "label name 'rax' is a register");
    asm_fail_msg("bits 16\nst: nop\n", "label name 'st' is a register");
    /* st0..st7 自 ADR-0031 D4 起也是寄存器名（`fadd st0, st1`）。 */
    asm_fail_msg("bits 16\nst0: nop\n", "label name 'st0' is a register");
    asm_fail_msg("bits 16\nst7: nop\n", "label name 'st7' is a register");
    /* 判定不分大小写：符号本身区分大小写，但这张表按寄存器匹配。 */
    asm_fail_msg("bits 16\nAX: nop\n", "label name 'AX' is a register");
    /* 尺寸前缀词 5 条。 */
    asm_fail_msg("bits 16\nbyte: nop\n",
                 "label name 'byte' is a size specifier");
    asm_fail_msg("bits 16\nword: nop\n",
                 "label name 'word' is a size specifier");
    asm_fail_msg("bits 16\ndword: nop\n",
                 "label name 'dword' is a size specifier");
    asm_fail_msg("bits 16\nqword: nop\n",
                 "label name 'qword' is a size specifier");
    asm_fail_msg("bits 16\ntword: nop\n",
                 "label name 'tword' is a size specifier");
    /* 正例：语句级关键字当标签仍可定义、可引用（90 + EB FD）。 */
    asm_ok("bits 16\nstart: nop\n", (const unsigned char *)"\x90", 1);
    asm_ok("bits 16\nmov: nop\njmp mov\n",
           (const unsigned char *)"\x90\xEB\xFD", 3);
    asm_ok("bits 16\norg: nop\njmp org\n",
           (const unsigned char *)"\x90\xEB\xFD", 3);
    asm_ok("bits 16\nbits: nop\njmp bits\n",
           (const unsigned char *)"\x90\xEB\xFD", 3);
    asm_ok("bits 16\nfar: nop\njmp far\n",
           (const unsigned char *)"\x90\xEB\xFD", 3);
    asm_ok("bits 16\nshort: nop\njmp short\n",
           (const unsigned char *)"\x90\xEB\xFD", 3);
    asm_ok("bits 16\nrep: nop\njmp rep\n",
           (const unsigned char *)"\x90\xEB\xFD", 3);
    /* 整名匹配：近似名不是保留词。 */
    asm_ok("bits 16\n_cs: nop\njmp _cs\n",
           (const unsigned char *)"\x90\xEB\xFD", 3);
    asm_ok("bits 16\nst8: nop\njmp st8\n",
           (const unsigned char *)"\x90\xEB\xFD", 3);
    /* 局部标签豁免：`.ax` / `.loop` 是另一个记号，没被吃掉。 */
    asm_ok("bits 16\nbase: nop\n.ax: nop\njmp .ax\n",
           (const unsigned char *)"\x90\x90\xEB\xFD", 4);
    asm_ok("bits 16\nstart: nop\n.loop: jmp .loop\n",
           (const unsigned char *)"\x90\xEB\xFE", 3);
    /* 段前缀词与方括号内的段超越不受影响（ADR-0013 / ADR-0009）。 */
    asm_ok("bits 16\ncs xlatb\n", (const unsigned char *)"\x2E\xD7", 2);
    asm_ok("bits 16\nmov ax, cs:[si]\n",
           (const unsigned char *)"\x2E\x8B\x04", 3);


    /* ---------------- 清单输出（LangAsmOptions.listing / --list） ---------------- */

    /* bin + 16 位：段标记、4 位地址列、字节列与源码列；清单不改变输出字节 */
    {
        static const char src[] = "bits 16\n"
                                  "org 0x100\n"
                                  "start:\n"
                                  "    mov dx, msg\n"
                                  "    mov ah, 9\n"
                                  "    int 0x21\n"
                                  "msg: db \"hi$\", 0\n";
        static const unsigned char want[] = {0xBA, 0x07, 0x01, 0xB4, 0x09,
                                             0xCD, 0x21, 0x68, 0x69, 0x24,
                                             0x00};
        SBuf        lst, bin;
        bool        ok = asm_listing(src, LANG_FMT_BIN, &lst, &bin);
        const char *t = lst.data ? lst.data : "";
        const char *l;

        CHECK(ok);
        if (ok) {
            g_checks++;
            if (bin.len != sizeof want || memcmp(bin.data, want, bin.len) != 0) {
                g_failures++;
                fprintf(stderr,
                        "FAIL %s:%d: listing changed the output bytes\n",
                        __FILE__, __LINE__);
            }
        }
        CHECK_STR(list_line_copy(t, 0), "; tatum listing for <test>");
        CHECK_STR(list_line_copy(t, 1), "; format bin");
        /* bits 16 之前的语句还不知道 org，基址为 0 */
        l = list_nth_line(t, 2);
        CHECK(l && strncmp(l, "    1  0000", 11) == 0);
        CHECK(line_ends_with(l, "bits 16"));
        l = list_nth_line(t, 3);
        CHECK(l && strncmp(l, "    2  0100", 11) == 0);
        CHECK(line_ends_with(l, "org 0x100"));
        /* 进入 .text 时出现一次段标记，之后的语句共用 */
        CHECK_STR(list_line_copy(t, 4), "; section .text");
        /* 纯标签语句：地址照常，字节列为空 */
        l = list_nth_line(t, 5);
        CHECK(l && strncmp(l, "    3  0100", 11) == 0);
        CHECK(l && l[13] == ' ');
        CHECK(line_ends_with(l, "start:"));
        /* 指令行：字节列自地址列后两格起，源码列在行尾 */
        l = list_nth_line(t, 6);
        CHECK(l && strncmp(l, "    4  0100", 11) == 0);
        CHECK(l && strncmp(l + 13, "BA 07 01", 8) == 0);
        CHECK(line_ends_with(l, "mov dx, msg"));
        l = list_nth_line(t, 7);
        CHECK(l && strncmp(l + 13, "B4 09", 5) == 0);
        CHECK(line_ends_with(l, "mov ah, 9"));
        l = list_nth_line(t, 8);
        CHECK(l && strncmp(l + 13, "CD 21", 5) == 0);
        CHECK(line_ends_with(l, "int 0x21"));
        /* 数据行 + 标签前缀 */
        l = list_nth_line(t, 9);
        CHECK(l && strncmp(l, "    7  0107", 11) == 0);
        CHECK(l && strncmp(l + 13, "68 69 24 00", 11) == 0);
        CHECK(line_ends_with(l, "msg: db \"hi$\", 0"));
        /* 10 行：2 行表头 + 1 行段标记 + 7 条语句；之后是符号表与
         * 交叉引用两节（ADR-0028），`start` 与 `msg` 各定义一次、各被引用一次 */
        CHECK_STR(list_line_copy(t, 10), "");
        CHECK_STR(list_line_copy(t, 11), "; symbols (2)");
        l = list_nth_line(t, 12);
        CHECK(l && strncmp(l, "name ", 5) == 0);
        l = list_nth_line(t, 13);
        CHECK(l && strncmp(l, "start", 5) == 0 &&
              strstr(l, "0100") != NULL && strstr(l, ".text") != NULL);
        l = list_nth_line(t, 14);
        CHECK(l && strncmp(l, "msg", 3) == 0 && strstr(l, "0107") != NULL);
        CHECK_STR(list_line_copy(t, 15), "");
        CHECK_STR(list_line_copy(t, 16), "; xref (1)");
        l = list_nth_line(t, 17);
        CHECK(l && strncmp(l, "symbol", 6) == 0);
        /* 只有 msg 被引用（start 只被定义，不进 xref） */
        l = list_nth_line(t, 18);
        CHECK(l && strncmp(l, "msg", 3) == 0 &&
              line_ends_with(l, "4:13 A")); /* 4 行 13 列：`mov dx, msg` 的
                                           * `msg` 起始列（ADR-0062 D2） */
        /* 统计附录（ADR-0060）：按节头定位，不写死行号 */
        {
            int st = list_find_section(t, "; stats (");
            CHECK(st == 18 + 2); /* 空行 + 表头 */
            CHECK_STR(list_line_copy(t, 20), "; stats (1 section)");
            l = list_nth_line(t, 21);
            CHECK(l && strncmp(l, "name ", 5) == 0);
            /* .text：3 条指令共 3+2+2=7 字节，加 `msg: db "hi$", 0` 的 4 字节 */
            l = list_nth_line(t, 22);
            CHECK(l && strncmp(l, ".text", 5) == 0 &&
                  strstr(l, " 000B") != NULL);
            l = list_nth_line(t, 23);
            CHECK(l && strncmp(l, "; total", 7) == 0 &&
                  strstr(l, " 000B") != NULL);
            /* 总计 7 条语句（`bits 16`/`org` 尚未进段，只进总计），
             * 其中 3 条指令、1 条数据声明，其余是布局类 */
            CHECK(l && strstr(l, "      7      3      1") != NULL);
            CHECK(list_nth_line(t, 24) == NULL);
        }
        sbuf_free(&lst);
        sbuf_free(&bin);
    }

    /* [list -]/[list +]（ADR-0210 / TC-298）：只控制清单是否输出该行，
     * 目标字节不变；`[list -]` 行本身仍在，`[list +]` 行本身被隐藏。 */
    {
        static const char src[] = "bits 16\n"
                                  "db 1\n"
                                  "[list -]\n"
                                  "db 2\n"
                                  "[list +]\n"
                                  "db 3\n";
        static const unsigned char want[] = {0x01, 0x02, 0x03};
        SBuf        lst, bin;
        bool        ok = asm_listing_nasm(src, LANG_FMT_BIN, &lst, &bin);
        const char *t = lst.data ? lst.data : "";
        CHECK(ok);
        CHECK(bin.len == sizeof want);
        if (bin.len == sizeof want) {
            CHECK(memcmp(bin.data, want, sizeof want) == 0);
        }
        CHECK(strstr(t, "db 1") != NULL);
        CHECK(strstr(t, "[list -]") != NULL);
        CHECK(strstr(t, "db 2") == NULL);
        CHECK(strstr(t, "[list +]") == NULL);
        CHECK(strstr(t, "db 3") != NULL);
        sbuf_free(&lst);
        sbuf_free(&bin);
    }
    {
        LangAsmOptions aopt;
        SBuf           lst;
        memset(&aopt, 0, sizeof aopt);
        aopt.nasm = 1;
        /* NASM 只看首个参数记号的首字符：+/-、-x、++ 都按首字符生效。 */
        CHECK(asm_listing_nasm("bits 16\n[list +/-]\ndb 1\n", LANG_FMT_BIN,
                               &lst, NULL));
        sbuf_free(&lst);
        CHECK(asm_listing_nasm("bits 16\n[list -x]\ndb 1\n", LANG_FMT_BIN,
                               &lst, NULL));
        sbuf_free(&lst);
        CHECK(asm_listing_nasm("bits 16\n[list ++]\ndb 1\n", LANG_FMT_BIN,
                               &lst, NULL));
        sbuf_free(&lst);
        /* 缺参数与首字符非法都报 AS280，且不依赖 --list 是否给出。 */
        asm_fail_msg_opt("bits 16\n[list]\n", &aopt,
                         "requires '+' or '-'");
        asm_fail_msg_opt("bits 16\n[list foo]\n", &aopt,
                         "invalid parameter to [list] directive");
        asm_fail_msg_opt("bits 16\n[list x-]\n", &aopt,
                         "invalid parameter to [list] directive");
        /* 默认方言仍不认方括号伪指令。 */
        asm_fail_msg("bits 16\n[list -]\n",
                     "expected label, directive or instruction");
    }

    /* [warning ±class] / [warning error=class]（ADR-0211 / TC-299）：
     * 只覆盖收窄点越界策略；- 静默截断、+ 警告截断、error= 报错；
     * 未知类别与缺参数静默忽略。 */
    {
        static const unsigned char want2c[] = {0x2C};
        static const unsigned char want1[] = {0x01};
        LangAsmOptions aopt;
        memset(&aopt, 0, sizeof aopt);
        aopt.nasm = 1;
        asm_ok_opt("bits 16\n[warning -number-overflow]\ndb 300\n", &aopt,
                   want2c, sizeof want2c);
        asm_ok_opt("bits 16\n[warning +number-overflow]\ndb 300\n", &aopt,
                   want2c, sizeof want2c);
        asm_ok_opt("bits 16\n[warning -all]\ndb 300\n", &aopt, want2c,
                   sizeof want2c);
        asm_ok_opt("bits 16\n[warning +all]\ndb 300\n", &aopt, want2c,
                   sizeof want2c);
        asm_ok_opt("bits 16\n[warning foo]\ndb 1\n", &aopt, want1,
                   sizeof want1);
        asm_ok_opt("bits 16\n[warning]\ndb 1\n", &aopt, want1, sizeof want1);
        /* 默认档仍是错误；error= 覆盖为错误；后写的开关覆盖前写的。 */
        asm_fail_msg_opt("bits 16\ndb 300\n", &aopt, "out of range");
        asm_fail_msg_opt(
            "bits 16\n[warning error=number-overflow]\ndb 300\n", &aopt,
            "out of range");
        asm_fail_msg_opt("bits 16\n[warning error=all]\ndb 300\n", &aopt,
                         "out of range");
        asm_fail_msg_opt("bits 16\n[warning -number-overflow]\n"
                         "[warning error=all]\ndb 300\n",
                         &aopt, "out of range");
        /* 用 warn 档作基线，证明 error= 确实把警告升成错误，而不是默认档
         * 本来就报错；− 确实把 AS241 静音。 */
        aopt.number_overflow = 1;
        asm_fail_msg_opt(
            "bits 16\n[warning error=number-overflow]\ndb 300\n", &aopt,
            "out of range");
        asm_fail_msg_opt("bits 16\n[warning error=all]\ndb 300\n", &aopt,
                         "out of range");
        asm_ok_diag_opt("bits 16\n[warning +number-overflow]\ndb 300\n",
                        &aopt, "out of range", true);
        asm_ok_diag_opt("bits 16\n[warning -number-overflow]\ndb 300\n",
                        &aopt, "out of range", false);
        asm_ok_diag_opt("bits 16\n[warning -all]\ndb 300\n", &aopt,
                        "out of range", false);
        aopt.number_overflow = 0;
        /* 默认方言仍不认方括号伪指令。 */
        asm_fail_msg("bits 16\n[warning -all]\ndb 1\n",
                     "expected label, directive or instruction");
    }

    /* [map]（ADR-0212 / TC-300）：摘要/完整、stdout/文件、第一条生效。 */
    {
        static const char src[] = "bits 16\n"
                                  "[map all m.map]\n"
                                  "org 0x100\n"
                                  "section .text\n"
                                  "start: nop\n"
                                  "next: jmp start\n"
                                  "section .data\n"
                                  "msg: db \"hi\", 0\n";
        LangAsmOptions aopt;
        SBuf           mb, out;
        const char    *path = NULL;
        const char    *t;
        memset(&aopt, 0, sizeof aopt);
        aopt.nasm = 1;
        aopt.map = &mb;
        aopt.map_path_out = &path;
        aopt.output_name = "out.bin";
        sbuf_init(&mb);
        CHECK(asm_src_opt(src, &aopt, &out));
        t = mb.data ? mb.data : "";
        CHECK(path != NULL && strcmp(path, "m.map") == 0);
        CHECK(strstr(t, "tatum Map file") != NULL);
        CHECK(strstr(t, "Source file:  <test>") != NULL);
        CHECK(strstr(t, "Output file:  out.bin") != NULL);
        CHECK(strstr(t, "00000100") != NULL);
        CHECK(strstr(t, "Sections (summary)") != NULL);
        CHECK(strstr(t, "progbits") != NULL);
        CHECK(strstr(t, "---- Section .text") != NULL);
        CHECK(strstr(t, "Real              Virtual") != NULL);
        CHECK(strstr(t, "start") != NULL);
        CHECK(strstr(t, "msg") != NULL);
        sbuf_free(&mb);
        sbuf_free(&out);
    }
    {
        /* 摘要形式没有段详情/符号；无文件名回传 NULL（stdout）。 */
        static const char src[] = "bits 16\n[map m2.map]\nsection .text\n"
                                  "x: db 1\n";
        LangAsmOptions aopt;
        SBuf           mb, out;
        const char    *path = NULL;
        const char    *t;
        memset(&aopt, 0, sizeof aopt);
        aopt.nasm = 1;
        aopt.map = &mb;
        aopt.map_path_out = &path;
        aopt.output_name = "out.bin";
        sbuf_init(&mb);
        CHECK(asm_src_opt(src, &aopt, &out));
        t = mb.data ? mb.data : "";
        CHECK(path != NULL && strcmp(path, "m2.map") == 0);
        CHECK(strstr(t, "Sections (summary)") != NULL);
        CHECK(strstr(t, "Sections (detailed)") == NULL);
        CHECK(strstr(t, "---- Section") == NULL);
        sbuf_free(&mb);
        sbuf_free(&out);
    }
    {
        /* `[map]` 与 `[map all]` 都写 stdout；第一条生效。 */
        LangAsmOptions aopt;
        SBuf           mb, out;
        const char    *path = (const char *)1;
        memset(&aopt, 0, sizeof aopt);
        aopt.nasm = 1;
        aopt.map = &mb;
        aopt.map_path_out = &path;
        aopt.output_name = "out.bin";
        sbuf_init(&mb);
        CHECK(asm_src_opt("bits 16\n[map]\ndb 1\n", &aopt, &out));
        CHECK(path == NULL);
        sbuf_free(&mb);
        sbuf_free(&out);
        path = (const char *)1;
        sbuf_init(&mb);
        CHECK(asm_src_opt("bits 16\n[map first.map]\n[map second.map]\n"
                          "db 1\n",
                          &aopt, &out));
        CHECK(path != NULL && strcmp(path, "first.map") == 0);
        sbuf_free(&mb);
        sbuf_free(&out);
    }
    asm_fail_msg("bits 16\n[map]\ndb 1\n",
                 "expected label, directive or instruction");

    /* 64 位：地址列 8 位宽；超长字节按每行 8 个续行，续行只有字节列 */
    {
        static const char src[] =
            "mov rax, 1\n"
            "db 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12\n";
        SBuf        lst;
        bool        ok = asm_listing(src, LANG_FMT_BIN, &lst, NULL);
        const char *t = lst.data ? lst.data : "";
        const char *l;

        CHECK(ok);
        /* 第一条语句建默认段 .text，段标记出现在它之前 */
        CHECK_STR(list_line_copy(t, 2), "; section .text");
        l = list_nth_line(t, 3);
        CHECK(l && strncmp(l, "    1  00000000", 15) == 0);
        /* 非负 32 位常量走零扩展短形式（ADR-0032 D1），5 字节 */
        CHECK(l && strncmp(l + 17, "B8 01 00 00 00", 14) == 0);
        CHECK(line_ends_with(l, "mov rax, 1"));
        /* 第 2 条语句从 00000005 开始，12 字节拆成 8 + 4 两行 */
        l = list_nth_line(t, 4);
        CHECK(l && strncmp(l, "    2  00000005", 15) == 0);
        CHECK(l && strncmp(l + 17, "01 02 03 04 05 06 07 08", 23) == 0);
        /* 续行：行号列与地址列都是空格，字节从同一列开始，且行尾无空白 */
        l = list_nth_line(t, 5);
        CHECK(l && strncmp(l, "                 09 0A 0B 0C", 28) == 0);
        CHECK(l && l[28] == '\n');
        /* 无符号文件：只留两行计数，不放空表头（ADR-0028） */
        CHECK_STR(list_line_copy(t, 6), "");
        CHECK_STR(list_line_copy(t, 7), "; symbols (0)");
        CHECK_STR(list_line_copy(t, 8), "");
        CHECK_STR(list_line_copy(t, 9), "; xref (0)");
        {
            int st = list_find_section(t, "; stats (");
            CHECK(st == 11);
            CHECK_STR(list_line_copy(t, (size_t)st), "; stats (1 section)");
            /* .text = 5 字节指令 + 12 字节数据；insns 1、data 1 */
            l = list_nth_line(t, (size_t)st + 2);
            CHECK(l && strncmp(l, ".text", 5) == 0 &&
                  strstr(l, " 00000011      2      1      1") != NULL);
            l = list_nth_line(t, (size_t)st + 3);
            CHECK(l && strncmp(l, "; total", 7) == 0 &&
                  strstr(l, "      2      1      1") != NULL);
            CHECK(list_nth_line(t, (size_t)st + 4) == NULL);
        }
        sbuf_free(&lst);
    }

    /* elf64：地址是节内偏移，每个节切换都打段标记；nobits 的 res* 无字节 */
    {
        static const char src[] = "section .text\n"
                                  "    mov eax, 60\n"
                                  "section .data\n"
                                  "    db 1\n"
                                  "section .bss\n"
                                  "    resb 4\n";
        SBuf        lst;
        bool        ok = asm_listing(src, LANG_FMT_ELF64, &lst, NULL);
        const char *t = lst.data ? lst.data : "";
        const char *l = NULL;
        int         markers = 0;

        CHECK(ok);
        CHECK_STR(list_line_copy(t, 1), "; format elf64");
        for (const char *p = t; (p = strstr(p, "; section ")) != NULL; p++) {
            markers++;
        }
        CHECK_I64(markers, 3);
        l = list_nth_line(t, 2);
        CHECK_STR(list_line_copy(t, 2), "; section .text");
        l = list_nth_line(t, 3);
        CHECK(l && strncmp(l, "    1  00000000", 15) == 0);
        CHECK(line_ends_with(l, "section .text"));
        /* .data 的地址重新从 0 开始（节内偏移） */
        l = list_nth_line(t, 5);
        CHECK_STR(list_line_copy(t, 5), "; section .data");
        l = list_nth_line(t, 7);
        CHECK(l && strncmp(l, "    4  00000000", 15) == 0);
        CHECK(line_ends_with(l, "db 1"));
        /* nobits：resb 不写字节，字节列留空 */
        l = list_nth_line(t, 8);
        CHECK_STR(list_line_copy(t, 8), "; section .bss");
        l = list_nth_line(t, 10);
        CHECK(l && strncmp(l, "    6  00000000", 15) == 0);
        CHECK(l && l[17] == ' ');
        CHECK(line_ends_with(l, "resb 4  ; 占 4 字节"));
        /* 统计附录：nobits 段照列——`size` 有值、两条为 0（ADR-0060 D4） */
        {
            int st = list_find_section(t, "; stats (");
            CHECK(st > 0);
            CHECK_STR(list_line_copy(t, (size_t)st), "; stats (3 sections)");
            l = list_nth_line(t, (size_t)st + 2);
            CHECK(l && strncmp(l, ".text", 5) == 0 &&
                  strstr(l, " 00000005      2      1      0") != NULL);
            l = list_nth_line(t, (size_t)st + 3);
            CHECK(l && strncmp(l, ".data", 5) == 0 &&
                  strstr(l, " 00000001      2      0      1") != NULL);
            l = list_nth_line(t, (size_t)st + 4);
            CHECK(l && strncmp(l, ".bss", 4) == 0 &&
                  strstr(l, " 00000004      2      0      0") != NULL);
        }
        sbuf_free(&lst);
    }

    /* 空源码：只有两行表头，没有段标记也没有语句行 */
    {
        SBuf        lst;
        bool        ok = asm_listing("", LANG_FMT_BIN, &lst, NULL);
        const char *t = lst.data ? lst.data : "";
        const char *l;

        CHECK(ok);
        CHECK_STR(list_line_copy(t, 0), "; tatum listing for <test>");
        CHECK_STR(list_line_copy(t, 1), "; format bin");
        CHECK_STR(list_line_copy(t, 2), "");
        CHECK_STR(list_line_copy(t, 3), "; symbols (0)");
        CHECK_STR(list_line_copy(t, 4), "");
        CHECK_STR(list_line_copy(t, 5), "; xref (0)");
        {
            int st = list_find_section(t, "; stats (");
            CHECK(st == 7);
            /* 一个段都没有：仍然给出全 0 的总计行（有 `; stats (0 …)` 才
             * 能区分「没有段」与「这一段没输出」） */
            CHECK_STR(list_line_copy(t, 7), "; stats (0 sections)");
            l = list_nth_line(t, 8);
            CHECK(l && strncmp(l, "; total", 7) == 0 &&
                  strstr(l, "      0      0      0") != NULL);
            CHECK(list_nth_line(t, 9) == NULL);
        }
        sbuf_free(&lst);
    }

    /* 64 位 bin + 多段：align 的填充字节进字节列；段切换后地址按拼接偏移
     * 继续而不是归零（bin 没有节的概念） */
    {
        static const char src[] = "section .text\n"
                                  "    db 1\n"
                                  "    align 8\n"
                                  "    db 2\n"
                                  "section .data\n"
                                  "    db 3\n";
        SBuf        lst;
        bool        ok = asm_listing(src, LANG_FMT_BIN, &lst, NULL);
        const char *t = lst.data ? lst.data : "";
        const char *l;

        CHECK(ok);
        CHECK_STR(list_line_copy(t, 2), "; section .text");
        /* section 语句本身也占一行，地址是进入该段时的偏移 */
        l = list_nth_line(t, 3);
        CHECK(l && strncmp(l, "    1  00000000", 15) == 0);
        CHECK(line_ends_with(l, "section .text"));
        /* align 8 在偏移 1 处补齐 7 字节，填充值是 0 */
        l = list_nth_line(t, 5);
        CHECK(l && strncmp(l, "    3  00000001", 15) == 0);
        CHECK(l && strncmp(l + 17, "00 00 00 00 00 00 00", 20) == 0);
        CHECK(line_ends_with(l, "align 8"));
        l = list_nth_line(t, 6);
        CHECK(l && strncmp(l, "    4  00000008", 15) == 0);
        /* .data 在 bin 中接着 .text 排：地址 00000009，段标记重新出现 */
        CHECK_STR(list_line_copy(t, 7), "; section .data");
        l = list_nth_line(t, 9);
        CHECK(l && strncmp(l, "    6  00000009", 15) == 0);
        CHECK(l && strncmp(l + 17, "03", 2) == 0);
        /* 无符号文件：只留两行计数（ADR-0028） */
        CHECK_STR(list_line_copy(t, 10), "");
        CHECK_STR(list_line_copy(t, 11), "; symbols (0)");
        CHECK_STR(list_line_copy(t, 12), "");
        CHECK_STR(list_line_copy(t, 13), "; xref (0)");
        {
            int st = list_find_section(t, "; stats (");
            CHECK(st == 15);
            CHECK_STR(list_line_copy(t, 15), "; stats (2 sections)");
            /* .text 9 字节（1 + 7 填充 + 1）、4 条语句里 2 条数据声明；
             * `align` 归布局类——它写字节但不是指令（ADR-0060 D3） */
            l = list_nth_line(t, 17);
            CHECK(l && strncmp(l, ".text", 5) == 0 &&
                  strstr(l, " 00000009      4      0      2") != NULL);
            l = list_nth_line(t, 18);
            CHECK(l && strncmp(l, ".data", 5) == 0 &&
                  strstr(l, " 00000001      2      0      1") != NULL);
            l = list_nth_line(t, 19);
            CHECK(l && strncmp(l, "; total", 7) == 0 &&
                  strstr(l, " 0000000A      6      0      3") != NULL);
            CHECK(list_nth_line(t, 20) == NULL);
        }
        sbuf_free(&lst);
    }

    /* ---------------- 清单的符号表与交叉引用（ADR-0028 / TC-029） ----------------
     * 符号表按定义顺序、value 与语句行地址同算法；xref 只列有引用的符号、
     * 行号升序去重、按首次引用行排序；局部标签用完整名。 */
    {
        static const char src[] = "bits 16\n"
                                  "org 0x100\n"
                                  "main:\n"
                                  ".loop:\n"
                                  "    mov dx, msg\n"
                                  "    jmp .loop\n"
                                  "msg: db \"hi$\", 0\n";
        SBuf        lst;
        bool        ok = asm_listing(src, LANG_FMT_BIN, &lst, NULL);
        const char *t = lst.data ? lst.data : "";
        const char *l;

        CHECK(ok);
        /* 符号表：3 个定义，局部标签以完整名 main.loop 出现 */
        CHECK(strstr(t, "; symbols (3)") != NULL);
        l = strstr(t, "main.loop");
        CHECK(l != NULL && strstr(l, ".text") != NULL);
        /* xref：main.loop 与 msg 各一条；main 只被定义、不进 xref */
        l = strstr(t, "; xref (2)");
        CHECK(l != NULL);
        l = strstr(t, "msg");
        CHECK(l != NULL);
        sbuf_free(&lst);
    }

    /* ---------------- 源位置标记（ADR-0063 / TC-094） ----------------
     * 输入带 `%line` 时清单**三处坐标**（语句行、符号 `line`、xref `refs`）
     * 都切到源行，宏体语句行尾标出来源；标记本身不算语句，统计不变。
     * `.pp` 行序是 2/4/5/6/7/8/9 的上文，源行是 4/5/9/9/5。 */
    {
        SBuf lst;
        bool ok = asm_listing("%line 4 \"src.asm\"\n"
                              "bits 16\n"
                              "%line 5 \"src.asm\"\n"
                              "start:\n"
                              "%line 9 \"src.asm\" \"emit\"\n"
                              "    dw start\n"
                              "    dw start - start\n"
                              "%line 5 \"src.asm\"\n"
                              "    dw start\n",
                              LANG_FMT_BIN, &lst, NULL);
        const char *t = lst.data ? lst.data : "";
        const char *l;

        CHECK(ok);
        /* 表头补源文件（D7：有标记才补，无标记一字不动） */
        CHECK_STR(list_line_copy(t, 0),
                  "; tatum listing for <test> (source src.asm)");
        l = list_nth_line(t, 2);
        CHECK(l && strncmp(l, "    4  0000", 11) == 0);
        l = list_nth_line(t, 4);
        CHECK(l && strncmp(l, "    5  0000", 11) == 0);
        /* 宏体两行都取**调用点**源行 9（`__LINE__` 口径），行尾标出宏名 */
        l = list_nth_line(t, 5);
        CHECK(l && strncmp(l, "    9  0000", 11) == 0);
        CHECK(line_ends_with(l, "dw start  ; <- %emit"));
        l = list_nth_line(t, 6);
        CHECK(l && strncmp(l, "    9  0002", 11) == 0);
        CHECK(line_ends_with(l, "dw start - start  ; <- %emit"));
        /* 宏调用之后的语句回到自己的源行，且没有宏名标注 */
        l = list_nth_line(t, 7);
        CHECK(l && strncmp(l, "    5  0004", 11) == 0);
        CHECK(line_ends_with(l, "dw start"));
        CHECK(l && strstr(l, "<- %") == NULL);
        /* 符号表的 line 同步到源行 */
        {
            int sy = list_find_section(t, "; symbols (");
            CHECK(sy > 0);
            l = list_nth_line(t, (size_t)sy + 2);
            CHECK(l && strncmp(l, "start", 5) == 0 && line_ends_with(l, "5"));
        }
        /* xref：宏体内两处引用共用一个调用点 → 去重成一条 `9`（只到行，
         * 列在展开文本里没有源意义）；宏外的引用仍是 `行:列`（D6）。
         * 排序按**映射后的源位置**（ADR-0064 D6），所以行 5 在前。 */
        {
            int xr = list_find_section(t, "; xref (");
            CHECK(xr > 0);
            l = list_nth_line(t, (size_t)xr + 2);
            CHECK(l && strncmp(l, "start", 5) == 0 &&
                  line_ends_with(l, "5:8 A, 9 A"));
        }
        /* 标记不产生语句：`.text` 里 1 条标签 + 3 条数据，`bits 16` 进总计 */
        {
            int st = list_find_section(t, "; stats (");
            CHECK(st > 0);
            l = list_nth_line(t, (size_t)st + 2);
            CHECK(l && strncmp(l, ".text", 5) == 0 && strstr(l, " 0006") &&
                  strstr(l, "     4      0      3") != NULL);
            l = list_nth_line(t, (size_t)st + 3);
            CHECK(l && strncmp(l, "; total", 7) == 0 &&
                  strstr(l, "     5      0      3") != NULL);
        }
        sbuf_free(&lst);
    }

    /* ---------------- 展开链增强（ADR-0106 D1/D2/D4） ----------------
     * D1：`#at` 给每层宏的调用点，按宏帧顺序与链里的宏名一一配对
     * （链里的 `@n` 不消费 `#at`）；D2：`%rep` 的总轮数写成 `@<i>/<n>`，
     * 旧形态 `@<n>` 仍被接受；D4：nobits 段「有大小没字节」的行标出占用。 */
    {
        SBuf lst;
        bool ok = asm_listing("%line 5 \"s.asm\"\n"
                              "bits 16\n"
                              "%line 9 \"s.asm\" \"m\" \"outer\""
                              " \"#at\" \"s.asm\" \"9\""
                              " \"#at\" \"main.asm\" \"3\"\n"
                              "    dw 0\n",
                              LANG_FMT_BIN, &lst, NULL);
        const char *t = lst.data ? lst.data : "";

        CHECK(ok);
        CHECK(strstr(t, "dw 0  ; <- %m (s.asm:9) <- %outer (main.asm:3)") !=
              NULL);
        sbuf_free(&lst);
    }
    {
        SBuf lst;
        bool ok = asm_listing("%line 5 \"s.asm\"\n"
                              "bits 16\n"
                              "%line 9 \"s.asm\" \"@2/5\" \"m\""
                              " \"#at\" \"a.asm\" \"7\"\n"
                              "    dw 0\n"
                              "%line 9 \"s.asm\" \"m\" \"@2\"\n"
                              "    dw 0\n",
                              LANG_FMT_BIN, &lst, NULL);
        const char *t = lst.data ? lst.data : "";

        CHECK(ok);
        /* 轮次字段在链首，`#at` 只配给紧跟着的宏名 */
        CHECK(strstr(t, "dw 0  ; <- @2/5 <- %m (a.asm:7)") != NULL);
        /* 旧形态：没有总数、也没有 `#at` 时链保持原样 */
        CHECK(strstr(t, "dw 0  ; <- %m <- @2") != NULL);
        sbuf_free(&lst);
    }
    {
        SBuf lst;
        bool ok = asm_listing("section .data\n"
                              "    db 1\n"
                              "section .bss\n"
                              "    resb 16\n"
                              "    resd 2\n",
                              LANG_FMT_ELF64, &lst, NULL);
        const char *t = lst.data ? lst.data : "";

        CHECK(ok);
        CHECK(strstr(t, "resb 16  ; 占 16 字节") != NULL);
        CHECK(strstr(t, "resd 2  ; 占 8 字节") != NULL);
        /* 有字节的行由字节列说明长度，不再重复 */
        CHECK(strstr(t, "db 1  ; 占") == NULL);
        sbuf_free(&lst);
    }

    /* `%line` 的形态错误一律 AS240（一类六文案，逐条给不同的偏差点） */
    asm_fail_msg("%line 4\n"
                 "bits 16\n",
                 "malformed source marker: expected %line <line>");
    asm_fail_msg("%line 0 \"a.asm\"\n"
                 "bits 16\n",
                 "line numbers start at 1");
    asm_fail_msg("%line 0x10 \"a.asm\"\n"
                 "bits 16\n",
                 "line number must be decimal");
    asm_fail_msg("%line 4 5\n"
                 "bits 16\n",
                 "file name must be a quoted string");
    asm_fail_msg("%line 4 \"a.asm\" 7\n"
                 "bits 16\n",
                 "macro name must be a quoted string");
    asm_fail_msg("%line 4 \"a.asm\" \"m\" 9\n"
                 "bits 16\n",
                 "macro name must be a quoted string");
    /* ADR-0106 D1/D2：`#at` 三元组与 `@<i>/<n>` 的形态错误 */
    asm_fail_msg("%line 4 \"a.asm\" \"#at\"\n"
                 "bits 16\n",
                 "#at needs \"<file>\" \"<line>\"");
    asm_fail_msg("%line 4 \"a.asm\" \"#at\" \"a.asm\" \"x\"\n"
                 "bits 16\n",
                 "#at line must be decimal and positive");
    asm_fail_msg("%line 4 \"a.asm\" \"@2/\"\n"
                 "bits 16\n",
                 "iteration must be");

    /* ---------------- 展开链与 %rep 迭代序号（ADR-0064 / TC-095） ----------------
     * 链由内向外，`@n` 是 `%rep` 轮次；`in_macro` 与「链非空」是两件事
     * （顶层 `%rep` 的列号有效），xref 按映射后的源位置排队。 */
    {
        SBuf lst;
        bool ok = asm_listing("%line 1 \"s.asm\"\n"
                              "bits 16\n"
                              "%line 5 \"s.asm\"\n"
                              "start:\n"
                              "%line 9 \"s.asm\" \"m\" \"outer\"\n"
                              "    dw start\n"
                              "%line 5 \"s.asm\"\n"
                              "    dw start\n",
                              LANG_FMT_BIN, &lst, NULL);
        const char *t = lst.data ? lst.data : "";
        const char *l;

        CHECK(ok);
        /* 嵌套两层：行尾是完整链（由内向外） */
        l = list_nth_line(t, 5);
        CHECK(l && strncmp(l, "    9  0000", 11) == 0);
        CHECK(line_ends_with(l, "dw start  ; <- %m <- %outer"));
        /* xref 按**映射后的源位置**排：宏内的行 9 排在宏外的行 5 之后，
         * 且宏内那条不带列（ADR-0064 D6 / ADR-0063 D6） */
        {
            int xr = list_find_section(t, "; xref (");
            CHECK(xr > 0);
            l = list_nth_line(t, (size_t)xr + 2);
            CHECK(l && strncmp(l, "start", 5) == 0 &&
                  line_ends_with(l, "5:8 A, 9 A"));
        }
        sbuf_free(&lst);
    }
    {
        /* 顶层 %rep：链里只有 `@n`，**列号必须保留**（in_macro 为假） */
        SBuf lst;
        bool ok = asm_listing("%line 1 \"s.asm\"\n"
                              "bits 16\n"
                              "%line 2 \"s.asm\"\n"
                              "start:\n"
                              "%line 3 \"s.asm\" \"@2\"\n"
                              "    dw start\n",
                              LANG_FMT_BIN, &lst, NULL);
        const char *t = lst.data ? lst.data : "";
        const char *l;

        CHECK(ok);
        l = list_nth_line(t, 5);
        CHECK(l && line_ends_with(l, "dw start  ; <- @2"));
        {
            int xr = list_find_section(t, "; xref (");
            CHECK(xr > 0);
            l = list_nth_line(t, (size_t)xr + 2);
            /* 顶层 %rep 不是宏体：引用仍给 `行:列` */
            CHECK(l && line_ends_with(l, "3:8 A"));
        }
        sbuf_free(&lst);
    }
    {
        /* 链深上限 8：第 9 层起写 `...`（与 preproc 的 MARK_CHAIN_MAX 一致） */
        SBuf lst;
        bool ok = asm_listing("%line 5 \"s.asm\" \"a1\" \"a2\" \"a3\" \"a4\" "
                              "\"a5\" \"a6\" \"a7\" \"a8\" \"a9\"\n"
                              "    db 1\n",
                              LANG_FMT_BIN, &lst, NULL);
        const char *t = lst.data ? lst.data : "";
        const char *l = list_nth_line(t, 3); /* 表头两行 + `; section .text` */

        CHECK(ok);
        CHECK(l && line_ends_with(l, "db 1  ; <- %a1 <- %a2 <- %a3 <- %a4 <- "
                                     "%a5 <- %a6 <- %a7 <- %a8 <- ..."));
        sbuf_free(&lst);
    }

    /* `@` 字段的三种坏形态（ADR-0064 D4） */
    asm_fail_msg("%line 4 \"a.asm\" \"@0\"\n"
                 "bits 16\n",
                 "%rep iteration must be");
    asm_fail_msg("%line 4 \"a.asm\" \"@x\"\n"
                 "bits 16\n",
                 "%rep iteration must be");
    asm_fail_msg("%line 4 \"a.asm\" \"@\"\n"
                 "bits 16\n",
                 "%rep iteration must be");

    /* ---------------- 清单交叉引用的规模化（ADR-0034 / TC-035） ----------------
     * 三件事：①同一行引用多个符号时按「首次引用序」并列（不是名字序）；
     * ②同一符号同一行引用多次**按列各记一条**——ADR-0062 D3 把去重键从
     *   `(名字, 行)` 扩成 `(名字, 行, 列)`，同行两处是不同位置；
     * ③引用数跨过哈希表的初始 256 槽后，翻倍重挂链不丢项。
     * 两趟求值 + 松弛轮仍会重复命中同一处引用，所以「完全相同的
     * `(名字, 行, 列)` 只记一次」这条性质要在更下层成立。 */
    {
        static const char src[] = "bits 16\n"
                                  "A: db 1\n"
                                  "B: db 2\n"
                                  "C: db 3\n"
                                  "    dw A - B\n"
                                  "    dw A\n"
                                  "    dw C - C\n";
        SBuf        lst;
        bool        ok = asm_listing(src, LANG_FMT_BIN, &lst, NULL);
        const char *t = lst.data ? lst.data : "";
        const char *xref;
        const char *pa, *pb;

        CHECK(ok);
        xref = strstr(t, "; xref (3)");
        CHECK(xref != NULL);
        /* A 与 B 的最小引用行都是 5，按首次引用序：A 在前 */
        pa = xref ? strstr(xref, "A                 5:8 A, 6:8 A") : NULL;
        pb = xref ? strstr(xref, "B                 5:12 A") : NULL;
        CHECK(pa != NULL);
        CHECK(pb != NULL);
        CHECK(pa && pb && pa < pb);
        /* `dw C - C` 同一行引用 C 两次，两个列各记一条（ADR-0062 D3） */
        CHECK(xref && strstr(xref, "C                 7:8 A, 7:12 A\n")
              != NULL);
        sbuf_free(&lst);
    }

    /* ---------------- xref 的访问分类（ADR-0065 / TC-096） ----------------
     * 逐类钉住：`W` 只给「指令不读这个值」的目的，算术/逻辑/移位/位测
     * 的读改写是 `RW`，`cmp`/`test`/`push`/`bt` 只读，`lea` 的内存操作数
     * 与立即数、数据初值、跳转目标都是 `A`（取地址，不访存）。 */
    {
        static const char src[] = "bits 16\n"
                                  "msg: dw 0\n"
                                  "    mov ax, [msg]\n"
                                  "    mov [msg], ax\n"
                                  "    add word [msg], 1\n"
                                  "    cmp word [msg], 1\n"
                                  "    push word [msg]\n"
                                  "    lea bx, [msg]\n"
                                  "    jmp msg\n"
                                  "    xchg ax, [msg]\n"
                                  "    bts word [msg], 1\n"
                                  "    bt word [msg], 1\n"
                                  "    imul ax, [msg]\n"
                                  "    mov ax, msg\n"
                                  "    dw msg\n";
        SBuf        lst;
        bool        ok = asm_listing(src, LANG_FMT_BIN, &lst, NULL);
        const char *t = lst.data ? lst.data : "";

        CHECK(ok);
        CHECK(t && strstr(t, "3:14 R, 4:10 W, 5:15 RW, 6:15 R, 7:16 R, "
                             "8:14 A, 9:9 A, 10:15 RW, 11:15 RW, 12:14 R, "
                             "13:15 R, 14:13 A, 15:8 A") != NULL);
        sbuf_free(&lst);
    }
    {
        /* 向量与 x87：`/s` 存储形式是 W，`/r` 装载是 R；`fld`/`fistp` 与
         * `fadd`/`fild` 分别落在读与写两侧；64 位的 `[msg]` 走 RIP 相对
         * 回填路径（`RipFix` 要带着访问类走到求值时刻）。 */
        static const char src[] = "bits 64\n"
                                  "msg: dq 0\n"
                                  "    movaps xmm0, [msg]\n"
                                  "    movaps [msg], xmm0\n"
                                  "    punpcklbw xmm0, [msg]\n"
                                  "    pshufd xmm0, [msg], 1\n"
                                  "    shufps xmm0, [msg], 1\n"
                                  "    comiss xmm0, [msg]\n"
                                  "    vaddps ymm0, ymm1, [msg]\n"
                                  "    vmovaps [msg], ymm0\n"
                                  "    fld dword [msg]\n"
                                  "    fstp dword [msg]\n"
                                  "    fadd dword [msg]\n"
                                  "    fild word [msg]\n"
                                  "    fistp word [msg]\n"
                                  "    setz [msg]\n"
                                  "    pop qword [msg]\n"
                                  "    mov rax, msg\n"
                                  "    jmp msg\n";
        SBuf        lst;
        bool        ok = asm_listing(src, LANG_FMT_BIN, &lst, NULL);
        const char *t = lst.data ? lst.data : "";

        CHECK(ok);
        CHECK(t && strstr(t, "3:19 R, 4:13 W, 5:22 R, 6:19 R, 7:19 R, "
                             "8:19 R, 9:25 R, 10:14 W, 11:16 R, 12:17 W, "
                             "13:17 R, 14:16 R, 15:17 W, 16:11 W, 17:16 W, "
                             "18:14 A, 19:9 A") != NULL);
        sbuf_free(&lst);
    }
    {
        /* 宏体里的读与写映射到**同一个调用点行**（宏体内没有列）：
         * 两条都要留（ADR-0065 D5），`R` 在 `W` 之前。 */
        SBuf        lst;
        bool        ok = asm_listing("%line 1 \"s.asm\"\n"
                                     "bits 16\n"
                                     "%line 2 \"s.asm\"\n"
                                     "msg: dw 0\n"
                                     "%line 3 \"s.asm\" \"%w\"\n"
                                     "    mov ax, [msg]\n"
                                     "%line 3 \"s.asm\" \"%w\"\n"
                                     "    mov [msg], ax\n",
                                     LANG_FMT_BIN, &lst, NULL);
        const char *t = lst.data ? lst.data : "";

        CHECK(ok);
        CHECK(t && strstr(t, "msg               3 R, 3 W\n") != NULL);
        sbuf_free(&lst);
    }
    {
        /* 400 条引用：初始 256 槽至少翻一次倍，逐条回查不能丢 */
        static char big[16384];
        size_t      off = 0;
        off += (size_t)snprintf(big + off, sizeof big - off, "bits 16\n");
        for (int i = 0; i < 400; i++) {
            off += (size_t)snprintf(big + off, sizeof big - off, "L%d: nop\n",
                                    i);
            off += (size_t)snprintf(big + off, sizeof big - off, "    jmp L%d\n",
                                    i);
        }
        SBuf        lst;
        bool        ok = asm_listing(big, LANG_FMT_BIN, &lst, NULL);
        const char *t = lst.data ? lst.data : "";
        const char *xref;

        CHECK(ok);
        CHECK(strstr(t, "; symbols (400)") != NULL);
        xref = strstr(t, "; xref (400)");
        CHECK(xref != NULL);
        /* 首尾两项都在：重挂链没有漏掉早期项或最后一项 */
        CHECK(xref && strstr(xref, "L0 ") != NULL);
        CHECK(xref && strstr(xref, "L399") != NULL);
        sbuf_free(&lst);
    }

    /* ---------------- 末轮松弛复用（ADR-0036 / TC-037） ----------------
     * 两个必查点：①松弛判定用 cur_override 把 `$` 钉在分支自身位置，
     * 收尾时必须清掉，否则第二趟所有 `$` 都取到最后一个分支的地址；
     * ②末轮布局即最终布局，第二趟必须按它编码（rel8 已升级为 rel16）。 */
    {
        const unsigned char w[] = {0xEB, 0x02, 0x02, 0x00, 0xC3};
        asm_ok("bits 16\nstart:\n    jmp l\n    dw $ - start\nl: ret\n", w,
               sizeof w);
    }
    {
        static const char src[] = "bits 16\n"
                                  "start:\n"
                                  "    jmp done\n"
                                  "    dw $ - start\n"
                                  "    resb 126\n"
                                  "done: ret\n";
        SBuf        lst;
        bool        ok = asm_listing(src, LANG_FMT_BIN, &lst, NULL);
        const char *t = lst.data ? lst.data : "";

        CHECK(ok);
        /* jmp 升级为近分支：rel16 = done(131) - 3 = 128 */
        CHECK(strstr(t, "E9 80 00") != NULL);
        /* `dw $ - start` 的 `$` 是自身位置 3，不是分支位置 0 */
        CHECK(strstr(t, "03 00") != NULL);
        /* done 落在 131（0x83）：布局按升级后的大小累计 */
        CHECK(strstr(t, "0083") != NULL);
        sbuf_free(&lst);
    }

    /* ---------------- 寄存器表索引（ADR-0029 / TC-030） ----------------
     * reg_lookup 的二分依赖两条：REG_NAME_ORDER 是 REGS[] 的排列，且按
     * 名字升序。生成器写坏时这里先失败，而不是在汇编结果里静默错判。
     * regs.dat 的名字已校验为小写字母数字，故字节序即 reg_name_cmp 的
     * ASCII 折叠序。 */
    {
        static const size_t n = sizeof REGS / sizeof REGS[0];
        static const size_t m =
            sizeof REG_NAME_ORDER / sizeof REG_NAME_ORDER[0];
        bool seen[512] = {false};
        bool perm_ok = true, sorted_ok = true;

        CHECK(n == m);
        CHECK(n <= 512);
        for (size_t i = 0; i < m && i < 512; i++) {
            unsigned idx = REG_NAME_ORDER[i];
            if (idx >= n || seen[idx]) {
                perm_ok = false;
            } else {
                seen[idx] = true;
            }
            if (i > 0 &&
                strcmp(REGS[REG_NAME_ORDER[i - 1]].name,
                       REGS[REG_NAME_ORDER[i]].name) >= 0) {
                sorted_ok = false;
            }
        }
        CHECK(perm_ok);
        CHECK(sorted_ok);
    }

    /* 寄存器名大小写不敏感——二分版与线性版的行为等价证据 */
    {
        SBuf lo, up;
        CHECK(asm_src("bits 64\nmov rax, rbx\n", &lo));
        CHECK(asm_src("bits 64\nmov RAX, rBX\n", &up));
        CHECK(lo.len == up.len && memcmp(lo.data, up.data, lo.len) == 0);
        sbuf_free(&lo);
        sbuf_free(&up);
    }

    /* ---------------- 既有小问题清理（ADR-0030 / TC-031） ----------------
     * ①`xchg r64, rN` 的 90+r 短形式（48 93，比 87 /r 少一字节）；
     * ②`les`/`lds` 接受显式宽度词，但必须与目的寄存器一致；
     * ③清单的 `seg:off` 冒号后不留空格。 */
    {
        static const unsigned char x_r64[] = {0x48, 0x93};
        static const unsigned char x_bx_cx[] = {0x66, 0x87, 0xCB};
        static const unsigned char x_ax_cx[] = {0x91};
        static const unsigned char lds32[] = {0xC5, 0x03};

        asm_ok("bits 64\nxchg rax, rbx\n", x_r64, sizeof x_r64);
        asm_ok("bits 64\nxchg rbx, rax\n", x_r64, sizeof x_r64);
        /* 非累加器对仍走 87 /r：短形式的判据（一个是累加器）不变 */
        asm_ok("bits 64\nxchg bx, cx\n", x_bx_cx, sizeof x_bx_cx);
        asm_ok("bits 16\nxchg ax, cx\n", x_ax_cx, sizeof x_ax_cx);
        asm_ok("bits 32\nlds eax, dword [ebx]\n", lds32, sizeof lds32);
    }
    {
        static const unsigned char ld32[] = {0xC4, 0x00};
        static const unsigned char ld16[] = {0x66, 0xC4, 0x00};

        asm_ok("bits 32\nles eax, dword [eax]\n", ld32, sizeof ld32);
        asm_ok("bits 32\nles ax, word [eax]\n", ld16, sizeof ld16);
        /* 显式宽度与目的寄存器不一致：报宽度冲突 */
        asm_fail_msg("bits 32\nles ax, dword [eax]\n",
                     "operand size mismatch");
        asm_fail_msg("bits 32\nles eax, word [eax]\n",
                     "operand size mismatch");
    }
    {
        SBuf        lst;
        const char *t;

        CHECK(asm_listing("bits 16\norg 0\njmp 0x1234:0x5678\n",
                          LANG_FMT_BIN, &lst, NULL));
        t = lst.data ? lst.data : "";
        CHECK(strstr(t, "0x1234:0x5678") != NULL);
        CHECK(strstr(t, "0x1234: 0x") == NULL);
        sbuf_free(&lst);
    }

    /* ---------------- 16/32 位寄存器可用性（TC-043 / ADR-0041） ---------------- */

    /* reg 字段里的扩展寄存器在 16/32 位模式不可编码。原先这条校验只在
     * `build_rex` 内、且只在 GPR 路径（`nops` 传 1）生效，SSE/MMX 形式的
     * reg 字段于是静默错码——产物是有效机器码，只是操作数变成了别的寄存器。 */
    asm_fail_msg("bits 32\npmovmskb r12d, xmm0\n",
                 "register 'r12d' is not available in 32-bit mode");
    asm_fail_msg("bits 32\npmovmskb r12d, mm0\n",
                 "register 'r12d' is not available in 32-bit mode");
    asm_fail_msg("bits 32\npextrw r12d, mm0, 1\n",
                 "register 'r12d' is not available in 32-bit mode");
    asm_fail_msg("bits 32\npextrw r12d, xmm0, 1\n",
                 "register 'r12d' is not available in 32-bit mode");
    asm_fail_msg("bits 32\nmovdqa xmm8, xmm0\n",
                 "register 'xmm8' is not available in 32-bit mode");
    asm_fail_msg("bits 16\nmovdqa xmm8, xmm0\n",
                 "register 'xmm8' is not available in 16-bit mode");
    asm_fail_msg("bits 16\nmovdqa xmm0, xmm8\n",
                 "register 'xmm8' is not available in 16-bit mode");

    /* 正例：低位编号寄存器照旧可编，字节与改动前一致（bits 64 的
     * `xmm8`/`r12d` 更是必须原样通过——那里整条校验短路）。 */
    asm_ok("bits 32\npmovmskb eax, xmm0\n",
           (const unsigned char *)"\x66\x0F\xD7\xC0", 4);
    asm_ok("bits 32\npextrw eax, mm0, 1\n",
           (const unsigned char *)"\x0F\xC5\xC0\x01", 4);
    asm_ok("bits 32\nmovdqa xmm0, xmm1\n",
           (const unsigned char *)"\x66\x0F\x6F\xC1", 4);
    asm_ok("bits 64\nmovdqa xmm8, xmm0\n",
           (const unsigned char *)"\x66\x44\x0F\x6F\xC0", 5);
    asm_ok("bits 64\npmovmskb r12d, xmm0\n",
           (const unsigned char *)"\x66\x44\x0F\xD7\xE0", 5);

    /* ---------------- 多错误恢复（ADR-0039 D5） ---------------- */

    /* 第一趟与第二趟各收一批：三个坏助记符 + 一个未定义符号 = 4 条 */
    asm_fail_n("bogus1\nbogus2\nbogus3\ndb nowhere\n", 4);

    /* 回归：失败语句的清单记录停在初值（sec = -1）。若按 memset 的 0 当段号，
     * 渲染清单时会拿 NULL 的段表解引用崩溃（此前 test_lang_asm 段错误）。 */
    {
        LangAsmOptions aopt;
        SBuf           lst;
        SBuf           out;

        memset(&aopt, 0, sizeof aopt);
        aopt.format = LANG_FMT_BIN;
        sbuf_init(&lst);
        aopt.listing = &lst;
        CHECK(!asm_src_opt("bogus1\ndb 1\nbogus2\n", &aopt, &out));
        CHECK(diag_error_count() == 2);
        CHECK(strstr(lst.data ? lst.data : "", "db 1") != NULL);
        sbuf_free(&lst);
        sbuf_free(&out);
    }

    /* ---------------- 逐语句地址与字节收集（ADR-0052 D5） ---------------- */

    /* `tatum-dbg` 需要「这一行编出来是哪个地址、哪几个字节」，走的是汇编器
     * 内部已有的 LstRec，而不是解析清单文本。这里锁住三件事：行号原样透出、
     * 地址与 `-l` 清单同算法、字节指针与 flat binary 逐字节一致。 */
    {
        LangAsmOptions aopt;
        LangAsmSpans   spans;
        SBuf           bin;
        SBuf           plain;

        memset(&aopt, 0, sizeof aopt);
        memset(&spans, 0, sizeof spans);
        aopt.format = LANG_FMT_BIN;
        aopt.spans = &spans;

        CHECK(asm_src_opt("bits 16\norg 0x100\nmov ax, 0x1234\nint 0x21\n",
                          &aopt, &bin));
        CHECK(spans.n == 4);
        if (spans.n == 4) {
            /* 前导的 bits / org 不产出字节：sec = -1、len = 0、无字节指针 */
            CHECK(spans.v[0].line == 1);
            CHECK(spans.v[0].len == 0);
            CHECK(spans.v[0].bytes == NULL);
            CHECK(spans.v[1].line == 2);
            CHECK(spans.v[1].len == 0);

            CHECK(spans.v[2].line == 3);
            CHECK(spans.v[2].sec == 0);
            CHECK(spans.v[2].addr == 0x100);
            CHECK(spans.v[2].len == 3);
            CHECK(spans.v[2].bytes != NULL && spans.v[2].bytes[0] == 0xB8);
            CHECK(spans.v[3].addr == 0x103);
            CHECK(spans.v[3].len == 2);
            CHECK(spans.v[3].bytes != NULL && spans.v[3].bytes[0] == 0xCD);

            /* 字节指向产物节缓冲：与 flat binary 的切片逐字节相同 */
            if (bin.len >= 5 && spans.v[2].bytes && spans.v[3].bytes) {
                CHECK(memcmp(spans.v[2].bytes, bin.data, 3) == 0);
                CHECK(memcmp(spans.v[3].bytes, bin.data + 3, 2) == 0);
            }
        }

        /* 打开收集不得改变产物字节（默认 NULL 路径与收集路径同字节） */
        CHECK(asm_src("bits 16\norg 0x100\nmov ax, 0x1234\nint 0x21\n",
                      &plain));
        CHECK(bin.len == 5);
        CHECK(plain.len == bin.len);
        CHECK(memcmp(bin.data, plain.data, bin.len) == 0);

        lang_asm_spans_free(&spans);
        sbuf_free(&bin);
        sbuf_free(&plain);
    }

    /* ---------------- 宽度冲突的文案族（TC-071） ----------------
     * `err_width` 早先清一色填 `E_VEC`，而 MATCH_WIDTH 只有一份只认
     * GPR/GPR_RANGE/KREG 的 switch，其余类别落到 default 的
     * 「must be a xmm register」——可 `imul eax, al` 的第二个操作数根本
     * 不允许向量寄存器。现在宽度路径与类别路径共用一份文案：纯整数指令
     * 只提通用寄存器，向量词才提 xmm/ymm/zmm。
     * 每条都以 `\n` 收尾：诊断是「一行一条」，钉住行尾才能确认没有拖上
     * 「或是一个内存操作数」那半句。 */
    asm_fail_msg("bits 64\nimul eax, al\n",
                 "operand 2 of 'imul' must be a 16/32/64-bit general "
                 "register\n");
    asm_fail_msg("bits 64\nmovsx eax, eax\n",
                 "operand 2 of 'movsx' must be a 8-bit general register\n");
    asm_fail_msg("bits 64\nmovzx eax, eax\n",
                 "operand 2 of 'movzx' must be a 8-bit general register\n");
    asm_fail_msg("bits 64\nmovsxd rax, cl\n",
                 "operand 2 of 'movsxd' must be a 32-bit general register\n");
    asm_fail_msg("bits 64\npopcnt ax, eax\n",
                 "operand 2 of 'popcnt' must be a 16-bit general register\n");
    asm_fail_msg("bits 64\nlzcnt ax, eax\n",
                 "operand 2 of 'lzcnt' must be a 16-bit general register\n");
    asm_fail_msg("bits 64\ntzcnt ax, eax\n",
                 "operand 2 of 'tzcnt' must be a 16-bit general register\n");
    /* 宽度唯一词（`r8/m8`）在宽度路径上不回退到「或内存」：操作数已经是
     * 通用寄存器，内存那半句是噪音（TC-069 的文案保持不变）。 */
    asm_fail_msg("bits 64\nsetz ax\n",
                 "operand 1 of 'setz' must be a 8-bit general register\n");
    /* 类别不符才提内存：`setz` 唯一的形式确实也收内存。 */
    asm_fail_msg("bits 64\nsetz xmm0\n",
                 "operand 1 of 'setz' must be a 8-bit general register or a "
                 "memory operand\n");
    /* 向量词零变化：宽度冲突仍按共享宽度说 xmm（best_vw 经 want_vw 送达）。 */
    asm_fail_msg("bits 64\npaddb ymm0, xmm1\n",
                 "operand 1 of 'paddb' must be a xmm register\n");
    asm_fail_msg("bits 64\npaddb xmm0, ymm1\n",
                 "operand 2 of 'paddb' must be a xmm register\n");
    asm_fail_msg("bits 64\nshl al, ch\n", "must be 'cl'\n");

    /* ---------------- TC-121 / ADR-0085：NASM incbin ----------------
     * 判据是与 NASM 3.02 逐字节相同；这里另外钉住方言隔离、-I 搜索与
     * 语法/文件负例。伴生文件写在 CWD（ctest 的工作目录可写），退出前删。 */
    {
        const char *payload = "tatum_incbin_payload.bin";
        FILE *f = fopen(payload, "wb");
        CHECK(f != NULL);
        if (f) {
            unsigned char bytes[16];
            for (int i = 0; i < 16; i++) {
                bytes[i] = (unsigned char)i;
            }
            CHECK(fwrite(bytes, 1, sizeof bytes, f) == sizeof bytes);
            fclose(f);

            LangAsmOptions nopt;
            SBuf bin;
            memset(&nopt, 0, sizeof nopt);
            nopt.nasm = 1;

            CHECK(asm_src_opt("bits 16\nincbin \"tatum_incbin_payload.bin\"\n",
                              &nopt, &bin));
            CHECK(bin.len == 16);
            CHECK(memcmp(bin.data, bytes, 16) == 0);
            sbuf_free(&bin);

            CHECK(asm_src_opt("bits 16\nincbin \"tatum_incbin_payload.bin\", 1, 2\n",
                              &nopt, &bin));
            CHECK(bin.len == 2);
            CHECK(bin.data[0] == 1 && bin.data[1] == 2);
            sbuf_free(&bin);

            CHECK(asm_src_opt("bits 16\nincbin \"tatum_incbin_payload.bin\", 15, 99\n",
                              &nopt, &bin));
            CHECK(bin.len == 1 && bin.data[0] == 15);
            sbuf_free(&bin);

            CHECK(asm_src_opt("bits 16\nX equ 2\n"
                              "incbin \"tatum_incbin_payload.bin\", X, X+1\n",
                              &nopt, &bin));
            CHECK(bin.len == 3);
            CHECK(bin.data[0] == 2 && bin.data[1] == 3 && bin.data[2] == 4);
            sbuf_free(&bin);

            CHECK(asm_src_opt("bits 16\ntimes 2 incbin "
                              "\"tatum_incbin_payload.bin\", 1, 3\n",
                              &nopt, &bin));
            CHECK(bin.len == 6);
            CHECK(memcmp(bin.data, bytes + 1, 3) == 0);
            CHECK(memcmp(bin.data + 3, bytes + 1, 3) == 0);
            sbuf_free(&bin);

            /* -I 搜索：字面路径不存在时回退到 include 目录。 */
            const char *sub = "tatum_incbin_dir";
            const char *alt = "tatum_incbin_dir/alt.bin";
            {
                FILE *probe = fopen(alt, "rb");
                if (probe) {
                    fclose(probe);
                } else {
                    (void)TATUM_TEST_MKDIR(sub);
                }
            }
            FILE *g = fopen(alt, "wb");
            CHECK(g != NULL);
            if (g) {
                fputc(0xAA, g);
                fputc(0xBB, g);
                fclose(g);
                const char *dirs[1] = { sub };
                nopt.include_dirs = dirs;
                nopt.n_include_dirs = 1;
                CHECK(asm_src_opt("bits 16\nincbin \"alt.bin\"\n",
                                  &nopt, &bin));
                CHECK(bin.len == 2);
                CHECK((unsigned char)bin.data[0] == 0xAA &&
                      (unsigned char)bin.data[1] == 0xBB);
                sbuf_free(&bin);
                nopt.include_dirs = NULL;
                nopt.n_include_dirs = 0;
                remove(alt);
                (void)TATUM_TEST_RMDIR(sub);
            }

            /* 默认方言不开 incbin；语法与文件负例都必须失败。 */
            LangAsmOptions topt;
            memset(&topt, 0, sizeof topt);
            CHECK(!asm_src_opt("bits 16\nincbin \"tatum_incbin_payload.bin\"\n",
                               &topt, &bin));
            sbuf_free(&bin);
            CHECK(!asm_src_opt("bits 16\nincbin\n", &nopt, &bin));
            sbuf_free(&bin);
            CHECK(!asm_src_opt("bits 16\nincbin 123\n", &nopt, &bin));
            sbuf_free(&bin);
            CHECK(!asm_src_opt("bits 16\nincbin \"tatum_incbin_payload.bin\", 1, 2, 3\n",
                               &nopt, &bin));
            sbuf_free(&bin);
            CHECK(!asm_src_opt("bits 16\nincbin \"tatum_missing.bin\"\n",
                               &nopt, &bin));
            sbuf_free(&bin);
            CHECK(!asm_src_opt("bits 16\nincbin \"tatum_incbin_payload.bin\", -1\n",
                               &nopt, &bin));
            sbuf_free(&bin);
            remove(payload);
        }
    }

    /* ---------------- TC-122 / ADR-0086：-f bin 的无类型 global ---------- */
    {
        LangAsmOptions nopt;
        SBuf bin;
        memset(&nopt, 0, sizeof nopt);
        nopt.nasm = 1;

        CHECK(asm_src_opt("bits 16\nglobal foo\nfoo: db 1\n", &nopt, &bin));
        CHECK(bin.len == 1 && (unsigned char)bin.data[0] == 1);
        sbuf_free(&bin);

        CHECK(asm_src_opt("bits 16\nglobal foo, bar\nfoo: db 1\nbar: db 2\n",
                          &nopt, &bin));
        CHECK(bin.len == 2);
        CHECK((unsigned char)bin.data[0] == 1 &&
              (unsigned char)bin.data[1] == 2);
        sbuf_free(&bin);

        CHECK(asm_src_opt("bits 16\nglobal foo\ndb 1\n", &nopt, &bin));
        CHECK(bin.len == 1 && (unsigned char)bin.data[0] == 1);
        sbuf_free(&bin);

        CHECK(asm_src_opt("bits 16\nglobal\ndb 1\n", &nopt, &bin));
        CHECK(bin.len == 1 && (unsigned char)bin.data[0] == 1);
        sbuf_free(&bin);

        CHECK(asm_src_opt("bits 16\nextern foo\ndb 1\n", &nopt, &bin));
        CHECK(bin.len == 1 && (unsigned char)bin.data[0] == 1);
        sbuf_free(&bin);

        /* 带类型与特殊名字必须拒收；默认方言仍报 AS155。 */
        CHECK(!asm_src_opt("bits 16\nglobal foo:function\nfoo: db 1\n",
                           &nopt, &bin));
        sbuf_free(&bin);
        CHECK(!asm_src_opt("bits 16\nglobal foo:data\nfoo: db 1\n",
                           &nopt, &bin));
        sbuf_free(&bin);
        CHECK(!asm_src_opt("bits 16\nglobal ..foo\ndb 1\n", &nopt, &bin));
        sbuf_free(&bin);

        LangAsmOptions topt;
        memset(&topt, 0, sizeof topt);
        CHECK(!asm_src_opt("bits 16\nglobal foo\nfoo: db 1\n", &topt, &bin));
        sbuf_free(&bin);
    }

    /* ---------------- TC-123 / ADR-0087：db/dw 的 8/16 位浮点 ------------ */
    {
        LangAsmOptions nopt;
        SBuf bin;
        memset(&nopt, 0, sizeof nopt);
        nopt.nasm = 1;

        CHECK(asm_src_opt("bits 16\ndb 1.5, -1.5, 0.5, 1.0, 2.0, 0.1\n",
                          &nopt, &bin));
        CHECK(bin.len == 6);
        CHECK((unsigned char)bin.data[0] == 0x3c);
        CHECK((unsigned char)bin.data[1] == 0xbc);
        CHECK((unsigned char)bin.data[2] == 0x30);
        CHECK((unsigned char)bin.data[3] == 0x38);
        CHECK((unsigned char)bin.data[4] == 0x40);
        CHECK((unsigned char)bin.data[5] == 0x1d);
        sbuf_free(&bin);

        CHECK(asm_src_opt("bits 16\ndb 480.0, 1e38, -1e38\n", &nopt, &bin));
        CHECK(bin.len == 3);
        CHECK((unsigned char)bin.data[0] == 0x7f);
        CHECK((unsigned char)bin.data[1] == 0x78);
        CHECK((unsigned char)bin.data[2] == 0xf8);
        sbuf_free(&bin);

        CHECK(asm_src_opt("bits 16\ndb 0.001, 1e-4, 1e-8\n", &nopt, &bin));
        CHECK(bin.len == 3);
        CHECK((unsigned char)bin.data[0] == 0x01);
        CHECK((unsigned char)bin.data[1] == 0x00);
        CHECK((unsigned char)bin.data[2] == 0x00);
        sbuf_free(&bin);

        CHECK(asm_src_opt("bits 16\ndw 1.5, -1.5, 0.1, 3.140625\n",
                          &nopt, &bin));
        CHECK(bin.len == 8);
        CHECK((unsigned char)bin.data[0] == 0x00 &&
              (unsigned char)bin.data[1] == 0x3e);
        CHECK((unsigned char)bin.data[2] == 0x00 &&
              (unsigned char)bin.data[3] == 0xbe);
        CHECK((unsigned char)bin.data[4] == 0x66 &&
              (unsigned char)bin.data[5] == 0x2e);
        CHECK((unsigned char)bin.data[6] == 0x48 &&
              (unsigned char)bin.data[7] == 0x42);
        sbuf_free(&bin);

        CHECK(asm_src_opt("bits 16\ndw 65504.0, 65520.0, 65521.0, 65536.0\n",
                          &nopt, &bin));
        CHECK(bin.len == 8);
        CHECK((unsigned char)bin.data[0] == 0xff &&
              (unsigned char)bin.data[1] == 0x7b);
        CHECK((unsigned char)bin.data[2] == 0xff &&
              (unsigned char)bin.data[3] == 0x7b);
        CHECK((unsigned char)bin.data[4] == 0x00 &&
              (unsigned char)bin.data[5] == 0x7c);
        CHECK((unsigned char)bin.data[6] == 0x00 &&
              (unsigned char)bin.data[7] == 0x7c);
        sbuf_free(&bin);

        /* TC-124 / ADR-0088：round-half-even——两个中点值进位到偶数尾数，
         * 与 NASM 逐字节相同（旧 ties-down 为 0x3c03 / 0x3801）。 */
        CHECK(asm_src_opt("bits 16\ndw 1.00341796875, 0.500732421875\n",
                          &nopt, &bin));
        CHECK(bin.len == 4);
        CHECK((unsigned char)bin.data[0] == 0x04 &&
              (unsigned char)bin.data[1] == 0x3c);
        CHECK((unsigned char)bin.data[2] == 0x02 &&
              (unsigned char)bin.data[3] == 0x38);
        sbuf_free(&bin);

        /* 上界 clamp：65519.5/65520.0 保 maxfinite，65520.5 才写 Inf。 */
        CHECK(asm_src_opt("bits 16\ndw 65519.5, 65520.0, 65520.5\n",
                          &nopt, &bin));
        CHECK(bin.len == 6);
        CHECK((unsigned char)bin.data[0] == 0xff &&
              (unsigned char)bin.data[1] == 0x7b);
        CHECK((unsigned char)bin.data[2] == 0xff &&
              (unsigned char)bin.data[3] == 0x7b);
        CHECK((unsigned char)bin.data[4] == 0x00 &&
              (unsigned char)bin.data[5] == 0x7c);
        sbuf_free(&bin);

        /* 默认方言的 AS011 口径不变。 */
        LangAsmOptions topt;
        memset(&topt, 0, sizeof topt);
        CHECK(!asm_src_opt("bits 16\ndb 1.5\n", &topt, &bin));
        sbuf_free(&bin);
        CHECK(!asm_src_opt("bits 16\ndw 1.5\n", &topt, &bin));
        sbuf_free(&bin);
    }

    /* ---------------- TC-189 / ADR-0133：EVEX map 5/6 与 AVX10 FP16/BF16 ----
     * 期望字节经 NASM 3.02 与 iced-x86 1.22 双重核对；装饰符挂在目标操作数。
     * 广播与标量的元组是 T2（2 字节），disp8 刻度为 2——NASM 3.02 在此
     * 按 4 字节算（BUG-039），故 +4 用例的期望取 SDM/iced 口径 `02`。 */
    {
        const unsigned char w[] = {0x62, 0xF5, 0x6C, 0x48, 0x58, 0xCB};
        asm_ok("cpu avx512fp16\nvaddph zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF5, 0x6C, 0x28, 0x58, 0xCB};
        asm_ok("cpu sapphirerapids\nvaddph ymm1, ymm2, ymm3\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF5, 0x6C, 0x08, 0x58, 0xCB};
        asm_ok("cpu sapphirerapids\nvaddph xmm1, xmm2, xmm3\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xA5, 0x74, 0x40, 0x58, 0xC2};
        asm_ok("cpu avx512fp16\nvaddph zmm16, zmm17, zmm18\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF5, 0x6C, 0x58, 0x58, 0x08};
        asm_ok("cpu avx512fp16\nvaddph zmm1, zmm2, word [rax]{1to32}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF5, 0x6C, 0xD9, 0x58, 0x08};
        asm_ok("cpu avx512fp16\n"
               "vaddph zmm1{k1}{z}, zmm2, word [rax]{1to32}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF5, 0x6C, 0x58, 0x58, 0x48, 0x01};
        asm_ok("cpu avx512fp16\nvaddph zmm1, zmm2, word [rax+2]{1to32}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF5, 0x6C, 0x58, 0x58, 0x48, 0x02};
        asm_ok("cpu avx512fp16\nvaddph zmm1, zmm2, word [rax+4]{1to32}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF5, 0x6C, 0x48, 0x5C, 0xCB};
        asm_ok("cpu avx512fp16\nvsubph zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF5, 0x6C, 0x48, 0x59, 0xCB};
        asm_ok("cpu avx512fp16\nvmulph zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF5, 0x6C, 0x48, 0x5E, 0xCB};
        asm_ok("cpu avx512fp16\nvdivph zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF5, 0x6C, 0x48, 0x5F, 0xCB};
        asm_ok("cpu avx512fp16\nvmaxph zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF5, 0x6C, 0x18, 0x5F, 0xCB};
        asm_ok("cpu avx512fp16\nvmaxph zmm1, zmm2, zmm3, {sae}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF5, 0x6C, 0x48, 0x5D, 0xCB};
        asm_ok("cpu avx512fp16\nvminph zmm1, zmm2, zmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF5, 0x7C, 0x48, 0x51, 0xCA};
        asm_ok("cpu avx512fp16\nvsqrtph zmm1, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF5, 0x7C, 0x58, 0x51, 0x08};
        asm_ok("cpu avx512fp16\nvsqrtph zmm1, word [rax]{1to32}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF5, 0x7C, 0x58, 0x51, 0x48, 0x01};
        asm_ok("cpu avx512fp16\nvsqrtph zmm1, word [rax+2]{1to32}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF5, 0x7C, 0xCA, 0x51, 0xCA};
        asm_ok("cpu avx512fp16\nvsqrtph zmm1{k2}{z}, zmm2\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF5, 0x6E, 0x08, 0x58, 0xCB};
        asm_ok("cpu avx512fp16\nvaddsh xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF5, 0x6E, 0x18, 0x58, 0xCB};
        asm_ok("cpu avx512fp16\nvaddsh xmm1{rn-sae}, xmm2, xmm3\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xA5, 0x76, 0x00, 0x58, 0xC2};
        asm_ok("cpu avx512fp16\nvaddsh xmm16, xmm17, xmm18\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF5, 0x6E, 0x08, 0x5C, 0xCB};
        asm_ok("cpu avx512fp16\nvsubsh xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF5, 0x6E, 0x08, 0x59, 0x08};
        asm_ok("cpu avx512fp16\nvmulsh xmm1, xmm2, word [rax]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF5, 0x6E, 0x08, 0x5E, 0x48, 0x02};
        asm_ok("cpu avx512fp16\nvdivsh xmm1, xmm2, word [rax+4]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF5, 0x6E, 0x18, 0x5F, 0xCB};
        asm_ok("cpu avx512fp16\nvmaxsh xmm1, xmm2, xmm3, {sae}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF5, 0x6E, 0x08, 0x5D, 0xCB};
        asm_ok("cpu avx512fp16\nvminsh xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF5, 0x6E, 0x08, 0x51, 0xCB};
        asm_ok("cpu avx512fp16\nvsqrtsh xmm1, xmm2, xmm3\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF5, 0x6E, 0x08, 0x51, 0x48, 0x01};
        asm_ok("cpu avx512fp16\nvsqrtsh xmm1, xmm2, word [rax+2]\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6E, 0x48, 0x52, 0xCB};
        asm_ok("cpu avx512bf16\nvdpbf16ps zmm1, zmm2, zmm3\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6E, 0x58, 0x52, 0x08};
        asm_ok("cpu avx512bf16\n"
               "vdpbf16ps zmm1, zmm2, dword [rax]{1to16}\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6E, 0xC9, 0x52, 0xCB};
        asm_ok("cpu avx512bf16\nvdpbf16ps zmm1{k1}{z}, zmm2, zmm3\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6E, 0x28, 0x52, 0xCB};
        asm_ok("cpu sapphirerapids\nvdpbf16ps ymm1, ymm2, ymm3\n",
               w, sizeof w);
    }
    {
        const unsigned char w[] = {0x62, 0xF2, 0x6E, 0x08, 0x52, 0xCB};
        asm_ok("cpu sapphirerapids\nvdpbf16ps xmm1, xmm2, xmm3\n",
               w, sizeof w);
    }
    /* 型号门控：SPR 两键齐全；Zen 4 只有 BF16；Ice Lake 两键皆无。 */
    asm_ok("cpu sapphirerapids\nvaddph zmm1, zmm2, zmm3\n",
           (const unsigned char[]){0x62, 0xF5, 0x6C, 0x48, 0x58, 0xCB}, 6);
    asm_ok("cpu sapphirerapids\nvdpbf16ps zmm1, zmm2, zmm3\n",
           (const unsigned char[]){0x62, 0xF2, 0x6E, 0x48, 0x52, 0xCB}, 6);
    /* cpu 只给 avx512fp16（无 avx512vl）时，128/256 位形式须报 VL 缺口。 */
    asm_ok("cpu avx512fp16\nvaddph zmm1, zmm2, zmm3\n",
           (const unsigned char[]){0x62, 0xF5, 0x6C, 0x48, 0x58, 0xCB}, 6);
    /* 错误路径 */
    asm_fail("cpu avx512fp16\nvaddph zmm1, zmm2, dword [rax]{1to16}\n");
    asm_fail("cpu avx512fp16\nvaddph ymm1, ymm2, zmm3\n");
    asm_fail("cpu avx512fp16\nvaddph zmm1, zmm2, word [rax]{1to16}\n");
    asm_fail("cpu avx512fp16\nvaddsh xmm1, xmm2, dword [rax]\n");
    asm_fail("cpu avx512fp16\nvmaxph zmm1, zmm2, zmm3, {rn-sae}\n");
    asm_fail("cpu avx512fp16\nvsqrtph zmm1, zmm2, zmm3\n");
    asm_fail("cpu avx512fp16\nvaddph xmm1, xmm2, xmm3\n");
    asm_fail("cpu icelake\nvaddph zmm1, zmm2, zmm3\n");
    asm_fail("cpu zen4\nvaddph zmm1, zmm2, zmm3\n");
    asm_fail("cpu icelake\nvdpbf16ps zmm1, zmm2, zmm3\n");
    asm_fail("cpu avx512bf16\nvaddph zmm1, zmm2, zmm3\n");


    /* ---------------- TC-190 / ADR-0134：AVX512-FP16 向量转换 ----------------
     * 期望字节来自 NASM 3.02 与 iced-x86 1.22 双重核对；NASM 3.02 对
     * 128 位 m16bcst 广播、vcvtuqq2ph 广播与两条无符号 ER 形式的缺口
     * （BUG-041）改用 iced 编码器取字节。 */
    {
        static const struct {
            const char   *src;
            unsigned char want[10];
            int           n;
        } cases[] = {
        {"cpu sapphirerapids\nvcvtph2psx xmm0, xmm1\n",
         {0x62, 0xF6, 0x7D, 0x08, 0x13, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtph2psx xmm0, word [rax]{1to4}\n",
         {0x62, 0xF6, 0x7D, 0x18, 0x13, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtph2psx ymm0, xmm1\n",
         {0x62, 0xF6, 0x7D, 0x28, 0x13, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtph2psx ymm0, word [rax]{1to8}\n",
         {0x62, 0xF6, 0x7D, 0x38, 0x13, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtph2psx zmm0, ymm1, {sae}\n",
         {0x62, 0xF6, 0x7D, 0x18, 0x13, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtph2psx zmm0, word [rax]{1to16}\n",
         {0x62, 0xF6, 0x7D, 0x58, 0x13, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtph2dq xmm0, xmm1\n",
         {0x62, 0xF5, 0x7D, 0x08, 0x5B, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtph2dq xmm0, word [rax]{1to4}\n",
         {0x62, 0xF5, 0x7D, 0x18, 0x5B, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtph2dq ymm0, xmm1\n",
         {0x62, 0xF5, 0x7D, 0x28, 0x5B, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtph2dq ymm0, word [rax]{1to8}\n",
         {0x62, 0xF5, 0x7D, 0x38, 0x5B, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtph2dq zmm0, ymm1, {rn-sae}\n",
         {0x62, 0xF5, 0x7D, 0x18, 0x5B, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtph2dq zmm0, word [rax]{1to16}\n",
         {0x62, 0xF5, 0x7D, 0x58, 0x5B, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtph2udq xmm0, xmm1\n",
         {0x62, 0xF5, 0x7C, 0x08, 0x79, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtph2udq xmm0, word [rax]{1to4}\n",
         {0x62, 0xF5, 0x7C, 0x18, 0x79, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtph2udq ymm0, xmm1\n",
         {0x62, 0xF5, 0x7C, 0x28, 0x79, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtph2udq ymm0, word [rax]{1to8}\n",
         {0x62, 0xF5, 0x7C, 0x38, 0x79, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtph2udq zmm0, ymm1, {rn-sae}\n",
         {0x62, 0xF5, 0x7C, 0x18, 0x79, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtph2udq zmm0, word [rax]{1to16}\n",
         {0x62, 0xF5, 0x7C, 0x58, 0x79, 0x00}, 6},
        {"cpu sapphirerapids\nvcvttph2dq xmm0, xmm1\n",
         {0x62, 0xF5, 0x7E, 0x08, 0x5B, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvttph2dq xmm0, word [rax]{1to4}\n",
         {0x62, 0xF5, 0x7E, 0x18, 0x5B, 0x00}, 6},
        {"cpu sapphirerapids\nvcvttph2dq ymm0, xmm1\n",
         {0x62, 0xF5, 0x7E, 0x28, 0x5B, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvttph2dq ymm0, word [rax]{1to8}\n",
         {0x62, 0xF5, 0x7E, 0x38, 0x5B, 0x00}, 6},
        {"cpu sapphirerapids\nvcvttph2dq zmm0, ymm1, {sae}\n",
         {0x62, 0xF5, 0x7E, 0x18, 0x5B, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvttph2dq zmm0, word [rax]{1to16}\n",
         {0x62, 0xF5, 0x7E, 0x58, 0x5B, 0x00}, 6},
        {"cpu sapphirerapids\nvcvttph2udq xmm0, xmm1\n",
         {0x62, 0xF5, 0x7C, 0x08, 0x78, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvttph2udq xmm0, word [rax]{1to4}\n",
         {0x62, 0xF5, 0x7C, 0x18, 0x78, 0x00}, 6},
        {"cpu sapphirerapids\nvcvttph2udq ymm0, xmm1\n",
         {0x62, 0xF5, 0x7C, 0x28, 0x78, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvttph2udq ymm0, word [rax]{1to8}\n",
         {0x62, 0xF5, 0x7C, 0x38, 0x78, 0x00}, 6},
        {"cpu sapphirerapids\nvcvttph2udq zmm0, ymm1, {sae}\n",
         {0x62, 0xF5, 0x7C, 0x18, 0x78, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvttph2udq zmm0, word [rax]{1to16}\n",
         {0x62, 0xF5, 0x7C, 0x58, 0x78, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtph2pd xmm0, xmm1\n",
         {0x62, 0xF5, 0x7C, 0x08, 0x5A, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtph2pd xmm0, word [rax]{1to2}\n",
         {0x62, 0xF5, 0x7C, 0x18, 0x5A, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtph2pd ymm0, xmm1\n",
         {0x62, 0xF5, 0x7C, 0x28, 0x5A, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtph2pd ymm0, word [rax]{1to4}\n",
         {0x62, 0xF5, 0x7C, 0x38, 0x5A, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtph2pd zmm0, xmm1, {sae}\n",
         {0x62, 0xF5, 0x7C, 0x18, 0x5A, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtph2pd zmm0, word [rax]{1to8}\n",
         {0x62, 0xF5, 0x7C, 0x58, 0x5A, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtph2qq xmm0, xmm1\n",
         {0x62, 0xF5, 0x7D, 0x08, 0x7B, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtph2qq xmm0, word [rax]{1to2}\n",
         {0x62, 0xF5, 0x7D, 0x18, 0x7B, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtph2qq ymm0, xmm1\n",
         {0x62, 0xF5, 0x7D, 0x28, 0x7B, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtph2qq ymm0, word [rax]{1to4}\n",
         {0x62, 0xF5, 0x7D, 0x38, 0x7B, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtph2qq zmm0, xmm1, {rn-sae}\n",
         {0x62, 0xF5, 0x7D, 0x18, 0x7B, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtph2qq zmm0, word [rax]{1to8}\n",
         {0x62, 0xF5, 0x7D, 0x58, 0x7B, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtph2uqq xmm0, xmm1\n",
         {0x62, 0xF5, 0x7D, 0x08, 0x79, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtph2uqq xmm0, word [rax]{1to2}\n",
         {0x62, 0xF5, 0x7D, 0x18, 0x79, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtph2uqq ymm0, xmm1\n",
         {0x62, 0xF5, 0x7D, 0x28, 0x79, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtph2uqq ymm0, word [rax]{1to4}\n",
         {0x62, 0xF5, 0x7D, 0x38, 0x79, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtph2uqq zmm0, xmm1, {rn-sae}\n",
         {0x62, 0xF5, 0x7D, 0x18, 0x79, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtph2uqq zmm0, word [rax]{1to8}\n",
         {0x62, 0xF5, 0x7D, 0x58, 0x79, 0x00}, 6},
        {"cpu sapphirerapids\nvcvttph2qq xmm0, xmm1\n",
         {0x62, 0xF5, 0x7D, 0x08, 0x7A, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvttph2qq xmm0, word [rax]{1to2}\n",
         {0x62, 0xF5, 0x7D, 0x18, 0x7A, 0x00}, 6},
        {"cpu sapphirerapids\nvcvttph2qq ymm0, xmm1\n",
         {0x62, 0xF5, 0x7D, 0x28, 0x7A, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvttph2qq ymm0, word [rax]{1to4}\n",
         {0x62, 0xF5, 0x7D, 0x38, 0x7A, 0x00}, 6},
        {"cpu sapphirerapids\nvcvttph2qq zmm0, xmm1, {sae}\n",
         {0x62, 0xF5, 0x7D, 0x18, 0x7A, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvttph2qq zmm0, word [rax]{1to8}\n",
         {0x62, 0xF5, 0x7D, 0x58, 0x7A, 0x00}, 6},
        {"cpu sapphirerapids\nvcvttph2uqq xmm0, xmm1\n",
         {0x62, 0xF5, 0x7D, 0x08, 0x78, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvttph2uqq xmm0, word [rax]{1to2}\n",
         {0x62, 0xF5, 0x7D, 0x18, 0x78, 0x00}, 6},
        {"cpu sapphirerapids\nvcvttph2uqq ymm0, xmm1\n",
         {0x62, 0xF5, 0x7D, 0x28, 0x78, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvttph2uqq ymm0, word [rax]{1to4}\n",
         {0x62, 0xF5, 0x7D, 0x38, 0x78, 0x00}, 6},
        {"cpu sapphirerapids\nvcvttph2uqq zmm0, xmm1, {sae}\n",
         {0x62, 0xF5, 0x7D, 0x18, 0x78, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvttph2uqq zmm0, word [rax]{1to8}\n",
         {0x62, 0xF5, 0x7D, 0x58, 0x78, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtph2w xmm0, xmm1\n",
         {0x62, 0xF5, 0x7D, 0x08, 0x7D, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtph2w xmm0, word [rax]{1to8}\n",
         {0x62, 0xF5, 0x7D, 0x18, 0x7D, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtph2w ymm0, ymm1\n",
         {0x62, 0xF5, 0x7D, 0x28, 0x7D, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtph2w ymm0, word [rax]{1to16}\n",
         {0x62, 0xF5, 0x7D, 0x38, 0x7D, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtph2w zmm0, zmm1, {rn-sae}\n",
         {0x62, 0xF5, 0x7D, 0x18, 0x7D, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtph2w zmm0, word [rax]{1to32}\n",
         {0x62, 0xF5, 0x7D, 0x58, 0x7D, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtph2uw xmm0, xmm1\n",
         {0x62, 0xF5, 0x7C, 0x08, 0x7D, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtph2uw xmm0, word [rax]{1to8}\n",
         {0x62, 0xF5, 0x7C, 0x18, 0x7D, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtph2uw ymm0, ymm1\n",
         {0x62, 0xF5, 0x7C, 0x28, 0x7D, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtph2uw ymm0, word [rax]{1to16}\n",
         {0x62, 0xF5, 0x7C, 0x38, 0x7D, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtph2uw zmm0, zmm1, {rn-sae}\n",
         {0x62, 0xF5, 0x7C, 0x18, 0x7D, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtph2uw zmm0, word [rax]{1to32}\n",
         {0x62, 0xF5, 0x7C, 0x58, 0x7D, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtw2ph xmm0, xmm1\n",
         {0x62, 0xF5, 0x7E, 0x08, 0x7D, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtw2ph xmm0, word [rax]{1to8}\n",
         {0x62, 0xF5, 0x7E, 0x18, 0x7D, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtw2ph ymm0, ymm1\n",
         {0x62, 0xF5, 0x7E, 0x28, 0x7D, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtw2ph ymm0, word [rax]{1to16}\n",
         {0x62, 0xF5, 0x7E, 0x38, 0x7D, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtw2ph zmm0, zmm1, {rn-sae}\n",
         {0x62, 0xF5, 0x7E, 0x18, 0x7D, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtw2ph zmm0, word [rax]{1to32}\n",
         {0x62, 0xF5, 0x7E, 0x58, 0x7D, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtuw2ph xmm0, xmm1\n",
         {0x62, 0xF5, 0x7F, 0x08, 0x7D, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtuw2ph xmm0, word [rax]{1to8}\n",
         {0x62, 0xF5, 0x7F, 0x18, 0x7D, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtuw2ph ymm0, ymm1\n",
         {0x62, 0xF5, 0x7F, 0x28, 0x7D, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtuw2ph ymm0, word [rax]{1to16}\n",
         {0x62, 0xF5, 0x7F, 0x38, 0x7D, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtuw2ph zmm0, zmm1, {rn-sae}\n",
         {0x62, 0xF5, 0x7F, 0x18, 0x7D, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtuw2ph zmm0, word [rax]{1to32}\n",
         {0x62, 0xF5, 0x7F, 0x58, 0x7D, 0x00}, 6},
        {"cpu sapphirerapids\nvcvttph2w xmm0, xmm1\n",
         {0x62, 0xF5, 0x7D, 0x08, 0x7C, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvttph2w xmm0, word [rax]{1to8}\n",
         {0x62, 0xF5, 0x7D, 0x18, 0x7C, 0x00}, 6},
        {"cpu sapphirerapids\nvcvttph2w ymm0, ymm1\n",
         {0x62, 0xF5, 0x7D, 0x28, 0x7C, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvttph2w ymm0, word [rax]{1to16}\n",
         {0x62, 0xF5, 0x7D, 0x38, 0x7C, 0x00}, 6},
        {"cpu sapphirerapids\nvcvttph2w zmm0, zmm1, {sae}\n",
         {0x62, 0xF5, 0x7D, 0x18, 0x7C, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvttph2w zmm0, word [rax]{1to32}\n",
         {0x62, 0xF5, 0x7D, 0x58, 0x7C, 0x00}, 6},
        {"cpu sapphirerapids\nvcvttph2uw xmm0, xmm1\n",
         {0x62, 0xF5, 0x7C, 0x08, 0x7C, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvttph2uw xmm0, word [rax]{1to8}\n",
         {0x62, 0xF5, 0x7C, 0x18, 0x7C, 0x00}, 6},
        {"cpu sapphirerapids\nvcvttph2uw ymm0, ymm1\n",
         {0x62, 0xF5, 0x7C, 0x28, 0x7C, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvttph2uw ymm0, word [rax]{1to16}\n",
         {0x62, 0xF5, 0x7C, 0x38, 0x7C, 0x00}, 6},
        {"cpu sapphirerapids\nvcvttph2uw zmm0, zmm1, {sae}\n",
         {0x62, 0xF5, 0x7C, 0x18, 0x7C, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvttph2uw zmm0, word [rax]{1to32}\n",
         {0x62, 0xF5, 0x7C, 0x58, 0x7C, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtps2phx xmm0, xmm1\n",
         {0x62, 0xF5, 0x7D, 0x08, 0x1D, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtps2phx xmm0, dword [rax]{1to4}\n",
         {0x62, 0xF5, 0x7D, 0x18, 0x1D, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtps2phx xmm0, ymm1\n",
         {0x62, 0xF5, 0x7D, 0x28, 0x1D, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtps2phx xmm0, dword [rax]{1to8}\n",
         {0x62, 0xF5, 0x7D, 0x38, 0x1D, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtps2phx ymm0, zmm1, {rn-sae}\n",
         {0x62, 0xF5, 0x7D, 0x18, 0x1D, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtps2phx ymm0, dword [rax]{1to16}\n",
         {0x62, 0xF5, 0x7D, 0x58, 0x1D, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtdq2ph xmm0, xmm1\n",
         {0x62, 0xF5, 0x7C, 0x08, 0x5B, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtdq2ph xmm0, dword [rax]{1to4}\n",
         {0x62, 0xF5, 0x7C, 0x18, 0x5B, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtdq2ph xmm0, ymm1\n",
         {0x62, 0xF5, 0x7C, 0x28, 0x5B, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtdq2ph xmm0, dword [rax]{1to8}\n",
         {0x62, 0xF5, 0x7C, 0x38, 0x5B, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtdq2ph ymm0, zmm1, {rn-sae}\n",
         {0x62, 0xF5, 0x7C, 0x18, 0x5B, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtdq2ph ymm0, dword [rax]{1to16}\n",
         {0x62, 0xF5, 0x7C, 0x58, 0x5B, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtudq2ph xmm0, xmm1\n",
         {0x62, 0xF5, 0x7F, 0x08, 0x7A, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtudq2ph xmm0, dword [rax]{1to4}\n",
         {0x62, 0xF5, 0x7F, 0x18, 0x7A, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtudq2ph xmm0, ymm1\n",
         {0x62, 0xF5, 0x7F, 0x28, 0x7A, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtudq2ph xmm0, dword [rax]{1to8}\n",
         {0x62, 0xF5, 0x7F, 0x38, 0x7A, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtudq2ph ymm0, zmm1, {rn-sae}\n",
         {0x62, 0xF5, 0x7F, 0x18, 0x7A, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtudq2ph ymm0, dword [rax]{1to16}\n",
         {0x62, 0xF5, 0x7F, 0x58, 0x7A, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtpd2ph xmm0, xmm1\n",
         {0x62, 0xF5, 0xFD, 0x08, 0x5A, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtpd2ph xmm0, qword [rax]{1to2}\n",
         {0x62, 0xF5, 0xFD, 0x18, 0x5A, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtpd2ph xmm0, ymm1\n",
         {0x62, 0xF5, 0xFD, 0x28, 0x5A, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtpd2ph xmm0, qword [rax]{1to4}\n",
         {0x62, 0xF5, 0xFD, 0x38, 0x5A, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtpd2ph xmm0, zmm1, {rn-sae}\n",
         {0x62, 0xF5, 0xFD, 0x18, 0x5A, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtpd2ph xmm0, qword [rax]{1to8}\n",
         {0x62, 0xF5, 0xFD, 0x58, 0x5A, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtqq2ph xmm0, xmm1\n",
         {0x62, 0xF5, 0xFC, 0x08, 0x5B, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtqq2ph xmm0, qword [rax]{1to2}\n",
         {0x62, 0xF5, 0xFC, 0x18, 0x5B, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtqq2ph xmm0, ymm1\n",
         {0x62, 0xF5, 0xFC, 0x28, 0x5B, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtqq2ph xmm0, qword [rax]{1to4}\n",
         {0x62, 0xF5, 0xFC, 0x38, 0x5B, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtqq2ph xmm0, zmm1, {rn-sae}\n",
         {0x62, 0xF5, 0xFC, 0x18, 0x5B, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtqq2ph xmm0, qword [rax]{1to8}\n",
         {0x62, 0xF5, 0xFC, 0x58, 0x5B, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtuqq2ph xmm0, xmm1\n",
         {0x62, 0xF5, 0xFF, 0x08, 0x7A, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtuqq2ph xmm0, qword [rax]{1to2}\n",
         {0x62, 0xF5, 0xFF, 0x18, 0x7A, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtuqq2ph xmm0, ymm1\n",
         {0x62, 0xF5, 0xFF, 0x28, 0x7A, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtuqq2ph xmm0, qword [rax]{1to4}\n",
         {0x62, 0xF5, 0xFF, 0x38, 0x7A, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtuqq2ph xmm0, zmm1, {rn-sae}\n",
         {0x62, 0xF5, 0xFF, 0x18, 0x7A, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtuqq2ph xmm0, qword [rax]{1to8}\n",
         {0x62, 0xF5, 0xFF, 0x58, 0x7A, 0x00}, 6},
        };
        for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
            asm_ok(cases[i].src, cases[i].want, (size_t)cases[i].n);
        }
    }
    /* 高位寄存器与 disp8 元组：T2 广播按 SDM/iced 的 2 字节刻度
     * （NASM 3.02 按 4 字节算，BUG-040），其余元组两侧一致。 */
    {
        const unsigned char w1[] = {0x62, 0x05, 0x7D, 0x48, 0x5B, 0xFE};
        asm_ok("cpu sapphirerapids\nvcvtph2dq zmm31, ymm30\n", w1,
               sizeof w1);
        const unsigned char w2[] = {0x62, 0x05, 0xFD, 0x48, 0x5A, 0xFE};
        asm_ok("cpu sapphirerapids\nvcvtpd2ph xmm31, zmm30\n", w2,
               sizeof w2);
        const unsigned char w3[] = {0x62, 0x05, 0x7D, 0x48, 0x1D, 0xFE};
        asm_ok("cpu sapphirerapids\nvcvtps2phx ymm31, zmm30\n", w3,
               sizeof w3);
        const unsigned char w4[] = {0x62, 0x05, 0xFC, 0x48, 0x5B, 0xFE};
        asm_ok("cpu sapphirerapids\nvcvtqq2ph xmm31, zmm30\n", w4,
               sizeof w4);
        const unsigned char t2a[] = {0x62, 0xF5, 0x7D, 0x58, 0x5B, 0x48, 0x01};
        asm_ok("cpu sapphirerapids\n"
               "vcvtph2dq zmm1, word [rax+2]{1to16}\n", t2a, sizeof t2a);
        const unsigned char t2b[] = {0x62, 0xF5, 0x7D, 0x58, 0x5B, 0x48, 0x02};
        asm_ok("cpu sapphirerapids\n"
               "vcvtph2dq zmm1, word [rax+4]{1to16}\n", t2b, sizeof t2b);
        const unsigned char t4[] = {0x62, 0xF5, 0x7C, 0x08, 0x5A, 0x48, 0x01};
        asm_ok("cpu sapphirerapids\nvcvtph2pd xmm1, [rax+4]\n", t4,
               sizeof t4);
        const unsigned char t8[] = {0x62, 0xF6, 0x7D, 0x08, 0x13, 0x48, 0x01};
        asm_ok("cpu sapphirerapids\nvcvtph2psx xmm1, [rax+8]\n", t8,
               sizeof t8);
        const unsigned char t16[] = {0x62, 0xF5, 0x7C, 0x48, 0x5A, 0x48, 0x01};
        asm_ok("cpu sapphirerapids\nvcvtph2pd zmm1, [rax+16]\n", t16,
               sizeof t16);
        const unsigned char t32[] = {0x62, 0xF5, 0x7D, 0x48, 0x5B, 0x48, 0x01};
        asm_ok("cpu sapphirerapids\nvcvtph2dq zmm1, [rax+32]\n", t32,
               sizeof t32);
        const unsigned char bc4[] = {0x62, 0xF5, 0x7C, 0x18, 0x5B, 0x48, 0x01};
        asm_ok("cpu sapphirerapids\n"
               "vcvtdq2ph xmm1, dword [rax+4]{1to4}\n", bc4, sizeof bc4);
        const unsigned char bc8[] = {0x62, 0xF5, 0xFC, 0x18, 0x5B, 0x48, 0x01};
        asm_ok("cpu sapphirerapids\n"
               "vcvtqq2ph xmm1, qword [rax+8]{1to2}\n", bc8, sizeof bc8);
        const unsigned char t64s[] = {0x62, 0xF5, 0x7D, 0x48, 0x1D, 0x48, 0x01};
        asm_ok("cpu sapphirerapids\nvcvtps2phx ymm1, [rax+0x40]\n", t64s,
               sizeof t64s);
    }
    /* 门控：纯 avx512fp16 只有 zmm 形式；icelake/zen4 无该键。 */
    asm_ok("cpu avx512fp16\nvcvtph2dq zmm1, ymm2\n",
           (const unsigned char[]){0x62, 0xF5, 0x7D, 0x48, 0x5B, 0xCA}, 6);
    asm_fail("cpu avx512fp16\nvcvtph2dq xmm1, xmm2\n");
    asm_fail("cpu icelake\nvcvtph2dq zmm1, ymm2\n");
    asm_fail("cpu zen4\nvcvtph2dq zmm1, ymm2\n");
    /* 错误路径：宽度、广播元素/数量、ER/SAE 权限、内存源舍入、目的宽度。 */
    asm_fail("cpu sapphirerapids\nvcvtph2dq zmm1, zmm2\n");
    asm_fail("cpu sapphirerapids\nvcvtph2qq zmm1, ymm2\n");
    asm_fail("cpu sapphirerapids\nvcvtph2dq zmm1, dword [rax]{1to16}\n");
    asm_fail("cpu sapphirerapids\nvcvtph2dq zmm1, word [rax]{1to8}\n");
    asm_fail("cpu sapphirerapids\nvcvttph2dq zmm1, ymm2, {rn-sae}\n");
    asm_fail("cpu sapphirerapids\nvcvtph2dq zmm1, ymm2, {sae}\n");
    asm_fail("cpu sapphirerapids\nvcvtph2dq zmm1, [rax], {rn-sae}\n");
    asm_fail("cpu sapphirerapids\nvcvtdq2ph xmm1, zmm2\n");
    asm_fail("cpu sapphirerapids\nvcvtqq2ph ymm1, zmm2\n");
    asm_fail("cpu sapphirerapids\nvcvtps2phx xmm1, xmm2, {rn-sae}\n");


    /* ---------------- TC-191 / ADR-0134：AVX512-FP16 FMA ----------------
     * 期望字节来自 NASM 3.02 与 iced-x86 1.22；广播 disp8 见下方 T2 用例。 */
    {
        static const struct {
            const char   *src;
            unsigned char want[10];
            int           n;
        } cases[] = {
        {"cpu sapphirerapids\nvfmadd132ph xmm0, xmm1, xmm2\n",
         {0x62, 0xF6, 0x75, 0x08, 0x98, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmadd132ph ymm0, ymm1, ymm2\n",
         {0x62, 0xF6, 0x75, 0x28, 0x98, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmadd132ph zmm0, zmm1, zmm2, {rn-sae}\n",
         {0x62, 0xF6, 0x75, 0x18, 0x98, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmadd132ph zmm0, zmm1, word [rax]{1to32}\n",
         {0x62, 0xF6, 0x75, 0x58, 0x98, 0x00}, 6},
        {"cpu sapphirerapids\nvfmsub132ph xmm0, xmm1, xmm2\n",
         {0x62, 0xF6, 0x75, 0x08, 0x9A, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmsub132ph ymm0, ymm1, ymm2\n",
         {0x62, 0xF6, 0x75, 0x28, 0x9A, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmsub132ph zmm0, zmm1, zmm2, {rn-sae}\n",
         {0x62, 0xF6, 0x75, 0x18, 0x9A, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmsub132ph zmm0, zmm1, word [rax]{1to32}\n",
         {0x62, 0xF6, 0x75, 0x58, 0x9A, 0x00}, 6},
        {"cpu sapphirerapids\nvfnmadd132ph xmm0, xmm1, xmm2\n",
         {0x62, 0xF6, 0x75, 0x08, 0x9C, 0xC2}, 6},
        {"cpu sapphirerapids\nvfnmadd132ph ymm0, ymm1, ymm2\n",
         {0x62, 0xF6, 0x75, 0x28, 0x9C, 0xC2}, 6},
        {"cpu sapphirerapids\nvfnmadd132ph zmm0, zmm1, zmm2, {rn-sae}\n",
         {0x62, 0xF6, 0x75, 0x18, 0x9C, 0xC2}, 6},
        {"cpu sapphirerapids\nvfnmadd132ph zmm0, zmm1, word [rax]{1to32}\n",
         {0x62, 0xF6, 0x75, 0x58, 0x9C, 0x00}, 6},
        {"cpu sapphirerapids\nvfnmsub132ph xmm0, xmm1, xmm2\n",
         {0x62, 0xF6, 0x75, 0x08, 0x9E, 0xC2}, 6},
        {"cpu sapphirerapids\nvfnmsub132ph ymm0, ymm1, ymm2\n",
         {0x62, 0xF6, 0x75, 0x28, 0x9E, 0xC2}, 6},
        {"cpu sapphirerapids\nvfnmsub132ph zmm0, zmm1, zmm2, {rn-sae}\n",
         {0x62, 0xF6, 0x75, 0x18, 0x9E, 0xC2}, 6},
        {"cpu sapphirerapids\nvfnmsub132ph zmm0, zmm1, word [rax]{1to32}\n",
         {0x62, 0xF6, 0x75, 0x58, 0x9E, 0x00}, 6},
        {"cpu sapphirerapids\nvfmaddsub132ph xmm0, xmm1, xmm2\n",
         {0x62, 0xF6, 0x75, 0x08, 0x96, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmaddsub132ph ymm0, ymm1, ymm2\n",
         {0x62, 0xF6, 0x75, 0x28, 0x96, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmaddsub132ph zmm0, zmm1, zmm2, {rn-sae}\n",
         {0x62, 0xF6, 0x75, 0x18, 0x96, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmaddsub132ph zmm0, zmm1, word [rax]{1to32}\n",
         {0x62, 0xF6, 0x75, 0x58, 0x96, 0x00}, 6},
        {"cpu sapphirerapids\nvfmsubadd132ph xmm0, xmm1, xmm2\n",
         {0x62, 0xF6, 0x75, 0x08, 0x97, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmsubadd132ph ymm0, ymm1, ymm2\n",
         {0x62, 0xF6, 0x75, 0x28, 0x97, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmsubadd132ph zmm0, zmm1, zmm2, {rn-sae}\n",
         {0x62, 0xF6, 0x75, 0x18, 0x97, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmsubadd132ph zmm0, zmm1, word [rax]{1to32}\n",
         {0x62, 0xF6, 0x75, 0x58, 0x97, 0x00}, 6},
        {"cpu sapphirerapids\nvfmadd132sh xmm0, xmm1, xmm2, {rn-sae}\n",
         {0x62, 0xF6, 0x75, 0x18, 0x99, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmadd132sh xmm0, xmm1, word [rax]\n",
         {0x62, 0xF6, 0x75, 0x08, 0x99, 0x00}, 6},
        {"cpu sapphirerapids\nvfmsub132sh xmm0, xmm1, xmm2, {rn-sae}\n",
         {0x62, 0xF6, 0x75, 0x18, 0x9B, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmsub132sh xmm0, xmm1, word [rax]\n",
         {0x62, 0xF6, 0x75, 0x08, 0x9B, 0x00}, 6},
        {"cpu sapphirerapids\nvfnmadd132sh xmm0, xmm1, xmm2, {rn-sae}\n",
         {0x62, 0xF6, 0x75, 0x18, 0x9D, 0xC2}, 6},
        {"cpu sapphirerapids\nvfnmadd132sh xmm0, xmm1, word [rax]\n",
         {0x62, 0xF6, 0x75, 0x08, 0x9D, 0x00}, 6},
        {"cpu sapphirerapids\nvfnmsub132sh xmm0, xmm1, xmm2, {rn-sae}\n",
         {0x62, 0xF6, 0x75, 0x18, 0x9F, 0xC2}, 6},
        {"cpu sapphirerapids\nvfnmsub132sh xmm0, xmm1, word [rax]\n",
         {0x62, 0xF6, 0x75, 0x08, 0x9F, 0x00}, 6},
        {"cpu sapphirerapids\nvfmadd213ph xmm0, xmm1, xmm2\n",
         {0x62, 0xF6, 0x75, 0x08, 0xA8, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmadd213ph ymm0, ymm1, ymm2\n",
         {0x62, 0xF6, 0x75, 0x28, 0xA8, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmadd213ph zmm0, zmm1, zmm2, {rn-sae}\n",
         {0x62, 0xF6, 0x75, 0x18, 0xA8, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmadd213ph zmm0, zmm1, word [rax]{1to32}\n",
         {0x62, 0xF6, 0x75, 0x58, 0xA8, 0x00}, 6},
        {"cpu sapphirerapids\nvfmsub213ph xmm0, xmm1, xmm2\n",
         {0x62, 0xF6, 0x75, 0x08, 0xAA, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmsub213ph ymm0, ymm1, ymm2\n",
         {0x62, 0xF6, 0x75, 0x28, 0xAA, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmsub213ph zmm0, zmm1, zmm2, {rn-sae}\n",
         {0x62, 0xF6, 0x75, 0x18, 0xAA, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmsub213ph zmm0, zmm1, word [rax]{1to32}\n",
         {0x62, 0xF6, 0x75, 0x58, 0xAA, 0x00}, 6},
        {"cpu sapphirerapids\nvfnmadd213ph xmm0, xmm1, xmm2\n",
         {0x62, 0xF6, 0x75, 0x08, 0xAC, 0xC2}, 6},
        {"cpu sapphirerapids\nvfnmadd213ph ymm0, ymm1, ymm2\n",
         {0x62, 0xF6, 0x75, 0x28, 0xAC, 0xC2}, 6},
        {"cpu sapphirerapids\nvfnmadd213ph zmm0, zmm1, zmm2, {rn-sae}\n",
         {0x62, 0xF6, 0x75, 0x18, 0xAC, 0xC2}, 6},
        {"cpu sapphirerapids\nvfnmadd213ph zmm0, zmm1, word [rax]{1to32}\n",
         {0x62, 0xF6, 0x75, 0x58, 0xAC, 0x00}, 6},
        {"cpu sapphirerapids\nvfnmsub213ph xmm0, xmm1, xmm2\n",
         {0x62, 0xF6, 0x75, 0x08, 0xAE, 0xC2}, 6},
        {"cpu sapphirerapids\nvfnmsub213ph ymm0, ymm1, ymm2\n",
         {0x62, 0xF6, 0x75, 0x28, 0xAE, 0xC2}, 6},
        {"cpu sapphirerapids\nvfnmsub213ph zmm0, zmm1, zmm2, {rn-sae}\n",
         {0x62, 0xF6, 0x75, 0x18, 0xAE, 0xC2}, 6},
        {"cpu sapphirerapids\nvfnmsub213ph zmm0, zmm1, word [rax]{1to32}\n",
         {0x62, 0xF6, 0x75, 0x58, 0xAE, 0x00}, 6},
        {"cpu sapphirerapids\nvfmaddsub213ph xmm0, xmm1, xmm2\n",
         {0x62, 0xF6, 0x75, 0x08, 0xA6, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmaddsub213ph ymm0, ymm1, ymm2\n",
         {0x62, 0xF6, 0x75, 0x28, 0xA6, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmaddsub213ph zmm0, zmm1, zmm2, {rn-sae}\n",
         {0x62, 0xF6, 0x75, 0x18, 0xA6, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmaddsub213ph zmm0, zmm1, word [rax]{1to32}\n",
         {0x62, 0xF6, 0x75, 0x58, 0xA6, 0x00}, 6},
        {"cpu sapphirerapids\nvfmsubadd213ph xmm0, xmm1, xmm2\n",
         {0x62, 0xF6, 0x75, 0x08, 0xA7, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmsubadd213ph ymm0, ymm1, ymm2\n",
         {0x62, 0xF6, 0x75, 0x28, 0xA7, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmsubadd213ph zmm0, zmm1, zmm2, {rn-sae}\n",
         {0x62, 0xF6, 0x75, 0x18, 0xA7, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmsubadd213ph zmm0, zmm1, word [rax]{1to32}\n",
         {0x62, 0xF6, 0x75, 0x58, 0xA7, 0x00}, 6},
        {"cpu sapphirerapids\nvfmadd213sh xmm0, xmm1, xmm2, {rn-sae}\n",
         {0x62, 0xF6, 0x75, 0x18, 0xA9, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmadd213sh xmm0, xmm1, word [rax]\n",
         {0x62, 0xF6, 0x75, 0x08, 0xA9, 0x00}, 6},
        {"cpu sapphirerapids\nvfmsub213sh xmm0, xmm1, xmm2, {rn-sae}\n",
         {0x62, 0xF6, 0x75, 0x18, 0xAB, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmsub213sh xmm0, xmm1, word [rax]\n",
         {0x62, 0xF6, 0x75, 0x08, 0xAB, 0x00}, 6},
        {"cpu sapphirerapids\nvfnmadd213sh xmm0, xmm1, xmm2, {rn-sae}\n",
         {0x62, 0xF6, 0x75, 0x18, 0xAD, 0xC2}, 6},
        {"cpu sapphirerapids\nvfnmadd213sh xmm0, xmm1, word [rax]\n",
         {0x62, 0xF6, 0x75, 0x08, 0xAD, 0x00}, 6},
        {"cpu sapphirerapids\nvfnmsub213sh xmm0, xmm1, xmm2, {rn-sae}\n",
         {0x62, 0xF6, 0x75, 0x18, 0xAF, 0xC2}, 6},
        {"cpu sapphirerapids\nvfnmsub213sh xmm0, xmm1, word [rax]\n",
         {0x62, 0xF6, 0x75, 0x08, 0xAF, 0x00}, 6},
        {"cpu sapphirerapids\nvfmadd231ph xmm0, xmm1, xmm2\n",
         {0x62, 0xF6, 0x75, 0x08, 0xB8, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmadd231ph ymm0, ymm1, ymm2\n",
         {0x62, 0xF6, 0x75, 0x28, 0xB8, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmadd231ph zmm0, zmm1, zmm2, {rn-sae}\n",
         {0x62, 0xF6, 0x75, 0x18, 0xB8, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmadd231ph zmm0, zmm1, word [rax]{1to32}\n",
         {0x62, 0xF6, 0x75, 0x58, 0xB8, 0x00}, 6},
        {"cpu sapphirerapids\nvfmsub231ph xmm0, xmm1, xmm2\n",
         {0x62, 0xF6, 0x75, 0x08, 0xBA, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmsub231ph ymm0, ymm1, ymm2\n",
         {0x62, 0xF6, 0x75, 0x28, 0xBA, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmsub231ph zmm0, zmm1, zmm2, {rn-sae}\n",
         {0x62, 0xF6, 0x75, 0x18, 0xBA, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmsub231ph zmm0, zmm1, word [rax]{1to32}\n",
         {0x62, 0xF6, 0x75, 0x58, 0xBA, 0x00}, 6},
        {"cpu sapphirerapids\nvfnmadd231ph xmm0, xmm1, xmm2\n",
         {0x62, 0xF6, 0x75, 0x08, 0xBC, 0xC2}, 6},
        {"cpu sapphirerapids\nvfnmadd231ph ymm0, ymm1, ymm2\n",
         {0x62, 0xF6, 0x75, 0x28, 0xBC, 0xC2}, 6},
        {"cpu sapphirerapids\nvfnmadd231ph zmm0, zmm1, zmm2, {rn-sae}\n",
         {0x62, 0xF6, 0x75, 0x18, 0xBC, 0xC2}, 6},
        {"cpu sapphirerapids\nvfnmadd231ph zmm0, zmm1, word [rax]{1to32}\n",
         {0x62, 0xF6, 0x75, 0x58, 0xBC, 0x00}, 6},
        {"cpu sapphirerapids\nvfnmsub231ph xmm0, xmm1, xmm2\n",
         {0x62, 0xF6, 0x75, 0x08, 0xBE, 0xC2}, 6},
        {"cpu sapphirerapids\nvfnmsub231ph ymm0, ymm1, ymm2\n",
         {0x62, 0xF6, 0x75, 0x28, 0xBE, 0xC2}, 6},
        {"cpu sapphirerapids\nvfnmsub231ph zmm0, zmm1, zmm2, {rn-sae}\n",
         {0x62, 0xF6, 0x75, 0x18, 0xBE, 0xC2}, 6},
        {"cpu sapphirerapids\nvfnmsub231ph zmm0, zmm1, word [rax]{1to32}\n",
         {0x62, 0xF6, 0x75, 0x58, 0xBE, 0x00}, 6},
        {"cpu sapphirerapids\nvfmaddsub231ph xmm0, xmm1, xmm2\n",
         {0x62, 0xF6, 0x75, 0x08, 0xB6, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmaddsub231ph ymm0, ymm1, ymm2\n",
         {0x62, 0xF6, 0x75, 0x28, 0xB6, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmaddsub231ph zmm0, zmm1, zmm2, {rn-sae}\n",
         {0x62, 0xF6, 0x75, 0x18, 0xB6, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmaddsub231ph zmm0, zmm1, word [rax]{1to32}\n",
         {0x62, 0xF6, 0x75, 0x58, 0xB6, 0x00}, 6},
        {"cpu sapphirerapids\nvfmsubadd231ph xmm0, xmm1, xmm2\n",
         {0x62, 0xF6, 0x75, 0x08, 0xB7, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmsubadd231ph ymm0, ymm1, ymm2\n",
         {0x62, 0xF6, 0x75, 0x28, 0xB7, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmsubadd231ph zmm0, zmm1, zmm2, {rn-sae}\n",
         {0x62, 0xF6, 0x75, 0x18, 0xB7, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmsubadd231ph zmm0, zmm1, word [rax]{1to32}\n",
         {0x62, 0xF6, 0x75, 0x58, 0xB7, 0x00}, 6},
        {"cpu sapphirerapids\nvfmadd231sh xmm0, xmm1, xmm2, {rn-sae}\n",
         {0x62, 0xF6, 0x75, 0x18, 0xB9, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmadd231sh xmm0, xmm1, word [rax]\n",
         {0x62, 0xF6, 0x75, 0x08, 0xB9, 0x00}, 6},
        {"cpu sapphirerapids\nvfmsub231sh xmm0, xmm1, xmm2, {rn-sae}\n",
         {0x62, 0xF6, 0x75, 0x18, 0xBB, 0xC2}, 6},
        {"cpu sapphirerapids\nvfmsub231sh xmm0, xmm1, word [rax]\n",
         {0x62, 0xF6, 0x75, 0x08, 0xBB, 0x00}, 6},
        {"cpu sapphirerapids\nvfnmadd231sh xmm0, xmm1, xmm2, {rn-sae}\n",
         {0x62, 0xF6, 0x75, 0x18, 0xBD, 0xC2}, 6},
        {"cpu sapphirerapids\nvfnmadd231sh xmm0, xmm1, word [rax]\n",
         {0x62, 0xF6, 0x75, 0x08, 0xBD, 0x00}, 6},
        {"cpu sapphirerapids\nvfnmsub231sh xmm0, xmm1, xmm2, {rn-sae}\n",
         {0x62, 0xF6, 0x75, 0x18, 0xBF, 0xC2}, 6},
        {"cpu sapphirerapids\nvfnmsub231sh xmm0, xmm1, word [rax]\n",
         {0x62, 0xF6, 0x75, 0x08, 0xBF, 0x00}, 6},
        };
        for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
            asm_ok(cases[i].src, cases[i].want, (size_t)cases[i].n);
        }
    }
    {
        const unsigned char h1[] = {0x62, 0x06, 0x0D, 0x40, 0x98, 0xFD};
        asm_ok("cpu sapphirerapids\nvfmadd132ph zmm31, zmm30, zmm29\n", h1,
               sizeof h1);
        const unsigned char h2[] = {0x62, 0x66, 0x0D, 0x00, 0xA9, 0x38};
        asm_ok("cpu sapphirerapids\n"
               "vfmadd213sh xmm31, xmm30, word [rax]\n", h2, sizeof h2);
        /* BUG-040：NASM 按 4 字节刻度，tatum 按 SDM 的 T2 压缩。 */
        const unsigned char d2[] = {0x62, 0xF6, 0x75, 0x58, 0x98, 0x40, 0x01};
        asm_ok("cpu sapphirerapids\n"
               "vfmadd132ph zmm0, zmm1, word [rax+2]{1to32}\n", d2, sizeof d2);
        const unsigned char d4[] = {0x62, 0xF6, 0x75, 0x58, 0x98, 0x40, 0x02};
        asm_ok("cpu sapphirerapids\n"
               "vfmadd132ph zmm0, zmm1, word [rax+4]{1to32}\n", d4, sizeof d4);
        const unsigned char d64[] = {0x62, 0xF6, 0x75, 0x58, 0x98, 0x40, 0x20};
        asm_ok("cpu sapphirerapids\n"
               "vfmadd132ph zmm0, zmm1, word [rax+0x40]{1to32}\n", d64,
               sizeof d64);
        const unsigned char s2[] = {0x62, 0xF6, 0x75, 0x08, 0xBF, 0x40, 0x01};
        asm_ok("cpu sapphirerapids\n"
               "vfnmsub231sh xmm0, xmm1, word [rax+2]\n", s2, sizeof s2);
    }
    /* 门控与错误路径：ER 只收舍入族、广播只收 ph、sh 源为 m16。 */
    asm_fail("cpu sapphirerapids\nvfmadd132ph zmm0, zmm1, zmm2, {sae}\n");
    asm_fail("cpu sapphirerapids\n"
             "vfmadd132ph zmm0, zmm1, word [rax], {rn-sae}\n");
    asm_fail("cpu sapphirerapids\n"
             "vfmadd132ph zmm0, zmm1, word [rax]{1to16}\n");
    asm_fail("cpu sapphirerapids\nvfmadd132sh xmm0, xmm1, dword [rax]\n");
    asm_fail("cpu sapphirerapids\nvfmaddsub132sh\n");
    asm_fail("cpu icelake\nvfmadd132ph zmm0, zmm1, zmm2\n");
    asm_fail("cpu zen4\nvfmadd132ph zmm0, zmm1, zmm2\n");
    asm_fail("cpu avx512fp16\nvfmadd132ph xmm0, xmm1, xmm2\n");

    /* ---------------- TC-192 / ADR-0135：AVX512-FP16 标量转换 ----------------
     * 期望字节来自 NASM 3.02 与 iced-x86 1.22 双重核对。浮点互转允许
     * 掩码；整数目的/源带 NM，ER 只落在寄存器源。 */
    {
        static const struct {
            const char   *src;
            unsigned char want[10];
            int           n;
        } cases[] = {
        {"cpu sapphirerapids\nvcvtsh2ss xmm0, xmm1, xmm2\n",
         {0x62, 0xF6, 0x74, 0x08, 0x13, 0xC2}, 6},
        {"cpu sapphirerapids\nvcvtsh2ss xmm0{k1}, xmm1, xmm2\n",
         {0x62, 0xF6, 0x74, 0x09, 0x13, 0xC2}, 6},
        {"cpu sapphirerapids\nvcvtsh2ss xmm0, xmm1, xmm2, {sae}\n",
         {0x62, 0xF6, 0x74, 0x18, 0x13, 0xC2}, 6},
        {"cpu sapphirerapids\nvcvtsh2ss xmm0, xmm1, word [rax]\n",
         {0x62, 0xF6, 0x74, 0x08, 0x13, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtss2sh xmm0, xmm1, xmm2, {rn-sae}\n",
         {0x62, 0xF5, 0x74, 0x18, 0x1D, 0xC2}, 6},
        {"cpu sapphirerapids\nvcvtss2sh xmm0, xmm1, dword [rax]\n",
         {0x62, 0xF5, 0x74, 0x08, 0x1D, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtss2sh xmm0, xmm1, dword [rax+4]\n",
         {0x62, 0xF5, 0x74, 0x08, 0x1D, 0x40, 0x01}, 7},
        {"cpu sapphirerapids\nvcvtsh2sd xmm0, xmm1, xmm2, {sae}\n",
         {0x62, 0xF5, 0x76, 0x18, 0x5A, 0xC2}, 6},
        {"cpu sapphirerapids\nvcvtsh2sd xmm0, xmm1, word [rax]\n",
         {0x62, 0xF5, 0x76, 0x08, 0x5A, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtsd2sh xmm0, xmm1, xmm2, {rn-sae}\n",
         {0x62, 0xF5, 0xF7, 0x18, 0x5A, 0xC2}, 6},
        {"cpu sapphirerapids\nvcvtsd2sh xmm0, xmm1, qword [rax]\n",
         {0x62, 0xF5, 0xF7, 0x08, 0x5A, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtsh2si eax, xmm1, {rn-sae}\n",
         {0x62, 0xF5, 0x7E, 0x18, 0x2D, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtsh2si eax, word [rax]\n",
         {0x62, 0xF5, 0x7E, 0x08, 0x2D, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtsh2si rax, xmm1, {rn-sae}\n",
         {0x62, 0xF5, 0xFE, 0x18, 0x2D, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtsh2usi eax, xmm1, {rn-sae}\n",
         {0x62, 0xF5, 0x7E, 0x18, 0x79, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtsh2usi rax, xmm1, {rn-sae}\n",
         {0x62, 0xF5, 0xFE, 0x18, 0x79, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvttsh2si eax, xmm1, {sae}\n",
         {0x62, 0xF5, 0x7E, 0x18, 0x2C, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvttsh2si rax, xmm1, {sae}\n",
         {0x62, 0xF5, 0xFE, 0x18, 0x2C, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvttsh2usi eax, xmm1, {sae}\n",
         {0x62, 0xF5, 0x7E, 0x18, 0x78, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvttsh2usi rax, xmm1, {sae}\n",
         {0x62, 0xF5, 0xFE, 0x18, 0x78, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtsi2sh xmm0, xmm1, eax\n",
         {0x62, 0xF5, 0x76, 0x08, 0x2A, 0xC0}, 6},
        {"cpu sapphirerapids\nvcvtsi2sh xmm0, xmm1, dword [rax]\n",
         {0x62, 0xF5, 0x76, 0x08, 0x2A, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtsi2sh xmm0, xmm1, rax, {rn-sae}\n",
         {0x62, 0xF5, 0xF6, 0x18, 0x2A, 0xC0}, 6},
        {"cpu sapphirerapids\nvcvtsi2sh xmm0, xmm1, qword [rax]\n",
         {0x62, 0xF5, 0xF6, 0x08, 0x2A, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtusi2sh xmm0, xmm1, eax\n",
         {0x62, 0xF5, 0x76, 0x08, 0x7B, 0xC0}, 6},
        {"cpu sapphirerapids\nvcvtusi2sh xmm0, xmm1, dword [rax]\n",
         {0x62, 0xF5, 0x76, 0x08, 0x7B, 0x00}, 6},
        {"cpu sapphirerapids\nvcvtusi2sh xmm0, xmm1, rax, {rn-sae}\n",
         {0x62, 0xF5, 0xF6, 0x18, 0x7B, 0xC0}, 6},
        {"cpu sapphirerapids\nvcvtusi2sh xmm0, xmm1, qword [rax]\n",
         {0x62, 0xF5, 0xF6, 0x08, 0x7B, 0x00}, 6},
        };
        for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
            asm_ok(cases[i].src, cases[i].want, (size_t)cases[i].n);
        }
    }
    /* 高位寄存器：EVEX.R' 置位后目的 xmm31 的编码。 */
    {
        const unsigned char h1[] = {0x62, 0x66, 0x74, 0x08, 0x13, 0xFA};
        asm_ok("cpu sapphirerapids\nvcvtsh2ss xmm31, xmm1, xmm2\n", h1,
               sizeof h1);
    }
    /* 门控：LIG 下只给 avx512fp16 即可，icelake/zen4 无该键。 */
    asm_ok("cpu avx512fp16\nvcvtsh2ss xmm0, xmm1, xmm2\n",
           (const unsigned char[]){0x62, 0xF6, 0x74, 0x08, 0x13, 0xC2}, 6);
    asm_fail("cpu icelake\nvcvtsh2ss xmm0, xmm1, xmm2\n");
    asm_fail("cpu zen4\nvcvtsh2si eax, xmm1\n");
    /* 错误路径：SAE/ER 权限、NM 拒绝掩码、内存源拒绝舍入、宽度。 */
    asm_fail("cpu sapphirerapids\nvcvtsh2ss xmm0, xmm1, xmm2, {rn-sae}\n");
    asm_fail("cpu sapphirerapids\nvcvtss2sh xmm0, xmm1, xmm2, {sae}\n");
    asm_fail("cpu sapphirerapids\nvcvtsh2si eax, xmm1, {sae}\n");
    asm_fail("cpu sapphirerapids\nvcvttsh2si eax, xmm1, {rn-sae}\n");
    asm_fail("cpu sapphirerapids\nvcvtsh2si eax, xmm1{k1}\n");
    asm_fail("cpu sapphirerapids\nvcvtsi2sh xmm0, xmm1, eax{k1}\n");
    asm_fail("cpu sapphirerapids\n"
             "vcvtsi2sh xmm0, xmm1, dword [rax], {rn-sae}\n");
    asm_fail("cpu sapphirerapids\nvcvtsh2si eax, xmm1, word [rax]\n");
    asm_fail("cpu sapphirerapids\nvcvtsh2ss xmm0, xmm1, dword [rax]\n");
    asm_fail("cpu sapphirerapids\nvcvtsi2sh xmm0, xmm1, word [rax]\n");
    asm_fail("cpu sapphirerapids\nvcvtsd2sh xmm0, xmm1, dword [rax]\n");

    /* ---------------- TC-193 / ADR-0136：AVX10.1/10.2 FP16/FP8 转换 ---------------- */
    {
        static const struct {
            const char   *src;
            unsigned char want[12];
            int           n;
        } cases[] = {
        {"cpu avx10-1\nvcvt2ps2phx xmm0, xmm1, xmm2\n",
         {0x62, 0xF2, 0x75, 0x08, 0x67, 0xC2}, 6},
        {"cpu avx10-1\nvcvt2ps2phx ymm0, ymm1, ymm2\n",
         {0x62, 0xF2, 0x75, 0x28, 0x67, 0xC2}, 6},
        {"cpu avx10-1\nvcvt2ps2phx zmm0, zmm1, zmm2\n",
         {0x62, 0xF2, 0x75, 0x48, 0x67, 0xC2}, 6},
        {"cpu avx10-2\nvcvthf82ph xmm0, xmm1\n",
         {0x62, 0xF5, 0x7F, 0x08, 0x1E, 0xC1}, 6},
        {"cpu avx10-2\nvcvthf82ph ymm0, xmm1\n",
         {0x62, 0xF5, 0x7F, 0x28, 0x1E, 0xC1}, 6},
        {"cpu avx10-2\nvcvthf82ph zmm0, ymm1\n",
         {0x62, 0xF5, 0x7F, 0x48, 0x1E, 0xC1}, 6},
        {"cpu avx10-2\nvcvtph2hf8 xmm0, xmm1\n",
         {0x62, 0xF5, 0x7E, 0x08, 0x18, 0xC1}, 6},
        {"cpu avx10-2\nvcvtph2hf8 xmm0, ymm1\n",
         {0x62, 0xF5, 0x7E, 0x28, 0x18, 0xC1}, 6},
        {"cpu avx10-2\nvcvtph2hf8 ymm0, zmm1\n",
         {0x62, 0xF5, 0x7E, 0x48, 0x18, 0xC1}, 6},
        {"cpu avx10-2\nvcvtph2hf8s xmm0, xmm1\n",
         {0x62, 0xF5, 0x7E, 0x08, 0x1B, 0xC1}, 6},
        {"cpu avx10-2\nvcvtph2hf8s xmm0, ymm1\n",
         {0x62, 0xF5, 0x7E, 0x28, 0x1B, 0xC1}, 6},
        {"cpu avx10-2\nvcvtph2hf8s ymm0, zmm1\n",
         {0x62, 0xF5, 0x7E, 0x48, 0x1B, 0xC1}, 6},
        {"cpu avx10-2\nvcvtph2bf8 xmm0, xmm1\n",
         {0x62, 0xF2, 0x7E, 0x08, 0x74, 0xC1}, 6},
        {"cpu avx10-2\nvcvtph2bf8 xmm0, ymm1\n",
         {0x62, 0xF2, 0x7E, 0x28, 0x74, 0xC1}, 6},
        {"cpu avx10-2\nvcvtph2bf8 ymm0, zmm1\n",
         {0x62, 0xF2, 0x7E, 0x48, 0x74, 0xC1}, 6},
        {"cpu avx10-2\nvcvtph2bf8s xmm0, xmm1\n",
         {0x62, 0xF5, 0x7E, 0x08, 0x74, 0xC1}, 6},
        {"cpu avx10-2\nvcvtph2bf8s xmm0, ymm1\n",
         {0x62, 0xF5, 0x7E, 0x28, 0x74, 0xC1}, 6},
        {"cpu avx10-2\nvcvtph2bf8s ymm0, zmm1\n",
         {0x62, 0xF5, 0x7E, 0x48, 0x74, 0xC1}, 6},
        {"cpu avx10-2\nvcvt2ph2hf8 xmm0, xmm1, xmm2\n",
         {0x62, 0xF5, 0x77, 0x08, 0x18, 0xC2}, 6},
        {"cpu avx10-2\nvcvt2ph2hf8 ymm0, ymm1, ymm2\n",
         {0x62, 0xF5, 0x77, 0x28, 0x18, 0xC2}, 6},
        {"cpu avx10-2\nvcvt2ph2hf8 zmm0, zmm1, zmm2\n",
         {0x62, 0xF5, 0x77, 0x48, 0x18, 0xC2}, 6},
        {"cpu avx10-2\nvcvt2ph2hf8s xmm0, xmm1, xmm2\n",
         {0x62, 0xF5, 0x77, 0x08, 0x1B, 0xC2}, 6},
        {"cpu avx10-2\nvcvt2ph2hf8s ymm0, ymm1, ymm2\n",
         {0x62, 0xF5, 0x77, 0x28, 0x1B, 0xC2}, 6},
        {"cpu avx10-2\nvcvt2ph2hf8s zmm0, zmm1, zmm2\n",
         {0x62, 0xF5, 0x77, 0x48, 0x1B, 0xC2}, 6},
        {"cpu avx10-2\nvcvt2ph2bf8 xmm0, xmm1, xmm2\n",
         {0x62, 0xF2, 0x77, 0x08, 0x74, 0xC2}, 6},
        {"cpu avx10-2\nvcvt2ph2bf8 ymm0, ymm1, ymm2\n",
         {0x62, 0xF2, 0x77, 0x28, 0x74, 0xC2}, 6},
        {"cpu avx10-2\nvcvt2ph2bf8 zmm0, zmm1, zmm2\n",
         {0x62, 0xF2, 0x77, 0x48, 0x74, 0xC2}, 6},
        {"cpu avx10-2\nvcvt2ph2bf8s xmm0, xmm1, xmm2\n",
         {0x62, 0xF5, 0x77, 0x08, 0x74, 0xC2}, 6},
        {"cpu avx10-2\nvcvt2ph2bf8s ymm0, ymm1, ymm2\n",
         {0x62, 0xF5, 0x77, 0x28, 0x74, 0xC2}, 6},
        {"cpu avx10-2\nvcvt2ph2bf8s zmm0, zmm1, zmm2\n",
         {0x62, 0xF5, 0x77, 0x48, 0x74, 0xC2}, 6},
        {"cpu avx10-2\nvcvtbiasph2hf8 xmm0, xmm1, xmm2\n",
         {0x62, 0xF5, 0x74, 0x08, 0x18, 0xC2}, 6},
        {"cpu avx10-2\nvcvtbiasph2hf8 xmm0, ymm1, ymm2\n",
         {0x62, 0xF5, 0x74, 0x28, 0x18, 0xC2}, 6},
        {"cpu avx10-2\nvcvtbiasph2hf8 ymm0, zmm1, zmm2\n",
         {0x62, 0xF5, 0x74, 0x48, 0x18, 0xC2}, 6},
        {"cpu avx10-2\nvcvtbiasph2hf8s xmm0, xmm1, xmm2\n",
         {0x62, 0xF5, 0x74, 0x08, 0x1B, 0xC2}, 6},
        {"cpu avx10-2\nvcvtbiasph2hf8s xmm0, ymm1, ymm2\n",
         {0x62, 0xF5, 0x74, 0x28, 0x1B, 0xC2}, 6},
        {"cpu avx10-2\nvcvtbiasph2hf8s ymm0, zmm1, zmm2\n",
         {0x62, 0xF5, 0x74, 0x48, 0x1B, 0xC2}, 6},
        {"cpu avx10-2\nvcvtbiasph2bf8 xmm0, xmm1, xmm2\n",
         {0x62, 0xF2, 0x74, 0x08, 0x74, 0xC2}, 6},
        {"cpu avx10-2\nvcvtbiasph2bf8 xmm0, ymm1, ymm2\n",
         {0x62, 0xF2, 0x74, 0x28, 0x74, 0xC2}, 6},
        {"cpu avx10-2\nvcvtbiasph2bf8 ymm0, zmm1, zmm2\n",
         {0x62, 0xF2, 0x74, 0x48, 0x74, 0xC2}, 6},
        {"cpu avx10-2\nvcvtbiasph2bf8s xmm0, xmm1, xmm2\n",
         {0x62, 0xF5, 0x74, 0x08, 0x74, 0xC2}, 6},
        {"cpu avx10-2\nvcvtbiasph2bf8s xmm0, ymm1, ymm2\n",
         {0x62, 0xF5, 0x74, 0x28, 0x74, 0xC2}, 6},
        {"cpu avx10-2\nvcvtbiasph2bf8s ymm0, zmm1, zmm2\n",
         {0x62, 0xF5, 0x74, 0x48, 0x74, 0xC2}, 6},
        {"cpu avx10-2\nvcvtph2ibs xmm0, xmm1\n",
         {0x62, 0xF5, 0x7C, 0x08, 0x69, 0xC1}, 6},
        {"cpu avx10-2\nvcvtph2ibs ymm0, ymm1\n",
         {0x62, 0xF5, 0x7C, 0x28, 0x69, 0xC1}, 6},
        {"cpu avx10-2\nvcvtph2ibs zmm0, zmm1, {rn-sae}\n",
         {0x62, 0xF5, 0x7C, 0x18, 0x69, 0xC1}, 6},
        {"cpu avx10-2\nvcvtph2iubs xmm0, xmm1\n",
         {0x62, 0xF5, 0x7C, 0x08, 0x6B, 0xC1}, 6},
        {"cpu avx10-2\nvcvtph2iubs ymm0, ymm1\n",
         {0x62, 0xF5, 0x7C, 0x28, 0x6B, 0xC1}, 6},
        {"cpu avx10-2\nvcvtph2iubs zmm0, zmm1, {rn-sae}\n",
         {0x62, 0xF5, 0x7C, 0x18, 0x6B, 0xC1}, 6},
        {"cpu avx10-2\nvcvttph2ibs xmm0, xmm1\n",
         {0x62, 0xF5, 0x7C, 0x08, 0x68, 0xC1}, 6},
        {"cpu avx10-2\nvcvttph2ibs ymm0, ymm1\n",
         {0x62, 0xF5, 0x7C, 0x28, 0x68, 0xC1}, 6},
        {"cpu avx10-2\nvcvttph2ibs zmm0, zmm1, {sae}\n",
         {0x62, 0xF5, 0x7C, 0x18, 0x68, 0xC1}, 6},
        {"cpu avx10-2\nvcvttph2iubs xmm0, xmm1\n",
         {0x62, 0xF5, 0x7C, 0x08, 0x6A, 0xC1}, 6},
        {"cpu avx10-2\nvcvttph2iubs ymm0, ymm1\n",
         {0x62, 0xF5, 0x7C, 0x28, 0x6A, 0xC1}, 6},
        {"cpu avx10-2\nvcvttph2iubs zmm0, zmm1, {sae}\n",
         {0x62, 0xF5, 0x7C, 0x18, 0x6A, 0xC1}, 6},
        {"cpu avx10-2\nvcvtps2ibs xmm0, xmm1\n",
         {0x62, 0xF5, 0x7D, 0x08, 0x69, 0xC1}, 6},
        {"cpu avx10-2\nvcvtps2ibs ymm0, ymm1\n",
         {0x62, 0xF5, 0x7D, 0x28, 0x69, 0xC1}, 6},
        {"cpu avx10-2\nvcvtps2ibs zmm0, zmm1, {rn-sae}\n",
         {0x62, 0xF5, 0x7D, 0x18, 0x69, 0xC1}, 6},
        {"cpu avx10-2\nvcvtps2iubs xmm0, xmm1\n",
         {0x62, 0xF5, 0x7D, 0x08, 0x6B, 0xC1}, 6},
        {"cpu avx10-2\nvcvtps2iubs ymm0, ymm1\n",
         {0x62, 0xF5, 0x7D, 0x28, 0x6B, 0xC1}, 6},
        {"cpu avx10-2\nvcvtps2iubs zmm0, zmm1, {rn-sae}\n",
         {0x62, 0xF5, 0x7D, 0x18, 0x6B, 0xC1}, 6},
        {"cpu avx10-2\nvcvttps2ibs xmm0, xmm1\n",
         {0x62, 0xF5, 0x7D, 0x08, 0x68, 0xC1}, 6},
        {"cpu avx10-2\nvcvttps2ibs ymm0, ymm1\n",
         {0x62, 0xF5, 0x7D, 0x28, 0x68, 0xC1}, 6},
        {"cpu avx10-2\nvcvttps2ibs zmm0, zmm1, {sae}\n",
         {0x62, 0xF5, 0x7D, 0x18, 0x68, 0xC1}, 6},
        {"cpu avx10-2\nvcvttps2iubs xmm0, xmm1\n",
         {0x62, 0xF5, 0x7D, 0x08, 0x6A, 0xC1}, 6},
        {"cpu avx10-2\nvcvttps2iubs ymm0, ymm1\n",
         {0x62, 0xF5, 0x7D, 0x28, 0x6A, 0xC1}, 6},
        {"cpu avx10-2\nvcvttps2iubs zmm0, zmm1, {sae}\n",
         {0x62, 0xF5, 0x7D, 0x18, 0x6A, 0xC1}, 6},
        {"cpu avx10-2\nvcvtbf162ibs xmm0, xmm1\n",
         {0x62, 0xF5, 0x7F, 0x08, 0x69, 0xC1}, 6},
        {"cpu avx10-2\nvcvtbf162ibs ymm0, ymm1\n",
         {0x62, 0xF5, 0x7F, 0x28, 0x69, 0xC1}, 6},
        {"cpu avx10-2\nvcvtbf162ibs zmm0, zmm1\n",
         {0x62, 0xF5, 0x7F, 0x48, 0x69, 0xC1}, 6},
        {"cpu avx10-2\nvcvtbf162iubs xmm0, xmm1\n",
         {0x62, 0xF5, 0x7F, 0x08, 0x6B, 0xC1}, 6},
        {"cpu avx10-2\nvcvtbf162iubs ymm0, ymm1\n",
         {0x62, 0xF5, 0x7F, 0x28, 0x6B, 0xC1}, 6},
        {"cpu avx10-2\nvcvtbf162iubs zmm0, zmm1\n",
         {0x62, 0xF5, 0x7F, 0x48, 0x6B, 0xC1}, 6},
        {"cpu avx10-2\nvcvttbf162ibs xmm0, xmm1\n",
         {0x62, 0xF5, 0x7F, 0x08, 0x68, 0xC1}, 6},
        {"cpu avx10-2\nvcvttbf162ibs ymm0, ymm1\n",
         {0x62, 0xF5, 0x7F, 0x28, 0x68, 0xC1}, 6},
        {"cpu avx10-2\nvcvttbf162ibs zmm0, zmm1\n",
         {0x62, 0xF5, 0x7F, 0x48, 0x68, 0xC1}, 6},
        {"cpu avx10-2\nvcvttbf162iubs xmm0, xmm1\n",
         {0x62, 0xF5, 0x7F, 0x08, 0x6A, 0xC1}, 6},
        {"cpu avx10-2\nvcvttbf162iubs ymm0, ymm1\n",
         {0x62, 0xF5, 0x7F, 0x28, 0x6A, 0xC1}, 6},
        {"cpu avx10-2\nvcvttbf162iubs zmm0, zmm1\n",
         {0x62, 0xF5, 0x7F, 0x48, 0x6A, 0xC1}, 6},
        };
        for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
            asm_ok(cases[i].src, cases[i].want, (size_t)cases[i].n);
        }
    }
    asm_ok("cpu avx10-1\nvcvt2ps2phx xmm0, xmm1, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF2, 0x75, 0x08, 0x67, 0x40, 0x04}, 7);
    asm_ok("cpu avx10-1\nvcvt2ps2phx ymm0, ymm1, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF2, 0x75, 0x28, 0x67, 0x40, 0x02}, 7);
    asm_ok("cpu avx10-1\nvcvt2ps2phx zmm0, zmm1, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF2, 0x75, 0x48, 0x67, 0x40, 0x01}, 7);
    asm_ok("cpu avx10-2\nvcvthf82ph xmm0, qword [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7F, 0x08, 0x1E, 0x40, 0x08}, 7);
    asm_ok("cpu avx10-2\nvcvthf82ph ymm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7F, 0x28, 0x1E, 0x40, 0x04}, 7);
    asm_ok("cpu avx10-2\nvcvthf82ph zmm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7F, 0x48, 0x1E, 0x40, 0x02}, 7);
    asm_ok("cpu avx10-2\nvcvtph2hf8 xmm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7E, 0x08, 0x18, 0x40, 0x04}, 7);
    asm_ok("cpu avx10-2\nvcvtph2hf8 ymm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7E, 0x48, 0x18, 0x40, 0x01}, 7);
    asm_ok("cpu avx10-2\nvcvtph2hf8s xmm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7E, 0x08, 0x1B, 0x40, 0x04}, 7);
    asm_ok("cpu avx10-2\nvcvtph2hf8s ymm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7E, 0x48, 0x1B, 0x40, 0x01}, 7);
    asm_ok("cpu avx10-2\nvcvtph2bf8 xmm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF2, 0x7E, 0x08, 0x74, 0x40, 0x04}, 7);
    asm_ok("cpu avx10-2\nvcvtph2bf8 ymm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF2, 0x7E, 0x48, 0x74, 0x40, 0x01}, 7);
    asm_ok("cpu avx10-2\nvcvtph2bf8s xmm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7E, 0x08, 0x74, 0x40, 0x04}, 7);
    asm_ok("cpu avx10-2\nvcvtph2bf8s ymm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7E, 0x48, 0x74, 0x40, 0x01}, 7);
    asm_ok("cpu avx10-2\nvcvt2ph2hf8 xmm0, xmm1, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x77, 0x08, 0x18, 0x40, 0x04}, 7);
    asm_ok("cpu avx10-2\nvcvt2ph2hf8 ymm0, ymm1, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x77, 0x28, 0x18, 0x40, 0x02}, 7);
    asm_ok("cpu avx10-2\nvcvt2ph2hf8 zmm0, zmm1, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x77, 0x48, 0x18, 0x40, 0x01}, 7);
    asm_ok("cpu avx10-2\nvcvt2ph2hf8s xmm0, xmm1, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x77, 0x08, 0x1B, 0x40, 0x04}, 7);
    asm_ok("cpu avx10-2\nvcvt2ph2hf8s ymm0, ymm1, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x77, 0x28, 0x1B, 0x40, 0x02}, 7);
    asm_ok("cpu avx10-2\nvcvt2ph2hf8s zmm0, zmm1, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x77, 0x48, 0x1B, 0x40, 0x01}, 7);
    asm_ok("cpu avx10-2\nvcvt2ph2bf8 xmm0, xmm1, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF2, 0x77, 0x08, 0x74, 0x40, 0x04}, 7);
    asm_ok("cpu avx10-2\nvcvt2ph2bf8 ymm0, ymm1, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF2, 0x77, 0x28, 0x74, 0x40, 0x02}, 7);
    asm_ok("cpu avx10-2\nvcvt2ph2bf8 zmm0, zmm1, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF2, 0x77, 0x48, 0x74, 0x40, 0x01}, 7);
    asm_ok("cpu avx10-2\nvcvt2ph2bf8s xmm0, xmm1, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x77, 0x08, 0x74, 0x40, 0x04}, 7);
    asm_ok("cpu avx10-2\nvcvt2ph2bf8s ymm0, ymm1, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x77, 0x28, 0x74, 0x40, 0x02}, 7);
    asm_ok("cpu avx10-2\nvcvt2ph2bf8s zmm0, zmm1, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x77, 0x48, 0x74, 0x40, 0x01}, 7);
    asm_ok("cpu avx10-2\nvcvtbiasph2hf8 xmm0, xmm1, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x74, 0x08, 0x18, 0x40, 0x04}, 7);
    asm_ok("cpu avx10-2\nvcvtbiasph2hf8 xmm0, ymm1, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x74, 0x28, 0x18, 0x40, 0x02}, 7);
    asm_ok("cpu avx10-2\nvcvtbiasph2hf8 ymm0, zmm1, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x74, 0x48, 0x18, 0x40, 0x01}, 7);
    asm_ok("cpu avx10-2\nvcvtbiasph2hf8s xmm0, xmm1, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x74, 0x08, 0x1B, 0x40, 0x04}, 7);
    asm_ok("cpu avx10-2\nvcvtbiasph2hf8s xmm0, ymm1, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x74, 0x28, 0x1B, 0x40, 0x02}, 7);
    asm_ok("cpu avx10-2\nvcvtbiasph2hf8s ymm0, zmm1, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x74, 0x48, 0x1B, 0x40, 0x01}, 7);
    asm_ok("cpu avx10-2\nvcvtbiasph2bf8 xmm0, xmm1, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF2, 0x74, 0x08, 0x74, 0x40, 0x04}, 7);
    asm_ok("cpu avx10-2\nvcvtbiasph2bf8 xmm0, ymm1, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF2, 0x74, 0x28, 0x74, 0x40, 0x02}, 7);
    asm_ok("cpu avx10-2\nvcvtbiasph2bf8 ymm0, zmm1, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF2, 0x74, 0x48, 0x74, 0x40, 0x01}, 7);
    asm_ok("cpu avx10-2\nvcvtbiasph2bf8s xmm0, xmm1, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x74, 0x08, 0x74, 0x40, 0x04}, 7);
    asm_ok("cpu avx10-2\nvcvtbiasph2bf8s xmm0, ymm1, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x74, 0x28, 0x74, 0x40, 0x02}, 7);
    asm_ok("cpu avx10-2\nvcvtbiasph2bf8s ymm0, zmm1, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x74, 0x48, 0x74, 0x40, 0x01}, 7);
    asm_ok("cpu avx10-2\nvcvtph2ibs xmm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7C, 0x08, 0x69, 0x40, 0x04}, 7);
    asm_ok("cpu avx10-2\nvcvtph2ibs ymm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7C, 0x28, 0x69, 0x40, 0x02}, 7);
    asm_ok("cpu avx10-2\nvcvtph2ibs zmm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7C, 0x48, 0x69, 0x40, 0x01}, 7);
    asm_ok("cpu avx10-2\nvcvtph2iubs xmm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7C, 0x08, 0x6B, 0x40, 0x04}, 7);
    asm_ok("cpu avx10-2\nvcvtph2iubs ymm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7C, 0x28, 0x6B, 0x40, 0x02}, 7);
    asm_ok("cpu avx10-2\nvcvtph2iubs zmm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7C, 0x48, 0x6B, 0x40, 0x01}, 7);
    asm_ok("cpu avx10-2\nvcvttph2ibs xmm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7C, 0x08, 0x68, 0x40, 0x04}, 7);
    asm_ok("cpu avx10-2\nvcvttph2ibs ymm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7C, 0x28, 0x68, 0x40, 0x02}, 7);
    asm_ok("cpu avx10-2\nvcvttph2ibs zmm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7C, 0x48, 0x68, 0x40, 0x01}, 7);
    asm_ok("cpu avx10-2\nvcvttph2iubs xmm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7C, 0x08, 0x6A, 0x40, 0x04}, 7);
    asm_ok("cpu avx10-2\nvcvttph2iubs ymm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7C, 0x28, 0x6A, 0x40, 0x02}, 7);
    asm_ok("cpu avx10-2\nvcvttph2iubs zmm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7C, 0x48, 0x6A, 0x40, 0x01}, 7);
    asm_ok("cpu avx10-2\nvcvtps2ibs xmm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7D, 0x08, 0x69, 0x40, 0x04}, 7);
    asm_ok("cpu avx10-2\nvcvtps2ibs ymm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7D, 0x28, 0x69, 0x40, 0x02}, 7);
    asm_ok("cpu avx10-2\nvcvtps2ibs zmm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7D, 0x48, 0x69, 0x40, 0x01}, 7);
    asm_ok("cpu avx10-2\nvcvtps2iubs xmm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7D, 0x08, 0x6B, 0x40, 0x04}, 7);
    asm_ok("cpu avx10-2\nvcvtps2iubs ymm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7D, 0x28, 0x6B, 0x40, 0x02}, 7);
    asm_ok("cpu avx10-2\nvcvtps2iubs zmm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7D, 0x48, 0x6B, 0x40, 0x01}, 7);
    asm_ok("cpu avx10-2\nvcvttps2ibs xmm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7D, 0x08, 0x68, 0x40, 0x04}, 7);
    asm_ok("cpu avx10-2\nvcvttps2ibs ymm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7D, 0x28, 0x68, 0x40, 0x02}, 7);
    asm_ok("cpu avx10-2\nvcvttps2ibs zmm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7D, 0x48, 0x68, 0x40, 0x01}, 7);
    asm_ok("cpu avx10-2\nvcvttps2iubs xmm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7D, 0x08, 0x6A, 0x40, 0x04}, 7);
    asm_ok("cpu avx10-2\nvcvttps2iubs ymm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7D, 0x28, 0x6A, 0x40, 0x02}, 7);
    asm_ok("cpu avx10-2\nvcvttps2iubs zmm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7D, 0x48, 0x6A, 0x40, 0x01}, 7);
    asm_ok("cpu avx10-2\nvcvtbf162ibs xmm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7F, 0x08, 0x69, 0x40, 0x04}, 7);
    asm_ok("cpu avx10-2\nvcvtbf162ibs ymm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7F, 0x28, 0x69, 0x40, 0x02}, 7);
    asm_ok("cpu avx10-2\nvcvtbf162ibs zmm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7F, 0x48, 0x69, 0x40, 0x01}, 7);
    asm_ok("cpu avx10-2\nvcvtbf162iubs xmm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7F, 0x08, 0x6B, 0x40, 0x04}, 7);
    asm_ok("cpu avx10-2\nvcvtbf162iubs ymm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7F, 0x28, 0x6B, 0x40, 0x02}, 7);
    asm_ok("cpu avx10-2\nvcvtbf162iubs zmm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7F, 0x48, 0x6B, 0x40, 0x01}, 7);
    asm_ok("cpu avx10-2\nvcvttbf162ibs xmm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7F, 0x08, 0x68, 0x40, 0x04}, 7);
    asm_ok("cpu avx10-2\nvcvttbf162ibs ymm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7F, 0x28, 0x68, 0x40, 0x02}, 7);
    asm_ok("cpu avx10-2\nvcvttbf162ibs zmm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7F, 0x48, 0x68, 0x40, 0x01}, 7);
    asm_ok("cpu avx10-2\nvcvttbf162iubs xmm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7F, 0x08, 0x6A, 0x40, 0x04}, 7);
    asm_ok("cpu avx10-2\nvcvttbf162iubs ymm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7F, 0x28, 0x6A, 0x40, 0x02}, 7);
    asm_ok("cpu avx10-2\nvcvttbf162iubs zmm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF5, 0x7F, 0x48, 0x6A, 0x40, 0x01}, 7);
    asm_ok("cpu avx10-2\nvcvtph2hf8 ymm0{k1}, zmm1\n", (const unsigned char[]){0x62, 0xF5, 0x7E, 0x49, 0x18, 0xC1}, 6);
    asm_ok("cpu avx10-2\nvcvt2ph2hf8 zmm0{k1}, zmm1, zmm2\n", (const unsigned char[]){0x62, 0xF5, 0x77, 0x49, 0x18, 0xC2}, 6);
    asm_ok("cpu avx10-2\nvcvthf82ph zmm0{k1}, ymm1\n", (const unsigned char[]){0x62, 0xF5, 0x7F, 0x49, 0x1E, 0xC1}, 6);
    asm_ok("cpu avx10-1\nvcvt2ps2phx zmm0{k1}, zmm1, zmm2\n", (const unsigned char[]){0x62, 0xF2, 0x75, 0x49, 0x67, 0xC2}, 6);
    asm_ok("cpu avx10-2\nvcvtph2ibs zmm0{k1}, zmm1\n", (const unsigned char[]){0x62, 0xF5, 0x7C, 0x49, 0x69, 0xC1}, 6);
    asm_ok("cpu avx10-2\nvcvt2ps2phx xmm0, xmm1, xmm2\n", (const unsigned char[]){0x62, 0xF2, 0x75, 0x08, 0x67, 0xC2}, 6);
    asm_ok("cpu avx10.1\nvcvt2ps2phx xmm0, xmm1, xmm2\n", (const unsigned char[]){0x62, 0xF2, 0x75, 0x08, 0x67, 0xC2}, 6);

    /* ---------------- TC-194 / ADR-0137：AVX512-BF16 转换与 AVX-NE-CONVERT ---------------- */
    {
        static const struct {
            const char   *src;
            unsigned char want[12];
            int           n;
        } cases[] = {
        /* vcvtne2ps2bf16：L0/L1/L2 + 三档广播 */
        {"cpu sapphirerapids\nvcvtne2ps2bf16 xmm0, xmm1, xmm2\n",
         {0x62, 0xF2, 0x77, 0x08, 0x72, 0xC2}, 6},
        {"cpu sapphirerapids\nvcvtne2ps2bf16 ymm0, ymm1, ymm2\n",
         {0x62, 0xF2, 0x77, 0x28, 0x72, 0xC2}, 6},
        {"cpu sapphirerapids\nvcvtne2ps2bf16 zmm0, zmm1, zmm2\n",
         {0x62, 0xF2, 0x77, 0x48, 0x72, 0xC2}, 6},
        {"cpu sapphirerapids\nvcvtne2ps2bf16 xmm0, xmm1, [rax+0x40]{1to4}\n",
         {0x62, 0xF2, 0x77, 0x18, 0x72, 0x40, 0x10}, 7},
        {"cpu sapphirerapids\nvcvtne2ps2bf16 ymm0, ymm1, [rax+0x40]{1to8}\n",
         {0x62, 0xF2, 0x77, 0x38, 0x72, 0x40, 0x10}, 7},
        {"cpu sapphirerapids\nvcvtne2ps2bf16 zmm0, zmm1, [rax+0x40]{1to16}\n",
         {0x62, 0xF2, 0x77, 0x58, 0x72, 0x40, 0x10}, 7},
        /* vcvtneps2bf16：目的宽度随 LL，源为完整向量 + 三档广播 */
        {"cpu sapphirerapids\nvcvtneps2bf16 xmm0, xmm1\n",
         {0x62, 0xF2, 0x7E, 0x08, 0x72, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtneps2bf16 xmm0, ymm1\n",
         {0x62, 0xF2, 0x7E, 0x28, 0x72, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtneps2bf16 ymm0, zmm1\n",
         {0x62, 0xF2, 0x7E, 0x48, 0x72, 0xC1}, 6},
        {"cpu sapphirerapids\nvcvtneps2bf16 xmm0, [rax+0x40]{1to4}\n",
         {0x62, 0xF2, 0x7E, 0x18, 0x72, 0x40, 0x10}, 7},
        {"cpu sapphirerapids\nvcvtneps2bf16 xmm0, [rax+0x40]{1to8}\n",
         {0x62, 0xF2, 0x7E, 0x38, 0x72, 0x40, 0x10}, 7},
        {"cpu sapphirerapids\nvcvtneps2bf16 ymm0, [rax+0x40]{1to16}\n",
         {0x62, 0xF2, 0x7E, 0x58, 0x72, 0x40, 0x10}, 7},
        /* AVX-NE-CONVERT：VEX 128/256，源仅内存 */
        {"cpu avxneconvert\nvcvtneebf162ps xmm0, [rax]\n",
         {0xC4, 0xE2, 0x7A, 0xB0, 0x00}, 5},
        {"cpu avxneconvert\nvcvtneebf162ps ymm0, [rax]\n",
         {0xC4, 0xE2, 0x7E, 0xB0, 0x00}, 5},
        {"cpu avxneconvert\nvcvtneobf162ps xmm0, [rax]\n",
         {0xC4, 0xE2, 0x7B, 0xB0, 0x00}, 5},
        {"cpu avxneconvert\nvcvtneobf162ps ymm0, [rax]\n",
         {0xC4, 0xE2, 0x7F, 0xB0, 0x00}, 5},
        {"cpu avxneconvert\nvcvtneeph2ps xmm0, [rax]\n",
         {0xC4, 0xE2, 0x79, 0xB0, 0x00}, 5},
        {"cpu avxneconvert\nvcvtneeph2ps ymm0, [rax]\n",
         {0xC4, 0xE2, 0x7D, 0xB0, 0x00}, 5},
        {"cpu avxneconvert\nvcvtneoph2ps xmm0, [rax]\n",
         {0xC4, 0xE2, 0x78, 0xB0, 0x00}, 5},
        {"cpu avxneconvert\nvcvtneoph2ps ymm0, [rax]\n",
         {0xC4, 0xE2, 0x7C, 0xB0, 0x00}, 5},
        {"cpu avxneconvert\nvbcstnebf162ps xmm0, [rax]\n",
         {0xC4, 0xE2, 0x7A, 0xB1, 0x00}, 5},
        {"cpu avxneconvert\nvbcstnebf162ps ymm0, [rax]\n",
         {0xC4, 0xE2, 0x7E, 0xB1, 0x00}, 5},
        {"cpu avxneconvert\nvbcstnesh2ps xmm0, [rax]\n",
         {0xC4, 0xE2, 0x79, 0xB1, 0x00}, 5},
        {"cpu avxneconvert\nvbcstnesh2ps ymm0, [rax]\n",
         {0xC4, 0xE2, 0x7D, 0xB1, 0x00}, 5},
        };
        for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
            asm_ok(cases[i].src, cases[i].want, (size_t)cases[i].n);
        }
    }
    /* 内存形式与 disp8 元组：EVEX 广播用 T4，非广播用 TFV；VEX 无压缩 */
    asm_ok("cpu sapphirerapids\nvcvtne2ps2bf16 zmm0, zmm1, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF2, 0x77, 0x48, 0x72, 0x40, 0x01}, 7);
    asm_ok("cpu sapphirerapids\nvcvtneps2bf16 xmm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF2, 0x7E, 0x08, 0x72, 0x40, 0x04}, 7);
    asm_ok("cpu sapphirerapids\nvcvtneps2bf16 ymm0, [rax+0x40]\n", (const unsigned char[]){0x62, 0xF2, 0x7E, 0x48, 0x72, 0x40, 0x01}, 7);
    asm_ok("cpu avxneconvert\nvcvtneebf162ps xmm0, [rax+0x40]\n", (const unsigned char[]){0xC4, 0xE2, 0x7A, 0xB0, 0x40, 0x40}, 6);
    asm_ok("cpu avxneconvert\nvbcstnebf162ps xmm0, [rax+0x40]\n", (const unsigned char[]){0xC4, 0xE2, 0x7A, 0xB1, 0x40, 0x40}, 6);
    /* 掩码 */
    asm_ok("cpu sapphirerapids\nvcvtne2ps2bf16 zmm0{k1}{z}, zmm1, zmm2\n", (const unsigned char[]){0x62, 0xF2, 0x77, 0xC9, 0x72, 0xC2}, 6);
    asm_ok("cpu sapphirerapids\nvcvtne2ps2bf16 zmm0{k1}, zmm1, [rax+0x40]{1to16}\n", (const unsigned char[]){0x62, 0xF2, 0x77, 0x59, 0x72, 0x40, 0x10}, 7);
    asm_ok("cpu sapphirerapids\nvcvtneps2bf16 ymm0{k1}{z}, zmm1\n", (const unsigned char[]){0x62, 0xF2, 0x7E, 0xC9, 0x72, 0xC1}, 6);
    /* 门控：两个键互不包含；128/256 位 EVEX 仍要求 avx512vl */
    asm_ok("cpu avx512bf16\nvcvtne2ps2bf16 zmm0, zmm1, zmm2\n", (const unsigned char[]){0x62, 0xF2, 0x77, 0x48, 0x72, 0xC2}, 6);
    asm_ok("cpu avx512bf16\nvcvtneps2bf16 ymm0, zmm1\n", (const unsigned char[]){0x62, 0xF2, 0x7E, 0x48, 0x72, 0xC1}, 6);
    asm_fail("cpu avx512bf16\nvcvtne2ps2bf16 xmm0, xmm1, xmm2\n");
    asm_fail("cpu avx512bf16\nvcvtneebf162ps xmm0, [rax]\n");
    asm_fail("cpu avxneconvert\nvcvtne2ps2bf16 zmm0, zmm1, zmm2\n");
    asm_fail("cpu zen4\nvcvtneebf162ps xmm0, [rax]\n");
    asm_fail("cpu haswell\nvcvtne2ps2bf16 zmm0, zmm1, zmm2\n");
    /* 负例：ER/SAE、寄存器源、VEX 掩码、广播数量不符 */
    asm_fail("cpu sapphirerapids\nvcvtne2ps2bf16 zmm0, zmm1, zmm2, {sae}\n");
    asm_fail("cpu sapphirerapids\nvcvtneps2bf16 ymm0, zmm1, {rn-sae}\n");
    asm_fail("cpu avxneconvert\nvcvtneebf162ps xmm0, xmm1\n");
    asm_fail("cpu avxneconvert\nvbcstnebf162ps xmm0, xmm1\n");
    asm_fail("cpu avxneconvert\nvcvtneebf162ps xmm0{k1}, [rax]\n");
    asm_fail("cpu sapphirerapids\nvcvtne2ps2bf16 zmm0, zmm1, [rax+0x40]{1to8}\n");
    asm_fail("cpu sapphirerapids\nvcvtneps2bf16 ymm0, [rax+0x40]{1to8}\n");
    /* ---------------- TC-195 / ADR-0138：AVX10.2 浮点非转换专用项 ---------------- */
    {
        static const struct {
            const char   *src;
            unsigned char want[12];
            int           n;
        } cases[] = {
        /* BF16 二元算术：寄存器 + 16 位广播（掩码代表放在 add） */
        {"cpu avx10-2\nvaddbf16 zmm0, zmm1, zmm2\n",
         {0x62, 0xF5, 0x75, 0x48, 0x58, 0xC2}, 6},
        {"cpu avx10-2\nvaddbf16 zmm0{k1}{z}, zmm1, [rax]{1to32}\n",
         {0x62, 0xF5, 0x75, 0xD9, 0x58, 0x00}, 6},
        {"cpu avx10-2\nvsubbf16 zmm0, zmm1, zmm2\n",
         {0x62, 0xF5, 0x75, 0x48, 0x5C, 0xC2}, 6},
        {"cpu avx10-2\nvsubbf16 zmm0, zmm1, [rax]{1to32}\n",
         {0x62, 0xF5, 0x75, 0x58, 0x5C, 0x00}, 6},
        {"cpu avx10-2\nvmulbf16 zmm0, zmm1, zmm2\n",
         {0x62, 0xF5, 0x75, 0x48, 0x59, 0xC2}, 6},
        {"cpu avx10-2\nvmulbf16 zmm0, zmm1, [rax]{1to32}\n",
         {0x62, 0xF5, 0x75, 0x58, 0x59, 0x00}, 6},
        {"cpu avx10-2\nvdivbf16 zmm0, zmm1, zmm2\n",
         {0x62, 0xF5, 0x75, 0x48, 0x5E, 0xC2}, 6},
        {"cpu avx10-2\nvdivbf16 zmm0, zmm1, [rax]{1to32}\n",
         {0x62, 0xF5, 0x75, 0x58, 0x5E, 0x00}, 6},
        {"cpu avx10-2\nvmaxbf16 zmm0, zmm1, zmm2\n",
         {0x62, 0xF5, 0x75, 0x48, 0x5F, 0xC2}, 6},
        {"cpu avx10-2\nvmaxbf16 zmm0, zmm1, [rax]{1to32}\n",
         {0x62, 0xF5, 0x75, 0x58, 0x5F, 0x00}, 6},
        {"cpu avx10-2\nvminbf16 zmm0, zmm1, zmm2\n",
         {0x62, 0xF5, 0x75, 0x48, 0x5D, 0xC2}, 6},
        {"cpu avx10-2\nvminbf16 zmm0, zmm1, [rax]{1to32}\n",
         {0x62, 0xF5, 0x75, 0x58, 0x5D, 0x00}, 6},
        /* BF16 MINMAX / 一元 / imm8 / 三源 */
        {"cpu avx10-2\nvminmaxbf16 zmm0, zmm1, zmm2, 1\n",
         {0x62, 0xF3, 0x77, 0x48, 0x52, 0xC2, 0x01}, 7},
        {"cpu avx10-2\nvminmaxbf16 zmm0, zmm1, [rax]{1to32}, 1\n",
         {0x62, 0xF3, 0x77, 0x58, 0x52, 0x00, 0x01}, 7},
        {"cpu avx10-2\nvsqrtbf16 zmm0, zmm1\n",
         {0x62, 0xF5, 0x7D, 0x48, 0x51, 0xC1}, 6},
        {"cpu avx10-2\nvsqrtbf16 zmm0, [rax]{1to32}\n",
         {0x62, 0xF5, 0x7D, 0x58, 0x51, 0x00}, 6},
        {"cpu avx10-2\nvscalefbf16 zmm0, zmm1, zmm2\n",
         {0x62, 0xF6, 0x74, 0x48, 0x2C, 0xC2}, 6},
        {"cpu avx10-2\nvscalefbf16 zmm0, zmm1, [rax]{1to32}\n",
         {0x62, 0xF6, 0x74, 0x58, 0x2C, 0x00}, 6},
        {"cpu avx10-2\nvgetexpbf16 zmm0, zmm1\n",
         {0x62, 0xF6, 0x7C, 0x48, 0x42, 0xC1}, 6},
        {"cpu avx10-2\nvgetexpbf16 zmm0, [rax]{1to32}\n",
         {0x62, 0xF6, 0x7C, 0x58, 0x42, 0x00}, 6},
        {"cpu avx10-2\nvgetmantbf16 zmm0, zmm1, 1\n",
         {0x62, 0xF3, 0x7F, 0x48, 0x26, 0xC1, 0x01}, 7},
        {"cpu avx10-2\nvgetmantbf16 zmm0, [rax]{1to32}, 1\n",
         {0x62, 0xF3, 0x7F, 0x58, 0x26, 0x00, 0x01}, 7},
        {"cpu avx10-2\nvrcpbf16 zmm0, zmm1\n",
         {0x62, 0xF6, 0x7C, 0x48, 0x4C, 0xC1}, 6},
        {"cpu avx10-2\nvrcpbf16 zmm0, [rax]{1to32}\n",
         {0x62, 0xF6, 0x7C, 0x58, 0x4C, 0x00}, 6},
        {"cpu avx10-2\nvrsqrtbf16 zmm0, zmm1\n",
         {0x62, 0xF6, 0x7C, 0x48, 0x4E, 0xC1}, 6},
        {"cpu avx10-2\nvrsqrtbf16 zmm0, [rax]{1to32}\n",
         {0x62, 0xF6, 0x7C, 0x58, 0x4E, 0x00}, 6},
        {"cpu avx10-2\nvreducebf16 zmm0, zmm1, 1\n",
         {0x62, 0xF3, 0x7F, 0x48, 0x56, 0xC1, 0x01}, 7},
        {"cpu avx10-2\nvreducebf16 zmm0, [rax]{1to32}, 1\n",
         {0x62, 0xF3, 0x7F, 0x58, 0x56, 0x00, 0x01}, 7},
        {"cpu avx10-2\nvrndscalebf16 zmm0, zmm1, 1\n",
         {0x62, 0xF3, 0x7F, 0x48, 0x08, 0xC1, 0x01}, 7},
        {"cpu avx10-2\nvrndscalebf16 zmm0, [rax]{1to32}, 1\n",
         {0x62, 0xF3, 0x7F, 0x58, 0x08, 0x00, 0x01}, 7},
        /* BF16 k 目的与标量比较 */
        {"cpu avx10-2\nvfpclassbf16 k1, zmm0, 1\n",
         {0x62, 0xF3, 0x7F, 0x48, 0x66, 0xC8, 0x01}, 7},
        {"cpu avx10-2\nvfpclassbf16 k1, [rax]{1to8}, 1\n",
         {0x62, 0xF3, 0x7F, 0x18, 0x66, 0x08, 0x01}, 7},
        {"cpu avx10-2\nvfpclassbf16 k1, [rax]{1to16}, 1\n",
         {0x62, 0xF3, 0x7F, 0x38, 0x66, 0x08, 0x01}, 7},
        {"cpu avx10-2\nvfpclassbf16 k1, [rax]{1to32}, 1\n",
         {0x62, 0xF3, 0x7F, 0x58, 0x66, 0x08, 0x01}, 7},
        {"cpu avx10-2\nvcmpbf16 k1, zmm0, zmm1, 0\n",
         {0x62, 0xF3, 0x7F, 0x48, 0xC2, 0xC9, 0x00}, 7},
        {"cpu avx10-2\nvcmpbf16 k1, zmm0, [rax]{1to32}, 0\n",
         {0x62, 0xF3, 0x7F, 0x58, 0xC2, 0x08, 0x00}, 7},
        {"cpu avx10-2\nvcomisbf16 xmm0, xmm1\n",
         {0x62, 0xF5, 0x7D, 0x08, 0x2F, 0xC1}, 6},
        /* BF16 FMA：12 条助记符，各寄存器 + 广播 */
        {"cpu avx10-2\nvfmadd132bf16 zmm0, zmm1, zmm2\n",
         {0x62, 0xF6, 0x74, 0x48, 0x98, 0xC2}, 6},
        {"cpu avx10-2\nvfmadd132bf16 zmm0, zmm1, [rax]{1to32}\n",
         {0x62, 0xF6, 0x74, 0x58, 0x98, 0x00}, 6},
        {"cpu avx10-2\nvfmadd213bf16 zmm0, zmm1, zmm2\n",
         {0x62, 0xF6, 0x74, 0x48, 0xA8, 0xC2}, 6},
        {"cpu avx10-2\nvfmadd213bf16 zmm0, zmm1, [rax]{1to32}\n",
         {0x62, 0xF6, 0x74, 0x58, 0xA8, 0x00}, 6},
        {"cpu avx10-2\nvfmadd231bf16 zmm0, zmm1, zmm2\n",
         {0x62, 0xF6, 0x74, 0x48, 0xB8, 0xC2}, 6},
        {"cpu avx10-2\nvfmadd231bf16 zmm0, zmm1, [rax]{1to32}\n",
         {0x62, 0xF6, 0x74, 0x58, 0xB8, 0x00}, 6},
        {"cpu avx10-2\nvfmsub132bf16 zmm0, zmm1, zmm2\n",
         {0x62, 0xF6, 0x74, 0x48, 0x9A, 0xC2}, 6},
        {"cpu avx10-2\nvfmsub132bf16 zmm0, zmm1, [rax]{1to32}\n",
         {0x62, 0xF6, 0x74, 0x58, 0x9A, 0x00}, 6},
        {"cpu avx10-2\nvfmsub213bf16 zmm0, zmm1, zmm2\n",
         {0x62, 0xF6, 0x74, 0x48, 0xAA, 0xC2}, 6},
        {"cpu avx10-2\nvfmsub213bf16 zmm0, zmm1, [rax]{1to32}\n",
         {0x62, 0xF6, 0x74, 0x58, 0xAA, 0x00}, 6},
        {"cpu avx10-2\nvfmsub231bf16 zmm0, zmm1, zmm2\n",
         {0x62, 0xF6, 0x74, 0x48, 0xBA, 0xC2}, 6},
        {"cpu avx10-2\nvfmsub231bf16 zmm0, zmm1, [rax]{1to32}\n",
         {0x62, 0xF6, 0x74, 0x58, 0xBA, 0x00}, 6},
        {"cpu avx10-2\nvfnmadd132bf16 zmm0, zmm1, zmm2\n",
         {0x62, 0xF6, 0x74, 0x48, 0x9C, 0xC2}, 6},
        {"cpu avx10-2\nvfnmadd132bf16 zmm0, zmm1, [rax]{1to32}\n",
         {0x62, 0xF6, 0x74, 0x58, 0x9C, 0x00}, 6},
        {"cpu avx10-2\nvfnmadd213bf16 zmm0, zmm1, zmm2\n",
         {0x62, 0xF6, 0x74, 0x48, 0xAC, 0xC2}, 6},
        {"cpu avx10-2\nvfnmadd213bf16 zmm0, zmm1, [rax]{1to32}\n",
         {0x62, 0xF6, 0x74, 0x58, 0xAC, 0x00}, 6},
        {"cpu avx10-2\nvfnmadd231bf16 zmm0, zmm1, zmm2\n",
         {0x62, 0xF6, 0x74, 0x48, 0xBC, 0xC2}, 6},
        {"cpu avx10-2\nvfnmadd231bf16 zmm0, zmm1, [rax]{1to32}\n",
         {0x62, 0xF6, 0x74, 0x58, 0xBC, 0x00}, 6},
        {"cpu avx10-2\nvfnmsub132bf16 zmm0, zmm1, zmm2\n",
         {0x62, 0xF6, 0x74, 0x48, 0x9E, 0xC2}, 6},
        {"cpu avx10-2\nvfnmsub132bf16 zmm0, zmm1, [rax]{1to32}\n",
         {0x62, 0xF6, 0x74, 0x58, 0x9E, 0x00}, 6},
        {"cpu avx10-2\nvfnmsub213bf16 zmm0, zmm1, zmm2\n",
         {0x62, 0xF6, 0x74, 0x48, 0xAE, 0xC2}, 6},
        {"cpu avx10-2\nvfnmsub213bf16 zmm0, zmm1, [rax]{1to32}\n",
         {0x62, 0xF6, 0x74, 0x58, 0xAE, 0x00}, 6},
        {"cpu avx10-2\nvfnmsub231bf16 zmm0, zmm1, zmm2\n",
         {0x62, 0xF6, 0x74, 0x48, 0xBE, 0xC2}, 6},
        {"cpu avx10-2\nvfnmsub231bf16 zmm0, zmm1, [rax]{1to32}\n",
         {0x62, 0xF6, 0x74, 0x58, 0xBE, 0x00}, 6},
        /* VMINMAX：打包三宽度 + 标量 */
        {"cpu avx10-2\nvminmaxps zmm0, zmm1, zmm2, 1\n",
         {0x62, 0xF3, 0x75, 0x48, 0x52, 0xC2, 0x01}, 7},
        {"cpu avx10-2\nvminmaxps zmm0, zmm1, [rax]{1to16}, 1\n",
         {0x62, 0xF3, 0x75, 0x58, 0x52, 0x00, 0x01}, 7},
        {"cpu avx10-2\nvminmaxpd zmm0, zmm1, zmm2, 1\n",
         {0x62, 0xF3, 0xF5, 0x48, 0x52, 0xC2, 0x01}, 7},
        {"cpu avx10-2\nvminmaxpd zmm0, zmm1, [rax]{1to8}, 1\n",
         {0x62, 0xF3, 0xF5, 0x58, 0x52, 0x00, 0x01}, 7},
        {"cpu avx10-2\nvminmaxph zmm0, zmm1, zmm2, 1\n",
         {0x62, 0xF3, 0x74, 0x48, 0x52, 0xC2, 0x01}, 7},
        {"cpu avx10-2\nvminmaxph zmm0, zmm1, [rax]{1to32}, 1\n",
         {0x62, 0xF3, 0x74, 0x58, 0x52, 0x00, 0x01}, 7},
        {"cpu avx10-2\nvminmaxss xmm0, xmm1, xmm2, 1\n",
         {0x62, 0xF3, 0x75, 0x08, 0x53, 0xC2, 0x01}, 7},
        {"cpu avx10-2\nvminmaxsd xmm0, xmm1, xmm2, 1\n",
         {0x62, 0xF3, 0xF5, 0x08, 0x53, 0xC2, 0x01}, 7},
        {"cpu avx10-2\nvminmaxsh xmm0, xmm1, xmm2, 1\n",
         {0x62, 0xF3, 0x74, 0x08, 0x53, 0xC2, 0x01}, 7},
        /* VCOMX / VUCOMX */
        {"cpu avx10-2\nvcomxss xmm0, xmm1\n",
         {0x62, 0xF1, 0x7E, 0x08, 0x2F, 0xC1}, 6},
        {"cpu avx10-2\nvucomxss xmm0, xmm1\n",
         {0x62, 0xF1, 0x7E, 0x08, 0x2E, 0xC1}, 6},
        {"cpu avx10-2\nvcomxsd xmm0, xmm1\n",
         {0x62, 0xF1, 0xFF, 0x08, 0x2F, 0xC1}, 6},
        {"cpu avx10-2\nvucomxsd xmm0, xmm1\n",
         {0x62, 0xF1, 0xFF, 0x08, 0x2E, 0xC1}, 6},
        {"cpu avx10-2\nvcomxsh xmm0, xmm1\n",
         {0x62, 0xF5, 0x7E, 0x08, 0x2F, 0xC1}, 6},
        {"cpu avx10-2\nvucomxsh xmm0, xmm1\n",
         {0x62, 0xF5, 0x7E, 0x08, 0x2E, 0xC1}, 6},
        };
        for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
            asm_ok(cases[i].src, cases[i].want, (size_t)cases[i].n);
        }
    }
    /* 128/256 位寄存器形式与掩码广播 */
    asm_ok("cpu avx10-2\nvaddbf16 xmm0, xmm1, xmm2\n", (const unsigned char[]){0x62, 0xF5, 0x75, 0x08, 0x58, 0xC2}, 6);
    asm_ok("cpu avx10-2\nvaddbf16 ymm0, ymm1, ymm2\n", (const unsigned char[]){0x62, 0xF5, 0x75, 0x28, 0x58, 0xC2}, 6);
    asm_ok("cpu avx10-2\nvminmaxps xmm0, xmm1, xmm2, 1\n", (const unsigned char[]){0x62, 0xF3, 0x75, 0x08, 0x52, 0xC2, 0x01}, 7);
    asm_ok("cpu avx10-2\nvminmaxps ymm0, ymm1, ymm2, 1\n", (const unsigned char[]){0x62, 0xF3, 0x75, 0x28, 0x52, 0xC2, 0x01}, 7);
    asm_ok("cpu avx10-2\nvminmaxps zmm0{k1}{z}, zmm1, [rax]{1to16}, 1\n", (const unsigned char[]){0x62, 0xF3, 0x75, 0xD9, 0x52, 0x00, 0x01}, 7);
    asm_ok("cpu avx10-2\nvcomisbf16 xmm0, [rax]\n", (const unsigned char[]){0x62, 0xF5, 0x7D, 0x08, 0x2F, 0x00}, 6);
    /* 16 位广播/标量的 disp8 按 SDM 用 T2（NASM 3.02 此处用 4 字节刻度，BUG-042） */
    asm_ok("cpu avx10-2\nvaddbf16 zmm0, zmm1, [rax+0x40]{1to32}\n", (const unsigned char[]){0x62, 0xF5, 0x75, 0x58, 0x58, 0x40, 0x20}, 7);
    asm_ok("cpu avx10-2\nvaddbf16 xmm0, xmm1, [rax+0x40]{1to8}\n", (const unsigned char[]){0x62, 0xF5, 0x75, 0x18, 0x58, 0x40, 0x20}, 7);
    asm_ok("cpu avx10-2\nvcomisbf16 xmm0, [rax+0x02]\n", (const unsigned char[]){0x62, 0xF5, 0x7D, 0x08, 0x2F, 0x40, 0x01}, 7);
    /* {sae} 正例：VMINMAX 与 VCOMX；打包 512 位、标量 LIG 均允许 */
    asm_ok("cpu avx10-2\nvminmaxps zmm0, zmm1, zmm2, {sae}, 1\n", (const unsigned char[]){0x62, 0xF3, 0x75, 0x18, 0x52, 0xC2, 0x01}, 7);
    asm_ok("cpu avx10-2\nvminmaxpd zmm0, zmm1, zmm2, {sae}, 1\n", (const unsigned char[]){0x62, 0xF3, 0xF5, 0x18, 0x52, 0xC2, 0x01}, 7);
    asm_ok("cpu avx10-2\nvminmaxph zmm0, zmm1, zmm2, {sae}, 1\n", (const unsigned char[]){0x62, 0xF3, 0x74, 0x18, 0x52, 0xC2, 0x01}, 7);
    asm_ok("cpu avx10-2\nvminmaxss xmm0, xmm1, xmm2, {sae}, 1\n", (const unsigned char[]){0x62, 0xF3, 0x75, 0x18, 0x53, 0xC2, 0x01}, 7);
    asm_ok("cpu avx10-2\nvminmaxsd xmm0, xmm1, xmm2, {sae}, 1\n", (const unsigned char[]){0x62, 0xF3, 0xF5, 0x18, 0x53, 0xC2, 0x01}, 7);
    asm_ok("cpu avx10-2\nvminmaxsh xmm0, xmm1, xmm2, {sae}, 1\n", (const unsigned char[]){0x62, 0xF3, 0x74, 0x18, 0x53, 0xC2, 0x01}, 7);
    asm_ok("cpu avx10-2\nvcomxss xmm0, xmm1, {sae}\n", (const unsigned char[]){0x62, 0xF1, 0x7E, 0x18, 0x2F, 0xC1}, 6);
    asm_ok("cpu avx10-2\nvucomxss xmm0, xmm1, {sae}\n", (const unsigned char[]){0x62, 0xF1, 0x7E, 0x18, 0x2E, 0xC1}, 6);
    asm_ok("cpu avx10-2\nvcomxsd xmm0, xmm1, {sae}\n", (const unsigned char[]){0x62, 0xF1, 0xFF, 0x18, 0x2F, 0xC1}, 6);
    asm_ok("cpu avx10-2\nvucomxsd xmm0, xmm1, {sae}\n", (const unsigned char[]){0x62, 0xF1, 0xFF, 0x18, 0x2E, 0xC1}, 6);
    asm_ok("cpu avx10-2\nvcomxsh xmm0, xmm1, {sae}\n", (const unsigned char[]){0x62, 0xF5, 0x7E, 0x18, 0x2F, 0xC1}, 6);
    asm_ok("cpu avx10-2\nvucomxsh xmm0, xmm1, {sae}\n", (const unsigned char[]){0x62, 0xF5, 0x7E, 0x18, 0x2E, 0xC1}, 6);
    /* 负例：BF16 不收 ER/SAE；VMINMAX 打包仅 512 位、内存源不可 SAE；VCOMX 无掩码/广播 */
    asm_fail("cpu avx10-2\nvaddbf16 zmm0, zmm1, zmm2, {sae}\n");
    asm_fail("cpu avx10-2\nvgetmantbf16 zmm0, zmm1, {sae}, 1\n");
    asm_fail("cpu avx10-2\nvminmaxps xmm0, xmm1, xmm2, {sae}, 1\n");
    asm_fail("cpu avx10-2\nvminmaxps zmm0, zmm1, [rax]{1to16}, {sae}, 1\n");
    asm_fail("cpu avx10-2\nvcomxss xmm0, xmm1, {rn-sae}\n");
    asm_fail("cpu avx10-2\nvcomxss xmm0{k1}, xmm1\n");
    asm_fail("cpu avx10-2\nvcomxss xmm0, [rax]{1to4}\n");
    asm_fail("cpu avx10-2\nvcomisbf16 xmm0{k1}, xmm1\n");
    asm_fail("cpu avx10-2\nvaddbf16 zmm0, zmm1, [rax]{1to16}\n");
    /* 门控：只在 avx10-2 下可用；avx10-1 / avx512bf16 / avx512fp16 / 型号预设都不够 */
    asm_fail("cpu avx10-1\nvaddbf16 zmm0, zmm1, zmm2\n");
    asm_fail("cpu avx10-1\nvminmaxps zmm0, zmm1, zmm2, 1\n");
    asm_fail("cpu avx10-1\nvcomxss xmm0, xmm1\n");
    asm_fail("cpu avx512bf16\nvaddbf16 zmm0, zmm1, zmm2\n");
    asm_fail("cpu avx512fp16\nvminmaxph zmm0, zmm1, zmm2, 1\n");
    asm_fail("cpu sapphirerapids\nvcomxss xmm0, xmm1\n");
    asm_fail("cpu haswell\nvminmaxps zmm0, zmm1, zmm2, 1\n");
    /* ---------------- TC-196 / ADR-0139：AVX10.2 整数 VNNI 与媒体 ---------------- */
    {
        static const struct {
            const char   *src;
            unsigned char want[12];
            int           n;
        } cases[] = {
        /* VNNI-INT8：寄存器 + 32 位广播（T4） */
        {"cpu avx10vnniint8\nvpdpbssd zmm0, zmm1, zmm2\n",
         {0x62, 0xF2, 0x77, 0x48, 0x50, 0xC2}, 6},
        {"cpu avx10vnniint8\nvpdpbssd zmm0, zmm1, [rax]{1to16}\n",
         {0x62, 0xF2, 0x77, 0x58, 0x50, 0x00}, 6},
        {"cpu avx10vnniint8\nvpdpbssds zmm0, zmm1, zmm2\n",
         {0x62, 0xF2, 0x77, 0x48, 0x51, 0xC2}, 6},
        {"cpu avx10vnniint8\nvpdpbssds zmm0, zmm1, [rax]{1to16}\n",
         {0x62, 0xF2, 0x77, 0x58, 0x51, 0x00}, 6},
        {"cpu avx10vnniint8\nvpdpbsud zmm0, zmm1, zmm2\n",
         {0x62, 0xF2, 0x76, 0x48, 0x50, 0xC2}, 6},
        {"cpu avx10vnniint8\nvpdpbsud zmm0, zmm1, [rax]{1to16}\n",
         {0x62, 0xF2, 0x76, 0x58, 0x50, 0x00}, 6},
        {"cpu avx10vnniint8\nvpdpbsuds zmm0, zmm1, zmm2\n",
         {0x62, 0xF2, 0x76, 0x48, 0x51, 0xC2}, 6},
        {"cpu avx10vnniint8\nvpdpbsuds zmm0, zmm1, [rax]{1to16}\n",
         {0x62, 0xF2, 0x76, 0x58, 0x51, 0x00}, 6},
        {"cpu avx10vnniint8\nvpdpbuud zmm0, zmm1, zmm2\n",
         {0x62, 0xF2, 0x74, 0x48, 0x50, 0xC2}, 6},
        {"cpu avx10vnniint8\nvpdpbuud zmm0, zmm1, [rax]{1to16}\n",
         {0x62, 0xF2, 0x74, 0x58, 0x50, 0x00}, 6},
        {"cpu avx10vnniint8\nvpdpbuuds zmm0, zmm1, zmm2\n",
         {0x62, 0xF2, 0x74, 0x48, 0x51, 0xC2}, 6},
        {"cpu avx10vnniint8\nvpdpbuuds zmm0, zmm1, [rax]{1to16}\n",
         {0x62, 0xF2, 0x74, 0x58, 0x51, 0x00}, 6},
        /* VNNI-INT16 */
        {"cpu avx10vnniint16\nvpdpwsud zmm0, zmm1, zmm2\n",
         {0x62, 0xF2, 0x76, 0x48, 0xD2, 0xC2}, 6},
        {"cpu avx10vnniint16\nvpdpwsud zmm0, zmm1, [rax]{1to16}\n",
         {0x62, 0xF2, 0x76, 0x58, 0xD2, 0x00}, 6},
        {"cpu avx10vnniint16\nvpdpwsuds zmm0, zmm1, zmm2\n",
         {0x62, 0xF2, 0x76, 0x48, 0xD3, 0xC2}, 6},
        {"cpu avx10vnniint16\nvpdpwsuds zmm0, zmm1, [rax]{1to16}\n",
         {0x62, 0xF2, 0x76, 0x58, 0xD3, 0x00}, 6},
        {"cpu avx10vnniint16\nvpdpwusd zmm0, zmm1, zmm2\n",
         {0x62, 0xF2, 0x75, 0x48, 0xD2, 0xC2}, 6},
        {"cpu avx10vnniint16\nvpdpwusd zmm0, zmm1, [rax]{1to16}\n",
         {0x62, 0xF2, 0x75, 0x58, 0xD2, 0x00}, 6},
        {"cpu avx10vnniint16\nvpdpwusds zmm0, zmm1, zmm2\n",
         {0x62, 0xF2, 0x75, 0x48, 0xD3, 0xC2}, 6},
        {"cpu avx10vnniint16\nvpdpwusds zmm0, zmm1, [rax]{1to16}\n",
         {0x62, 0xF2, 0x75, 0x58, 0xD3, 0x00}, 6},
        {"cpu avx10vnniint16\nvpdpwuud zmm0, zmm1, zmm2\n",
         {0x62, 0xF2, 0x74, 0x48, 0xD2, 0xC2}, 6},
        {"cpu avx10vnniint16\nvpdpwuud zmm0, zmm1, [rax]{1to16}\n",
         {0x62, 0xF2, 0x74, 0x58, 0xD2, 0x00}, 6},
        {"cpu avx10vnniint16\nvpdpwuuds zmm0, zmm1, zmm2\n",
         {0x62, 0xF2, 0x74, 0x48, 0xD3, 0xC2}, 6},
        {"cpu avx10vnniint16\nvpdpwuuds zmm0, zmm1, [rax]{1to16}\n",
         {0x62, 0xF2, 0x74, 0x58, 0xD3, 0x00}, 6},
        /* VDPPHPS */
        {"cpu avx10-2\nvdpphps zmm0, zmm1, zmm2\n",
         {0x62, 0xF2, 0x74, 0x48, 0x52, 0xC2}, 6},
        {"cpu avx10-2\nvdpphps zmm0, zmm1, [rax]{1to16}\n",
         {0x62, 0xF2, 0x74, 0x58, 0x52, 0x00}, 6},
        /* VMPSADBW：VEX 在前、EVEX 在后 */
        {"cpu avx\nvmpsadbw xmm0, xmm1, xmm2, 1\n",
         {0xC4, 0xE3, 0x71, 0x42, 0xC2, 0x01}, 6},
        {"cpu avx2\nvmpsadbw ymm0, ymm1, ymm2, 1\n",
         {0xC4, 0xE3, 0x75, 0x42, 0xC2, 0x01}, 6},
        {"cpu avx10-2\nvmpsadbw zmm0, zmm1, zmm2, 1\n",
         {0x62, 0xF3, 0x76, 0x48, 0x42, 0xC2, 0x01}, 7},
        };
        for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
            asm_ok(cases[i].src, cases[i].want, (size_t)cases[i].n);
        }
    }
    /* 128/256 位、掩码与 disp8（32 位广播按 T4） */
    asm_ok("cpu avx10vnniint8\nvpdpbssd xmm0, xmm1, xmm2\n", (const unsigned char[]){0x62, 0xF2, 0x77, 0x08, 0x50, 0xC2}, 6);
    asm_ok("cpu avx10vnniint8\nvpdpbssd ymm0, ymm1, ymm2\n", (const unsigned char[]){0x62, 0xF2, 0x77, 0x28, 0x50, 0xC2}, 6);
    asm_ok("cpu avx10vnniint8\nvpdpbssd zmm0{k1}{z}, zmm1, zmm2\n", (const unsigned char[]){0x62, 0xF2, 0x77, 0xC9, 0x50, 0xC2}, 6);
    asm_ok("cpu avx10vnniint8\nvpdpbssd zmm0{k1}{z}, zmm1, [rax]{1to16}\n", (const unsigned char[]){0x62, 0xF2, 0x77, 0xD9, 0x50, 0x00}, 6);
    asm_ok("cpu avx10vnniint8\nvpdpbssd zmm0, zmm1, [rax+0x40]{1to16}\n", (const unsigned char[]){0x62, 0xF2, 0x77, 0x58, 0x50, 0x40, 0x10}, 7);
    asm_ok("cpu avx10-2\nvdpphps xmm0, xmm1, xmm2\n", (const unsigned char[]){0x62, 0xF2, 0x74, 0x08, 0x52, 0xC2}, 6);
    asm_ok("cpu avx10-2\nvdpphps ymm0, ymm1, ymm2\n", (const unsigned char[]){0x62, 0xF2, 0x74, 0x28, 0x52, 0xC2}, 6);
    asm_ok("cpu avx10-2\nvdpphps zmm0{k1}{z}, zmm1, zmm2\n", (const unsigned char[]){0x62, 0xF2, 0x74, 0xC9, 0x52, 0xC2}, 6);
    asm_ok("cpu avx10-2\nvmpsadbw ymm0{k1}, ymm1, ymm2, 1\n", (const unsigned char[]){0x62, 0xF3, 0x76, 0x29, 0x42, 0xC2, 0x01}, 7);
    /* 负例：VNNI 键互不隐含；不收 ER/SAE；VMPSADBW 无广播；VEX 无掩码 */
    asm_fail("cpu avx10-2\nvpdpbssd zmm0, zmm1, zmm2\n");
    asm_fail("cpu avx10-1\nvpdpbssd zmm0, zmm1, zmm2\n");
    asm_fail("cpu avx10vnniint8\nvpdpwsud zmm0, zmm1, zmm2\n");
    asm_fail("cpu avx10vnniint16\nvpdpbssd zmm0, zmm1, zmm2\n");
    asm_fail("cpu sapphirerapids\nvpdpbssd zmm0, zmm1, zmm2\n");
    asm_fail("cpu avx10vnniint8\nvpdpbssd zmm0, zmm1, zmm2, {sae}\n");
    asm_fail("cpu avx10-2\nvdpphps zmm0, zmm1, zmm2, {sae}\n");
    asm_fail("cpu avx10-1\nvdpphps zmm0, zmm1, zmm2\n");
    asm_fail("cpu avx10-2\nvmpsadbw zmm0, zmm1, [rax]{1to16}, 1\n");
    asm_fail("cpu avx2\nvmpsadbw ymm0{k1}, ymm1, ymm2, 1\n");
    asm_fail("cpu avx2\nvmpsadbw zmm0, zmm1, zmm2, 1\n");
    asm_fail("cpu avx10vnniint8\nvpdpbssd zmm0, zmm1, [rax]{1to8}\n");
    /* ---------------- TC-197 / ADR-0140：AVX-512 FP16 遗留非转换 ---------------- */
    {
        static const struct {
            const char   *src;
            unsigned char want[12];
            int           n;
        } cases[] = {
        /* 标量比较：NM + SAE，无掩码 */
        {"cpu avx512fp16\nvcomish xmm0, xmm1\n",
         {0x62, 0xF5, 0x7C, 0x08, 0x2F, 0xC1}, 6},
        {"cpu avx512fp16\nvcomish xmm0, xmm1, {sae}\n",
         {0x62, 0xF5, 0x7C, 0x18, 0x2F, 0xC1}, 6},
        {"cpu avx512fp16\nvcomish xmm0, word [rax]\n",
         {0x62, 0xF5, 0x7C, 0x08, 0x2F, 0x00}, 6},
        {"cpu avx512fp16\nvucomish xmm0, xmm1\n",
         {0x62, 0xF5, 0x7C, 0x08, 0x2E, 0xC1}, 6},
        /* 归约与缩放：imm8 + m16bcst + 掩码 */
        {"cpu avx512fp16\nvreduceph zmm0, zmm1, 1\n",
         {0x62, 0xF3, 0x7C, 0x48, 0x56, 0xC1, 0x01}, 7},
        {"cpu sapphirerapids\nvreduceph ymm0, ymm1, 1\n",
         {0x62, 0xF3, 0x7C, 0x28, 0x56, 0xC1, 0x01}, 7},
        {"cpu sapphirerapids\nvreduceph xmm0, xmm1, 1\n",
         {0x62, 0xF3, 0x7C, 0x08, 0x56, 0xC1, 0x01}, 7},
        {"cpu avx512fp16\nvreduceph zmm0, [rax]{1to32}, 1\n",
         {0x62, 0xF3, 0x7C, 0x58, 0x56, 0x00, 0x01}, 7},
        {"cpu avx512fp16\nvreduceph zmm0{k1}{z}, zmm1, 1\n",
         {0x62, 0xF3, 0x7C, 0xC9, 0x56, 0xC1, 0x01}, 7},
        {"cpu avx512fp16\nvreducesh xmm0, xmm1, xmm2, 1\n",
         {0x62, 0xF3, 0x74, 0x08, 0x57, 0xC2, 0x01}, 7},
        {"cpu avx512fp16\nvrndscaleph zmm0, zmm1, 1\n",
         {0x62, 0xF3, 0x7C, 0x48, 0x08, 0xC1, 0x01}, 7},
        {"cpu avx512fp16\nvrndscalesh xmm0, xmm1, xmm2, 1\n",
         {0x62, 0xF3, 0x74, 0x08, 0x0A, 0xC2, 0x01}, 7},
        /* 复数乘法：共轭 F2 / 非共轭 F3，广播单位为 32 位 */
        {"cpu avx512fp16\nvfcmulcsh xmm0, xmm1, xmm2\n",
         {0x62, 0xF6, 0x77, 0x08, 0xD7, 0xC2}, 6},
        {"cpu avx512fp16\nvfcmulcsh xmm0, xmm1, dword [rax]\n",
         {0x62, 0xF6, 0x77, 0x08, 0xD7, 0x00}, 6},
        {"cpu avx512fp16\nvfcmulcsh xmm0{k1}{z}, xmm1, xmm2\n",
         {0x62, 0xF6, 0x77, 0x89, 0xD7, 0xC2}, 6},
        {"cpu avx512fp16\nvfmulcsh xmm0, xmm1, xmm2\n",
         {0x62, 0xF6, 0x76, 0x08, 0xD7, 0xC2}, 6},
        {"cpu avx512fp16\nvfcmulcph zmm0, zmm1, zmm2\n",
         {0x62, 0xF6, 0x77, 0x48, 0xD6, 0xC2}, 6},
        {"cpu avx512fp16\nvfcmulcph zmm0, zmm1, [rax]{1to16}\n",
         {0x62, 0xF6, 0x77, 0x58, 0xD6, 0x00}, 6},
        {"cpu avx512fp16\nvfmulcph zmm0, zmm1, zmm2\n",
         {0x62, 0xF6, 0x76, 0x48, 0xD6, 0xC2}, 6},
        {"cpu avx512fp16\nvfmulcph zmm0, zmm1, [rax]{1to16}\n",
         {0x62, 0xF6, 0x76, 0x58, 0xD6, 0x00}, 6},
        {"cpu avx512fp16\nvfmulcph zmm0{k1}{z}, zmm1, zmm2\n",
         {0x62, 0xF6, 0x76, 0xC9, 0xD6, 0xC2}, 6},
        };
        for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
            asm_ok(cases[i].src, cases[i].want, (size_t)cases[i].n);
        }
    }
    /* 负例：门控、无掩码的比较、不收 SAE、广播计数与内存宽度 */
    asm_fail("cpu skylake-avx512\nvcomish xmm0, xmm1\n");
    asm_fail("cpu avx512fp16\nvcomish xmm1{k1}, xmm2, xmm3\n");
    asm_fail("cpu avx512fp16\nvcomish xmm0, dword [rax]\n");
    asm_fail("cpu avx512f\nvreduceph zmm0, zmm1, 1\n");
    asm_fail("cpu avx512fp16\nvreduceph zmm0, zmm1, 1, {sae}\n");
    asm_fail("cpu avx512fp16\nvfmulcph zmm0, zmm1, zmm2, {sae}\n");
    asm_fail("cpu avx512fp16\nvfmulcph zmm0, zmm1, [rax]{1to32}\n");
    /* ---------------- TC-203 / ADR-0146：AVX-512 FP16 遗留非转换（第二批） ---------------- */
    {
        static const struct {
            const char   *src;
            unsigned char want[12];
            int           n;
        } cases[] = {
        /* 指数：MAP6 + SAE（仅 512/标量），打包广播 T2 */
        {"cpu sapphirerapids\nvgetexpph xmm0, xmm1\n",
         {0x62, 0xF6, 0x7D, 0x08, 0x42, 0xC1}, 6},
        {"cpu sapphirerapids\nvgetexpph ymm0, ymm1\n",
         {0x62, 0xF6, 0x7D, 0x28, 0x42, 0xC1}, 6},
        {"cpu avx512fp16\nvgetexpph zmm0, zmm1\n",
         {0x62, 0xF6, 0x7D, 0x48, 0x42, 0xC1}, 6},
        {"cpu avx512fp16\nvgetexpph zmm0, zmm1, {sae}\n",
         {0x62, 0xF6, 0x7D, 0x18, 0x42, 0xC1}, 6},
        {"cpu avx512fp16\nvgetexpph zmm1{k3}{z}, zmm2\n",
         {0x62, 0xF6, 0x7D, 0xCB, 0x42, 0xCA}, 6},
        {"cpu avx512fp16\nvgetexpph zmm0, word [rax]{1to32}\n",
         {0x62, 0xF6, 0x7D, 0x58, 0x42, 0x00}, 6},
        /* 标量指数：SDM 三操作数 NDS（vvvv=src1）+ SAE */
        {"cpu avx512fp16\nvgetexpsh xmm0, xmm1, xmm2\n",
         {0x62, 0xF6, 0x75, 0x08, 0x43, 0xC2}, 6},
        {"cpu avx512fp16\nvgetexpsh xmm0, xmm1, xmm2, {sae}\n",
         {0x62, 0xF6, 0x75, 0x18, 0x43, 0xC2}, 6},
        {"cpu avx512fp16\nvgetexpsh xmm0, xmm1, word [rax]\n",
         {0x62, 0xF6, 0x75, 0x08, 0x43, 0x00}, 6},
        {"cpu avx512fp16\nvgetexpsh xmm1{k1}{z}, xmm2, xmm3\n",
         {0x62, 0xF6, 0x6D, 0x89, 0x43, 0xCB}, 6},
        /* 缩放：NDS + ER（512/标量），广播 T2 */
        {"cpu sapphirerapids\nvscalefph xmm0, xmm1, xmm2\n",
         {0x62, 0xF6, 0x75, 0x08, 0x2C, 0xC2}, 6},
        {"cpu avx512fp16\nvscalefph zmm0, zmm1, zmm2, {rn-sae}\n",
         {0x62, 0xF6, 0x75, 0x18, 0x2C, 0xC2}, 6},
        {"cpu avx512fp16\nvscalefph zmm0, zmm1, word [rax]{1to32}\n",
         {0x62, 0xF6, 0x75, 0x58, 0x2C, 0x00}, 6},
        {"cpu avx512fp16\nvscalefsh xmm0, xmm1, xmm2\n",
         {0x62, 0xF6, 0x75, 0x08, 0x2D, 0xC2}, 6},
        {"cpu avx512fp16\nvscalefsh xmm0, xmm1, word [rax]\n",
         {0x62, 0xF6, 0x75, 0x08, 0x2D, 0x00}, 6},
        /* 近似倒数：SDM 无 SAE */
        {"cpu sapphirerapids\nvrcpph xmm0, xmm1\n",
         {0x62, 0xF6, 0x7D, 0x08, 0x4C, 0xC1}, 6},
        {"cpu avx512fp16\nvrcpph zmm0, word [rax]{1to32}\n",
         {0x62, 0xF6, 0x7D, 0x58, 0x4C, 0x00}, 6},
        {"cpu avx512fp16\nvrcpsh xmm0, word [rax]\n",
         {0x62, 0xF6, 0x7D, 0x08, 0x4D, 0x00}, 6},
        {"cpu avx512fp16\nvrsqrtph zmm0, zmm1\n",
         {0x62, 0xF6, 0x7D, 0x48, 0x4E, 0xC1}, 6},
        {"cpu avx512fp16\nvrsqrtsh xmm0, xmm1\n",
         {0x62, 0xF6, 0x7D, 0x08, 0x4F, 0xC1}, 6},
        /* 分类：NP 前缀 + k 目的；广播计数由 BC 标记锁定 */
        {"cpu avx512fp16\nvfpclassph k1, zmm0, 1\n",
         {0x62, 0xF3, 0x7C, 0x48, 0x66, 0xC8, 0x01}, 7},
        {"cpu avx512fp16\nvfpclassph k1{k2}, zmm0, 1\n",
         {0x62, 0xF3, 0x7C, 0x4A, 0x66, 0xC8, 0x01}, 7},
        {"cpu avx512fp16\nvfpclassph k1, word [rax]{1to32}, 1\n",
         {0x62, 0xF3, 0x7C, 0x58, 0x66, 0x08, 0x01}, 7},
        {"cpu avx512fp16\nvfpclasssh k1, xmm0, 1\n",
         {0x62, 0xF3, 0x7C, 0x08, 0x67, 0xC8, 0x01}, 7},
        {"cpu avx512fp16\nvfpclasssh k1, word [rax], 1\n",
         {0x62, 0xF3, 0x7C, 0x08, 0x67, 0x08, 0x01}, 7},
        /* 标量搬移：三操作数寄存器 / load / store，T2 + 掩码 */
        {"cpu avx512fp16\nvmovsh xmm0, xmm1, xmm2\n",
         {0x62, 0xF5, 0x76, 0x08, 0x10, 0xC2}, 6},
        {"cpu avx512fp16\nvmovsh xmm1{k1}{z}, xmm2, xmm3\n",
         {0x62, 0xF5, 0x6E, 0x89, 0x10, 0xCB}, 6},
        {"cpu avx512fp16\nvmovsh xmm0, word [rax]\n",
         {0x62, 0xF5, 0x7E, 0x08, 0x10, 0x00}, 6},
        {"cpu avx512fp16\nvmovsh xmm1{k1}{z}, word [rax]\n",
         {0x62, 0xF5, 0x7E, 0x89, 0x10, 0x08}, 6},
        {"cpu avx512fp16\nvmovsh word [rax], xmm0\n",
         {0x62, 0xF5, 0x7E, 0x08, 0x11, 0x00}, 6},
        {"cpu avx512fp16\nvmovsh word [rax]{k1}, xmm1\n",
         {0x62, 0xF5, 0x7E, 0x09, 0x11, 0x08}, 6},
        };
        for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
            asm_ok(cases[i].src, cases[i].want, (size_t)cases[i].n);
        }
    }
    /* 负例：门控、SAE 位宽、按 SDM 拒收的装饰符与操作数形态 */
    asm_fail("cpu skylake-avx512\nvgetexpph zmm0, zmm1\n");
    asm_fail("cpu avx512f\nvrcpph zmm0, zmm1\n");
    asm_fail("cpu sapphirerapids\nvgetexpph xmm0, xmm1, {sae}\n");
    asm_fail("cpu avx512fp16\nvscalefph zmm0, zmm1, zmm2, {sae}\n");
    asm_fail("cpu avx512fp16\nvrcpsh xmm0, xmm1, {sae}\n");
    asm_fail("cpu avx512fp16\nvrsqrtsh xmm0, xmm1, {sae}\n");
    asm_fail("cpu avx512fp16\nvgetexpsh xmm0, xmm1\n");
    asm_fail("cpu avx512fp16\nvfpclassph k1, word [rax], 1\n");
    asm_fail("cpu avx512fp16\nvfpclassph k1, dword [rax]{1to16}, 1\n");
    {
        const unsigned char w[] = {0x62, 0xF5, 0x7E, 0x08, 0x10, 0xC1};
        asm_ok("cpu avx512fp16\nvmovsh xmm0, xmm1\n", w, sizeof w);
    }
    /* ---------------- TC-204 / ADR-0147：AVX-512 FP16 收尾补码（getmant / compare） ---------------- */
    {
        static const struct {
            const char   *src;
            unsigned char want[12];
            int           n;
        } cases[] = {
        /* 取尾数：NP 前缀，imm8 收尾；SAE 仅 512，广播 T2 */
        {"cpu sapphirerapids\nvgetmantph xmm0, xmm1, 0\n",
         {0x62, 0xF3, 0x7C, 0x08, 0x26, 0xC1, 0x00}, 7},
        {"cpu sapphirerapids\nvgetmantph ymm2, ymm3, 3\n",
         {0x62, 0xF3, 0x7C, 0x28, 0x26, 0xD3, 0x03}, 7},
        {"cpu avx512fp16\nvgetmantph zmm4, zmm5, 5\n",
         {0x62, 0xF3, 0x7C, 0x48, 0x26, 0xE5, 0x05}, 7},
        {"cpu avx512fp16\nvgetmantph zmm0, zmm1, {sae}, 5\n",
         {0x62, 0xF3, 0x7C, 0x18, 0x26, 0xC1, 0x05}, 7},
        {"cpu sapphirerapids\nvgetmantph ymm1{k3}{z}, ymm2, 1\n",
         {0x62, 0xF3, 0x7C, 0xAB, 0x26, 0xCA, 0x01}, 7},
        {"cpu avx512fp16\nvgetmantph zmm0, word [rax]{1to32}, 2\n",
         {0x62, 0xF3, 0x7C, 0x58, 0x26, 0x00, 0x02}, 7},
        /* 标量取尾数：SDM 三操作数 NDS（vvvv=src1）+ SAE */
        {"cpu avx512fp16\nvgetmantsh xmm0, xmm1, xmm2, 0\n",
         {0x62, 0xF3, 0x74, 0x08, 0x27, 0xC2, 0x00}, 7},
        {"cpu avx512fp16\nvgetmantsh xmm0, xmm1, xmm2, {sae}, 0\n",
         {0x62, 0xF3, 0x74, 0x18, 0x27, 0xC2, 0x00}, 7},
        {"cpu avx512fp16\nvgetmantsh xmm0, xmm1, word [rax], 3\n",
         {0x62, 0xF3, 0x74, 0x08, 0x27, 0x00, 0x03}, 7},
        {"cpu avx512fp16\nvgetmantsh xmm3{k2}, xmm4, word [rax], 3\n",
         {0x62, 0xF3, 0x5C, 0x0A, 0x27, 0x18, 0x03}, 7},
        /* 打包比较：NP 前缀 + k 目的；SAE 仅 512，广播 T2 */
        {"cpu sapphirerapids\nvcmpph k1, xmm2, xmm3, 0\n",
         {0x62, 0xF3, 0x6C, 0x08, 0xC2, 0xCB, 0x00}, 7},
        {"cpu sapphirerapids\nvcmpph k2, ymm3, ymm4, 1\n",
         {0x62, 0xF3, 0x64, 0x28, 0xC2, 0xD4, 0x01}, 7},
        {"cpu avx512fp16\nvcmpph k3, zmm4, zmm5, 2\n",
         {0x62, 0xF3, 0x5C, 0x48, 0xC2, 0xDD, 0x02}, 7},
        {"cpu avx512fp16\nvcmpph k3, zmm4, zmm5, {sae}, 2\n",
         {0x62, 0xF3, 0x5C, 0x18, 0xC2, 0xDD, 0x02}, 7},
        {"cpu avx512fp16\nvcmpph k4, zmm6, word [rax]{1to32}, 3\n",
         {0x62, 0xF3, 0x4C, 0x58, 0xC2, 0x20, 0x03}, 7},
        {"cpu sapphirerapids\nvcmpph k2, ymm3, word [rax]{1to16}, 1\n",
         {0x62, 0xF3, 0x64, 0x38, 0xC2, 0x10, 0x01}, 7},
        {"cpu sapphirerapids\nvcmpph k1{k2}, xmm2, xmm3, 4\n",
         {0x62, 0xF3, 0x6C, 0x0A, 0xC2, 0xCB, 0x04}, 7},
        /* 标量比较：F3 前缀（与打包 vcmpph 的 NP 刻意区分） */
        {"cpu avx512fp16\nvcmpsh k1, xmm2, xmm3, 0\n",
         {0x62, 0xF3, 0x6E, 0x08, 0xC2, 0xCB, 0x00}, 7},
        {"cpu avx512fp16\nvcmpsh k1, xmm2, xmm3, {sae}, 5\n",
         {0x62, 0xF3, 0x6E, 0x18, 0xC2, 0xCB, 0x05}, 7},
        {"cpu avx512fp16\nvcmpsh k1, xmm2, word [rax], 0\n",
         {0x62, 0xF3, 0x6E, 0x08, 0xC2, 0x08, 0x00}, 7},
        {"cpu avx512fp16\nvcmpsh k1{k2}, xmm2, word [rax], 5\n",
         {0x62, 0xF3, 0x6E, 0x0A, 0xC2, 0x08, 0x05}, 7},
        };
        for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
            asm_ok(cases[i].src, cases[i].want, (size_t)cases[i].n);
        }
    }
    /* 负例：门控、SAE 位宽、三操作数形态、缺 imm8、广播计数与冲突 */
    asm_fail("cpu skylake-avx512\nvgetmantph zmm0, zmm1, 0\n");
    asm_fail("cpu skylake-avx512\nvcmpph k1, zmm2, zmm3, 0\n");
    asm_fail("cpu avx512fp16\nvgetmantph ymm0, ymm1, {sae}, 0\n");
    asm_fail("cpu avx512fp16\nvcmpph k1, ymm2, ymm3, {sae}, 0\n");
    asm_fail("cpu avx512fp16\nvgetmantsh xmm0, xmm1, 0\n");
    asm_fail("cpu avx512fp16\nvgetmantph zmm0, zmm1\n");
    asm_fail("cpu avx512fp16\nvcmpph k1, zmm2, zmm3\n");
    asm_fail("cpu avx512fp16\nvgetmantph zmm0, word [rax]{1to16}, 2\n");
    asm_fail("cpu avx512fp16\nvcmpph k1, zmm2, word [rax]{1to16}, 1\n");
    asm_fail("cpu avx512fp16\nvcmpsh k1, ymm2, ymm3, 0\n");
    asm_fail("cpu avx512fp16\nvcmpph k1, zmm2, word [rax]{1to32}, {sae}, 0\n");
    /* ---------------- TC-198 / ADR-0141：HINT_NOP 保留 NOP 族 ---------------- */
    {
        static const struct {
            const char   *src;
            unsigned char want[12];
            int           n;
        } cases[] = {
        /* 23 个助记符的 16 位代表形式 */
        {"hint_nop21 ax\n", {0x66, 0x0F, 0x1A, 0xE8}, 4},
        {"hint_nop22 ax\n", {0x66, 0x0F, 0x1A, 0xF0}, 4},
        {"hint_nop23 ax\n", {0x66, 0x0F, 0x1A, 0xF8}, 4},
        {"hint_nop24 ax\n", {0x66, 0x0F, 0x1B, 0xC0}, 4},
        {"hint_nop25 ax\n", {0x66, 0x0F, 0x1B, 0xC8}, 4},
        {"hint_nop26 ax\n", {0x66, 0x0F, 0x1B, 0xD0}, 4},
        {"hint_nop27 ax\n", {0x66, 0x0F, 0x1B, 0xD8}, 4},
        {"hint_nop28 ax\n", {0x66, 0x0F, 0x1B, 0xE0}, 4},
        {"hint_nop29 ax\n", {0x66, 0x0F, 0x1B, 0xE8}, 4},
        {"hint_nop30 ax\n", {0x66, 0x0F, 0x1B, 0xF0}, 4},
        {"hint_nop31 ax\n", {0x66, 0x0F, 0x1B, 0xF8}, 4},
        {"hint_nop32 ax\n", {0x66, 0x0F, 0x1C, 0xC0}, 4},
        {"hint_nop33 ax\n", {0x66, 0x0F, 0x1C, 0xC8}, 4},
        {"hint_nop34 ax\n", {0x66, 0x0F, 0x1C, 0xD0}, 4},
        {"hint_nop35 ax\n", {0x66, 0x0F, 0x1C, 0xD8}, 4},
        {"hint_nop36 ax\n", {0x66, 0x0F, 0x1C, 0xE0}, 4},
        {"hint_nop37 ax\n", {0x66, 0x0F, 0x1C, 0xE8}, 4},
        {"hint_nop38 ax\n", {0x66, 0x0F, 0x1C, 0xF0}, 4},
        {"hint_nop39 ax\n", {0x66, 0x0F, 0x1C, 0xF8}, 4},
        {"hint_nop40 ax\n", {0x66, 0x0F, 0x1D, 0xC0}, 4},
        {"hint_nop41 ax\n", {0x66, 0x0F, 0x1D, 0xC8}, 4},
        {"hint_nop42 ax\n", {0x66, 0x0F, 0x1D, 0xD0}, 4},
        {"hint_nop43 ax\n", {0x66, 0x0F, 0x1D, 0xD8}, 4},
        /* 另两种宽度、内存与寄存器扩展 */
        {"hint_nop21 eax\n", {0x0F, 0x1A, 0xE8}, 3},
        {"hint_nop21 rax\n", {0x48, 0x0F, 0x1A, 0xE8}, 4},
        {"hint_nop21 [rax]\n", {0x66, 0x0F, 0x1A, 0x28}, 4},
        {"hint_nop21 dword [rax]\n", {0x0F, 0x1A, 0x28}, 3},
        {"hint_nop21 r8w\n", {0x66, 0x41, 0x0F, 0x1A, 0xE8}, 5},
        {"hint_nop31 eax\n", {0x0F, 0x1B, 0xF8}, 3},
        {"hint_nop32 eax\n", {0x0F, 0x1C, 0xC0}, 3},
        {"hint_nop39 eax\n", {0x0F, 0x1C, 0xF8}, 3},
        {"hint_nop43 eax\n", {0x0F, 0x1D, 0xD8}, 3},
        {"hint_nop43 rax\n", {0x48, 0x0F, 0x1D, 0xD8}, 4},
        };
        for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
            asm_ok(cases[i].src, cases[i].want, (size_t)cases[i].n);
        }
    }
    /* 负例：族外编号、错误宽度/操作数个数/类型 */
    asm_fail("hint_nop64 ax\n");
    asm_fail("hint_nop21 al\n");
    asm_fail("hint_nop21 xmm0\n");
    asm_fail("hint_nop21 ax, bx\n");
    asm_fail("hint_nop21 byte [rax]\n");
    asm_fail("hint_nop21 1\n");
    /* ---------------- TC-199 / ADR-0142：XSAVE64 + MOVRS/PREFETCH ---------------- */
    {
        static const struct {
            const char   *src;
            unsigned char want[12];
            int           n;
        } cases[] = {
        /* XSAVE64 四条：既有 xsave 键 + REX.W */
        {"xsaveopt64 [rax]\n",
         {0x48, 0x0F, 0xAE, 0x30}, 4},
        {"xsavec64 [rax]\n",
         {0x48, 0x0F, 0xC7, 0x20}, 4},
        {"xsaves64 [rax]\n",
         {0x48, 0x0F, 0xC7, 0x28}, 4},
        {"xrstors64 [rax]\n",
         {0x48, 0x0F, 0xC7, 0x18}, 4},
        {"xsaveopt64 [eax]\n",
         {0x67, 0x48, 0x0F, 0xAE, 0x30}, 5},
        /* PREFETCHI 与 MOVRS 特性标记 */
        {"prefetchit0 [rax]\n", {0x0F, 0x18, 0x38}, 3},
        {"prefetchit1 [rax]\n", {0x0F, 0x18, 0x30}, 3},
        {"prefetchrst2 [rax]\n", {0x0F, 0x18, 0x20}, 3},
        {"prefetchit0 [rbx+8]\n", {0x0F, 0x18, 0x7B, 0x08}, 4},
        /* MOVRS：8 位独立 opcode 8A，16/32/64 位用 8B */
        {"movrs al, [ebx]\n", {0x67, 0x0F, 0x38, 0x8A, 0x03}, 5},
        {"movrs r8b, [rbx]\n", {0x44, 0x0F, 0x38, 0x8A, 0x03}, 5},
        {"movrs ax, [ebx]\n", {0x67, 0x66, 0x0F, 0x38, 0x8B, 0x03}, 6},
        {"movrs eax, [ebx]\n", {0x67, 0x0F, 0x38, 0x8B, 0x03}, 5},
        {"movrs rax, [rbx]\n", {0x48, 0x0F, 0x38, 0x8B, 0x03}, 5},
        {"movrs r8d, [rbx]\n", {0x44, 0x0F, 0x38, 0x8B, 0x03}, 5},
        };
        for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
            asm_ok(cases[i].src, cases[i].want, (size_t)cases[i].n);
        }
    }
    /* 负例：寄存器源、非内存操作数、门控 */
    asm_fail("movrs eax, ebx\n");
    asm_fail("prefetchit0 eax\n");
    asm_fail("xsaveopt64 eax\n");
    asm_fail("movrs eax, dword [ebx], 1\n");
    asm_fail("cpu 8086\nxsaveopt64 [rax]\n");
    asm_fail("cpu xsave\nmovrs eax, [ebx]\n");
    /* ---------------- TC-200 / ADR-0143：NASM {vex} 语句前缀 ---------------- */
    {
        LangAsmOptions aopt;
        memset(&aopt, 0, sizeof aopt);
        aopt.nasm = 1;
        static const struct {
            const char   *src;
            unsigned char want[4];
            size_t        n;
        } ok_cases[] = {
            {"bits 64\n{vex} vaddps xmm0, xmm1, xmm2\n",
             {0xC5, 0xF0, 0x58, 0xC2}, 4},
            {"bits 64\n{VEX} vaddps xmm0, xmm1, xmm2\n",
             {0xC5, 0xF0, 0x58, 0xC2}, 4},
            {"bits 64\n{vex} {vex} vaddps xmm0, xmm1, xmm2\n",
             {0xC5, 0xF0, 0x58, 0xC2}, 4},
            {"bits 64\nfoo:\n{vex} vaddps xmm0, xmm1, xmm2\n",
             {0xC5, 0xF0, 0x58, 0xC2}, 4},
        };
        for (size_t i = 0; i < sizeof ok_cases / sizeof ok_cases[0]; i++) {
            asm_ok_opt(ok_cases[i].src, &aopt, ok_cases[i].want,
                       ok_cases[i].n);
        }
        /* 默认方言不认 {vex}，仍走 AS165。 */
        SBuf out;
        sbuf_init(&out);
        CHECK(!asm_src_opt("bits 64\n{vex} vaddps xmm0, xmm1, xmm2\n",
                           NULL, &out));
        CHECK(diag_error_count() >= 1);
        sbuf_free(&out);
        /* NASM 方言下，{vex} 后面只能是可编出 VEX 形式的指令。 */
        static const char *const bad_cases[] = {
            "bits 64\n{vex}\n",
            "bits 64\n{vex} mov eax, ebx\n",
            "bits 64\n{vex} rep movsb\n",
            "bits 64\n{vex} db 1\n",
            "bits 64\n{vex} times 2 db 1\n",
        };
        for (size_t i = 0; i < sizeof bad_cases / sizeof bad_cases[0]; i++) {
            sbuf_init(&out);
            CHECK(!asm_src_opt(bad_cases[i], &aopt, &out));
            CHECK(diag_error_count() >= 1);
            sbuf_free(&out);
        }
        asm_fail_msg_opt("bits 64\n{vex} mov eax, ebx\n", &aopt,
                         "requires a VEX-encoded form");
        asm_fail_msg_opt("bits 64\n{vex} rep movsb\n", &aopt,
                         "must directly precede an instruction");
    }
    /* ---------------- TC-201 / ADR-0144：AVX-VNNI VEX 族 ---------------- */
    {
        LangAsmOptions aopt;
        SBuf out;
        static const struct {
            const char   *mn;
            unsigned char v3x, v3y, op;
        } vnn[] = {
            {"vpdpbusd",   0x71, 0x75, 0x50},
            {"vpdpbusds",  0x71, 0x75, 0x51},
            {"vpdpwssd",   0x71, 0x75, 0x52},
            {"vpdpwssds",  0x71, 0x75, 0x53},
            {"vpdpbssd",   0x73, 0x77, 0x50},
            {"vpdpbssds",  0x73, 0x77, 0x51},
            {"vpdpbsud",   0x72, 0x76, 0x50},
            {"vpdpbsuds",  0x72, 0x76, 0x51},
            {"vpdpbuud",   0x70, 0x74, 0x50},
            {"vpdpbuuds",  0x70, 0x74, 0x51},
            {"vpdpwsud",   0x72, 0x76, 0xD2},
            {"vpdpwsuds",  0x72, 0x76, 0xD3},
            {"vpdpwusd",   0x71, 0x75, 0xD2},
            {"vpdpwusds",  0x71, 0x75, 0xD3},
            {"vpdpwuud",   0x70, 0x74, 0xD2},
            {"vpdpwuuds",  0x70, 0x74, 0xD3},
        };
        static const char *const width[2] = {"xmm", "ymm"};

        memset(&aopt, 0, sizeof aopt);
        aopt.nasm = 1;
        for (size_t i = 0; i < sizeof vnn / sizeof vnn[0]; i++) {
            unsigned char v3[2] = {vnn[i].v3x, vnn[i].v3y};
            for (size_t w = 0; w < 2; w++) {
                unsigned char want[5] = {0xC4, 0xE2, v3[w], vnn[i].op,
                                         0xC2};
                char src[192];
                snprintf(src, sizeof src,
                         "bits 64\n{vex} %s %s0, %s1, %s2\n",
                         vnn[i].mn, width[w], width[w], width[w]);
                asm_ok_opt(src, &aopt, want, sizeof want);
                want[4] = 0x03;
                snprintf(src, sizeof src,
                         "bits 64\n{vex} %s %s0, %s1, [rbx]\n",
                         vnn[i].mn, width[w], width[w]);
                asm_ok_opt(src, &aopt, want, sizeof want);
            }
        }
        /* 默认 EVEX 形态保持不变（INV-04 行序守卫）。 */
        {
            static const struct {
                const char   *src;
                unsigned char want[6];
            } guards[] = {
                {"bits 64\nvpdpbusd xmm0, xmm1, xmm2\n",
                 {0x62, 0xF2, 0x75, 0x08, 0x50, 0xC2}},
                {"bits 64\nvpdpbssd xmm0, xmm1, xmm2\n",
                 {0x62, 0xF2, 0x77, 0x08, 0x50, 0xC2}},
                {"bits 64\nvpdpbsud xmm0, xmm1, xmm2\n",
                 {0x62, 0xF2, 0x76, 0x08, 0x50, 0xC2}},
                {"bits 64\nvpdpwuud xmm0, xmm1, xmm2\n",
                 {0x62, 0xF2, 0x74, 0x08, 0xD2, 0xC2}},
            };
            for (size_t i = 0; i < sizeof guards / sizeof guards[0]; i++) {
                asm_ok_opt(guards[i].src, &aopt, guards[i].want,
                           sizeof guards[i].want);
            }
        }
        /* 只开 VEX 键时不带 {vex} 也应命中 VEX；EVEX 门控不成立。 */
        {
            static const unsigned char wbusd[5] =
                {0xC4, 0xE2, 0x71, 0x50, 0xC2};
            static const unsigned char wbssd[5] =
                {0xC4, 0xE2, 0x73, 0x50, 0xC2};
            static const unsigned char wwsud[5] =
                {0xC4, 0xE2, 0x72, 0xD2, 0xC2};
            asm_ok_opt("bits 64\ncpu avxvnni\nvpdpbusd xmm0, xmm1, xmm2\n",
                       &aopt, wbusd, sizeof wbusd);
            asm_ok_opt("bits 64\ncpu avxvnniint8\nvpdpbssd xmm0, xmm1, xmm2\n",
                       &aopt, wbssd, sizeof wbssd);
            asm_ok_opt("bits 64\ncpu avxvnniint16\nvpdpwsud xmm0, xmm1, xmm2\n",
                       &aopt, wwsud, sizeof wwsud);
        }
        /* zmm/掩码不属于 VEX 形式；EVEX 键不能放行 VEX，VEX 键之间独立。 */
        {
            static const char *const bad_cases[] = {
                "bits 64\n{vex} vpdpbusd zmm0, zmm1, zmm2\n",
                "bits 64\n{vex} vpdpbusd xmm0{k1}, xmm1, xmm2\n",
                "bits 64\ncpu avx512vnni\n{vex} vpdpbusd xmm0, xmm1, xmm2\n",
                "bits 64\ncpu avx10vnniint8\n{vex} vpdpbssd xmm0, xmm1, xmm2\n",
                "bits 64\ncpu avxvnni\nvpdpbssd xmm0, xmm1, xmm2\n",
            };
            for (size_t i = 0; i < sizeof bad_cases / sizeof bad_cases[0];
                 i++) {
                sbuf_init(&out);
                CHECK(!asm_src_opt(bad_cases[i], &aopt, &out));
                CHECK(diag_error_count() >= 1);
                sbuf_free(&out);
            }
        }
    }
    /* ---------------- TC-202 / ADR-0145：零扩展部分向量拷贝 ---------------- */
    {
        /* 向量源形式（F3）与 r/m 源形式（66）由 pp 区分。 */
        {
            const unsigned char w[] = {0x62, 0xF1, 0x7E, 0x08, 0x7E, 0xC1};
            asm_ok("vmovd xmm0, xmm1\n", w, sizeof w);
            asm_ok("cpu avx10-2\nvmovd xmm0, xmm1\n", w, sizeof w);
        }
        {
            const unsigned char w[] = {0x62, 0x81, 0x7E, 0x08, 0x7E, 0xC7};
            asm_ok("vmovd xmm16, xmm31\n", w, sizeof w);
        }
        {
            const unsigned char w[] = {0x62, 0xF5, 0x7E, 0x08, 0x6E, 0xC1};
            asm_ok("vmovw xmm0, xmm1\n", w, sizeof w);
        }
        {
            const unsigned char w[] = {0x62, 0x85, 0x7E, 0x08, 0x6E, 0xC7};
            asm_ok("vmovw xmm16, xmm31\n", w, sizeof w);
        }
        {
            const unsigned char w[] = {0x62, 0xF5, 0x7D, 0x08, 0x6E, 0xC0};
            asm_ok("vmovw xmm0, ax\n", w, sizeof w);
            asm_ok("cpu avx10-2\nvmovw xmm0, ax\n", w, sizeof w);
        }
        {
            const unsigned char w[] = {0x62, 0xF5, 0x7D, 0x08, 0x6E, 0x00};
            asm_ok("vmovw xmm0, [rax]\n", w, sizeof w);
        }
        {
            const unsigned char w[] = {0x62, 0x45, 0x7D, 0x08, 0x6E, 0xF9};
            asm_ok("vmovw xmm31, r9w\n", w, sizeof w);
        }
        {
            const unsigned char w[] = {0x62, 0xF5, 0x7D, 0x08, 0x7E, 0xC0};
            asm_ok("vmovw ax, xmm0\n", w, sizeof w);
        }
        {
            const unsigned char w[] = {0x62, 0xF5, 0x7D, 0x08, 0x7E, 0x00};
            asm_ok("vmovw [rax], xmm0\n", w, sizeof w);
        }
        {
            const unsigned char w[] = {0x62, 0xC5, 0x7D, 0x08, 0x7E, 0xC1};
            asm_ok("vmovw r9w, xmm16\n", w, sizeof w);
        }
        /* TC-207 / ADR-0150：加载方向收 {k}{z}，存储与向量-向量方向仍不收。 */
        {
            const unsigned char w[] = {0x62, 0xF5, 0x7D, 0x09, 0x6E, 0xC0};
            asm_ok("vmovw xmm0{k1}, ax\n", w, sizeof w);
        }
        {
            const unsigned char w[] = {0x62, 0xF5, 0x7D, 0x89, 0x6E, 0xC0};
            asm_ok("vmovw xmm0{k1}{z}, ax\n", w, sizeof w);
        }
        {
            const unsigned char w[] = {0x62, 0xF5, 0x7D, 0x89, 0x6E, 0xC8};
            asm_ok("vmovw xmm1{k1}{z}, ax\n", w, sizeof w);
        }
        {
            const unsigned char w[] = {0x62, 0xF5, 0x7D, 0x89, 0x6E, 0x08};
            asm_ok("vmovw xmm1{k1}{z}, word [rax]\n", w, sizeof w);
        }
        {
            const unsigned char w[] = {0x62, 0xF5, 0x7D, 0x09, 0x6E, 0x08};
            asm_ok("vmovw xmm1{k1}, word [rax]\n", w, sizeof w);
        }
        {
            const unsigned char w[] = {0x62, 0xF5, 0x7D, 0x89, 0x6E, 0x00};
            asm_ok("vmovw xmm0{k1}{z}, [rax]\n", w, sizeof w);
        }
        {
            const unsigned char w[] = {0x62, 0xD5, 0x7D, 0x8B, 0x6E, 0xC1};
            asm_ok("vmovw xmm0{k3}{z}, r9w\n", w, sizeof w);
        }
        /* 既有 vmovd 的 VEX 短形与 EVEX(66) 行必须逐字节不变。 */
        {
            const unsigned char w[] = {0xC5, 0xF9, 0x6E, 0xC0};
            asm_ok("vmovd xmm0, eax\n", w, sizeof w);
        }
        {
            const unsigned char w[] = {0x62, 0xE1, 0x7D, 0x08, 0x6E, 0xC0};
            asm_ok("cpu all\nvmovd xmm16, eax\n", w, sizeof w);
        }
        /* 门控、zmm、掩码：新行只接 avx10-2，且不收装饰符。 */
        asm_fail("cpu avx512f\nvmovd xmm0, xmm1\n");
        asm_fail("cpu avx512fp16\nvmovw xmm0, ax\n");
        asm_fail("vmovd zmm0, zmm1\n");
        asm_fail("vmovw zmm0, zmm1\n");
        asm_fail("vmovd xmm0{k1}, xmm1\n");
        asm_fail("vmovw xmm0{k1}, xmm1\n");
        asm_fail("vmovw ax{k1}, xmm0\n");
        asm_fail("vmovw xmm0{k1}, eax\n");
        asm_fail("vmovw xmm0{k1}, [rax]{1to8}\n");
    }
    /* ---------------- TC-205 / ADR-0148：AVX10.2 饱和转换 + AVX-512F 无符号转换 ---------------- */
    {
        static const struct {
            const char   *src;
            unsigned char want[12];
            int           n;
        } cases[] = {
        /* 收窄（pd 源全宽 → 目的半宽）：显式 L0/L1/L2 与 BC2/4/8 */
        {"cpu avx10-2\nvcvttpd2dqs xmm0, xmm1\n",
         {0x62, 0xF5, 0xFC, 0x08, 0x6D, 0xC1}, 6},
        {"cpu avx10-2\nvcvttpd2dqs xmm0, ymm1\n",
         {0x62, 0xF5, 0xFC, 0x28, 0x6D, 0xC1}, 6},
        {"cpu avx10-2\nvcvttpd2dqs ymm0, zmm1\n",
         {0x62, 0xF5, 0xFC, 0x48, 0x6D, 0xC1}, 6},
        {"cpu avx10-2\nvcvttpd2dqs ymm0, zmm1, {sae}\n",
         {0x62, 0xF5, 0xFC, 0x18, 0x6D, 0xC1}, 6},
        {"cpu avx10-2\nvcvttpd2dqs xmm0, [rax]{1to2}\n",
         {0x62, 0xF5, 0xFC, 0x18, 0x6D, 0x00}, 6},
        {"cpu avx10-2\nvcvttpd2dqs xmm0, [rax]{1to4}\n",
         {0x62, 0xF5, 0xFC, 0x38, 0x6D, 0x00}, 6},
        {"cpu avx10-2\nvcvttpd2dqs ymm0, [rax]{1to8}\n",
         {0x62, 0xF5, 0xFC, 0x58, 0x6D, 0x00}, 6},
        {"cpu avx10-2\nvcvttpd2dqs ymm1{k3}{z}, zmm2\n",
         {0x62, 0xF5, 0xFC, 0xCB, 0x6D, 0xCA}, 6},
        {"cpu avx10-2\nvcvttpd2udqs ymm0, zmm1\n",
         {0x62, 0xF5, 0xFC, 0x48, 0x6C, 0xC1}, 6},
        {"cpu avx10-2\nvcvttpd2udqs ymm0, [rax]{1to8}\n",
         {0x62, 0xF5, 0xFC, 0x58, 0x6C, 0x00}, 6},
        /* 同宽（TFV）：LL 由目的宽度派生 */
        {"cpu avx10-2\nvcvttpd2qqs xmm0, xmm1\n",
         {0x62, 0xF5, 0xFD, 0x08, 0x6D, 0xC1}, 6},
        {"cpu avx10-2\nvcvttpd2qqs zmm0, zmm1\n",
         {0x62, 0xF5, 0xFD, 0x48, 0x6D, 0xC1}, 6},
        {"cpu avx10-2\nvcvttpd2qqs zmm0, [rax]{1to8}\n",
         {0x62, 0xF5, 0xFD, 0x58, 0x6D, 0x00}, 6},
        {"cpu avx10-2\nvcvttpd2uqqs zmm0, zmm1\n",
         {0x62, 0xF5, 0xFD, 0x48, 0x6C, 0xC1}, 6},
        {"cpu avx10-2\nvcvttpd2uqqs zmm0, [rax]{1to8}\n",
         {0x62, 0xF5, 0xFD, 0x58, 0x6C, 0x00}, 6},
        {"cpu avx10-2\nvcvttps2dqs xmm0, xmm1\n",
         {0x62, 0xF5, 0x7C, 0x08, 0x6D, 0xC1}, 6},
        {"cpu avx10-2\nvcvttps2dqs zmm0, zmm1, {sae}\n",
         {0x62, 0xF5, 0x7C, 0x18, 0x6D, 0xC1}, 6},
        {"cpu avx10-2\nvcvttps2dqs zmm0, [rax]{1to16}\n",
         {0x62, 0xF5, 0x7C, 0x58, 0x6D, 0x00}, 6},
        {"cpu avx10-2\nvcvttps2udqs ymm0, ymm1\n",
         {0x62, 0xF5, 0x7C, 0x28, 0x6C, 0xC1}, 6},
        {"cpu avx10-2\nvcvttps2udqs zmm0, [rax]{1to16}\n",
         {0x62, 0xF5, 0x7C, 0x58, 0x6C, 0x00}, 6},
        /* 加宽（ps 源半宽 → 目的全宽）：显式 L 与 BC2/4/8 */
        {"cpu avx10-2\nvcvttps2qqs xmm0, xmm1\n",
         {0x62, 0xF5, 0x7D, 0x08, 0x6D, 0xC1}, 6},
        {"cpu avx10-2\nvcvttps2qqs zmm0, ymm1\n",
         {0x62, 0xF5, 0x7D, 0x48, 0x6D, 0xC1}, 6},
        {"cpu avx10-2\nvcvttps2qqs zmm0, [rax]{1to8}\n",
         {0x62, 0xF5, 0x7D, 0x58, 0x6D, 0x00}, 6},
        {"cpu avx10-2\nvcvttps2uqqs zmm0, ymm1\n",
         {0x62, 0xF5, 0x7D, 0x48, 0x6C, 0xC1}, 6},
        {"cpu avx10-2\nvcvttps2uqqs zmm0, [rax]{1to8}\n",
         {0x62, 0xF5, 0x7D, 0x58, 0x6C, 0x00}, 6},
        /* 标量：LIG.NM.SAE，W0/W1 两档目的寄存器 */
        {"cpu avx10-2\nvcvttsd2sis eax, xmm1\n",
         {0x62, 0xF5, 0x7F, 0x08, 0x6D, 0xC1}, 6},
        {"cpu avx10-2\nvcvttsd2sis rax, xmm1\n",
         {0x62, 0xF5, 0xFF, 0x08, 0x6D, 0xC1}, 6},
        {"cpu avx10-2\nvcvttsd2sis rax, xmm1, {sae}\n",
         {0x62, 0xF5, 0xFF, 0x18, 0x6D, 0xC1}, 6},
        {"cpu avx10-2\nvcvttsd2usis eax, xmm1\n",
         {0x62, 0xF5, 0x7F, 0x08, 0x6C, 0xC1}, 6},
        {"cpu avx10-2\nvcvttss2sis eax, xmm1\n",
         {0x62, 0xF5, 0x7E, 0x08, 0x6D, 0xC1}, 6},
        {"cpu avx10-2\nvcvttss2usis rax, [rax]\n",
         {0x62, 0xF5, 0xFE, 0x08, 0x6C, 0x00}, 6},
        /* AVX-512F 无符号 dword 转换：0F map、ER/SAE、广播 */
        {"cpu skylake-avx512\nvcvtps2udq xmm0, xmm1\n",
         {0x62, 0xF1, 0x7C, 0x08, 0x79, 0xC1}, 6},
        {"cpu skylake-avx512\nvcvtps2udq zmm0, zmm1, {rn-sae}\n",
         {0x62, 0xF1, 0x7C, 0x18, 0x79, 0xC1}, 6},
        {"cpu skylake-avx512\nvcvtps2udq zmm0, [rax]{1to16}\n",
         {0x62, 0xF1, 0x7C, 0x58, 0x79, 0x00}, 6},
        {"cpu skylake-avx512\nvcvttps2udq zmm0, zmm1, {sae}\n",
         {0x62, 0xF1, 0x7C, 0x18, 0x78, 0xC1}, 6},
        {"cpu skylake-avx512\nvcvttps2udq ymm0, ymm1\n",
         {0x62, 0xF1, 0x7C, 0x28, 0x78, 0xC1}, 6},
        {"cpu skylake-avx512\nvcvttps2udq xmm0, [rax]{1to4}\n",
         {0x62, 0xF1, 0x7C, 0x18, 0x78, 0x00}, 6},
        };
        for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
            asm_ok(cases[i].src, cases[i].want, (size_t)cases[i].n);
        }
    }
    /* 负例：能力门控、非 512 装饰符、广播计数、内存源加 SAE、目的宽度 */
    asm_fail("cpu avx512f\nvcvttpd2dqs xmm0, xmm1\n");
    asm_fail("cpu avx512f\nvcvttsd2sis eax, xmm1\n");
    asm_fail("cpu avx2\nvcvtps2udq xmm0, xmm1\n");
    asm_fail("cpu avx10-2\nvcvttpd2dqs xmm0, xmm1, {sae}\n");
    asm_fail("cpu avx10-2\nvcvttpd2dqs ymm0, [rax]{1to8}, {sae}\n");
    asm_fail("cpu avx10-2\nvcvttpd2dqs xmm0, [rax]{1to16}\n");
    asm_fail("cpu avx10-2\nvcvttps2qqs ymm0, ymm1\n");
    asm_fail("cpu avx10-2\nvcvttpd2qqs zmm0, [rax]{1to16}\n");
    asm_fail("cpu avx10-2\nvcvttpd2qqs zmm0, zmm1, {rn-sae}\n");
    asm_fail("cpu avx10-2\nvcvttsd2sis eax{k1}, xmm1\n");
    asm_fail("cpu avx10-2\nvcvttsd2sis eax, [rax]{1to2}\n");
    asm_fail("cpu avx10-2\nvcvttsd2sis eax, [rax], {sae}\n");
    asm_fail("cpu avx10-2\nvcvttsd2sis xmm0, xmm1\n");
    /* ---------------- TC-206 / ADR-0149：HINT_NOP 前半段 ---------------- */
    {
        static const struct {
            const char   *src;
            unsigned char want[12];
            int           n;
        } cases[] = {
        /* 20 个助记符的 16 位代表形式 */
        {"hint_nop1 ax\n", {0x66, 0x0F, 0x18, 0xC8}, 4},
        {"hint_nop2 ax\n", {0x66, 0x0F, 0x18, 0xD0}, 4},
        {"hint_nop3 ax\n", {0x66, 0x0F, 0x18, 0xD8}, 4},
        {"hint_nop4 ax\n", {0x66, 0x0F, 0x18, 0xE0}, 4},
        {"hint_nop5 ax\n", {0x66, 0x0F, 0x18, 0xE8}, 4},
        {"hint_nop6 ax\n", {0x66, 0x0F, 0x18, 0xF0}, 4},
        {"hint_nop7 ax\n", {0x66, 0x0F, 0x18, 0xF8}, 4},
        {"hint_nop8 ax\n", {0x66, 0x0F, 0x19, 0xC0}, 4},
        {"hint_nop9 ax\n", {0x66, 0x0F, 0x19, 0xC8}, 4},
        {"hint_nop10 ax\n", {0x66, 0x0F, 0x19, 0xD0}, 4},
        {"hint_nop11 ax\n", {0x66, 0x0F, 0x19, 0xD8}, 4},
        {"hint_nop12 ax\n", {0x66, 0x0F, 0x19, 0xE0}, 4},
        {"hint_nop13 ax\n", {0x66, 0x0F, 0x19, 0xE8}, 4},
        {"hint_nop14 ax\n", {0x66, 0x0F, 0x19, 0xF0}, 4},
        {"hint_nop15 ax\n", {0x66, 0x0F, 0x19, 0xF8}, 4},
        {"hint_nop16 ax\n", {0x66, 0x0F, 0x1A, 0xC0}, 4},
        {"hint_nop17 ax\n", {0x66, 0x0F, 0x1A, 0xC8}, 4},
        {"hint_nop18 ax\n", {0x66, 0x0F, 0x1A, 0xD0}, 4},
        {"hint_nop19 ax\n", {0x66, 0x0F, 0x1A, 0xD8}, 4},
        {"hint_nop20 ax\n", {0x66, 0x0F, 0x1A, 0xE0}, 4},
        /* 另两种宽度、内存与寄存器扩展 */
        {"hint_nop1 eax\n", {0x0F, 0x18, 0xC8}, 3},
        {"hint_nop1 rax\n", {0x48, 0x0F, 0x18, 0xC8}, 4},
        {"hint_nop1 [rax]\n", {0x66, 0x0F, 0x18, 0x08}, 4},
        {"hint_nop1 dword [rax]\n", {0x0F, 0x18, 0x08}, 3},
        {"hint_nop1 r8w\n", {0x66, 0x41, 0x0F, 0x18, 0xC8}, 5},
        {"hint_nop5 eax\n", {0x0F, 0x18, 0xE8}, 3},
        {"hint_nop7 rax\n", {0x48, 0x0F, 0x18, 0xF8}, 4},
        {"hint_nop8 [rax]\n", {0x66, 0x0F, 0x19, 0x00}, 4},
        {"hint_nop15 eax\n", {0x0F, 0x19, 0xF8}, 3},
        {"hint_nop16 rax\n", {0x48, 0x0F, 0x1A, 0xC0}, 4},
        {"hint_nop20 eax\n", {0x0F, 0x1A, 0xE0}, 3},
        };
        for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
            asm_ok(cases[i].src, cases[i].want, (size_t)cases[i].n);
        }
    }
    /* ---------------- TC-209 / ADR-0152：HINT_NOP 收尾 ---------------- */
    {
        static const struct {
            const char   *src;
            unsigned char want[12];
            int           n;
        } cases[] = {
        /* 21 个助记符的 16 位代表形式 */
        {"hint_nop0 ax\n", {0x66, 0x0F, 0x18, 0xC0}, 4},
        {"hint_nop44 ax\n", {0x66, 0x0F, 0x1D, 0xE0}, 4},
        {"hint_nop45 ax\n", {0x66, 0x0F, 0x1D, 0xE8}, 4},
        {"hint_nop46 ax\n", {0x66, 0x0F, 0x1D, 0xF0}, 4},
        {"hint_nop47 ax\n", {0x66, 0x0F, 0x1D, 0xF8}, 4},
        {"hint_nop48 ax\n", {0x66, 0x0F, 0x1E, 0xC0}, 4},
        {"hint_nop49 ax\n", {0x66, 0x0F, 0x1E, 0xC8}, 4},
        {"hint_nop50 ax\n", {0x66, 0x0F, 0x1E, 0xD0}, 4},
        {"hint_nop51 ax\n", {0x66, 0x0F, 0x1E, 0xD8}, 4},
        {"hint_nop52 ax\n", {0x66, 0x0F, 0x1E, 0xE0}, 4},
        {"hint_nop53 ax\n", {0x66, 0x0F, 0x1E, 0xE8}, 4},
        {"hint_nop54 ax\n", {0x66, 0x0F, 0x1E, 0xF0}, 4},
        {"hint_nop55 ax\n", {0x66, 0x0F, 0x1E, 0xF8}, 4},
        {"hint_nop56 ax\n", {0x66, 0x0F, 0x1F, 0xC0}, 4},
        {"hint_nop57 ax\n", {0x66, 0x0F, 0x1F, 0xC8}, 4},
        {"hint_nop58 ax\n", {0x66, 0x0F, 0x1F, 0xD0}, 4},
        {"hint_nop59 ax\n", {0x66, 0x0F, 0x1F, 0xD8}, 4},
        {"hint_nop60 ax\n", {0x66, 0x0F, 0x1F, 0xE0}, 4},
        {"hint_nop61 ax\n", {0x66, 0x0F, 0x1F, 0xE8}, 4},
        {"hint_nop62 ax\n", {0x66, 0x0F, 0x1F, 0xF0}, 4},
        {"hint_nop63 ax\n", {0x66, 0x0F, 0x1F, 0xF8}, 4},
        /* 另两种宽度、内存与寄存器扩展 */
        {"hint_nop0 eax\n", {0x0F, 0x18, 0xC0}, 3},
        {"hint_nop0 rax\n", {0x48, 0x0F, 0x18, 0xC0}, 4},
        {"hint_nop0 [rax]\n", {0x66, 0x0F, 0x18, 0x00}, 4},
        {"hint_nop0 dword [rax]\n", {0x0F, 0x18, 0x00}, 3},
        {"hint_nop0 r8w\n", {0x66, 0x41, 0x0F, 0x18, 0xC0}, 5},
        {"hint_nop44 eax\n", {0x0F, 0x1D, 0xE0}, 3},
        {"hint_nop44 rax\n", {0x48, 0x0F, 0x1D, 0xE0}, 4},
        {"hint_nop44 [rax]\n", {0x66, 0x0F, 0x1D, 0x20}, 4},
        {"hint_nop44 dword [rax]\n", {0x0F, 0x1D, 0x20}, 3},
        {"hint_nop48 eax\n", {0x0F, 0x1E, 0xC0}, 3},
        {"hint_nop48 rax\n", {0x48, 0x0F, 0x1E, 0xC0}, 4},
        {"hint_nop48 [rax]\n", {0x66, 0x0F, 0x1E, 0x00}, 4},
        {"hint_nop56 eax\n", {0x0F, 0x1F, 0xC0}, 3},
        {"hint_nop56 rax\n", {0x48, 0x0F, 0x1F, 0xC0}, 4},
        {"hint_nop56 [rax]\n", {0x66, 0x0F, 0x1F, 0x00}, 4},
        {"hint_nop56 dword [rax]\n", {0x0F, 0x1F, 0x00}, 3},
        {"hint_nop63 eax\n", {0x0F, 0x1F, 0xF8}, 3},
        {"hint_nop63 rax\n", {0x48, 0x0F, 0x1F, 0xF8}, 4},
        {"hint_nop63 [rax]\n", {0x66, 0x0F, 0x1F, 0x38}, 4},
        {"hint_nop63 dword [rax]\n", {0x0F, 0x1F, 0x38}, 3},
        {"hint_nop63 r8w\n", {0x66, 0x41, 0x0F, 0x1F, 0xF8}, 5},
        };
        for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
            asm_ok(cases[i].src, cases[i].want, (size_t)cases[i].n);
        }
    }
    /* 负例：族外编号、错误宽度/操作数个数/类型 */
    asm_fail("hint_nop0 al\n");
    asm_fail("hint_nop0 xmm0\n");
    asm_fail("hint_nop0 ax, bx\n");
    asm_fail("hint_nop0 byte [rax]\n");
    asm_fail("hint_nop0 1\n");
    asm_fail("hint_nop1 al\n");
    asm_fail("hint_nop1 xmm0\n");
    asm_fail("hint_nop1 ax, bx\n");
    asm_fail("hint_nop1 byte [rax]\n");
    asm_fail("hint_nop1 1\n");
    /* ---------------- TC-210 / ADR-0153：XOP（TBM/LWP） ---------------- */
    {
        static const struct {
            const char   *src;
            unsigned char want[8];
            int           n;
        } cases[] = {
        /* TBM 9 个助记符的 32 位代表形式 */
        {"blcfill eax, ebx\n", {0x8F, 0xE9, 0x78, 0x01, 0xCB}, 5},
        {"blci eax, ebx\n", {0x8F, 0xE9, 0x78, 0x02, 0xF3}, 5},
        {"blcic eax, ebx\n", {0x8F, 0xE9, 0x78, 0x01, 0xEB}, 5},
        {"blcmsk eax, ebx\n", {0x8F, 0xE9, 0x78, 0x02, 0xCB}, 5},
        {"blcs eax, ebx\n", {0x8F, 0xE9, 0x78, 0x01, 0xDB}, 5},
        {"blsfill eax, ebx\n", {0x8F, 0xE9, 0x78, 0x01, 0xD3}, 5},
        {"blsic eax, ebx\n", {0x8F, 0xE9, 0x78, 0x01, 0xF3}, 5},
        {"t1mskc eax, ebx\n", {0x8F, 0xE9, 0x78, 0x01, 0xFB}, 5},
        {"tzmsk eax, ebx\n", {0x8F, 0xE9, 0x78, 0x01, 0xE3}, 5},
        /* 64 位宽度、内存源、REX.R/REX.B 扩展（XOP 前缀自带） */
        {"blcfill rax, rbx\n", {0x8F, 0xE9, 0xF8, 0x01, 0xCB}, 5},
        {"blcfill eax, [rax]\n", {0x8F, 0xE9, 0x78, 0x01, 0x08}, 5},
        {"blcfill rax, [rax]\n", {0x8F, 0xE9, 0xF8, 0x01, 0x08}, 5},
        {"blcfill eax, r8d\n", {0x8F, 0xC9, 0x78, 0x01, 0xC8}, 5},
        {"blcfill r8d, eax\n", {0x8F, 0xE9, 0x38, 0x01, 0xC8}, 5},
        /* LWP：只有寄存器形式，W 位区分 32/64 */
        {"llwpcb eax\n", {0x8F, 0xE9, 0x78, 0x12, 0xC0}, 5},
        {"llwpcb rax\n", {0x8F, 0xE9, 0xF8, 0x12, 0xC0}, 5},
        {"llwpcb r8d\n", {0x8F, 0xC9, 0x78, 0x12, 0xC0}, 5},
        {"slwpcb eax\n", {0x8F, 0xE9, 0x78, 0x12, 0xC8}, 5},
        {"slwpcb rax\n", {0x8F, 0xE9, 0xF8, 0x12, 0xC8}, 5},
        {"slwpcb r8d\n", {0x8F, 0xC9, 0x78, 0x12, 0xC8}, 5},
        /* XOP 在 16/32 位模式下同样可用，字节与 64 位相同 */
        {"bits 16\nblcfill eax, ebx\n", {0x8F, 0xE9, 0x78, 0x01, 0xCB}, 5},
        {"bits 32\nblcfill eax, ebx\n", {0x8F, 0xE9, 0x78, 0x01, 0xCB}, 5},
        {"bits 32\nblcfill eax, [ebx]\n", {0x8F, 0xE9, 0x78, 0x01, 0x0B}, 5},
        };
        for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
            asm_ok(cases[i].src, cases[i].want, (size_t)cases[i].n);
        }
    }
    /* 负例：无 16 位宽度、无内存/高位寄存器形式、缺 tbm/lwp 能力键时拒绝。
     * `bits 32` 下的 `r64` 不在本批断言：VEX/XOP 共用的匹配层尚未做
     * 模式判定（既有缺口，见本批交接记录的偏离项）。 */
    asm_fail("blcfill ax, bx\n");
    asm_fail("blcfill eax, ah\n");
    asm_fail("llwpcb [rax]\n");
    asm_fail("slwpcb [rax]\n");
    asm_fail("cpu sse2\nblcfill eax, ebx\n");
    asm_fail("cpu sse2\nllwpcb eax\n");
    /* ---------------- TC-211：非 64 位模式的 64 位通用寄存器必须拒绝 ---------------- */
    asm_fail("bits 32\nandn rax, rbx, rcx\n");
    asm_fail("bits 32\nvcvtss2si rax, xmm0\n");
    asm_fail("bits 32\nblcfill rax, rbx\n");
    asm_fail("bits 32\nllwpcb rax\n");
    asm_fail("bits 16\nblcfill rax, rbx\n");
    /* 正例：32 位模式的 r32 与 m64 内存形式字节不变 */
    {
        static const unsigned char andn32[] = {0xC4, 0xE2, 0x60, 0xF2, 0xC1};
        static const unsigned char llw32[] = {0x8F, 0xE9, 0x78, 0x12, 0xC0};
        static const unsigned char movsd[] = {0xF2, 0x0F, 0x10, 0x00};
        static const unsigned char fld64[] = {0xDD, 0x00};
        asm_ok("bits 32\nandn eax, ebx, ecx\n", andn32, sizeof andn32);
        asm_ok("bits 32\nllwpcb eax\n", llw32, sizeof llw32);
        asm_ok("bits 32\nmovsd xmm0, qword [eax]\n", movsd, sizeof movsd);
        asm_ok("bits 32\nfld qword [eax]\n", fld64, sizeof fld64);
    }
    /* ---------------- TC-212 / ADR-0154：XOP 向量族 ---------------- */
    {
        static const struct {
            const char   *src;
            unsigned char want[8];
            int           n;
        } cases[] = {
        /* VFRCZ：xmm/ymm 两宽度与标量 m32/m64 */
        {"vfrczps xmm0, xmm1\n", {0x8F, 0xE9, 0x78, 0x80, 0xC1}, 5},
        {"vfrczps ymm0, ymm1\n", {0x8F, 0xE9, 0x7C, 0x80, 0xC1}, 5},
        {"vfrczps xmm0, [rax]\n", {0x8F, 0xE9, 0x78, 0x80, 0x00}, 5},
        {"vfrczps ymm0, [rax]\n", {0x8F, 0xE9, 0x7C, 0x80, 0x00}, 5},
        {"vfrczpd xmm0, xmm1\n", {0x8F, 0xE9, 0x78, 0x81, 0xC1}, 5},
        {"vfrczpd ymm0, [rax]\n", {0x8F, 0xE9, 0x7C, 0x81, 0x00}, 5},
        {"vfrczss xmm0, xmm1\n", {0x8F, 0xE9, 0x78, 0x82, 0xC1}, 5},
        {"vfrczss xmm0, [rax]\n", {0x8F, 0xE9, 0x78, 0x82, 0x00}, 5},
        {"vfrczsd xmm0, xmm1\n", {0x8F, 0xE9, 0x78, 0x83, 0xC1}, 5},
        {"vfrczsd xmm0, [rax]\n", {0x8F, 0xE9, 0x78, 0x83, 0x00}, 5},
        /* VPHADD：12 个助记符，map 9 的 C1-C3/C6-C7/CB/D1-D3/D6-D7/DB */
        {"vphaddbw xmm0, xmm1\n", {0x8F, 0xE9, 0x78, 0xC1, 0xC1}, 5},
        {"vphaddbd xmm0, xmm1\n", {0x8F, 0xE9, 0x78, 0xC2, 0xC1}, 5},
        {"vphaddbq xmm0, xmm1\n", {0x8F, 0xE9, 0x78, 0xC3, 0xC1}, 5},
        {"vphaddwd xmm0, [rax]\n", {0x8F, 0xE9, 0x78, 0xC6, 0x00}, 5},
        {"vphaddwq xmm0, xmm1\n", {0x8F, 0xE9, 0x78, 0xC7, 0xC1}, 5},
        {"vphadddq xmm0, xmm1\n", {0x8F, 0xE9, 0x78, 0xCB, 0xC1}, 5},
        {"vphaddubw xmm0, xmm1\n", {0x8F, 0xE9, 0x78, 0xD1, 0xC1}, 5},
        {"vphaddubd xmm0, xmm1\n", {0x8F, 0xE9, 0x78, 0xD2, 0xC1}, 5},
        {"vphaddubq xmm0, xmm1\n", {0x8F, 0xE9, 0x78, 0xD3, 0xC1}, 5},
        {"vphadduwd xmm0, xmm1\n", {0x8F, 0xE9, 0x78, 0xD6, 0xC1}, 5},
        {"vphadduwq xmm0, xmm1\n", {0x8F, 0xE9, 0x78, 0xD7, 0xC1}, 5},
        {"vphaddudq xmm0, xmm1\n", {0x8F, 0xE9, 0x78, 0xDB, 0xC1}, 5},
        /* VPHSUB：E1/E2/E3 */
        {"vphsubbw xmm0, xmm1\n", {0x8F, 0xE9, 0x78, 0xE1, 0xC1}, 5},
        {"vphsubwd xmm0, xmm1\n", {0x8F, 0xE9, 0x78, 0xE2, 0xC1}, 5},
        {"vphsubdq xmm0, [rax]\n", {0x8F, 0xE9, 0x78, 0xE3, 0x00}, 5},
        /* VPROT：rmv（W0）、rvm（W1）与 map 8 立即数三种形式 */
        {"vprotb xmm0, xmm1, xmm2\n", {0x8F, 0xE9, 0x68, 0x90, 0xC1}, 5},
        {"vprotb xmm0, [rax], xmm1\n", {0x8F, 0xE9, 0x70, 0x90, 0x00}, 5},
        {"vprotb xmm0, xmm1, [rax]\n", {0x8F, 0xE9, 0xF0, 0x90, 0x00}, 5},
        {"vprotb xmm0, xmm1, 5\n", {0x8F, 0xE8, 0x78, 0xC0, 0xC1, 0x05}, 6},
        {"vprotw xmm0, xmm1, 5\n", {0x8F, 0xE8, 0x78, 0xC1, 0xC1, 0x05}, 6},
        {"vprotd xmm0, xmm1, 5\n", {0x8F, 0xE8, 0x78, 0xC2, 0xC1, 0x05}, 6},
        {"vprotq xmm0, xmm1, 5\n", {0x8F, 0xE8, 0x78, 0xC3, 0xC1, 0x05}, 6},
        /* VPSHA / VPSHL：只有 rmv 与 rvm，没有立即数形式 */
        {"vpshab xmm0, xmm1, xmm2\n", {0x8F, 0xE9, 0x68, 0x98, 0xC1}, 5},
        {"vpshab xmm0, [rax], xmm1\n", {0x8F, 0xE9, 0x70, 0x98, 0x00}, 5},
        {"vpshab xmm0, xmm1, [rax]\n", {0x8F, 0xE9, 0xF0, 0x98, 0x00}, 5},
        {"vpshaw xmm0, xmm1, xmm2\n", {0x8F, 0xE9, 0x68, 0x99, 0xC1}, 5},
        {"vpshad xmm0, xmm1, xmm2\n", {0x8F, 0xE9, 0x68, 0x9A, 0xC1}, 5},
        {"vpshaq xmm0, xmm1, xmm2\n", {0x8F, 0xE9, 0x68, 0x9B, 0xC1}, 5},
        {"vpshlb xmm0, xmm1, xmm2\n", {0x8F, 0xE9, 0x68, 0x94, 0xC1}, 5},
        {"vpshlw xmm0, xmm1, xmm2\n", {0x8F, 0xE9, 0x68, 0x95, 0xC1}, 5},
        {"vpshld xmm0, xmm1, xmm2\n", {0x8F, 0xE9, 0x68, 0x96, 0xC1}, 5},
        {"vpshlq xmm0, xmm1, xmm2\n", {0x8F, 0xE9, 0x68, 0x97, 0xC1}, 5},
        };
        for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
            asm_ok(cases[i].src, cases[i].want, (size_t)cases[i].n);
        }
    }
    /* NASM 方言的两操作数简写（ADR-0074 D3）：目的复制到第二操作数。 */
    {
        static const unsigned char vprot_reg[] = {0x8F, 0xE9, 0x70, 0x90, 0xC0};
        static const unsigned char vprot_mem[] = {0x8F, 0xE9, 0xF8, 0x90, 0x00};
        static const unsigned char vpsha_reg[] = {0x8F, 0xE9, 0x70, 0x98, 0xC0};
        static const unsigned char vpshl_mem[] = {0x8F, 0xE9, 0xF8, 0x95, 0x00};
        LangAsmOptions aopt;
        memset(&aopt, 0, sizeof aopt);
        aopt.nasm = 1;
        asm_ok_opt("vprotb xmm0, xmm1\n", &aopt, vprot_reg, sizeof vprot_reg);
        asm_ok_opt("vprotb xmm0, [rax]\n", &aopt, vprot_mem, sizeof vprot_mem);
        asm_ok_opt("vpshab xmm0, xmm1\n", &aopt, vpsha_reg, sizeof vpsha_reg);
        asm_ok_opt("vpshlw xmm0, [rax]\n", &aopt, vpshl_mem, sizeof vpshl_mem);
        /* tatum 方言不做简写：两操作数按个数拒绝。 */
        asm_fail("vprotb xmm0, xmm1\n");
        asm_fail("vpshab xmm0, xmm1\n");
    }
    /* 负例：该两族无立即数形式、无 GPR 形式、无 256 位/三操作数标量形式；
     * 缺 `xop` 能力键时拒绝。 */
    asm_fail("vpshab xmm0, xmm1, 5\n");
    asm_fail("vpshlw xmm0, xmm1, 5\n");
    asm_fail("vprotb eax, ebx, ecx\n");
    asm_fail("vfrczps xmm0, xmm1, xmm2\n");
    asm_fail("vpshab ymm0, ymm1, ymm2\n");
    asm_fail("vfrczss ymm0, ymm1\n");
    asm_fail("cpu sse2\nvfrczps xmm0, xmm1\n");
    /* ---------------- TC-213 / ADR-0155：XOP 比较族（VPCOM） ---------------- */
    {
        static const struct {
            const char   *src;
            unsigned char want[8];
            int           n;
        } cases[] = {
        {"vpcomb xmm0, xmm1, xmm2, 3\n", {0x8F, 0xE8, 0x70, 0xCC, 0xC2, 0x03}, 6},
        {"vpcomw xmm0, xmm1, xmm2, 3\n", {0x8F, 0xE8, 0x70, 0xCD, 0xC2, 0x03}, 6},
        {"vpcomd xmm0, xmm1, xmm2, 3\n", {0x8F, 0xE8, 0x70, 0xCE, 0xC2, 0x03}, 6},
        {"vpcomq xmm0, xmm1, xmm2, 3\n", {0x8F, 0xE8, 0x70, 0xCF, 0xC2, 0x03}, 6},
        {"vpcomub xmm0, xmm1, xmm2, 3\n", {0x8F, 0xE8, 0x70, 0xEC, 0xC2, 0x03}, 6},
        {"vpcomuw xmm0, xmm1, xmm2, 3\n", {0x8F, 0xE8, 0x70, 0xED, 0xC2, 0x03}, 6},
        {"vpcomud xmm0, xmm1, xmm2, 3\n", {0x8F, 0xE8, 0x70, 0xEE, 0xC2, 0x03}, 6},
        {"vpcomuq xmm0, xmm1, xmm2, 3\n", {0x8F, 0xE8, 0x70, 0xEF, 0xC2, 0x03}, 6},
        /* 第三源在内存：xmm/m128 无宽度前缀 */
        {"vpcomb xmm0, xmm1, [rax], 3\n", {0x8F, 0xE8, 0x70, 0xCC, 0x00, 0x03}, 6},
        {"vpcomq xmm0, xmm1, [rax], 0x7F\n",
         {0x8F, 0xE8, 0x70, 0xCF, 0x00, 0x7F}, 6},
        /* imm8 边界 */
        {"vpcomb xmm0, xmm1, xmm2, 0\n", {0x8F, 0xE8, 0x70, 0xCC, 0xC2, 0x00}, 6},
        {"vpcomb xmm0, xmm1, xmm2, 255\n", {0x8F, 0xE8, 0x70, 0xCC, 0xC2, 0xFF}, 6},
        };
        for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
            asm_ok(cases[i].src, cases[i].want, (size_t)cases[i].n);
        }
    }
    /* 省略第二源（NASM 方言，ADR-0074 D3）：目的复制进 vvvv。 */
    {
        static const unsigned char vpcomb_reg[] =
            {0x8F, 0xE8, 0x78, 0xCC, 0xC2, 0x03};
        static const unsigned char vpcomb_mem[] =
            {0x8F, 0xE8, 0x78, 0xCC, 0x00, 0x03};
        LangAsmOptions aopt;
        memset(&aopt, 0, sizeof aopt);
        aopt.nasm = 1;
        asm_ok_opt("vpcomb xmm0, xmm2, 3\n", &aopt, vpcomb_reg, sizeof vpcomb_reg);
        asm_ok_opt("vpcomb xmm0, [rax], 3\n", &aopt, vpcomb_mem, sizeof vpcomb_mem);
        /* tatum 方言不做简写：三操作数按个数拒绝。 */
        asm_fail("vpcomb xmm0, xmm2, 3\n");
    }
    /* 负例：缺 imm8、无 256 位、无 GPR 形式、缺 `xop` 能力键。 */
    asm_fail("vpcomb xmm0, xmm1, xmm2\n");
    asm_fail("vpcomb ymm0, ymm1, ymm2, 3\n");
    asm_fail("vpcomb eax, ebx, ecx, 0\n");
    asm_fail("cpu sse2\nvpcomb xmm0, xmm1, xmm2, 3\n");
    /* ---------------- TC-214 / ADR-0156：XOP /is4 四操作数族 ---------------- */
    {
        static const struct {
            const char   *src;
            unsigned char want[8];
            int           n;
        } cases[] = {
        /* vpcmov：W0 规范形（rm=op3、imm4=op4） */
        {"vpcmov xmm0, xmm1, xmm2, xmm3\n",
         {0x8F, 0xE8, 0x70, 0xA2, 0xC2, 0x30}, 6},
        {"vpcmov xmm0, xmm1, [rax], xmm3\n",
         {0x8F, 0xE8, 0x70, 0xA2, 0x00, 0x30}, 6},
        {"vpcmov ymm0, ymm1, ymm2, ymm3\n",
         {0x8F, 0xE8, 0x74, 0xA2, 0xC2, 0x30}, 6},
        {"vpcmov ymm0, ymm1, [rax], ymm3\n",
         {0x8F, 0xE8, 0x74, 0xA2, 0x00, 0x30}, 6},
        /* vpcmov：W1（rm=op4、imm4=op3） */
        {"vpcmov xmm0, xmm1, xmm2, [rax]\n",
         {0x8F, 0xE8, 0xF0, 0xA2, 0x00, 0x20}, 6},
        /* vpperm：W1 规范形（rm=op4）与 W0（rm=op3） */
        {"vpperm xmm0, xmm1, xmm2, xmm3\n",
         {0x8F, 0xE8, 0xF0, 0xA3, 0xC3, 0x20}, 6},
        {"vpperm xmm0, xmm1, xmm2, [rax]\n",
         {0x8F, 0xE8, 0xF0, 0xA3, 0x00, 0x20}, 6},
        {"vpperm xmm0, xmm1, [rax], xmm3\n",
         {0x8F, 0xE8, 0x70, 0xA3, 0x00, 0x30}, 6},
        /* 12 条 vpmac*：仅 W0，rm=op3、imm4=op4 */
        {"vpmacssww xmm0, xmm1, xmm2, xmm3\n",
         {0x8F, 0xE8, 0x70, 0x85, 0xC2, 0x30}, 6},
        {"vpmacsswd xmm0, xmm1, xmm2, xmm3\n",
         {0x8F, 0xE8, 0x70, 0x86, 0xC2, 0x30}, 6},
        {"vpmacssdql xmm0, xmm1, xmm2, xmm3\n",
         {0x8F, 0xE8, 0x70, 0x87, 0xC2, 0x30}, 6},
        {"vpmacssdd xmm0, xmm1, xmm2, xmm3\n",
         {0x8F, 0xE8, 0x70, 0x8E, 0xC2, 0x30}, 6},
        {"vpmacssdqh xmm0, xmm1, xmm2, xmm3\n",
         {0x8F, 0xE8, 0x70, 0x8F, 0xC2, 0x30}, 6},
        {"vpmacsww xmm0, xmm1, xmm2, xmm3\n",
         {0x8F, 0xE8, 0x70, 0x95, 0xC2, 0x30}, 6},
        {"vpmacswd xmm0, xmm1, xmm2, xmm3\n",
         {0x8F, 0xE8, 0x70, 0x96, 0xC2, 0x30}, 6},
        {"vpmacsdql xmm0, xmm1, xmm2, xmm3\n",
         {0x8F, 0xE8, 0x70, 0x97, 0xC2, 0x30}, 6},
        {"vpmacsdd xmm0, xmm1, xmm2, xmm3\n",
         {0x8F, 0xE8, 0x70, 0x9E, 0xC2, 0x30}, 6},
        {"vpmacsdqh xmm0, xmm1, xmm2, xmm3\n",
         {0x8F, 0xE8, 0x70, 0x9F, 0xC2, 0x30}, 6},
        {"vpmadcsswd xmm0, xmm1, xmm2, xmm3\n",
         {0x8F, 0xE8, 0x70, 0xA6, 0xC2, 0x30}, 6},
        {"vpmadcswd xmm0, xmm1, xmm2, xmm3\n",
         {0x8F, 0xE8, 0x70, 0xB6, 0xC2, 0x30}, 6},
        {"vpmacssww xmm0, xmm1, [rax], xmm3\n",
         {0x8F, 0xE8, 0x70, 0x85, 0x00, 0x30}, 6},
        };
        for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
            asm_ok(cases[i].src, cases[i].want, (size_t)cases[i].n);
        }
    }
    /* 省略第二源（NASM 方言，ADR-0074 D3）：目的复制进 vvvv。 */
    {
        static const unsigned char vpcmov_reg[] =
            {0x8F, 0xE8, 0x78, 0xA2, 0xC1, 0x20};
        LangAsmOptions aopt;
        memset(&aopt, 0, sizeof aopt);
        aopt.nasm = 1;
        asm_ok_opt("vpcmov xmm0, xmm1, xmm2\n", &aopt, vpcmov_reg,
                   sizeof vpcmov_reg);
        asm_fail("vpcmov xmm0, xmm1, xmm2\n");
    }
    /* 负例：缺第四源、256 位限 vpcmov、vpmac 内存只能第三位、无 GPR、
     * 无第五位寄存器、缺 `xop` 能力键。 */
    asm_fail("vpcmov xmm0, xmm1, xmm2, xmm3, xmm4\n");
    asm_fail("vpperm ymm0, ymm1, ymm2, ymm3\n");
    asm_fail("vpmacssww ymm0, ymm1, ymm2, ymm3\n");
    asm_fail("vpmacssww xmm0, xmm1, xmm2, [rax]\n");
    asm_fail("vpcmov eax, ebx, ecx, edx\n");
    asm_fail("vpcmov xmm0, xmm1, xmm2, xmm16\n");
    asm_fail("cpu sse2\nvpcmov xmm0, xmm1, xmm2, xmm3\n");

    /* ---------------- TC-215 / ADR-0157：TBM bextr（XOP M10 + imm32） ---------------- */
    {
        static const struct {
            const char   *src;
            unsigned char want[9];
        } cases[] = {
            {"bextr eax, ebx, 0x12345678\n",
             {0x8F, 0xEA, 0x78, 0x10, 0xC3, 0x78, 0x56, 0x34, 0x12}},
            {"bextr rax, rbx, 0x12345678\n",
             {0x8F, 0xEA, 0xF8, 0x10, 0xC3, 0x78, 0x56, 0x34, 0x12}},
            {"bextr eax, [rbx], 0x12345678\n",
             {0x8F, 0xEA, 0x78, 0x10, 0x03, 0x78, 0x56, 0x34, 0x12}},
            {"bextr rax, [rbx], 0x12345678\n",
             {0x8F, 0xEA, 0xF8, 0x10, 0x03, 0x78, 0x56, 0x34, 0x12}},
            {"bextr r8, r9, 0x12345678\n",
             {0x8F, 0x4A, 0xF8, 0x10, 0xC1, 0x78, 0x56, 0x34, 0x12}},
            {"bits 32\nbextr eax, ebx, 0x12345678\n",
             {0x8F, 0xEA, 0x78, 0x10, 0xC3, 0x78, 0x56, 0x34, 0x12}},
            {"bits 16\nbextr eax, ebx, 0x12345678\n",
             {0x8F, 0xEA, 0x78, 0x10, 0xC3, 0x78, 0x56, 0x34, 0x12}},
        };
        size_t i;
        for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
            asm_ok(cases[i].src, cases[i].want, sizeof cases[i].want);
        }
    }
    /* 能力按形式分族：tbm 只开 imm 形式、bmi1 只开寄存器控制形式。
     * bulldozer 有 tbm 而无 bmi1；bmi1 只有 bmi1 而缺 tbm。 */
    {
        const unsigned char w[] = {0x8F, 0xEA, 0x78, 0x10, 0xC3,
                                   0x78, 0x56, 0x34, 0x12};
        asm_ok("cpu bulldozer\nbextr eax, ebx, 0x12345678\n", w, sizeof w);
    }
    asm_fail_msg("cpu bulldozer\nbextr eax, ebx, ecx\n", "requires BMI1");
    asm_fail_msg("cpu bmi1\nbextr eax, ebx, 0x12345678\n", "requires TBM");
    asm_fail("cpu sse2\nbextr eax, ebx, 0x12345678\n");
    asm_fail("bextr ax, bx, 1\n");
    asm_fail("bextr eax, ebx, 0x100000000\n");
    {
        LangAsmOptions aopt;
        memset(&aopt, 0, sizeof aopt);
        aopt.format = LANG_FMT_ELF64;
        asm_fail_msg_opt("bits 64\nbextr eax, ebx, target\ntarget:\n", &aopt,
                         "symbol reference is not allowed in the "
                         "immediate operand of 'bextr'");
    }

    /* ---------------- TC-216 / ADR-0158：Intel Key Locker ---------------- */
    {
        static const struct {
            const char   *src;
            unsigned char want[7];
            int           n;
        } cases[] = {
            {"encodekey128 eax, ebx\n",
             {0xF3, 0x0F, 0x38, 0xFA, 0xC3}, 5},
            {"encodekey128 r8d, r9d\n",
             {0xF3, 0x45, 0x0F, 0x38, 0xFA, 0xC1}, 6},
            {"encodekey256 eax, ebx\n",
             {0xF3, 0x0F, 0x38, 0xFB, 0xC3}, 5},
            {"loadiwkey xmm1, xmm2\n",
             {0xF3, 0x0F, 0x38, 0xDC, 0xCA}, 5},
            {"loadiwkey xmm8, xmm9\n",
             {0xF3, 0x45, 0x0F, 0x38, 0xDC, 0xC1}, 6},
            {"aesenc128kl xmm0, [rax]\n",
             {0xF3, 0x0F, 0x38, 0xDC, 0x00}, 5},
            {"aesenc128kl xmm8, [rax]\n",
             {0xF3, 0x44, 0x0F, 0x38, 0xDC, 0x00}, 6},
            {"aesenc128kl xmm0, [r8+16]\n",
             {0xF3, 0x41, 0x0F, 0x38, 0xDC, 0x40, 0x10}, 7},
            {"aesdec128kl xmm0, [rax]\n",
             {0xF3, 0x0F, 0x38, 0xDD, 0x00}, 5},
            {"aesenc256kl xmm0, [rax]\n",
             {0xF3, 0x0F, 0x38, 0xDE, 0x00}, 5},
            {"aesdec256kl xmm0, [rax]\n",
             {0xF3, 0x0F, 0x38, 0xDF, 0x00}, 5},
            {"aesencwide128kl [rax]\n",
             {0xF3, 0x0F, 0x38, 0xD8, 0x00}, 5},
            {"aesdecwide128kl [rax]\n",
             {0xF3, 0x0F, 0x38, 0xD8, 0x08}, 5},
            {"aesencwide256kl [rax]\n",
             {0xF3, 0x0F, 0x38, 0xD8, 0x10}, 5},
            {"aesdecwide256kl [rax]\n",
             {0xF3, 0x0F, 0x38, 0xD8, 0x18}, 5},
            {"bits 32\naesencwide128kl [eax+ebx*4]\n",
             {0xF3, 0x0F, 0x38, 0xD8, 0x04, 0x98}, 6},
            {"bits 16\naesencwide128kl [bx+si]\n",
             {0xF3, 0x0F, 0x38, 0xD8, 0x00}, 5},
            {"bits 16\nencodekey128 eax, ebx\n",
             {0xF3, 0x0F, 0x38, 0xFA, 0xC3}, 5},
        };
        size_t i;
        for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
            asm_ok(cases[i].src, cases[i].want, cases[i].n);
        }
    }
    {
        const unsigned char w128[] = {0xF3, 0x0F, 0x38, 0xDC, 0x00};
        const unsigned char wwide[] = {0xF3, 0x0F, 0x38, 0xD8, 0x18};
        const unsigned char wek[] = {0xF3, 0x0F, 0x38, 0xFB, 0xC3};
        const unsigned char wli[] = {0xF3, 0x0F, 0x38, 0xDC, 0xCA};
        asm_ok("cpu tigerlake\naesenc128kl xmm0, [rax]\n", w128, sizeof w128);
        asm_ok("cpu raptorlake\naesdecwide256kl [rax]\n", wwide, sizeof wwide);
        asm_ok("cpu alderlake\nencodekey256 eax, ebx\n", wek, sizeof wek);
        asm_ok("cpu tigerlake\nloadiwkey xmm1, xmm2\n", wli, sizeof wli);
    }
    asm_fail_msg("cpu nehalem\nencodekey128 eax, ebx\n", "requires KeyLocker");
    asm_fail_msg("cpu nehalem\naesencwide128kl [rax]\n", "requires KeyLocker");
    asm_fail("encodekey128 rax, rbx\n");
    asm_fail("encodekey128 eax, [rax]\n");
    asm_fail("loadiwkey xmm1, [rax]\n");
    asm_fail("aesenc128kl xmm0, xmm1\n");
    asm_fail("aesencwide128kl xmm0, [rax]\n");
    asm_fail("aesenc128kl xmm16, [rax]\n");
    asm_fail_msg("aesenc128kl xmm0, qword [rax]\n", "48-byte");
    asm_fail_msg("aesencwide256kl qword [rax]\n", "64-byte");

    /* ---------------- TC-217 / ADR-0159：Intel AMX ---------------- */
    {
        static const struct {
            const char   *src;
            unsigned char want[7];
            int           n;
        } cases[] = {
            {"ldtilecfg [rax]\n",
             {0xC4, 0xE2, 0x78, 0x49, 0x00}, 5},
            {"sttilecfg [rax]\n",
             {0xC4, 0xE2, 0x79, 0x49, 0x00}, 5},
            {"tilerelease\n",
             {0xC4, 0xE2, 0x78, 0x49, 0xC0}, 5},
            {"tilezero tmm0\n",
             {0xC4, 0xE2, 0x7B, 0x49, 0xC0}, 5},
            {"tilezero tmm7\n",
             {0xC4, 0xE2, 0x7B, 0x49, 0xF8}, 5},
            {"tileloadd tmm0, [rax+rbx]\n",
             {0xC4, 0xE2, 0x7B, 0x4B, 0x04, 0x18}, 6},
            {"tileloadd tmm0, [rax]\n",
             {0xC4, 0xE2, 0x7B, 0x4B, 0x04, 0x20}, 6},
            {"tileloadd tmm0, [rax+rbx*2]\n",
             {0xC4, 0xE2, 0x7B, 0x4B, 0x04, 0x58}, 6},
            {"tileloadd tmm0, [rax+16]\n",
             {0xC4, 0xE2, 0x7B, 0x4B, 0x44, 0x20, 0x10}, 7},
            {"tileloadd tmm7, [r8+r9]\n",
             {0xC4, 0x82, 0x7B, 0x4B, 0x3C, 0x08}, 6},
            {"tileloaddt1 tmm1, [rcx+rdx]\n",
             {0xC4, 0xE2, 0x79, 0x4B, 0x0C, 0x11}, 6},
            {"tilestored [rsi+rdi], tmm2\n",
             {0xC4, 0xE2, 0x7A, 0x4B, 0x14, 0x3E}, 6},
            {"tdpbssd tmm0, tmm1, tmm2\n",
             {0xC4, 0xE2, 0x6B, 0x5E, 0xC1}, 5},
            {"tdpbsud tmm3, tmm4, tmm5\n",
             {0xC4, 0xE2, 0x52, 0x5E, 0xDC}, 5},
            {"tdpbusd tmm6, tmm7, tmm0\n",
             {0xC4, 0xE2, 0x79, 0x5E, 0xF7}, 5},
            {"tdpbuud tmm1, tmm2, tmm3\n",
             {0xC4, 0xE2, 0x60, 0x5E, 0xCA}, 5},
            {"tdpbf16ps tmm0, tmm1, tmm2\n",
             {0xC4, 0xE2, 0x6A, 0x5C, 0xC1}, 5},
            {"tdpfp16ps tmm3, tmm4, tmm5\n",
             {0xC4, 0xE2, 0x53, 0x5C, 0xDC}, 5},
            {"tdpbf8ps tmm0, tmm1, tmm2\n",
             {0xC4, 0xE5, 0x68, 0xFD, 0xC1}, 5},
            {"tdphf8ps tmm0, tmm1, tmm2\n",
             {0xC4, 0xE5, 0x69, 0xFD, 0xC1}, 5},
            {"tdpbhf8ps tmm0, tmm1, tmm2\n",
             {0xC4, 0xE5, 0x6B, 0xFD, 0xC1}, 5},
            {"tdphbf8ps tmm0, tmm1, tmm2\n",
             {0xC4, 0xE5, 0x6A, 0xFD, 0xC1}, 5},
            {"ttransposed tmm0, tmm1\n",
             {0xC4, 0xE2, 0x7A, 0x5F, 0xC1}, 5},
            {"ttdpbf16ps tmm0, tmm1, tmm2\n",
             {0xC4, 0xE2, 0x6A, 0x6C, 0xC1}, 5},
            {"t2rpntlvwz0 tmm0, [rax+rbx]\n",
             {0xC4, 0xE2, 0x78, 0x6E, 0x04, 0x18}, 6},
            {"t2rpntlvwz0t1 tmm0, [rax+rbx]\n",
             {0xC4, 0xE2, 0x78, 0x6F, 0x04, 0x18}, 6},
            {"t2rpntlvwz1 tmm0, [rax+rbx]\n",
             {0xC4, 0xE2, 0x79, 0x6E, 0x04, 0x18}, 6},
            {"t2rpntlvwz1t1 tmm0, [rax+rbx]\n",
             {0xC4, 0xE2, 0x79, 0x6F, 0x04, 0x18}, 6},
            {"tileloaddrs tmm0, [rax+rbx]\n",
             {0xC4, 0xE2, 0x7B, 0x4A, 0x04, 0x18}, 6},
            {"tileloaddrst1 tmm0, [rax+rbx]\n",
             {0xC4, 0xE2, 0x79, 0x4A, 0x04, 0x18}, 6},
            /* TC-218 / ADR-0160：AMX-COMPLEX 与 AMX-TF32 */
            {"tcmmimfp16ps tmm0, tmm1, tmm2\n",
             {0xC4, 0xE2, 0x69, 0x6C, 0xC1}, 5},
            {"tcmmrlfp16ps tmm0, tmm1, tmm2\n",
             {0xC4, 0xE2, 0x68, 0x6C, 0xC1}, 5},
            {"tmmultf32ps tmm0, tmm1, tmm2\n",
             {0xC4, 0xE2, 0x69, 0x48, 0xC1}, 5},
            {"tcmmimfp16ps tmm7, tmm3, tmm5\n",
             {0xC4, 0xE2, 0x51, 0x6C, 0xFB}, 5},
            {"tcmmrlfp16ps tmm7, tmm3, tmm5\n",
             {0xC4, 0xE2, 0x50, 0x6C, 0xFB}, 5},
            {"tmmultf32ps tmm1, tmm6, tmm7\n",
             {0xC4, 0xE2, 0x41, 0x48, 0xCE}, 5},
            /* TC-219 / ADR-0161：AMX-AVX512（6 助记符 × reg32/imm8） */
            {"tcvtrowd2ps zmm0, tmm1, eax\n",
             {0x62, 0xF2, 0x7E, 0x48, 0x4A, 0xC1}, 6},
            {"tcvtrowd2ps zmm0, tmm1, 3\n",
             {0x62, 0xF3, 0x7E, 0x48, 0x07, 0xC1, 0x03}, 7},
            {"tcvtrowps2bf16h zmm0, tmm1, eax\n",
             {0x62, 0xF2, 0x7F, 0x48, 0x6D, 0xC1}, 6},
            {"tcvtrowps2bf16h zmm0, tmm1, 3\n",
             {0x62, 0xF3, 0x7F, 0x48, 0x07, 0xC1, 0x03}, 7},
            {"tcvtrowps2bf16l zmm0, tmm1, eax\n",
             {0x62, 0xF2, 0x7E, 0x48, 0x6D, 0xC1}, 6},
            {"tcvtrowps2bf16l zmm0, tmm1, 3\n",
             {0x62, 0xF3, 0x7E, 0x48, 0x77, 0xC1, 0x03}, 7},
            {"tcvtrowps2phh zmm0, tmm1, eax\n",
             {0x62, 0xF2, 0x7C, 0x48, 0x6D, 0xC1}, 6},
            {"tcvtrowps2phh zmm0, tmm1, 3\n",
             {0x62, 0xF3, 0x7C, 0x48, 0x07, 0xC1, 0x03}, 7},
            {"tcvtrowps2phl zmm0, tmm1, eax\n",
             {0x62, 0xF2, 0x7D, 0x48, 0x6D, 0xC1}, 6},
            {"tcvtrowps2phl zmm0, tmm1, 3\n",
             {0x62, 0xF3, 0x7F, 0x48, 0x77, 0xC1, 0x03}, 7},
            {"tilemovrow zmm0, tmm1, eax\n",
             {0x62, 0xF2, 0x7D, 0x48, 0x4A, 0xC1}, 6},
            {"tilemovrow zmm0, tmm1, 3\n",
             {0x62, 0xF3, 0x7D, 0x48, 0x07, 0xC1, 0x03}, 7},
            {"tcvtrowd2ps zmm31, tmm7, r13d\n",
             {0x62, 0x62, 0x16, 0x48, 0x4A, 0xFF}, 6},
            {"tcvtrowd2ps zmm31, tmm7, 0x7F\n",
             {0x62, 0x63, 0x7E, 0x48, 0x07, 0xFF, 0x7F}, 7},
            {"tilemovrow zmm31, tmm7, r13d\n",
             {0x62, 0x62, 0x15, 0x48, 0x4A, 0xFF}, 6},
            {"tilemovrow zmm31, tmm7, 0x7F\n",
             {0x62, 0x63, 0x7D, 0x48, 0x07, 0xFF, 0x7F}, 7},
            {"tcvtrowps2bf16h zmm31, tmm7, 0x7F\n",
             {0x62, 0x63, 0x7F, 0x48, 0x07, 0xFF, 0x7F}, 7},
        };
        size_t i;
        for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
            asm_ok(cases[i].src, cases[i].want, cases[i].n);
        }
    }
    {
        const unsigned char wtile[] = {0xC4, 0xE2, 0x6B, 0x5E, 0xC1};
        const unsigned char wload[] = {0xC4, 0xE2, 0x7B, 0x4B, 0x04, 0x18};
        const unsigned char wbf16[] = {0xC4, 0xE2, 0x6A, 0x5C, 0xC1};
        asm_ok("cpu sapphirerapids\ntdpbssd tmm0, tmm1, tmm2\n",
               wtile, sizeof wtile);
        asm_ok("cpu sapphirerapids\ntileloadd tmm0, [rax+rbx]\n",
               wload, sizeof wload);
        /* SPR 公开特性只含 amx-tile/amx-int8/amx-bf16；transpose 等不挂型号。 */
        asm_ok("cpu sapphirerapids\ntdpbf16ps tmm0, tmm1, tmm2\n",
               wbf16, sizeof wbf16);
    }
    asm_fail("tileloadd tmm8, [rax+rbx]\n");
    asm_fail("tileloadd xmm0, [rax+rbx]\n");
    asm_fail("tilezero [rax]\n");
    asm_fail("tileloadd tmm0, tmm1\n");
    asm_fail("tdpbssd tmm0, tmm1\n");
    asm_fail("ldtilecfg xmm0\n");
    asm_fail("bits 32\ntileloadd tmm0, [eax+ebx]\n");
    asm_fail("bits 16\ntilerelease\n");
    asm_fail_msg("cpu nehalem\ntdpbssd tmm0, tmm1, tmm2\n",
                 "requires AMX-INT8");
    asm_fail_msg("cpu sapphirerapids\ntdpfp16ps tmm0, tmm1, tmm2\n",
                 "requires AMX-FP16");
    asm_fail_msg("cpu sapphirerapids\ntdpbf8ps tmm0, tmm1, tmm2\n",
                 "requires AMX-FP8");
    /* TC-218 / ADR-0160：AMX-COMPLEX 与 AMX-TF32 */
    asm_fail("tcmmimfp16ps tmm8, tmm1, tmm2\n");
    asm_fail("tcmmimfp16ps tmm0, tmm1\n");
    asm_fail("tmmultf32ps tmm0, tmm1, [rax]\n");
    asm_fail("tcmmrlfp16ps tmm0, xmm1, tmm2\n");
    asm_fail("bits 32\ntcmmimfp16ps tmm0, tmm1, tmm2\n");
    asm_fail("bits 16\ntmmultf32ps tmm0, tmm1, tmm2\n");
    asm_fail_msg("cpu nehalem\ntcmmimfp16ps tmm0, tmm1, tmm2\n",
                 "requires AMX-COMPLEX");
    asm_fail_msg("cpu sapphirerapids\ntmmultf32ps tmm0, tmm1, tmm2\n",
                 "requires AMX-TF32");
    /* TC-219 / ADR-0161：AMX-AVX512 */
    asm_fail("tcvtrowd2ps tmm0, zmm1, eax\n");
    asm_fail("tcvtrowd2ps zmm0, tmm1\n");
    asm_fail("tcvtrowd2ps zmm0, tmm8, eax\n");
    asm_fail("tcvtrowd2ps zmm0, tmm1, ax\n");
    asm_fail("tilemovrow zmm0, tmm1, 256\n");
    asm_fail("tcvtrowd2ps zmm0{k1}, tmm1, eax\n");
    asm_fail("bits 32\ntcvtrowd2ps zmm0, tmm1, eax\n");
    asm_fail("bits 16\ntilemovrow zmm0, tmm1, 3\n");
    asm_fail_msg("cpu sapphirerapids\ntcvtrowd2ps zmm0, tmm1, eax\n",
                 "requires AMX-AVX512");
    asm_fail_msg("cpu nehalem\ntilemovrow zmm0, tmm1, 3\n",
                 "requires AMX-AVX512");
    /* ---------------- TC-225 / ADR-0165：SHA512 / SM3 / SM4 ---------------- */
    {
        static const struct {
            const char   *src;
            unsigned char want[7];
            int           n;
        } cases[] = {
            {"vsha512msg1 ymm0, xmm1\n",
             {0xC4, 0xE2, 0x7F, 0xCC, 0xC1}, 5},
            {"vsha512msg2 ymm0, ymm1\n",
             {0xC4, 0xE2, 0x7F, 0xCD, 0xC1}, 5},
            {"vsha512rnds2 ymm0, ymm1, xmm2\n",
             {0xC4, 0xE2, 0x77, 0xCB, 0xC2}, 5},
            {"vsm3msg1 xmm0, xmm1, xmm2\n",
             {0xC4, 0xE2, 0x70, 0xDA, 0xC2}, 5},
            {"vsm3msg2 xmm0, xmm1, xmm2\n",
             {0xC4, 0xE2, 0x71, 0xDA, 0xC2}, 5},
            {"vsm3rnds2 xmm0, xmm1, xmm2, 1\n",
             {0xC4, 0xE3, 0x71, 0xDE, 0xC2, 0x01}, 6},
            {"vsm4key4 xmm0, xmm1, xmm2\n",
             {0xC4, 0xE2, 0x72, 0xDA, 0xC2}, 5},
            {"vsm4key4 ymm0, ymm1, ymm2\n",
             {0xC4, 0xE2, 0x76, 0xDA, 0xC2}, 5},
            {"vsm4rnds4 xmm0, xmm1, xmm2\n",
             {0xC4, 0xE2, 0x73, 0xDA, 0xC2}, 5},
            {"vsm4rnds4 ymm0, ymm1, ymm2\n",
             {0xC4, 0xE2, 0x77, 0xDA, 0xC2}, 5},
            {"vsm4key4 zmm0, zmm1, zmm2\n",
             {0x62, 0xF2, 0x76, 0x48, 0xDA, 0xC2}, 6},
            {"vsm4rnds4 zmm0, zmm1, zmm2\n",
             {0x62, 0xF2, 0x77, 0x48, 0xDA, 0xC2}, 6},
            {"vsm4key4 ymm0, ymm1, [rax]\n",
             {0xC4, 0xE2, 0x76, 0xDA, 0x00}, 5},
            {"vsm4key4 xmm0, xmm1, [rax+16]\n",
             {0xC4, 0xE2, 0x72, 0xDA, 0x40, 0x10}, 6},
            {"vsm4rnds4 ymm0, ymm1, [rax+32]\n",
             {0xC4, 0xE2, 0x77, 0xDA, 0x40, 0x20}, 6},
            {"vsha512msg1 ymm8, xmm9\n",
             {0xC4, 0x42, 0x7F, 0xCC, 0xC1}, 5},
            {"vsm3msg1 xmm0, xmm8, xmm15\n",
             {0xC4, 0xC2, 0x38, 0xDA, 0xC7}, 5},
            {"vsm3rnds2 xmm0, xmm1, xmm2, 0xFF\n",
             {0xC4, 0xE3, 0x71, 0xDE, 0xC2, 0xFF}, 6},
        };
        size_t i;
        for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
            asm_ok(cases[i].src, cases[i].want, cases[i].n);
        }
    }
    asm_ok("cpu sha512\nvsha512msg2 ymm0, ymm1\n",
           (const unsigned char *)"\xC4\xE2\x7F\xCD\xC1", 5);
    asm_fail("vsha512msg1 ymm0, [rax]\n");
    asm_fail("vsha512msg2 ymm0, [rax]\n");
    asm_fail("vsha512rnds2 ymm0, ymm1, [rax]\n");
    asm_fail("vsm3msg1 xmm0, xmm1, [rax]\n");
    asm_fail("vsm3msg2 xmm0, xmm1, [rax]\n");
    asm_fail("vsm3rnds2 xmm0, xmm1, xmm2, [rax]\n");
    asm_fail("vsha512msg1 zmm0, zmm1\n");
    asm_fail("vsha512msg2 xmm0, xmm1\n");
    asm_fail("vsha512rnds2 ymm0, ymm1, ymm2\n");
    asm_fail("vsm3msg1 ymm0, ymm1, ymm2\n");
    asm_fail("vsm3rnds2 xmm0, xmm1, xmm2, 0x100\n");
    asm_fail_msg("cpu avx2\nvsha512msg1 ymm0, xmm1\n", "requires SHA512");
    asm_fail_msg("cpu avx2\nvsm3msg1 xmm0, xmm1, xmm2\n", "requires SM3");
    asm_fail_msg("cpu avx2\nvsm4key4 xmm0, xmm1, xmm2\n", "requires SM4");
    /* ---------------- TC-226 / ADR-0166：Intel RAO-INT ---------------- */
    {
        static const struct {
            const char   *src;
            unsigned char want[7];
            int           n;
        } cases[] = {
            {"aadd [rax], rax\n",
             {0x48, 0x0F, 0x38, 0xFC, 0x00}, 5},
            {"aadd [eax], eax\n",
             {0x67, 0x0F, 0x38, 0xFC, 0x00}, 5},
            {"aand [rax], rax\n",
             {0x66, 0x48, 0x0F, 0x38, 0xFC, 0x00}, 6},
            {"aand [eax], eax\n",
             {0x67, 0x66, 0x0F, 0x38, 0xFC, 0x00}, 6},
            {"aor [rax], rax\n",
             {0xF2, 0x48, 0x0F, 0x38, 0xFC, 0x00}, 6},
            {"aor [eax], eax\n",
             {0x67, 0xF2, 0x0F, 0x38, 0xFC, 0x00}, 6},
            {"axor [rax], rax\n",
             {0xF3, 0x48, 0x0F, 0x38, 0xFC, 0x00}, 6},
            {"axor [eax], eax\n",
             {0x67, 0xF3, 0x0F, 0x38, 0xFC, 0x00}, 6},
            {"aadd [rax+8], rbx\n",
             {0x48, 0x0F, 0x38, 0xFC, 0x58, 0x08}, 6},
            {"axor [eax+16], ecx\n",
             {0x67, 0xF3, 0x0F, 0x38, 0xFC, 0x48, 0x10}, 7},
            {"aadd [rax], eax\n",
             {0x0F, 0x38, 0xFC, 0x00}, 4},
            {"aand [rax], eax\n",
             {0x66, 0x0F, 0x38, 0xFC, 0x00}, 5},
        };
        size_t i;
        for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
            asm_ok(cases[i].src, cases[i].want, cases[i].n);
        }
    }
    asm_ok("cpu rao-int\naadd [rax], rax\n",
           (const unsigned char *)"\x48\x0F\x38\xFC\x00", 5);
    asm_fail("aadd eax, ebx\n");
    asm_fail("aand eax, ebx\n");
    asm_fail("aadd [rax], ax\n");
    asm_fail("axor [rax], rax, 1\n");
    asm_fail_msg("cpu avx2\naadd [rax], rax\n", "requires RAO-INT");
    /* ---------------- TC-221 / ADR-0162：ASM86 子集与 ROM 映像 -------- */
    {
        LangAsmOptions ao;
        memset(&ao, 0, sizeof ao);
        ao.asm86 = 1;

        /* 绝对段 + EQU + PROC + 紧凑 ROM：ORG 把代码放到 0E000H，
         * 输出起点 = 0F0000H + 0E000H。 */
        {
            const unsigned char want[] = {0xB8, 0x05, 0x00, 0xC3, 0x41, 0x42};
            asm_ok_opt("ABS0 SEGMENT AT 0\n"
                       "X EQU 5\n"
                       "ABS0 ENDS\n"
                       "CODE SEGMENT AT 0F000H\n"
                       "ORG 0E000H\n"
                       "F0 PROC NEAR\n"
                       "MOV AX,X\n"
                       "RET\n"
                       "F0 ENDP\n"
                       "DB 'AB'\n"
                       "CODE ENDS\n"
                       "END\n",
                       &ao, want, sizeof want);
        }
        /* --rom-size 16：窗口按 16 下取整到 0FE000H，空位填 0xFF。 */
        {
            const unsigned char want[] = {
                0xB8, 0x05, 0x00, 0xC3, 0x41, 0x42, 0xFF, 0xFF,
                0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
            LangAsmOptions ro = ao;
            ro.rom_size = 16;
            asm_ok_opt("ABS0 SEGMENT AT 0\n"
                       "X EQU 5\n"
                       "ABS0 ENDS\n"
                       "CODE SEGMENT AT 0F000H\n"
                       "ORG 0E000H\n"
                       "F0 PROC NEAR\n"
                       "MOV AX,X\n"
                       "RET\n"
                       "F0 ENDP\n"
                       "DB 'AB'\n"
                       "CODE ENDS\n"
                       "END\n",
                       &ro, want, sizeof want);
        }
        /* FAR 过程 RET/RET n、NOT 掩码、TEST reg,mem 交换、LODS 隐式宽度、
         * OFFSET 与跨段 JMP 的远形式。 */
        {
            const unsigned char want[] = {
                0x24, 0xF7,             /* and al, NOT 08H */
                0x84, 0x26, 0x00, 0x00, /* test ah, KB_FLAG_1（交换后 mem,reg） */
                0xAC,                   /* lodsb NEC_STATUS */
                0xBB, 0x01, 0x00,       /* mov bx, OFFSET NEC_STATUS */
                0xCA, 0x02, 0x00,       /* ret 2（FAR 过程 → RETF imm16） */
                0xEA, 0x00, 0x7C, 0x00, 0x00 /* jmp BOOT_LOCN（跨段 EA） */
            };
            asm_ok_opt("ABS0 SEGMENT AT 0\n"
                       "KB_FLAG_1 DB ?\n"
                       "NEC_STATUS DB 2 DUP(?)\n"
                       "ORG 7C00H\n"
                       "BOOT_LOCN LABEL FAR\n"
                       "ABS0 ENDS\n"
                       "CODE SEGMENT AT 0F000H\n"
                       "ORG 0E000H\n"
                       "FPROC PROC FAR\n"
                       "AND AL,NOT 08H\n"
                       "TEST AH,KB_FLAG_1\n"
                       "LODS NEC_STATUS\n"
                       "MOV BX,OFFSET NEC_STATUS\n"
                       "RET 2\n"
                       "FPROC ENDP\n"
                       "JMP BOOT_LOCN\n"
                       "CODE ENDS\n"
                       "END\n",
                       &ao, want, sizeof want);
        }
        /* 段超越裸表达式、XLAT 段前缀、SHORT 分支。 */
        {
            const unsigned char want[] = {0x26, 0xC7, 0x06, 0x02, 0x00, 0x00,
                                          0xF0, 0x2E, 0xD7, 0xEB, 0x01, 0x00};
            asm_ok_opt("ABS0 SEGMENT AT 0\n"
                       "NMI_PTR LABEL WORD\n"
                       "K11 DB ?\n"
                       "ABS0 ENDS\n"
                       "CODE SEGMENT AT 0F000H\n"
                       "ORG 0E000H\n"
                       "MOV ES:NMI_PTR+2,CODE\n"
                       "XLAT CS:K11\n"
                       "JMP SHORT L1\n"
                       "DB 0\n"
                       "L1:\n"
                       "CODE ENDS\n"
                       "END\n",
                       &ao, want, sizeof want);
        }
        /* `--compat asm86` 与 `--syntax asm86` 正交：同一个 `MOV BX,CX`
         * 在纯语法方言下用 tatum 方向（89 CB），兼容编码下用原汇编器
         * 方向（8B D9）。 */
        {
            const unsigned char want_syntax[] = {0x89, 0xCB, 0xC3};
            const unsigned char want_compat[] = {0x8B, 0xD9, 0xC3};
            LangAsmOptions co = ao;
            const char *src = "ABS0 SEGMENT AT 0\n"
                              "ABS0 ENDS\n"
                              "CODE SEGMENT AT 0F000H\n"
                              "ORG 0E000H\n"
                              "MOV BX,CX\n"
                              "RET\n"
                              "CODE ENDS\n"
                              "END\n";
            asm_ok_opt(src, &ao, want_syntax, sizeof want_syntax);
            co.compat_asm86 = 1;
            asm_ok_opt(src, &co, want_compat, sizeof want_compat);
        }
        /* TC-222 / ADR-0162 D3：ASM86 相位布局（仅 --compat asm86）。
         * 同 PROC 段内的前向普通 `JMP` 占 3 字节，第二趟缩成
         * `EB rel8 90`；显式 `SHORT` 仍是 2 字节，不补 `nop`。 */
        {
            LangAsmOptions co = ao;
            co.compat_asm86 = 1;
            /* 同 PROC：EB 02（目标偏移 4 = 跳转起点 + 2 + 2）+ 90。 */
            {
                const unsigned char want[] = {0xEB, 0x02, 0x90, 0x00, 0xC3};
                asm_ok_opt("CODE SEGMENT AT 0F000H\n"
                           "ORG 0E000H\n"
                           "START PROC NEAR\n"
                           "JMP L1\n"
                           "DB 0\n"
                           "L1:\n"
                           "RET\n"
                           "START ENDP\n"
                           "CODE ENDS\n"
                           "END\n",
                           &co, want, sizeof want);
            }
            /* 跨 PROC/ENDP：保持 3 字节近分支 E9 rel16。 */
            {
                const unsigned char want[] = {0xE9, 0x01, 0x00, 0x00, 0xC3};
                asm_ok_opt("CODE SEGMENT AT 0F000H\n"
                           "ORG 0E000H\n"
                           "START PROC NEAR\n"
                           "JMP L1\n"
                           "START ENDP\n"
                           "P2 PROC NEAR\n"
                           "DB 0\n"
                           "L1:\n"
                           "RET\n"
                           "P2 ENDP\n"
                           "CODE ENDS\n"
                           "END\n",
                           &co, want, sizeof want);
            }
            /* 后向普通 `JMP` 直接用短形式，只有 2 字节。 */
            {
                const unsigned char want[] = {0xC3, 0xEB, 0xFD};
                asm_ok_opt("CODE SEGMENT AT 0F000H\n"
                           "ORG 0E000H\n"
                           "START PROC NEAR\n"
                           "L1:\n"
                           "RET\n"
                           "JMP L1\n"
                           "START ENDP\n"
                           "CODE ENDS\n"
                           "END\n",
                           &co, want, sizeof want);
            }
            /* 显式 `JMP SHORT` 前向：2 字节，不补相位 `nop`。 */
            {
                const unsigned char want[] = {0xEB, 0x01, 0x00, 0xC3};
                asm_ok_opt("CODE SEGMENT AT 0F000H\n"
                           "ORG 0E000H\n"
                           "START PROC NEAR\n"
                           "JMP SHORT L1\n"
                           "DB 0\n"
                           "L1:\n"
                           "RET\n"
                           "START ENDP\n"
                           "CODE ENDS\n"
                           "END\n",
                           &co, want, sizeof want);
            }
            /* 逻辑组不用符号扩展的 83：`AND DX,0EH` → `81 E2 0E 00`。 */
            {
                const unsigned char want[] = {0x81, 0xE2, 0x0E, 0x00};
                asm_ok_opt("CODE SEGMENT AT 0F000H\n"
                           "ORG 0E000H\n"
                           "AND DX,0EH\n"
                           "CODE ENDS\n"
                           "END\n",
                           &co, want, sizeof want);
            }
            /* AX 目的优先累加器短形：`CMP AX,20H` → `3D 20 00`。 */
            {
                const unsigned char want[] = {0x3D, 0x20, 0x00};
                asm_ok_opt("CODE SEGMENT AT 0F000H\n"
                           "ORG 0E000H\n"
                           "CMP AX,20H\n"
                           "CODE ENDS\n"
                           "END\n",
                           &co, want, sizeof want);
            }
            /* 两寄存器的对称形式没有「首操作数在 reg」变体时，把第一个
             * 寄存器编进 ModRM.reg：`TEST AX,CX` → `85 C1`。 */
            {
                const unsigned char want[] = {0x85, 0xC1};
                asm_ok_opt("CODE SEGMENT AT 0F000H\n"
                           "ORG 0E000H\n"
                           "TEST AX,CX\n"
                           "CODE ENDS\n"
                           "END\n",
                           &co, want, sizeof want);
            }
            /* 裸数据符号的 `符号+常量` 是内存操作数：
             * `MOV AL,NEC_STATUS+3` → `A0 03 00`（MOFFS 直址）。 */
            {
                const unsigned char want[] = {0x00, 0x00, 0x00, 0x00, 0x00,
                                              0x00, 0xA0, 0x03, 0xE0};
                asm_ok_opt("CODE SEGMENT AT 0F000H\n"
                           "ORG 0E000H\n"
                           "NEC_STATUS DB 0,0,0,0,0,0\n"
                           "MOV AL,NEC_STATUS+3\n"
                           "CODE ENDS\n"
                           "END\n",
                           &co, want, sizeof want);
            }
            /* 前向 `Jcc` 之后的 `MOV reg,OFFSET <同目标>` 多补一个 `nop`
             * （原 ROM 的 0xDAB 处）：L1 在偏移 0xE006。 */
            {
                const unsigned char want[] = {0x72, 0x04, 0xBE, 0x06,
                                              0xE0, 0x90, 0xC3};
                asm_ok_opt("CODE SEGMENT AT 0F000H\n"
                           "ORG 0E000H\n"
                           "START PROC NEAR\n"
                           "JC L1\n"
                           "MOV SI,OFFSET L1\n"
                           "L1:\n"
                           "RET\n"
                           "START ENDP\n"
                           "CODE ENDS\n"
                           "END\n",
                           &co, want, sizeof want);
            }
            /* 没有前向 `Jcc` 时，前向 `OFFSET` 不补 `nop`。 */
            {
                const unsigned char want[] = {0xB8, 0x03, 0xE0, 0xC3};
                asm_ok_opt("CODE SEGMENT AT 0F000H\n"
                           "ORG 0E000H\n"
                           "MOV AX,OFFSET L1\n"
                           "L1:\n"
                           "RET\n"
                           "CODE ENDS\n"
                           "END\n",
                           &co, want, sizeof want);
            }
        }
        /* TC-223 / ADR-0163：同段 `LABEL FAR` 的直接分支发远形式 EA/9A；
         * NEAR 标签仍按普通分支（此处回跳用短形式 EB）。 */
        {
            const unsigned char want[] = {0xC3, 0xEA, 0x00, 0xE0, 0x00, 0xF0};
            asm_ok_opt("CODE SEGMENT AT 0F000H\n"
                       "ORG 0E000H\n"
                       "RESET LABEL FAR\n"
                       "RET\n"
                       "JMP RESET\n"
                       "CODE ENDS\n"
                       "END\n",
                       &ao, want, sizeof want);
        }
        {
            const unsigned char want[] = {0xC3, 0x9A, 0x00, 0xE0, 0x00, 0xF0};
            asm_ok_opt("CODE SEGMENT AT 0F000H\n"
                       "ORG 0E000H\n"
                       "RESET LABEL FAR\n"
                       "RET\n"
                       "CALL RESET\n"
                       "CODE ENDS\n"
                       "END\n",
                       &ao, want, sizeof want);
        }
        {
            const unsigned char want[] = {0xC3, 0xEB, 0xFD};
            asm_ok_opt("CODE SEGMENT AT 0F000H\n"
                       "ORG 0E000H\n"
                       "L1 LABEL NEAR\n"
                       "RET\n"
                       "JMP L1\n"
                       "CODE ENDS\n"
                       "END\n",
                       &ao, want, sizeof want);
        }
        /* ASM86 省略与默认段相同的 DS 超越；ES 超越保留。 */
        {
            const unsigned char want[] = {0x02, 0x07, 0x26, 0x02, 0x07};
            asm_ok_opt("CODE SEGMENT AT 0F000H\n"
                       "ORG 0E000H\n"
                       "ADD AL,DS:[BX]\n"
                       "ADD AL,ES:[BX]\n"
                       "CODE ENDS\n"
                       "END\n",
                       &ao, want, sizeof want);
        }
        /* TC-223：V2（compat 2）把已知符号的 16 位寻址位移压成 disp8；
         * V1（compat 1）保持 disp16；前向符号两版都用 disp16。 */
        {
            const char *src = "DATA SEGMENT AT 40H\n"
                              "RS232_BASE DW 4 DUP(?)\n"
                              "PRINTER_BASE DW 4 DUP(?)\n"
                              "DATA ENDS\n"
                              "CODE SEGMENT AT 0F000H\n"
                              "ORG 0E000H\n"
                              "MOV PRINTER_BASE[SI],DX\n"
                              "CODE ENDS\n"
                              "END\n";
            const unsigned char v1[] = {0x89, 0x94, 0x08, 0x00};
            const unsigned char v2[] = {0x89, 0x54, 0x08};
            LangAsmOptions o1 = ao, o2 = ao;
            o1.compat_asm86 = 1;
            o2.compat_asm86 = 2;
            asm_ok_opt(src, &o1, v1, sizeof v1);
            asm_ok_opt(src, &o2, v2, sizeof v2);
        }
        /* SEGMENT 缺少 AT 报 AS261。 */
        asm_fail_msg_opt("C1 SEGMENT\nC1 ENDS\n", &ao,
                         "SEGMENT requires 'AT");
    }

    /* TC-228 / ADR-0168：空数据声明、空 org 与独立 o16/o32 前缀。
     * 期望字节全部取自 NASM 3.02 -f bin 实测（temp/probe-pseudo.txt）。 */
    {
        static const unsigned char one[] = {0x01};
        static const unsigned char p66[] = {0x66};
        static const unsigned char p6666[] = {0x66, 0x66};
        static const unsigned char mov_eax_1[] = {
            0x66, 0xB8, 0x01, 0x00, 0x00, 0x00};

        /* 8 条空 Dx 声明：成功、0 字节。 */
        asm_ok("db\n", NULL, 0);
        asm_ok("dw\n", NULL, 0);
        asm_ok("dd\n", NULL, 0);
        asm_ok("dq\n", NULL, 0);
        asm_ok("dt\n", NULL, 0);
        asm_ok("do\n", NULL, 0);
        asm_ok("dy\n", NULL, 0);
        asm_ok("dz\n", NULL, 0);

        /* 空 org：不改变 origin、不受首条语句约束。 */
        asm_ok("org\n", NULL, 0);
        asm_ok("db 1\norg\n", one, sizeof one);

        /* 独立前缀：按「请求宽度 != 模式默认」发 66。 */
        asm_ok("o16\n", p66, sizeof p66);
        asm_ok("o32\n", NULL, 0);
        asm_ok("bits 32\no16\n", p66, sizeof p66);
        asm_ok("bits 32\no32\n", NULL, 0);
        asm_ok("bits 16\no16\n", NULL, 0);
        asm_ok("bits 16\no32\n", p66, sizeof p66);
        asm_ok("o16\no16\n", p6666, sizeof p6666);
        /* 不持久：66 只属前缀行，下一行按原宽度编。 */
        asm_ok("o16\nmov eax, 1\n", mov_eax_1, sizeof mov_eax_1);

        /* 负例：宽数据只收空写法；同行多前缀仍拒。 */
        asm_fail("dt 1\n");
        asm_fail("do 1\n");
        asm_fail("o16 o32\n");
        /* 既有字节守卫。 */
        asm_ok("db 1\n", one, sizeof one);
    }

    /* ---------------- TC-229 / ADR-0169：未来 ISA 三条 ---------------- */
    {
        /* 字节全部取自 NASM 3.02 -f bin 实测（temp/probe-apx/g*.asm）。 */
        const unsigned char urdmsr_ab[] = {0xF2, 0x0F, 0x38, 0xF8, 0xD8};
        const unsigned char urdmsr_ba[] = {0xF2, 0x0F, 0x38, 0xF8, 0xC3};
        const unsigned char uwrmsr_ab[] = {0xF3, 0x0F, 0x38, 0xF8, 0xC3};
        const unsigned char uwrmsr_ba[] = {0xF3, 0x0F, 0x38, 0xF8, 0xD8};
        const unsigned char vbitrev_x[] = {0x62, 0xF6, 0x7C, 0x08, 0x81, 0xC1};
        const unsigned char vbitrev_y[] = {0x62, 0xF6, 0x7C, 0x28, 0x81, 0xC1};
        const unsigned char vbitrev_z[] = {0x62, 0xF6, 0x7C, 0x48, 0x81, 0xC1};
        const unsigned char vbitrev_kz[] = {0x62, 0xF6, 0x7C, 0x89, 0x81, 0xC1};
        const unsigned char vbitrev_dx[] = {0x62, 0xF6, 0x7C, 0x08, 0x81, 0x40, 0x08};
        const unsigned char vbitrev_dy[] = {0x62, 0xF6, 0x7C, 0x28, 0x81, 0x40, 0x04};
        const unsigned char vbitrev_dz[] = {0x62, 0xF6, 0x7C, 0x48, 0x81, 0x40, 0x02};

        /* /s 与 /r 方向相反，只差 F2/F3。 */
        asm_ok("urdmsr rax, rbx\n", urdmsr_ab, sizeof urdmsr_ab);
        asm_ok("urdmsr rbx, rax\n", urdmsr_ba, sizeof urdmsr_ba);
        asm_ok("uwrmsr rax, rbx\n", uwrmsr_ab, sizeof uwrmsr_ab);
        asm_ok("uwrmsr rbx, rax\n", uwrmsr_ba, sizeof uwrmsr_ba);
        /* vzx 三档 + 掩码 + disp8 元组。 */
        asm_ok("vbitrev xmm0, xmm1\n", vbitrev_x, sizeof vbitrev_x);
        asm_ok("vbitrev ymm0, ymm1\n", vbitrev_y, sizeof vbitrev_y);
        asm_ok("vbitrev zmm0, zmm1\n", vbitrev_z, sizeof vbitrev_z);
        asm_ok("vbitrev xmm0{k1}{z}, xmm1\n", vbitrev_kz, sizeof vbitrev_kz);
        asm_ok("vbitrev xmm0, [rax+128]\n", vbitrev_dx, sizeof vbitrev_dx);
        asm_ok("vbitrev ymm0, [rax+128]\n", vbitrev_dy, sizeof vbitrev_dy);
        asm_ok("vbitrev zmm0, [rax+128]\n", vbitrev_dz, sizeof vbitrev_dz);
        /* 显式 cpu 门控（源码 cpu 伪指令）。 */
        asm_ok("cpu avx512bmm\nvbitrev xmm0, xmm1\n",
               vbitrev_x, sizeof vbitrev_x);
        /* TC-290 / ADR-0205：imm 在前由 ILEAD 支持，不再是负例。 */
        {
            const unsigned char uwrmsr_imm1[] = {
                0xC4, 0xE7, 0x7A, 0xF8, 0xC0, 0x01, 0x00, 0x00, 0x00
            };
            asm_ok("uwrmsr 1, rax\n", uwrmsr_imm1, sizeof uwrmsr_imm1);
        }
        /* 负例：内存操作数 / 错误宽度。 */
        asm_fail("urdmsr rax, [rbx]\n");
        asm_fail("uwrmsr [rax], rbx\n");
        asm_fail("urdmsr eax, ebx\n");
        asm_fail("vbitrev xmm0, 1\n");
    }

    /* ---------------- TC-230 / ADR-0170：APX EVEX map4 四条 ---------------- */
    {
        /* NASM 3.02 -f bin 实测（temp/probe_apx_push.py）。 */
        const unsigned char push2_ab[] = {0x62, 0xF4, 0x7C, 0x18, 0xFF, 0xF3};
        const unsigned char push2_ba[] = {0x62, 0xF4, 0x64, 0x18, 0xFF, 0xF0};
        const unsigned char push2_89[] = {0x62, 0xD4, 0x3C, 0x18, 0xFF, 0xF1};
        const unsigned char push2p_ab[] = {0x62, 0xF4, 0xFC, 0x18, 0xFF, 0xF3};
        const unsigned char pop2_ab[] = {0x62, 0xF4, 0x7C, 0x18, 0x8F, 0xC3};
        const unsigned char pop2_ba[] = {0x62, 0xF4, 0x64, 0x18, 0x8F, 0xC0};
        const unsigned char pop2p_ab[] = {0x62, 0xF4, 0xFC, 0x18, 0x8F, 0xC3};

        /* NDD：vvvv 取首操作数，ModRM.rm 取次操作数；W 位区分 p 后缀。 */
        asm_ok("push2 rax, rbx\n", push2_ab, sizeof push2_ab);
        asm_ok("push2 rbx, rax\n", push2_ba, sizeof push2_ba);
        asm_ok("push2 r8, r9\n", push2_89, sizeof push2_89);
        asm_ok("push2p rax, rbx\n", push2p_ab, sizeof push2p_ab);
        asm_ok("pop2 rax, rbx\n", pop2_ab, sizeof pop2_ab);
        asm_ok("pop2 rbx, rax\n", pop2_ba, sizeof pop2_ba);
        asm_ok("pop2p rax, rbx\n", pop2p_ab, sizeof pop2p_ab);
        asm_ok("cpu apx\npush2 rax, rbx\n", push2_ab, sizeof push2_ab);

        /* 负例：内存/立即数/单操作数/错误宽度/非 64 位模式；REX2 两条留白。 */
        asm_fail("push2 rax, [rbx]\n");
        asm_fail("push2 rax, 1\n");
        asm_fail("push2 rax\n");
        asm_fail("push2 eax, ebx\n");
        asm_fail("push2 ax, bx\n");
        asm_fail("bits 32\npush2 rax, rbx\n");
        /* BUG-049 / TC-234：APX 的 EVEX.aaa[1:0] 必须为 0、aaa[2] 是 NF 而
         * 不是掩码，四个形式都不收 {k}/{z}（NASM 报 mask not permitted）。 */
        asm_fail("push2 rax{k5}, rbx\n");
        asm_fail("push2 rax{k5}{z}, rbx\n");
        asm_fail("push2p rax{k1}, rbx\n");
        asm_fail("pop2 rax{k3}, rbx\n");
        asm_fail("pop2p rax{k1}, rbx\n");
    }

    /* ---------------- TC-235 / ADR-0174：APX add 与 {evex}/{nf} ---------------- */
    {
        /* NASM 3.02 -f bin 实测（temp/probe_apx_add.py）。P2 的 bit4 是 ND、
         * bit2 是 NF、bit1:0 必须为 0：`08` = ND0/NF0、`0c` = ND0/NF1。 */
        const unsigned char add_r64[] = {0x62, 0xF4, 0xFC, 0x08, 0x03, 0xC3};
        const unsigned char add_nf64[] = {0x62, 0xF4, 0xFC, 0x0C, 0x03, 0xC3};
        const unsigned char add_r32[] = {0x62, 0xF4, 0x7C, 0x08, 0x03, 0xC3};
        const unsigned char add_r16[] = {0x62, 0xF4, 0x7D, 0x08, 0x03, 0xC3};
        const unsigned char add_r8[]  = {0x62, 0xF4, 0x7C, 0x08, 0x02, 0xC3};
        const unsigned char add_ld[]  = {0x62, 0xF4, 0xFC, 0x08, 0x03, 0x03};
        const unsigned char add_st[]  = {0x62, 0xF4, 0xFC, 0x08, 0x01, 0x03};
        const unsigned char add_leg[] = {0x48, 0x01, 0xD8};

        asm_ok("add {evex} rax, rbx\n", add_r64, sizeof add_r64);
        asm_ok("add {nf} rax, rbx\n", add_nf64, sizeof add_nf64);
        asm_ok("{nf} add rax, rbx\n", add_nf64, sizeof add_nf64);
        asm_ok("add {evex} {nf} rax, rbx\n", add_nf64, sizeof add_nf64);
        asm_ok("add {evex} eax, ebx\n", add_r32, sizeof add_r32);
        asm_ok("add {evex} ax, bx\n", add_r16, sizeof add_r16);
        asm_ok("add {evex} al, bl\n", add_r8, sizeof add_r8);
        asm_ok("add {evex} rax, [rbx]\n", add_ld, sizeof add_ld);
        asm_ok("add {evex} [rbx], rax\n", add_st, sizeof add_st);
        /* 隐式匹配必须让给传统行：两条 APX 形式与 `add gprW,gprmW` 同签名，
         * 不写装饰符时字节不能变。 */
        asm_ok("add rax, rbx\n", add_leg, sizeof add_leg);

        /* 负例：`{nf}` 只落在 NFOK 形式上；`{evex}` 只落在有 EVEX 形式的
         * 助记符上；两操作数 APX 形式不收三操作数；32 位模式没有 APX。 */
        asm_fail("adc {evex} {nf} rax, rbx\n");
        asm_fail("push2 {nf} rax, rbx\n");
        asm_fail("lea {evex} rax, rbx\n");
        asm_fail("db {evex} 1\n");
        asm_fail("add {evex} ax, ebx\n");
        /* 三操作数的 `{nf}`/`{evex}` 组合自 TC-236 起成立，负例移到那里。 */
        asm_fail("bits 32\nadd {evex} eax, ebx\n");
    }

    /* ---------------- TC-236 / ADR-0175：APX 三操作数 ND ---------------- */
    {
        /* NASM 3.02 -f bin 实测（temp/probe_apx_nd.py）。P2 = 0x18 → ND=1、
         * aaa = 000；`{nf}` 版 P2 = 0x1c（只多 bit2）。位置：vvvv = op0，
         * NDD3 时 reg = op1、rm = op2；NDM 时 rm = op1、reg = op2。 */
        const unsigned char nd64[]      = {0x62, 0xF4, 0xFC, 0x18, 0x03, 0xD9};
        const unsigned char nd64_nf[]   = {0x62, 0xF4, 0xFC, 0x1C, 0x03, 0xD9};
        const unsigned char nd32[]      = {0x62, 0xF4, 0x7C, 0x18, 0x03, 0xD9};
        const unsigned char nd16[]      = {0x62, 0xF4, 0x7D, 0x18, 0x03, 0xD9};
        const unsigned char nd8[]       = {0x62, 0xF4, 0x7C, 0x18, 0x02, 0xD9};
        const unsigned char nd8_nf[]    = {0x62, 0xF4, 0x7C, 0x1C, 0x02, 0xD9};
        const unsigned char nd_ld[]     = {0x62, 0xF4, 0xFC, 0x18, 0x03, 0x19};
        const unsigned char nd_disp[]   = {0x62, 0xF4, 0xFC, 0x18, 0x03, 0x59,
                                           0x08};
        const unsigned char nd_mem[]    = {0x62, 0xF4, 0xFC, 0x18, 0x01, 0x0B};
        const unsigned char nd_mem_nf[] = {0x62, 0xF4, 0xFC, 0x1C, 0x01, 0x0B};
        const unsigned char nd_mem8[]   = {0x62, 0xF4, 0x7C, 0x18, 0x00, 0x0B};
        const unsigned char add_leg[]   = {0x48, 0x01, 0xD8};

        asm_ok("add rax, rbx, rcx\n", nd64, sizeof nd64);
        asm_ok("add {evex} rax, rbx, rcx\n", nd64, sizeof nd64);
        asm_ok("add {nf} rax, rbx, rcx\n", nd64_nf, sizeof nd64_nf);
        asm_ok("add eax, ebx, ecx\n", nd32, sizeof nd32);
        asm_ok("add ax, bx, cx\n", nd16, sizeof nd16);
        asm_ok("add al, bl, cl\n", nd8, sizeof nd8);
        asm_ok("add {nf} al, bl, cl\n", nd8_nf, sizeof nd8_nf);
        asm_ok("add rax, rbx, [rcx]\n", nd_ld, sizeof nd_ld);
        asm_ok("add rax, rbx, [rcx+8]\n", nd_disp, sizeof nd_disp);
        asm_ok("add rax, rbx, qword [rcx+8]\n", nd_disp, sizeof nd_disp);
        asm_ok("add rax, [rbx], rcx\n", nd_mem, sizeof nd_mem);
        asm_ok("add rax, qword [rbx], rcx\n", nd_mem, sizeof nd_mem);
        asm_ok("add {nf} rax, [rbx], rcx\n", nd_mem_nf, sizeof nd_mem_nf);
        asm_ok("add al, [rbx], cl\n", nd_mem8, sizeof nd_mem8);

        /* NOOPT 守卫（ADR-0175 D5）：三操作数形式存在之后，两操作数的
         * `add rax, rbx` 仍必须走传统编码。nasm 方言尤其要守——那里的
         * 「可省略操作数」规则会把两操作数补成三个、静默发 APX 字节。 */
        asm_ok("add rax, rbx\n", add_leg, sizeof add_leg);
        {
            LangAsmOptions nopt;
            memset(&nopt, 0, sizeof nopt);
            nopt.nasm = 1;
            asm_ok_opt("add rax, rbx\n", &nopt, add_leg, sizeof add_leg);
            asm_ok_opt("add rax, rbx, rcx\n", &nopt, nd64, sizeof nd64);
        }

        /* 负例：目的恒为寄存器；三操作数宽度必须同档；立即数形状见 TC-237。 */
        asm_fail("add [rax], rbx, rcx\n");
        asm_fail("add rax, rbx, ecx\n");
        asm_fail("add rax, ebx, rcx\n");
        asm_fail("add rax, rbx, rcx, rdx\n");
        asm_fail("bits 32\nadd eax, ebx, ecx\n");
    }

    /* ---------------- TC-237 / ADR-0176：APX add 立即数形状 ---------------- */
    {
        /* NASM 3.02 -f bin 实测（temp/probe_apx_imm.py /
         * temp/probe_apx_imm2.py）。两操作数：b=0（P2=0x08）、vvvv 保留、
         * reg=/0、rm=dest；三操作数：b=1（P2=0x18）、vvvv=op0、reg=/0、
         * rm=op1。{nf} 只改 aaa bit2。 */
        const unsigned char e_rax_ib[]   = {0x62, 0xF4, 0xFC, 0x08, 0x83, 0xC0,
                                            0x01};
        const unsigned char e_rax_nf[]   = {0x62, 0xF4, 0xFC, 0x0C, 0x83, 0xC0,
                                            0x01};
        const unsigned char e_rax_7f[]   = {0x62, 0xF4, 0xFC, 0x08, 0x83, 0xC0,
                                            0x7F};
        const unsigned char e_rax_80[]   = {0x62, 0xF4, 0xFC, 0x08, 0x81, 0xC0,
                                            0x80, 0x00, 0x00, 0x00};
        const unsigned char e_rax_neg1[] = {0x62, 0xF4, 0xFC, 0x08, 0x83, 0xC0,
                                            0xFF};
        const unsigned char e_ax_ff[]    = {0x62, 0xF4, 0x7D, 0x08, 0x81, 0xC0,
                                            0xFF, 0x00};
        const unsigned char e_ax_iz[]    = {0x62, 0xF4, 0x7D, 0x08, 0x81, 0xC0,
                                            0x34, 0x12};
        const unsigned char e_al_ib[]    = {0x62, 0xF4, 0x7C, 0x08, 0x80, 0xC0,
                                            0x01};
        const unsigned char e_m64[]      = {0x62, 0xF4, 0xFC, 0x08, 0x83, 0x00,
                                            0x01};
        const unsigned char e_m16[]      = {0x62, 0xF4, 0x7D, 0x08, 0x83, 0x00,
                                            0x01};
        const unsigned char nd_imm64[]   = {0x62, 0xF4, 0xFC, 0x18, 0x83, 0xC3,
                                            0x01};
        const unsigned char nd_imm64nf[] = {0x62, 0xF4, 0xFC, 0x1C, 0x83, 0xC3,
                                            0x01};
        const unsigned char nd_imm32[]   = {0x62, 0xF4, 0x7C, 0x18, 0x83, 0xC3,
                                            0x01};
        const unsigned char nd_imm16[]   = {0x62, 0xF4, 0x7D, 0x18, 0x83, 0xC3,
                                            0x01};
        const unsigned char nd_imm8[]    = {0x62, 0xF4, 0x7C, 0x18, 0x80, 0xC3,
                                            0x12};
        const unsigned char nd_iz64[]    = {0x62, 0xF4, 0xFC, 0x18, 0x81, 0xC3,
                                            0x78, 0x56, 0x34, 0x12};
        const unsigned char nd_iz16[]    = {0x62, 0xF4, 0x7D, 0x18, 0x81, 0xC3,
                                            0x34, 0x12};
        const unsigned char nd_iz16s[]   = {0x62, 0xF4, 0x7D, 0x18, 0x81, 0xC3,
                                            0x7F, 0x00};
        const unsigned char nd_mem[]     = {0x62, 0xF4, 0xFC, 0x18, 0x83, 0x03,
                                            0x01};
        const unsigned char nd_mem16[]   = {0x62, 0xF4, 0x7D, 0x18, 0x83, 0x03,
                                            0x01};
        const unsigned char nd_nf_iz[]   = {0x62, 0xF4, 0xFC, 0x1C, 0x81, 0xC3,
                                            0x34, 0x12, 0x00, 0x00};
        const unsigned char nd_neg1[]    = {0x62, 0xF4, 0xFC, 0x18, 0x83, 0xC3,
                                            0xFF};
        const unsigned char add_leg[]    = {0x48, 0x83, 0xC0, 0x01};

        /* 两操作数 {evex}/{nf}：SEL 让不带装饰符的传统行优先。 */
        asm_ok("add {evex} rax, 1\n", e_rax_ib, sizeof e_rax_ib);
        asm_ok("add {nf} rax, 1\n", e_rax_nf, sizeof e_rax_nf);
        asm_ok("add {evex} {nf} rax, 1\n", e_rax_nf, sizeof e_rax_nf);
        asm_ok("add {evex} rax, 0x7f\n", e_rax_7f, sizeof e_rax_7f);
        asm_ok("add {evex} rax, 0x80\n", e_rax_80, sizeof e_rax_80);
        asm_ok("add {evex} rax, -1\n", e_rax_neg1, sizeof e_rax_neg1);
        asm_ok("add {evex} ax, 0xff\n", e_ax_ff, sizeof e_ax_ff);
        asm_ok("add {evex} ax, 0x1234\n", e_ax_iz, sizeof e_ax_iz);
        asm_ok("add {evex} al, 1\n", e_al_ib, sizeof e_al_ib);
        asm_ok("add {evex} qword [rax], 1\n", e_m64, sizeof e_m64);
        asm_ok("add {evex} word [rax], 1\n", e_m16, sizeof e_m16);
        asm_ok("add {nf} rax, 0x1234\n",
               (const unsigned char[]){0x62, 0xF4, 0xFC, 0x0C, 0x81, 0xC0,
                                       0x34, 0x12, 0x00, 0x00}, 10);

        /* 三操作数 ND 立即数：role=2 + /0，NOOPT 保护 `add rax, 1`。 */
        asm_ok("add rax, rbx, 1\n", nd_imm64, sizeof nd_imm64);
        asm_ok("add {evex} rax, rbx, 1\n", nd_imm64, sizeof nd_imm64);
        asm_ok("add {nf} rax, rbx, 1\n", nd_imm64nf, sizeof nd_imm64nf);
        asm_ok("add eax, ebx, 1\n", nd_imm32, sizeof nd_imm32);
        asm_ok("add ax, bx, 1\n", nd_imm16, sizeof nd_imm16);
        asm_ok("add al, bl, 0x12\n", nd_imm8, sizeof nd_imm8);
        asm_ok("add rax, rbx, 0x12345678\n", nd_iz64, sizeof nd_iz64);
        asm_ok("add ax, bx, 0x1234\n", nd_iz16, sizeof nd_iz16);
        asm_ok("add ax, bx, strict word 0x7f\n", nd_iz16s, sizeof nd_iz16s);
        asm_ok("add rax, [rbx], 1\n", nd_mem, sizeof nd_mem);
        asm_ok("add ax, word [rbx], 1\n", nd_mem16, sizeof nd_mem16);
        asm_ok("add {nf} rax, rbx, 0x1234\n", nd_nf_iz, sizeof nd_nf_iz);
        asm_ok("add rax, rbx, -1\n", nd_neg1, sizeof nd_neg1);

        /* 回归：传统两操作数 / 累加器编码不得被 SEL 或 NOOPT 抢走。 */
        asm_ok("add rax, 1\n", add_leg, sizeof add_leg);
        asm_ok("add rax, rbx\n",
               (const unsigned char[]){0x48, 0x01, 0xD8}, 3);
        {
            LangAsmOptions nopt;
            memset(&nopt, 0, sizeof nopt);
            nopt.nasm = 1;
            asm_ok_opt("add rax, 1\n", &nopt, add_leg, sizeof add_leg);
            asm_ok_opt("add rax, rbx\n", &nopt,
                       (const unsigned char[]){0x48, 0x01, 0xD8}, 3);
            asm_ok_opt("add rax, rbx, 1\n", &nopt, nd_imm64,
                       sizeof nd_imm64);
            asm_ok_opt("add al, bl, 0x12\n", &nopt, nd_imm8,
                       sizeof nd_imm8);
        }

        /* 负例：裸内存缺宽度；值域/符号扩展；64 位模式；目的恒为寄存器。 */
        asm_fail("add {evex} [rax], 1\n");
        asm_fail("add al, bl, 0x100\n");
        asm_fail("add ax, bx, 0x10000\n");
        asm_fail("add eax, ebx, 0x100000000\n");
        asm_fail("add {evex} rax, 0xFFFFFFFF\n");
        asm_fail("add rax, rbx, 0x123456789\n");
        asm_fail("add [rax], rbx, 1\n");
        asm_fail("add rax, rbx, ecx\n");
        asm_fail("bits 32\nadd eax, ebx, 1\n");
        asm_fail("add {evex} ax, strict dword 0x7f\n");
    }

    /* ---------------- TC-231 / ADR-0171：APX REX2 pushp/popp 两条 ---------------- */
    {
        /* NASM 3.02 -f bin 实测（temp/probe_rex2.py）：payload = 08|reg[3]，
         * 操作码 = 50|58 + reg[2:0]。 */
        const unsigned char pushp_rax[] = {0xD5, 0x08, 0x50};
        const unsigned char pushp_rbx[] = {0xD5, 0x08, 0x53};
        const unsigned char pushp_r8[]  = {0xD5, 0x09, 0x50};
        const unsigned char pushp_r15[] = {0xD5, 0x09, 0x57};
        const unsigned char popp_rax[]  = {0xD5, 0x08, 0x58};
        const unsigned char popp_r15[]  = {0xD5, 0x09, 0x5F};

        asm_ok("pushp rax\n", pushp_rax, sizeof pushp_rax);
        asm_ok("pushp rbx\n", pushp_rbx, sizeof pushp_rbx);
        asm_ok("pushp r8\n", pushp_r8, sizeof pushp_r8);
        asm_ok("pushp r15\n", pushp_r15, sizeof pushp_r15);
        asm_ok("popp rax\n", popp_rax, sizeof popp_rax);
        asm_ok("popp r15\n", popp_r15, sizeof popp_r15);
        asm_ok("cpu apx\npushp rax\n", pushp_rax, sizeof pushp_rax);
        asm_ok("cpu x86-64\ncpu apx\npopp r15\n", popp_r15, sizeof popp_r15);

        /* 负例：非 64 位模式、错误宽度、内存/立即数/零或双操作数、缺门控。 */
        asm_fail("bits 32\npushp rax\n");
        asm_fail("pushp eax\n");
        asm_fail("pushp ax\n");
        asm_fail("pushp [rax]\n");
        asm_fail("pushp 1\n");
        asm_fail("pushp\n");
        /* TC-290 / ADR-0204：两操作数 ND 别名现在与 push2p/pop2p 同字节。 */
        {
            const unsigned char pushp_nd[] = {
                0x62, 0xF4, 0xFC, 0x18, 0xFF, 0xF3
            };
            const unsigned char popp_nd[] = {
                0x62, 0xF4, 0xFC, 0x18, 0x8F, 0xC3
            };
            asm_ok("pushp rax, rbx\n", pushp_nd, sizeof pushp_nd);
            asm_ok("popp rax, rbx\n", popp_nd, sizeof popp_nd);
        }
        asm_fail("cpu x86-64\npushp rax\n");
    }

    /* ---------------- TC-232 / ADR-0172：APX EGPR R16–R31 ---------------- */
    {
        /* NASM 3.02 -f bin 实测（temp/probe_apx_egpr.py）。 */
        const unsigned char push2_16_17[] = {0x62, 0xFC, 0x7C, 0x10, 0xFF, 0xF1};
        const unsigned char push2_31_31[] = {0x62, 0xDC, 0x04, 0x10, 0xFF, 0xF7};
        const unsigned char push2_rax_16[] = {0x62, 0xFC, 0x7C, 0x18, 0xFF, 0xF0};
        const unsigned char push2_16_rax[] = {0x62, 0xF4, 0x7C, 0x10, 0xFF, 0xF0};
        const unsigned char push2p_16_17[] = {0x62, 0xFC, 0xFC, 0x10, 0xFF, 0xF1};
        const unsigned char pop2_16_17[]  = {0x62, 0xFC, 0x7C, 0x10, 0x8F, 0xC1};
        const unsigned char pop2p_16_17[] = {0x62, 0xFC, 0xFC, 0x10, 0x8F, 0xC1};
        const unsigned char pushp_16[] = {0xD5, 0x18, 0x50};
        const unsigned char pushp_31[] = {0xD5, 0x19, 0x57};
        const unsigned char popp_16[]  = {0xD5, 0x18, 0x58};
        const unsigned char popp_31[]  = {0xD5, 0x19, 0x5F};

        asm_ok("cpu apx\npush2 r16, r17\n", push2_16_17, sizeof push2_16_17);
        asm_ok("cpu apx\npush2 r31, r31\n", push2_31_31, sizeof push2_31_31);
        asm_ok("cpu apx\npush2 rax, r16\n", push2_rax_16, sizeof push2_rax_16);
        asm_ok("cpu apx\npush2 r16, rax\n", push2_16_rax, sizeof push2_16_rax);
        asm_ok("cpu apx\npush2p r16, r17\n", push2p_16_17, sizeof push2p_16_17);
        asm_ok("cpu apx\npop2 r16, r17\n", pop2_16_17, sizeof pop2_16_17);
        asm_ok("cpu apx\npop2p r16, r17\n", pop2p_16_17, sizeof pop2p_16_17);
        asm_ok("cpu apx\npushp r16\n", pushp_16, sizeof pushp_16);
        asm_ok("cpu apx\npushp r31\n", pushp_31, sizeof pushp_31);
        asm_ok("cpu apx\npopp r16\n", popp_16, sizeof popp_16);
        asm_ok("cpu apx\npopp r31\n", popp_31, sizeof popp_31);

        /* 负例：栈族只收 r64 名字（r16d/w/b 虽已注册，本族没有对应形式）；
         * 另含内存/双操作数/非 64 位/门控缺失。 */
        asm_fail("cpu apx\npush2 r16d, r17d\n");
        asm_fail("cpu apx\npush2 r16w, r17w\n");
        asm_fail("cpu apx\npushp r16b\n");
        asm_fail("cpu apx\npush2 [r16]\n");
        /* TC-290：ND 别名同样支持 EGPR 双操作数。 */
        asm_ok("cpu apx\npushp r16, r17\n", push2p_16_17,
               sizeof push2p_16_17);
        asm_fail("bits 32\npush2 r16, r17\n");
        asm_fail("cpu x86-64\npush2 r16, r17\n");
        asm_fail("cpu x86-64\npushp r31\n");
    }

    /* ---------------- TC-233 / ADR-0173：movsx/movzx 的 r16 目的 ---------------- */
    {
        /* NASM 3.02 -f bin 实测（temp/probe_movsx16.py）。66 前缀随「模式默认
         * 操作数尺寸 ≠ 16」出现，与既有 gpr16 形式同规则。 */
        const unsigned char movsx_ax_bx[]  = {0x66, 0x0F, 0xBF, 0xC3};
        const unsigned char movzx_ax_bx[]  = {0x66, 0x0F, 0xB7, 0xC3};
        const unsigned char movsx_ax_bl[]  = {0x66, 0x0F, 0xBE, 0xC3};
        const unsigned char movsx_ax_mw[]  = {0x66, 0x0F, 0xBF, 0x03};
        const unsigned char movzx_ax_mw[]  = {0x66, 0x0F, 0xB7, 0x03};
        const unsigned char movsx_ax_mb[]  = {0x66, 0x0F, 0xBE, 0x03};
        const unsigned char movsx_r8w_r9w[] = {0x66, 0x45, 0x0F, 0xBF, 0xC1};
        const unsigned char movsx_ax_bx_16[] = {0x0F, 0xBF, 0xC3};

        asm_ok("movsx ax, bx\n", movsx_ax_bx, sizeof movsx_ax_bx);
        asm_ok("movzx ax, bx\n", movzx_ax_bx, sizeof movzx_ax_bx);
        /* movsxw/movzxw 是源码层宽度别名：把**源**固定成 2，字节同上。 */
        asm_ok("movsxw ax, bx\n", movsx_ax_bx, sizeof movsx_ax_bx);
        asm_ok("movzxw ax, bx\n", movzx_ax_bx, sizeof movzx_ax_bx);
        asm_ok("movsx ax, bl\n", movsx_ax_bl, sizeof movsx_ax_bl);
        asm_ok("movsx ax, word [rbx]\n", movsx_ax_mw, sizeof movsx_ax_mw);
        asm_ok("movzx ax, word [rbx]\n", movzx_ax_mw, sizeof movzx_ax_mw);
        asm_ok("movsx ax, byte [rbx]\n", movsx_ax_mb, sizeof movsx_ax_mb);
        asm_ok("movsx r8w, r9w\n", movsx_r8w_r9w, sizeof movsx_r8w_r9w);
        /* 16 位模式默认就是 16 位操作数，不发 0x66。 */
        asm_ok("bits 16\nmovsx ax, bx\n", movsx_ax_bx_16,
               sizeof movsx_ax_bx_16);

        /* 负例：裸内存仍要显式宽度词；别名固定源宽后尺寸不匹配要拒；
         * 目的/源宽度必须成对（16 位目的不能配 32 位源）。 */
        asm_fail("movsx ax, [rbx]\n");
        asm_fail("movzx ax, [rbx]\n");
        asm_fail("movsxw ax, bl\n");
        asm_fail("movsx ax, eax\n");
        asm_fail("movzx ax, eax\n");
        asm_fail("bits 32\nmovsx ax, r8w\n");
    }

    /* ---------------- TC-239 / ADR-0177：{rex2} 与 EGPR 自动选择 ---------------- */
    {
        /* NASM 3.02 -f bin 实测（temp/probe_rex2*.asm）。REX2 是同一传统
         * 形式的前缀替换：payload = M0 R4 X4 B4 W R3 X3 B3，66 在 D5 前。 */
        const unsigned char r_rr[]      = {0xD5, 0x08, 0x01, 0xD8};
        const unsigned char r_egpr[]    = {0xD5, 0x48, 0x01, 0xC0};
        const unsigned char r_egpr_dst[] = {0xD5, 0x18, 0x01, 0xC0};
        const unsigned char r_egpr_both[] = {0xD5, 0x58, 0x01, 0xC8};
        const unsigned char r_16[]      = {0x66, 0xD5, 0x00, 0x01, 0xD8};
        const unsigned char r_8[]       = {0xD5, 0x00, 0x00, 0xD8};
        const unsigned char r_32[]      = {0xD5, 0x00, 0x01, 0xD8};
        const unsigned char r_ib[]      = {0xD5, 0x08, 0x83, 0xC0, 0x01};
        const unsigned char r_store[]   = {0xD5, 0x08, 0x01, 0x18};
        const unsigned char r_load[]    = {0xD5, 0x08, 0x03, 0x03};
        const unsigned char r_mem_ib[]  = {0xD5, 0x08, 0x83, 0x00, 0x01};
        const unsigned char r_acc[]     = {0xD5, 0x08, 0x05, 0x34, 0x12, 0x00,
                                           0x00};
        const unsigned char r_ibs[]     = {0xD5, 0x08, 0x83, 0xC1, 0x7F};
        const unsigned char r_iz[]      = {0xD5, 0x08, 0x81, 0xC1, 0x80, 0x00,
                                           0x00, 0x00};
        const unsigned char r_disp[]    = {0xD5, 0x08, 0x03, 0x43, 0x08};
        const unsigned char r_low8[]    = {0xD5, 0x00, 0x00, 0xEC};
        const unsigned char r_legacy[]  = {0x48, 0x01, 0xD8};
        /* TC-246 / ADR-0184：EGPR 作内存基址（B4 进 payload）。 */
        const unsigned char r_egpr_mem[] = {0xD5, 0x18, 0x03, 0x00};

        /* 装饰符两种位置等价；EGPR 自动走 REX2。 */
        asm_ok("add {rex2} rax, rbx\n", r_rr, sizeof r_rr);
        asm_ok("{rex2} add rax, rbx\n", r_rr, sizeof r_rr);
        asm_ok("add rax, r16\n", r_egpr, sizeof r_egpr);
        asm_ok("add r16, rax\n", r_egpr_dst, sizeof r_egpr_dst);
        asm_ok("add r16, r17\n", r_egpr_both, sizeof r_egpr_both);
        asm_ok("add {rex2} rax, r16\n", r_egpr, sizeof r_egpr);

        /* 8/16/32/64 位与累加器、内存、立即数形状全部复用传统行序。 */
        asm_ok("add {rex2} ax, bx\n", r_16, sizeof r_16);
        asm_ok("add {rex2} al, bl\n", r_8, sizeof r_8);
        asm_ok("add {rex2} eax, ebx\n", r_32, sizeof r_32);
        asm_ok("add {rex2} rax, 1\n", r_ib, sizeof r_ib);
        asm_ok("add {rex2} qword [rax], rbx\n", r_store, sizeof r_store);
        asm_ok("add {rex2} rax, [rbx]\n", r_load, sizeof r_load);
        asm_ok("add {rex2} qword [rax], 1\n", r_mem_ib, sizeof r_mem_ib);
        asm_ok("add {rex2} rax, 0x1234\n", r_acc, sizeof r_acc);
        asm_ok("add {rex2} rcx, 0x7f\n", r_ibs, sizeof r_ibs);
        asm_ok("add {rex2} rcx, 0x80\n", r_iz, sizeof r_iz);
        asm_ok("add {rex2} rax, [rbx+8]\n", r_disp, sizeof r_disp);
        asm_ok("add {rex2} spl, bpl\n", r_low8, sizeof r_low8);

        /* 回归：无装饰符、无 EGPR 时字节必须与原传统路径完全一致。 */
        asm_ok("add rax, rbx\n", r_legacy, sizeof r_legacy);
        {
            LangAsmOptions nopt;
            memset(&nopt, 0, sizeof nopt);
            nopt.nasm = 1;
            asm_ok_opt("add {rex2} rax, rbx\n", &nopt, r_rr, sizeof r_rr);
            asm_ok_opt("add rax, r16\n", &nopt, r_egpr, sizeof r_egpr);
        }

        /* 负例：装饰符冲突/模式/能力、high-byte、EGPR 无 REX2 形式。 */
        asm_fail_msg("add {rex2} {evex} rax, rbx\n",
                     "cannot be combined with '{vex}', '{evex}' or '{nf}'");
        asm_fail_msg("add {rex2} {nf} rax, rbx\n",
                     "cannot be combined with '{vex}', '{evex}' or '{nf}'");
        /* TC-253 / ADR-0190：`{rex2}` 与 `{vex}` 的任意组合都报同一个
         * 冲突码，不再落到 AS259（缺 VEX 形式）或 AS267（缺 REX2 形式）。
         * `{vex}` 是 NASM 方言装饰符，故用 nasm 选项。 */
        {
            LangAsmOptions vopt;
            memset(&vopt, 0, sizeof vopt);
            vopt.nasm = 1;
            asm_fail_msg_opt("{rex2} {vex} add rax, rbx\n", &vopt,
                             "cannot be combined with '{vex}'");
            asm_fail_msg_opt("{vex} {rex2} add rax, rbx\n", &vopt,
                             "cannot be combined with '{vex}'");
            asm_fail_msg_opt("{rex2} {vex} add eax, ebx\n", &vopt,
                             "cannot be combined with '{vex}'");
            asm_fail_msg_opt("{vex} vaddps {rex2} xmm0, xmm1, xmm2\n", &vopt,
                             "cannot be combined with '{vex}'");
            asm_fail_msg_opt("{evex} {rex2} add rax, rbx\n", &vopt,
                             "cannot be combined with '{vex}'");
        }
        asm_fail_msg("bits 32\nadd {rex2} eax, ebx\n", "requires 64-bit mode");
        asm_fail_msg("add {rex2} ah, al\n",
                     "cannot be used with a REX prefix");
        asm_fail("mov r16, ds\n");
        /* `{rex2} lea` 已由 TC-247 / ADR-0185 转正。 */
        asm_fail_msg("add {rex2} rax, rbx, rcx\n",
                     "requires a REX2-encoded form");
        asm_ok("add rax, [r16]\n", r_egpr_mem, sizeof r_egpr_mem);
        asm_fail_msg("cpu x86-64\nadd {rex2} rax, rbx\n",
                     "requires APX, which is not enabled");
    }

    /* ---------------- TC-242 / ADR-0180：mov/jmp/call 的 REX2 扩面 ---------------- */
    {
        /* NASM 3.02 -f bin 实测（TC-242 §3）：payload = 08 W | 0x40 R4 |
         * 0x10 B4 | 0x04 R3 | 0x01 B3，66 在 D5 之前。 */
        const unsigned char m_rr[]        = {0xD5, 0x08, 0x89, 0xD8};
        const unsigned char m_16[]        = {0x66, 0xD5, 0x00, 0x89, 0xD8};
        const unsigned char m_8[]         = {0xD5, 0x00, 0x88, 0xD8};
        const unsigned char m_r8b_r9b[]   = {0xD5, 0x05, 0x88, 0xC8};
        const unsigned char m_r8w_r9w[]   = {0x66, 0xD5, 0x05, 0x89, 0xC8};
        const unsigned char m_egpr_src[]  = {0xD5, 0x48, 0x89, 0xC0};
        const unsigned char m_egpr_dst[]  = {0xD5, 0x18, 0x89, 0xC0};
        const unsigned char m_load[]      = {0xD5, 0x08, 0x8B, 0x03};
        const unsigned char m_store[]     = {0xD5, 0x08, 0x89, 0x03};
        const unsigned char m_disp8[]     = {0xD5, 0x08, 0x8B, 0x43, 0x08};
        const unsigned char m_disp32[]    = {0xD5, 0x08, 0x8B, 0x83, 0x00, 0x10,
                                             0x00, 0x00};
        const unsigned char m_egpr_load[] = {0xD5, 0x48, 0x8B, 0x03};
        /* TC-246 / ADR-0184：EGPR 内存基址（B4 进 payload）。 */
        const unsigned char m_egpr_mem[]  = {0xD5, 0x18, 0x8B, 0x00};
        const unsigned char m_ib[]        = {0xD5, 0x00, 0xB0, 0x01};
        const unsigned char m_iw[]        = {0x66, 0xD5, 0x00, 0xB8, 0x01, 0x00};
        const unsigned char m_id[]        = {0xD5, 0x00, 0xB8, 0x01, 0x00, 0x00,
                                             0x00};
        const unsigned char m_r8d[]       = {0xD5, 0x01, 0xB8, 0x01, 0x00, 0x00,
                                             0x00};
        const unsigned char m_idz[]       = {0xD5, 0x00, 0xB8, 0x01, 0x00, 0x00,
                                             0x00};
        const unsigned char m_egpr_idz[]  = {0xD5, 0x10, 0xB8, 0x01, 0x00, 0x00,
                                             0x00};
        const unsigned char m_egpr_idz_max[] = {0xD5, 0x10, 0xB8, 0xFF, 0xFF,
                                                0xFF, 0xFF};
        const unsigned char m_iz_neg[]    = {0xD5, 0x08, 0xC7, 0xC0, 0xFF, 0xFF,
                                             0xFF, 0xFF};
        const unsigned char m_egpr_iz_neg[] = {0xD5, 0x18, 0xC7, 0xC0, 0xFF, 0xFF,
                                               0xFF, 0xFF};
        const unsigned char m_io[]        = {0xD5, 0x08, 0xB8, 0x88, 0x77, 0x66,
                                             0x55, 0x44, 0x33, 0x22, 0x11};
        const unsigned char m_egpr_io[]   = {0xD5, 0x18, 0xB8, 0x88, 0x77, 0x66,
                                             0x55, 0x44, 0x33, 0x22, 0x11};
        const unsigned char m_mem_iz[]    = {0xD5, 0x08, 0xC7, 0x00, 0x01, 0x00,
                                             0x00, 0x00};
        const unsigned char m_mem_ib[]    = {0xD5, 0x00, 0xC6, 0x00, 0x01};
        const unsigned char j_reg[]       = {0xD5, 0x00, 0xFF, 0xE0};
        const unsigned char j_egpr[]      = {0xD5, 0x10, 0xFF, 0xE0};
        const unsigned char j_mem[]       = {0xD5, 0x00, 0xFF, 0x20};
        const unsigned char c_reg[]       = {0xD5, 0x00, 0xFF, 0xD0};
        const unsigned char c_egpr[]      = {0xD5, 0x10, 0xFF, 0xD0};
        const unsigned char c_mem[]       = {0xD5, 0x00, 0xFF, 0x10};

        asm_ok("{rex2} mov rax, rbx\n", m_rr, sizeof m_rr);
        asm_ok("mov {rex2} rax, rbx\n", m_rr, sizeof m_rr);
        asm_ok("{rex2} mov ax, bx\n", m_16, sizeof m_16);
        asm_ok("{rex2} mov al, bl\n", m_8, sizeof m_8);
        asm_ok("{rex2} mov r8b, r9b\n", m_r8b_r9b, sizeof m_r8b_r9b);
        asm_ok("{rex2} mov r8w, r9w\n", m_r8w_r9w, sizeof m_r8w_r9w);
        asm_ok("mov rax, r16\n", m_egpr_src, sizeof m_egpr_src);
        asm_ok("mov r16, rax\n", m_egpr_dst, sizeof m_egpr_dst);
        asm_ok("{rex2} mov rax, [rbx]\n", m_load, sizeof m_load);
        asm_ok("{rex2} mov [rbx], rax\n", m_store, sizeof m_store);
        asm_ok("{rex2} mov rax, [rbx+8]\n", m_disp8, sizeof m_disp8);
        asm_ok("{rex2} mov rax, [rbx+0x1000]\n", m_disp32, sizeof m_disp32);
        asm_ok("mov r16, [rbx]\n", m_egpr_load, sizeof m_egpr_load);
        asm_ok("{rex2} mov al, 1\n", m_ib, sizeof m_ib);
        asm_ok("{rex2} mov ax, 1\n", m_iw, sizeof m_iw);
        asm_ok("{rex2} mov eax, 1\n", m_id, sizeof m_id);
        asm_ok("{rex2} mov r8d, 1\n", m_r8d, sizeof m_r8d);
        asm_ok("{rex2} mov rax, 1\n", m_idz, sizeof m_idz);
        asm_ok("mov r16, 1\n", m_egpr_idz, sizeof m_egpr_idz);
        asm_ok("mov r16, 0xffffffff\n", m_egpr_idz_max, sizeof m_egpr_idz_max);
        asm_ok("{rex2} mov rax, -1\n", m_iz_neg, sizeof m_iz_neg);
        asm_ok("mov r16, -1\n", m_egpr_iz_neg, sizeof m_egpr_iz_neg);
        asm_ok("{rex2} mov rax, 0x1122334455667788\n", m_io, sizeof m_io);
        asm_ok("mov r16, 0x1122334455667788\n", m_egpr_io, sizeof m_egpr_io);
        asm_ok("{rex2} mov qword [rax], 1\n", m_mem_iz, sizeof m_mem_iz);
        asm_ok("{rex2} mov byte [rax], 1\n", m_mem_ib, sizeof m_mem_ib);
        asm_ok("{rex2} jmp rax\n", j_reg, sizeof j_reg);
        asm_ok("jmp r16\n", j_egpr, sizeof j_egpr);
        asm_ok("{rex2} jmp [rax]\n", j_mem, sizeof j_mem);
        asm_ok("{rex2} call rax\n", c_reg, sizeof c_reg);
        asm_ok("call r16\n", c_egpr, sizeof c_egpr);
        asm_ok("{rex2} call [rax]\n", c_mem, sizeof c_mem);

        /* 回归：无装饰符、无 EGPR 时 mov/jmp/call 字节不变。 */
        {
            const unsigned char m_legacy[] = {0x48, 0x89, 0xD8};
            const unsigned char j_legacy[] = {0xFF, 0xE0};
            const unsigned char c_legacy[] = {0xFF, 0xD0};
            asm_ok("mov rax, rbx\n", m_legacy, sizeof m_legacy);
            asm_ok("jmp rax\n", j_legacy, sizeof j_legacy);
            asm_ok("call rax\n", c_legacy, sizeof c_legacy);
        }

        /* EGPR 内存基址已由 TC-246 放开；负例只剩段寄存器行、模式与能力。 */
        asm_ok("mov rax, [r16]\n", m_egpr_mem, sizeof m_egpr_mem);
        asm_fail("mov r16, ds\n");
        asm_fail("mov ds, r16\n");
        asm_fail_msg("bits 32\n{rex2} mov eax, ebx\n", "requires 64-bit mode");
        asm_fail_msg("{rex2} mov ah, al\n",
                     "cannot be used with a REX prefix");
        asm_fail_msg("cpu x86-64\n{rex2} mov rax, rbx\n",
                     "requires APX, which is not enabled");
        /* NASM 接受 `{rex2} jmp rel`（D5 00 E9 rel32），本批未开放：
         * 落到既有多匹配诊断而不是 AS267（ADR-0180 D4）。 */
        asm_fail("{rex2} jmp 0x10\n");
    }

    /* ---------------- TC-243 / ADR-0181：传统 push/pop 的 REX2 扩面 ---------------- */
    {
        /* NASM 3.02 -f bin 实测（TC-243 §3）：传统 push/pop 的 REX2 恒
         * W=0（D64/D16），B3/B4 取寄存器号 bit3/bit4；与 pushp/popp 的
         * W=1 形状（D5 08/18 …）互不重叠。 */
        const unsigned char push_rax[] = {0xD5, 0x00, 0x50};
        const unsigned char push_ax[]  = {0x66, 0xD5, 0x00, 0x50};
        const unsigned char push_r8[]  = {0xD5, 0x01, 0x50};
        const unsigned char push_r15[] = {0xD5, 0x01, 0x57};
        const unsigned char push_r16[] = {0xD5, 0x10, 0x50};
        const unsigned char push_r24[] = {0xD5, 0x11, 0x50};
        const unsigned char pop_rax[]  = {0xD5, 0x00, 0x58};
        const unsigned char pop_ax[]   = {0x66, 0xD5, 0x00, 0x58};
        const unsigned char pop_r8[]   = {0xD5, 0x01, 0x58};
        const unsigned char pop_r15[]  = {0xD5, 0x01, 0x5F};
        const unsigned char pop_r16[]  = {0xD5, 0x10, 0x58};
        const unsigned char push_m64[] = {0xD5, 0x00, 0xFF, 0x30};
        const unsigned char pop_m64[]  = {0xD5, 0x00, 0x8F, 0x00};
        const unsigned char push_m16[] = {0x66, 0xD5, 0x00, 0xFF, 0x30};
        const unsigned char pop_m16[]  = {0x66, 0xD5, 0x00, 0x8F, 0x00};
        /* TC-246 / ADR-0184：EGPR 内存基址与 push 立即数（W=0）。 */
        const unsigned char push_m64_egpr[] = {0xD5, 0x10, 0xFF, 0x30};
        const unsigned char push_imm1[]     = {0xD5, 0x00, 0x6A, 0x01};

        asm_ok("{rex2} push rax\n", push_rax, sizeof push_rax);
        asm_ok("push {rex2} rax\n", push_rax, sizeof push_rax);
        asm_ok("{rex2} push ax\n", push_ax, sizeof push_ax);
        asm_ok("{rex2} push r8\n", push_r8, sizeof push_r8);
        asm_ok("{rex2} push r15\n", push_r15, sizeof push_r15);
        asm_ok("push r16\n", push_r16, sizeof push_r16);
        asm_ok("push r24\n", push_r24, sizeof push_r24);
        asm_ok("{rex2} pop rax\n", pop_rax, sizeof pop_rax);
        asm_ok("{rex2} pop ax\n", pop_ax, sizeof pop_ax);
        asm_ok("{rex2} pop r8\n", pop_r8, sizeof pop_r8);
        asm_ok("{rex2} pop r15\n", pop_r15, sizeof pop_r15);
        asm_ok("pop r16\n", pop_r16, sizeof pop_r16);
        asm_ok("{rex2} push qword [rax]\n", push_m64, sizeof push_m64);
        asm_ok("{rex2} pop qword [rax]\n", pop_m64, sizeof pop_m64);
        asm_ok("{rex2} push word [rax]\n", push_m16, sizeof push_m16);
        asm_ok("{rex2} pop word [rax]\n", pop_m16, sizeof pop_m16);

        /* 回归：无装饰符、无 EGPR 时字节不变；pushp/popp 的 W=1 形状不变。 */
        {
            const unsigned char p_legacy[]  = {0x50};
            const unsigned char pa_legacy[] = {0x66, 0x50};
            const unsigned char po_legacy[] = {0x58};
            const unsigned char pm_legacy[] = {0xFF, 0x30};
            const unsigned char om_legacy[] = {0x8F, 0x00};
            const unsigned char pushp_r16[] = {0xD5, 0x18, 0x50};
            asm_ok("push rax\n", p_legacy, sizeof p_legacy);
            asm_ok("push ax\n", pa_legacy, sizeof pa_legacy);
            asm_ok("pop rax\n", po_legacy, sizeof po_legacy);
            asm_ok("push qword [rax]\n", pm_legacy, sizeof pm_legacy);
            asm_ok("pop qword [rax]\n", om_legacy, sizeof om_legacy);
            asm_ok("pushp r16\n", pushp_r16, sizeof pushp_r16);
        }

        /* 负例：模式与能力；EGPR 内存基址与 push imm 已由 TC-246 放开。 */
        asm_ok("push qword [r16]\n", push_m64_egpr, sizeof push_m64_egpr);
        asm_ok("{rex2} push 1\n", push_imm1, sizeof push_imm1);
        asm_fail_msg("bits 32\n{rex2} push eax\n", "requires 64-bit mode");
        asm_fail_msg("cpu x86-64\n{rex2} push rax\n",
                     "requires APX, which is not enabled");
    }

    /* ---------------- TC-244 / ADR-0182：REX2 的 M0=1 0F 映射与同族扩面 ---------------- */
    {
        /* NASM 3.02 -f bin 实测（ADR-0182 §2）：test/imul/mul/div/idiv 的
         * map0 行与 imul 0F AF、mov cr/dr 的 M0=1 行。test 的 A8/A9
         * 累加器行刻意不标 R2OK，REX2 下走 F6/0、F7/0。 */
        const unsigned char test_rr[]       = {0xD5, 0x08, 0x85, 0xD8};
        const unsigned char test_egpr_src[] = {0xD5, 0x48, 0x85, 0xC0};
        const unsigned char test_egpr_dst[] = {0xD5, 0x18, 0x85, 0xC0};
        const unsigned char test_al_imm[]   = {0xD5, 0x00, 0xF6, 0xC0, 0x01};
        const unsigned char test_rax_imm[]  = {0xD5, 0x08, 0xF7, 0xC0, 0x01,
                                               0x00, 0x00, 0x00};
        const unsigned char test_ax_imm[]   = {0x66, 0xD5, 0x00, 0xF7, 0xC0,
                                               0x01, 0x00};
        const unsigned char test_mem_imm[]  = {0xD5, 0x08, 0xF7, 0x00, 0x01,
                                               0x00, 0x00, 0x00};
        /* TC-246 / ADR-0184：EGPR 内存基址（map0 与 M0=1 0F 映射）。 */
        const unsigned char test_egpr_mem[] = {0xD5, 0x18, 0x85, 0x00};
        const unsigned char imul_egpr_mem[] = {0xD5, 0x98, 0xAF, 0x00};
        const unsigned char imul_rr[]       = {0xD5, 0x88, 0xAF, 0xC3};
        const unsigned char imul_egpr_src[] = {0xD5, 0x98, 0xAF, 0xC0};
        const unsigned char imul_egpr_dst[] = {0xD5, 0xC8, 0xAF, 0xC0};
        const unsigned char imul_egpr_both[] = {0xD5, 0xD8, 0xAF, 0xC1};
        const unsigned char imul_ax[]       = {0x66, 0xD5, 0x80, 0xAF, 0xC3};
        const unsigned char imul_mem[]      = {0xD5, 0x88, 0xAF, 0x03};
        const unsigned char imul_one[]      = {0xD5, 0x08, 0xF7, 0xE8};
        const unsigned char imul_r16_imm[]  = {0xD5, 0x58, 0x69, 0xC0, 0x34,
                                               0x12, 0x00, 0x00};
        const unsigned char imul2_imm[]     = {0xD5, 0x08, 0x69, 0xC0, 0x01,
                                               0x00, 0x00, 0x00};
        const unsigned char mul_rax[]       = {0xD5, 0x08, 0xF7, 0xE0};
        const unsigned char mul_r16[]       = {0xD5, 0x18, 0xF7, 0xE0};
        const unsigned char div_r16[]       = {0xD5, 0x18, 0xF7, 0xF0};
        const unsigned char idiv_r16[]      = {0xD5, 0x18, 0xF7, 0xF8};
        const unsigned char mov_cr_rax[]    = {0xD5, 0x80, 0x22, 0xC0};
        const unsigned char mov_cr_r16[]    = {0xD5, 0x90, 0x22, 0xC0};
        const unsigned char mov_rax_cr[]    = {0xD5, 0x80, 0x20, 0xC0};
        const unsigned char mov_r16_cr[]    = {0xD5, 0x90, 0x20, 0xC0};
        const unsigned char mov_dr_rax[]    = {0xD5, 0x80, 0x23, 0xC0};

        asm_ok("{rex2} test rax, rbx\n", test_rr, sizeof test_rr);
        asm_ok("test rax, r16\n", test_egpr_src, sizeof test_egpr_src);
        asm_ok("test r16, rax\n", test_egpr_dst, sizeof test_egpr_dst);
        asm_ok("{rex2} test al, 1\n", test_al_imm, sizeof test_al_imm);
        asm_ok("{rex2} test rax, 1\n", test_rax_imm, sizeof test_rax_imm);
        asm_ok("{rex2} test ax, 1\n", test_ax_imm, sizeof test_ax_imm);
        asm_ok("{rex2} test qword [rax], 1\n", test_mem_imm,
               sizeof test_mem_imm);
        asm_ok("{rex2} imul rax, rbx\n", imul_rr, sizeof imul_rr);
        asm_ok("imul rax, r16\n", imul_egpr_src, sizeof imul_egpr_src);
        asm_ok("imul r16, rax\n", imul_egpr_dst, sizeof imul_egpr_dst);
        asm_ok("{rex2} imul r16, r17\n", imul_egpr_both,
               sizeof imul_egpr_both);
        asm_ok("{rex2} imul ax, bx\n", imul_ax, sizeof imul_ax);
        asm_ok("{rex2} imul rax, qword [rbx]\n", imul_mem, sizeof imul_mem);
        asm_ok("{rex2} imul rax\n", imul_one, sizeof imul_one);
        asm_ok("{rex2} imul r16, 0x1234\n", imul_r16_imm,
               sizeof imul_r16_imm);
        /* 2 操作数 imul 立即数沿用既有 69/iz 择短（ADR-0182 D7 的 diff）。 */
        asm_ok("{rex2} imul rax, 1\n", imul2_imm, sizeof imul2_imm);
        asm_ok("{rex2} mul rax\n", mul_rax, sizeof mul_rax);
        asm_ok("mul r16\n", mul_r16, sizeof mul_r16);
        asm_ok("{rex2} div r16\n", div_r16, sizeof div_r16);
        asm_ok("{rex2} idiv r16\n", idiv_r16, sizeof idiv_r16);
        asm_ok("{rex2} mov cr0, rax\n", mov_cr_rax, sizeof mov_cr_rax);
        asm_ok("mov cr0, r16\n", mov_cr_r16, sizeof mov_cr_r16);
        asm_ok("{rex2} mov rax, cr0\n", mov_rax_cr, sizeof mov_rax_cr);
        asm_ok("{rex2} mov r16, cr0\n", mov_r16_cr, sizeof mov_r16_cr);
        asm_ok("{rex2} mov dr0, rax\n", mov_dr_rax, sizeof mov_dr_rax);

        /* 回归：无装饰符、无 EGPR 时既有字节不变。 */
        {
            const unsigned char t_legacy[]  = {0x48, 0xA9, 0x01, 0x00, 0x00,
                                               0x00};
            const unsigned char ta_legacy[] = {0xA8, 0x01};
            const unsigned char i_legacy[]  = {0x48, 0x0F, 0xAF, 0xC3};
            const unsigned char m_legacy[]  = {0x48, 0xF7, 0xE0};
            const unsigned char c_legacy[]  = {0x0F, 0x22, 0xC0};
            asm_ok("test rax, 1\n", t_legacy, sizeof t_legacy);
            asm_ok("test al, 1\n", ta_legacy, sizeof ta_legacy);
            asm_ok("imul rax, rbx\n", i_legacy, sizeof i_legacy);
            asm_ok("mul rax\n", m_legacy, sizeof m_legacy);
            asm_ok("mov cr0, rax\n", c_legacy, sizeof c_legacy);
        }

        /* 负例：模式、能力与装饰符冲突；EGPR 内存基址由 TC-246 放开。
         * test 的寄存器在第二位（/s 的 rm 在前），与 NASM 的字节一致。 */
        asm_ok("test [r16], rax\n", test_egpr_mem, sizeof test_egpr_mem);
        asm_ok("imul rax, [r16]\n", imul_egpr_mem, sizeof imul_egpr_mem);
        asm_fail_msg("bits 32\n{rex2} test eax, ebx\n",
                     "requires 64-bit mode");
        /* test 没有 EVEX 形式，`{evex}` 的形状检查先于 `{rex2}` 冲突
         * 判定；两者都拒收，冲突语义另由 TC-239 的 add 用例覆盖。 */
        asm_fail("{rex2} {evex} test rax, rbx\n");
        asm_fail_msg("cpu x86-64\n{rex2} test rax, rbx\n",
                     "requires APX, which is not enabled");
    }

    /* ---------------- TC-245 / ADR-0183：传统一元与移位的 REX2 扩面 ---------------- */
    {
        /* NASM 3.02 -f bin 实测（ADR-0183 §2）：inc/dec/neg/not 与八条移位的
         * 56 条传统行加 R2OK。W 由宽度决定，0x66 仍在 D5 之前，隐式 1 的
         * D0/D1 择优不变。 */
        const unsigned char inc_rax[]   = {0xD5, 0x08, 0xFF, 0xC0};
        const unsigned char inc_ax[]    = {0x66, 0xD5, 0x00, 0xFF, 0xC0};
        const unsigned char inc_al[]    = {0xD5, 0x00, 0xFE, 0xC0};
        const unsigned char inc_mem[]   = {0xD5, 0x08, 0xFF, 0x00};
        const unsigned char inc_r16[]   = {0xD5, 0x18, 0xFF, 0xC0};
        const unsigned char dec_eax[]   = {0xD5, 0x00, 0xFF, 0xC8};
        const unsigned char dec_al[]    = {0xD5, 0x00, 0xFE, 0xC8};
        const unsigned char dec_r16[]   = {0xD5, 0x18, 0xFF, 0xC8};
        const unsigned char neg_rax[]   = {0xD5, 0x08, 0xF7, 0xD8};
        const unsigned char neg_ax[]    = {0x66, 0xD5, 0x00, 0xF7, 0xD8};
        const unsigned char neg_al[]    = {0xD5, 0x00, 0xF6, 0xD8};
        const unsigned char neg_r16[]   = {0xD5, 0x18, 0xF7, 0xD8};
        const unsigned char not_rax[]   = {0xD5, 0x08, 0xF7, 0xD0};
        const unsigned char not_ax[]    = {0x66, 0xD5, 0x00, 0xF7, 0xD0};
        const unsigned char not_al[]    = {0xD5, 0x00, 0xF6, 0xD0};
        const unsigned char not_r16[]   = {0xD5, 0x18, 0xF7, 0xD0};
        const unsigned char shl_cl[]    = {0xD5, 0x08, 0xD3, 0xE0};
        const unsigned char shl_one[]   = {0xD5, 0x08, 0xD1, 0xE0};
        const unsigned char shl_two[]   = {0xD5, 0x08, 0xC1, 0xE0, 0x02};
        const unsigned char shl_al1[]   = {0xD5, 0x00, 0xD0, 0xE0};
        const unsigned char shl_mem[]   = {0xD5, 0x08, 0xC1, 0x20, 0x02};
        const unsigned char shr_mem[]   = {0x66, 0xD5, 0x00, 0xD1, 0x28};
        const unsigned char sar_mem[]   = {0xD5, 0x00, 0xD3, 0x38};
        const unsigned char shl_r16_cl[] = {0xD5, 0x18, 0xD3, 0xE0};
        const unsigned char shl_r16_one[] = {0xD5, 0x18, 0xD1, 0xE0};
        const unsigned char shr_r16_imm[] = {0xD5, 0x18, 0xC1, 0xE8, 0x03};
        const unsigned char sar_r16_cl[] = {0xD5, 0x18, 0xD3, 0xF8};
        const unsigned char sal_r16_imm[] = {0xD5, 0x18, 0xC1, 0xE0, 0x02};
        const unsigned char rol_eax[]   = {0xD5, 0x00, 0xC1, 0xC0, 0x02};
        const unsigned char ror_al[]    = {0xD5, 0x00, 0xC0, 0xC8, 0x03};
        const unsigned char rol_r16_one[] = {0xD5, 0x18, 0xD1, 0xC0};
        const unsigned char ror_r16_cl[] = {0xD5, 0x18, 0xD3, 0xC8};
        const unsigned char rcl_rax[]   = {0xD5, 0x08, 0xD1, 0xD0};
        const unsigned char rcr_ax[]    = {0x66, 0xD5, 0x00, 0xD3, 0xD8};
        const unsigned char rcl_r16_imm[] = {0xD5, 0x18, 0xC1, 0xD0, 0x03};
        const unsigned char rcr_r16_cl[] = {0xD5, 0x18, 0xD3, 0xD8};
        const unsigned char rcl_mem[]   = {0xD5, 0x08, 0xD1, 0x50, 0x08};
        const unsigned char inc_rsp[]   = {0xD5, 0x00, 0xFE, 0x04, 0x24};
        const unsigned char dec_r12[]   = {0x66, 0xD5, 0x01, 0xFF, 0x0C, 0x24};
        /* TC-246 / ADR-0184：EGPR 内存基址。 */
        const unsigned char inc_egpr_mem[] = {0xD5, 0x18, 0xFF, 0x00};
        const unsigned char shl_egpr_mem[] = {0xD5, 0x18, 0xD1, 0x20};

        asm_ok("{rex2} inc rax\n", inc_rax, sizeof inc_rax);
        asm_ok("{rex2} inc ax\n", inc_ax, sizeof inc_ax);
        asm_ok("{rex2} inc al\n", inc_al, sizeof inc_al);
        asm_ok("{rex2} inc qword [rax]\n", inc_mem, sizeof inc_mem);
        asm_ok("inc r16\n", inc_r16, sizeof inc_r16);
        asm_ok("{rex2} dec eax\n", dec_eax, sizeof dec_eax);
        asm_ok("{rex2} dec al\n", dec_al, sizeof dec_al);
        asm_ok("dec r16\n", dec_r16, sizeof dec_r16);
        asm_ok("{rex2} neg rax\n", neg_rax, sizeof neg_rax);
        asm_ok("{rex2} neg ax\n", neg_ax, sizeof neg_ax);
        asm_ok("{rex2} neg al\n", neg_al, sizeof neg_al);
        asm_ok("neg r16\n", neg_r16, sizeof neg_r16);
        asm_ok("{rex2} not rax\n", not_rax, sizeof not_rax);
        asm_ok("{rex2} not ax\n", not_ax, sizeof not_ax);
        asm_ok("{rex2} not al\n", not_al, sizeof not_al);
        asm_ok("not r16\n", not_r16, sizeof not_r16);
        asm_ok("{rex2} shl rax, cl\n", shl_cl, sizeof shl_cl);
        asm_ok("{rex2} shl rax, 1\n", shl_one, sizeof shl_one);
        asm_ok("{rex2} shl rax, 2\n", shl_two, sizeof shl_two);
        asm_ok("{rex2} shl al, 1\n", shl_al1, sizeof shl_al1);
        asm_ok("{rex2} shl qword [rax], 2\n", shl_mem, sizeof shl_mem);
        asm_ok("{rex2} shr word [rax], 1\n", shr_mem, sizeof shr_mem);
        asm_ok("{rex2} sar dword [rax], cl\n", sar_mem, sizeof sar_mem);
        asm_ok("shl r16, cl\n", shl_r16_cl, sizeof shl_r16_cl);
        asm_ok("shl r16, 1\n", shl_r16_one, sizeof shl_r16_one);
        asm_ok("shr r16, 3\n", shr_r16_imm, sizeof shr_r16_imm);
        asm_ok("sar r16, cl\n", sar_r16_cl, sizeof sar_r16_cl);
        asm_ok("sal r16, 2\n", sal_r16_imm, sizeof sal_r16_imm);
        asm_ok("{rex2} rol eax, 2\n", rol_eax, sizeof rol_eax);
        asm_ok("{rex2} ror al, 3\n", ror_al, sizeof ror_al);
        asm_ok("rol r16, 1\n", rol_r16_one, sizeof rol_r16_one);
        asm_ok("ror r16, cl\n", ror_r16_cl, sizeof ror_r16_cl);
        asm_ok("{rex2} rcl rax, 1\n", rcl_rax, sizeof rcl_rax);
        asm_ok("{rex2} rcr ax, cl\n", rcr_ax, sizeof rcr_ax);
        asm_ok("rcl r16, 3\n", rcl_r16_imm, sizeof rcl_r16_imm);
        asm_ok("rcr r16, cl\n", rcr_r16_cl, sizeof rcr_r16_cl);
        asm_ok("{rex2} rcl qword [rax+8], 1\n", rcl_mem, sizeof rcl_mem);
        asm_ok("{rex2} inc byte [rsp]\n", inc_rsp, sizeof inc_rsp);
        asm_ok("{rex2} dec word [r12]\n", dec_r12, sizeof dec_r12);

        /* 回归：无装饰符、无 EGPR 时字节不变。 */
        {
            const unsigned char i_legacy[]  = {0x48, 0xFF, 0xC0};
            const unsigned char ia_legacy[] = {0x66, 0xFF, 0xC0};
            const unsigned char s_legacy[]  = {0x48, 0xD1, 0xE0};
            const unsigned char r_legacy[]  = {0xC0, 0xC8, 0x03};
            asm_ok("inc rax\n", i_legacy, sizeof i_legacy);
            asm_ok("inc ax\n", ia_legacy, sizeof ia_legacy);
            asm_ok("shl rax, 1\n", s_legacy, sizeof s_legacy);
            asm_ok("ror al, 3\n", r_legacy, sizeof r_legacy);
        }

        /* 负例：模式、装饰符冲突、high-byte 与能力；EGPR 内存由 TC-246 放开。 */
        asm_ok("inc qword [r16]\n", inc_egpr_mem, sizeof inc_egpr_mem);
        asm_ok("shl qword [r16], 1\n", shl_egpr_mem, sizeof shl_egpr_mem);
        asm_fail_msg("bits 32\n{rex2} inc eax\n", "requires 64-bit mode");
        asm_fail("{rex2} {evex} shl rax, 1\n");
        asm_fail_msg("{rex2} inc ah\n",
                     "cannot be used with a REX prefix");
        asm_fail_msg("cpu x86-64\n{rex2} inc rax\n",
                     "requires APX, which is not enabled");
    }

    /* ---------------- TC-246 / ADR-0184：EGPR 内存基址/变址与 push 立即数 ---------------- */
    {
        /* NASM 3.02 -f bin 实测（ADR-0184 §2）：B4/X4 进 payload，低 3 位
         * 仍在 ModRM/SIB；[reg*2] 的地址压缩与基址低 3 位=5 的 disp8
         * 强制原样复用；push imm 恒 W=0。 */
        const unsigned char e_r16[]       = {0xD5, 0x18, 0x8B, 0x00};
        const unsigned char e_r17[]       = {0xD5, 0x18, 0x8B, 0x01};
        const unsigned char e_r20[]       = {0xD5, 0x18, 0x8B, 0x04, 0x24};
        const unsigned char e_r21[]       = {0xD5, 0x18, 0x8B, 0x45, 0x00};
        const unsigned char e_disp8[]     = {0xD5, 0x18, 0x8B, 0x40, 0x08};
        const unsigned char e_bi[]        = {0xD5, 0x38, 0x8B, 0x04, 0x48};
        const unsigned char e_bi20[]      = {0xD5, 0x38, 0x8B, 0x04, 0x60};
        const unsigned char e_ix[]        = {0xD5, 0x28, 0x8B, 0x04, 0x43};
        const unsigned char e_disp32[]    = {0xD5, 0x38, 0x8B, 0x84, 0xA8, 0x34,
                                             0x12, 0x00, 0x00};
        const unsigned char e_store[]     = {0xD5, 0x18, 0x89, 0x00};
        const unsigned char e_mem_iz[]    = {0xD5, 0x18, 0xC7, 0x00, 0x01, 0x00,
                                             0x00, 0x00};
        const unsigned char e_inc[]       = {0xD5, 0x18, 0xFF, 0x00};
        const unsigned char e_shl[]       = {0xD5, 0x18, 0xD1, 0x20};
        const unsigned char e_push_m[]    = {0xD5, 0x10, 0xFF, 0x30};
        const unsigned char e_pop_m[]     = {0xD5, 0x10, 0x8F, 0x00};
        const unsigned char e_imul[]      = {0xD5, 0x98, 0xAF, 0x00};
        const unsigned char e_test[]      = {0xD5, 0x18, 0x85, 0x00};
        const unsigned char e_scale2[]    = {0xD5, 0x38, 0x8B, 0x04, 0x00};
        const unsigned char e_scale4[]    = {0xD5, 0x28, 0x8B, 0x04, 0x85, 0x00,
                                             0x00, 0x00, 0x00};
        const unsigned char e_r31[]       = {0xD5, 0x19, 0x8B, 0x07};
        const unsigned char e_push_1[]    = {0xD5, 0x00, 0x6A, 0x01};
        const unsigned char e_push_7f[]   = {0xD5, 0x00, 0x6A, 0x7F};
        const unsigned char e_push_80[]   = {0xD5, 0x00, 0x68, 0x80, 0x00, 0x00,
                                             0x00};
        const unsigned char e_push_1234[] = {0xD5, 0x00, 0x68, 0x34, 0x12, 0x00,
                                             0x00};
        const unsigned char e_push_ff[]   = {0xD5, 0x00, 0x6A, 0xFF};
        const unsigned char e_legacy[]    = {0x48, 0x8B, 0x03};
        const unsigned char e_push_leg[]  = {0x6A, 0x01};

        /* 基址：B4、SIB、disp8、低 3 位=5 的强制位移。 */
        asm_ok("mov rax, [r16]\n", e_r16, sizeof e_r16);
        asm_ok("mov rax, [r17]\n", e_r17, sizeof e_r17);
        asm_ok("mov rax, [r20]\n", e_r20, sizeof e_r20);
        asm_ok("mov rax, [r21]\n", e_r21, sizeof e_r21);
        asm_ok("mov rax, [r16+8]\n", e_disp8, sizeof e_disp8);
        asm_ok("mov rax, [r31]\n", e_r31, sizeof e_r31);

        /* 基址 + 变址：B4/X4 独立；r20 作变址（低 3 位=4）合法。 */
        asm_ok("mov rax, [r16+r17*2]\n", e_bi, sizeof e_bi);
        asm_ok("mov rax, [r16+r20*2]\n", e_bi20, sizeof e_bi20);
        asm_ok("mov rax, [rbx+r16*2]\n", e_ix, sizeof e_ix);
        asm_ok("mov rax, [r16+r21*4+0x1234]\n", e_disp32, sizeof e_disp32);

        /* 无基址：既有 [reg*s] 压缩与无基址 SIB 原样复用。 */
        asm_ok("mov rax, [r16*2]\n", e_scale2, sizeof e_scale2);
        asm_ok("mov rax, [r16*4]\n", e_scale4, sizeof e_scale4);

        /* 存储、内存立即数与其它已标 R2OK 的传统族。 */
        asm_ok("mov [r16], rax\n", e_store, sizeof e_store);
        asm_ok("mov qword [r16], 1\n", e_mem_iz, sizeof e_mem_iz);
        asm_ok("inc qword [r16]\n", e_inc, sizeof e_inc);
        asm_ok("shl qword [r16], 1\n", e_shl, sizeof e_shl);
        asm_ok("push qword [r16]\n", e_push_m, sizeof e_push_m);
        asm_ok("pop qword [r16]\n", e_pop_m, sizeof e_pop_m);
        asm_ok("imul rax, [r16]\n", e_imul, sizeof e_imul);
        asm_ok("test [r16], rax\n", e_test, sizeof e_test);

        /* push 立即数：两行加 R2OK，W 恒 0。 */
        asm_ok("{rex2} push 1\n", e_push_1, sizeof e_push_1);
        asm_ok("push {rex2} 1\n", e_push_1, sizeof e_push_1);
        asm_ok("{rex2} push 0x7f\n", e_push_7f, sizeof e_push_7f);
        asm_ok("{rex2} push 0x80\n", e_push_80, sizeof e_push_80);
        asm_ok("{rex2} push 0x1234\n", e_push_1234, sizeof e_push_1234);
        asm_ok("{rex2} push 0xffffffff\n", e_push_ff, sizeof e_push_ff);

        /* 回归：无 EGPR、无装饰符时字节不变。 */
        asm_ok("mov rax, [rbx]\n", e_legacy, sizeof e_legacy);
        asm_ok("push 1\n", e_push_leg, sizeof e_push_leg);

        /* 负例：能力缺口与模式；`lea rax, [r16]` 已由 TC-247 转正。 */
        asm_fail_msg("cpu x86-64\nmov rax, [r16]\n",
                     "requires APX, which is not enabled");
        asm_fail_msg("bits 32\n{rex2} mov eax, ebx\n", "requires 64-bit mode");
    }

    /* ---------------- TC-247 / ADR-0185：lea 与 shld/shrd/bt 族的 REX2 扩面 ---------------- */
    {
        /* NASM 3.02 -f bin 实测（ADR-0185 §2）：四族都是 kind 4 的传统
         * GPR 形式，REX2 只替换前缀；EGPR 的 bit4 进 payload 的 R/B/X，
         * `66` 仍在 `D5` 之前。 */
        const unsigned char e_lea_rx[]     = {0xD5, 0x08, 0x8D, 0x03};
        const unsigned char e_lea_r16b[]   = {0xD5, 0x18, 0x8D, 0x00};
        const unsigned char e_lea_bi[]     = {0xD5, 0x38, 0x8D, 0x44, 0x48,
                                              0x08};
        const unsigned char e_lea_r16[]    = {0xD5, 0x48, 0x8D, 0x00};
        const unsigned char e_lea_r31b[]   = {0xD5, 0x59, 0x8D, 0x07};
        const unsigned char e_lea_r16r16[] = {0xD5, 0x58, 0x8D, 0x00};
        const unsigned char e_lea_r31[]    = {0xD5, 0x5C, 0x8D, 0x38};
        const unsigned char e_lea_eax16[]  = {0xD5, 0x10, 0x8D, 0x00};
        const unsigned char e_lea_ax16[]   = {0x66, 0xD5, 0x10, 0x8D, 0x00};

        const unsigned char e_bt_rx[]      = {0xD5, 0x88, 0xA3, 0xD8};
        const unsigned char e_bt_src16[]   = {0xD5, 0xC8, 0xA3, 0xC0};
        const unsigned char e_bt_dst16[]   = {0xD5, 0x98, 0xA3, 0xC0};
        const unsigned char e_bt_imm[]     = {0xD5, 0x98, 0xBA, 0xE0, 0x03};
        const unsigned char e_bt_mem_imm[] = {0xD5, 0x98, 0xBA, 0x20, 0x03};
        const unsigned char e_bt_mem_src[] = {0xD5, 0xC8, 0xA3, 0x00};
        const unsigned char e_bt_bi[]      = {0xD5, 0xB8, 0xA3, 0x04, 0x48};
        const unsigned char e_bts_mem[]    = {0xD5, 0x98, 0xAB, 0x00};
        const unsigned char e_bts_ix[]     = {0xD5, 0xE8, 0xAB, 0x04, 0x43};
        const unsigned char e_btr_mem[]    = {0xD5, 0xC8, 0xB3, 0x00};
        const unsigned char e_btr_r16[]    = {0xD5, 0xD8, 0xB3, 0xC0};
        const unsigned char e_btc_mem[]    = {0xD5, 0xD8, 0xBB, 0x00};
        const unsigned char e_btc_imm[]    = {0xD5, 0x98, 0xBA, 0xF8, 0x03};

        const unsigned char e_shld_rx[]    = {0xD5, 0x88, 0xA5, 0xD8};
        const unsigned char e_shld_src[]   = {0xD5, 0xC8, 0xA5, 0xC0};
        const unsigned char e_shld_dst[]   = {0xD5, 0x98, 0xA5, 0xC0};
        const unsigned char e_shld_mem[]   = {0xD5, 0x98, 0xA5, 0x00};
        const unsigned char e_shld_mem_ib[] = {0xD5, 0x98, 0xA4, 0x00, 0x03};
        const unsigned char e_shld_ax[]    = {0x66, 0xD5, 0x80, 0xA4, 0xD8,
                                              0x03};
        const unsigned char e_shrd_rx[]    = {0xD5, 0x88, 0xAC, 0xD8, 0x03};
        const unsigned char e_shrd_dst[]   = {0xD5, 0x98, 0xAD, 0xC0};
        const unsigned char e_shrd_src[]   = {0xD5, 0xC8, 0xAD, 0x00};
        const unsigned char e_shrd_mem_ib[] = {0xD5, 0x98, 0xAC, 0x00, 0x03};

        /* lea：前缀替换、目的 R4、基址 B4、基址+变址 B4/X4、`66` 位次。 */
        asm_ok("{rex2} lea rax, [rbx]\n", e_lea_rx, sizeof e_lea_rx);
        asm_ok("{rex2} lea rax, [r16]\n", e_lea_r16b, sizeof e_lea_r16b);
        asm_ok("lea rax, [r16+r17*2+8]\n", e_lea_bi, sizeof e_lea_bi);
        asm_ok("{rex2} lea r16, [rax]\n", e_lea_r16, sizeof e_lea_r16);
        asm_ok("lea r16, [r31]\n", e_lea_r31b, sizeof e_lea_r31b);
        asm_ok("{rex2} lea r16, [r16]\n", e_lea_r16r16,
               sizeof e_lea_r16r16);
        asm_ok("lea r31, [r16]\n", e_lea_r31, sizeof e_lea_r31);
        asm_ok("lea eax, [r16]\n", e_lea_eax16, sizeof e_lea_eax16);
        asm_ok("lea ax, [r16]\n", e_lea_ax16, sizeof e_lea_ax16);

        /* bt 族：/s 的 reg 与 rm 两侧都能是 EGPR；BA/4..7 的 imm8 形状。 */
        asm_ok("{rex2} bt rax, rbx\n", e_bt_rx, sizeof e_bt_rx);
        asm_ok("{rex2} bt rax, r16\n", e_bt_src16, sizeof e_bt_src16);
        asm_ok("bt r16, rax\n", e_bt_dst16, sizeof e_bt_dst16);
        asm_ok("bt r16, 3\n", e_bt_imm, sizeof e_bt_imm);
        asm_ok("bt qword [r16], 3\n", e_bt_mem_imm, sizeof e_bt_mem_imm);
        asm_ok("bt qword [rax], r16\n", e_bt_mem_src, sizeof e_bt_mem_src);
        asm_ok("bt qword [r16+r17*2], rax\n", e_bt_bi, sizeof e_bt_bi);
        asm_ok("bts qword [r16], rax\n", e_bts_mem, sizeof e_bts_mem);
        asm_ok("bts qword [rbx+r16*2], r16\n", e_bts_ix, sizeof e_bts_ix);
        asm_ok("btr qword [rax], r16\n", e_btr_mem, sizeof e_btr_mem);
        asm_ok("btr r16, r16\n", e_btr_r16, sizeof e_btr_r16);
        asm_ok("btc qword [r16], r16\n", e_btc_mem, sizeof e_btc_mem);
        asm_ok("btc r16, 3\n", e_btc_imm, sizeof e_btc_imm);

        /* shld/shrd：cl 与 imm8 不占 ModRM.reg；目的 rm 与源 reg 都可扩展。 */
        asm_ok("{rex2} shld rax, rbx, cl\n", e_shld_rx, sizeof e_shld_rx);
        asm_ok("shld rax, r16, cl\n", e_shld_src, sizeof e_shld_src);
        asm_ok("shld r16, rax, cl\n", e_shld_dst, sizeof e_shld_dst);
        asm_ok("shld qword [r16], rax, cl\n", e_shld_mem, sizeof e_shld_mem);
        asm_ok("shld qword [r16], rax, 3\n", e_shld_mem_ib,
               sizeof e_shld_mem_ib);
        asm_ok("{rex2} shld ax, bx, 3\n", e_shld_ax, sizeof e_shld_ax);
        asm_ok("{rex2} shrd rax, rbx, 3\n", e_shrd_rx, sizeof e_shrd_rx);
        asm_ok("shrd r16, rax, cl\n", e_shrd_dst, sizeof e_shrd_dst);
        asm_ok("shrd qword [rax], r16, cl\n", e_shrd_src, sizeof e_shrd_src);
        asm_ok("shrd qword [r16], rax, 3\n", e_shrd_mem_ib,
               sizeof e_shrd_mem_ib);

        /* 负例：能力缺口、模式、操作数形状（lea 只收内存源）。 */
        asm_fail_msg("cpu x86-64\nlea rax, [r16]\n",
                     "requires APX, which is not enabled");
        asm_fail_msg("bits 32\n{rex2} lea eax, ebx\n",
                     "requires 64-bit mode");
        asm_fail_msg("lea rax, rbx\n",
                     "operand 2 of 'lea' must be a memory operand");
    }

    /* ---------------- TC-248 / ADR-0186：段寄存器 push/pop 的 REX2 ----------------
     * NASM 3.02 -f bin 实测（ADR-0186 §2）：FIXED 0F A0/A8/A1/A9 只换前缀，
     * payload 0x80 = M0=1（0F 映射）、W=0；固定字节流里不再出现 0F。 */
    {
        const unsigned char e_push_fs[] = {0xD5, 0x80, 0xA0};
        const unsigned char e_pop_fs[]  = {0xD5, 0x80, 0xA1};
        const unsigned char e_push_gs[] = {0xD5, 0x80, 0xA8};
        const unsigned char e_pop_gs[]  = {0xD5, 0x80, 0xA9};

        asm_ok("{rex2} push fs\n", e_push_fs, sizeof e_push_fs);
        asm_ok("{rex2} pop fs\n", e_pop_fs, sizeof e_pop_fs);
        asm_ok("{rex2} push gs\n", e_push_gs, sizeof e_push_gs);
        asm_ok("{rex2} pop gs\n", e_pop_gs, sizeof e_pop_gs);
        /* 助记符后的装饰符与语句头等价（ADR-0174 实测两侧同字节）。 */
        asm_ok("push {rex2} fs\n", e_push_fs, sizeof e_push_fs);

        /* 非 REX2 字节零变化（回归）。 */
        const unsigned char e_legacy_push[] = {0x0F, 0xA0};
        const unsigned char e_legacy_pop[]  = {0x0F, 0xA9};
        asm_ok("push fs\n", e_legacy_push, sizeof e_legacy_push);
        asm_ok("pop gs\n", e_legacy_pop, sizeof e_legacy_pop);

        /* 负例：模式、能力，以及 es 在长模式没有 REX2 形式。 */
        asm_fail_msg("bits 32\n{rex2} push fs\n", "requires 64-bit mode");
        asm_fail_msg("cpu x86-64\n{rex2} push fs\n",
                     "requires APX, which is not enabled");
        asm_fail("{rex2} push es\n");
    }

    /* ---------------- TC-249 / ADR-0187：32 位 EGPR 地址（r16d–r31d） ----------------
     * NASM 3.02 -f bin 实测（ADR-0187 §2）：地址尺寸由基址/变址宽度给，
     * 4 字节寄存器触发 `0x67`（在 `66`/`D5` 之前）；B4/X4 仍在 payload。 */
    {
        const unsigned char a_r16d[]   = {0x67, 0xD5, 0x10, 0x8B, 0x00};
        const unsigned char a_r16d_w[] = {0x67, 0xD5, 0x18, 0x8B, 0x00};
        const unsigned char a_r17d[]   = {0x67, 0xD5, 0x10, 0x8B, 0x01};
        const unsigned char a_r20d[]   = {0x67, 0xD5, 0x10, 0x8B, 0x04,
                                          0x24};
        const unsigned char a_r21d[]   = {0x67, 0xD5, 0x10, 0x8B, 0x45,
                                          0x00};
        const unsigned char a_disp8[]  = {0x67, 0xD5, 0x10, 0x8B, 0x40,
                                          0x08};
        const unsigned char a_bi[]     = {0x67, 0xD5, 0x30, 0x8B, 0x04,
                                          0x48};
        const unsigned char a_bi4[]    = {0x67, 0xD5, 0x30, 0x8B, 0x04,
                                          0x60};
        const unsigned char a_r31d[]   = {0x67, 0xD5, 0x11, 0x8B, 0x07};
        const unsigned char a_nobase[] = {0x67, 0xD5, 0x20, 0x8B, 0x04,
                                          0x85, 0x00, 0x00, 0x00, 0x00};
        const unsigned char a_store[]  = {0x67, 0xD5, 0x10, 0x89, 0x00};
        const unsigned char a_movimm[] = {0x67, 0xD5, 0x18, 0xC7, 0x00,
                                          0x01, 0x00, 0x00, 0x00};
        const unsigned char a_inc[]    = {0x67, 0xD5, 0x10, 0xFF, 0x00};
        const unsigned char a_shl[]    = {0x67, 0xD5, 0x10, 0xD1, 0x20};
        const unsigned char a_lea[]    = {0x67, 0xD5, 0x10, 0x8D, 0x00};
        const unsigned char a_reg_dst[] = {0xD5, 0x10, 0x89, 0xC0};
        const unsigned char a_reg_src[] = {0xD5, 0x40, 0x89, 0xC0};
        const unsigned char a_add[]    = {0xD5, 0x10, 0x01, 0xC0};
        const unsigned char a_mov_imm_r[] = {0xD5, 0x10, 0xB8,
                                             0x01, 0x00, 0x00, 0x00};
        const unsigned char a_both[]   = {0x67, 0xD5, 0x50, 0x8B, 0x00};
        const unsigned char a_explicit[] = {0x67, 0xD5, 0x00, 0x8B, 0x03};
        /* 既有非 EGPR 字节零变化（回归）。 */
        const unsigned char a_ebx[]    = {0x67, 0x8B, 0x03};
        const unsigned char a_r16[]    = {0xD5, 0x18, 0x8B, 0x00};

        asm_ok("mov eax, [r16d]\n", a_r16d, sizeof a_r16d);
        asm_ok("mov rax, [r16d]\n", a_r16d_w, sizeof a_r16d_w);
        asm_ok("mov eax, [r17d]\n", a_r17d, sizeof a_r17d);
        asm_ok("mov eax, [r20d]\n", a_r20d, sizeof a_r20d);
        asm_ok("mov eax, [r21d]\n", a_r21d, sizeof a_r21d);
        asm_ok("mov eax, [r16d+8]\n", a_disp8, sizeof a_disp8);
        asm_ok("mov eax, [r16d+r17d*2]\n", a_bi, sizeof a_bi);
        asm_ok("mov eax, [r16d+r20d*2]\n", a_bi4, sizeof a_bi4);
        asm_ok("mov eax, [r31d]\n", a_r31d, sizeof a_r31d);
        asm_ok("mov eax, [r16d*4]\n", a_nobase, sizeof a_nobase);
        asm_ok("mov [r16d], eax\n", a_store, sizeof a_store);
        asm_ok("mov qword [r16d], 1\n", a_movimm, sizeof a_movimm);
        asm_ok("inc dword [r16d]\n", a_inc, sizeof a_inc);
        asm_ok("shl dword [r16d], 1\n", a_shl, sizeof a_shl);
        asm_ok("lea eax, [r16d]\n", a_lea, sizeof a_lea);
        asm_ok("mov r16d, eax\n", a_reg_dst, sizeof a_reg_dst);
        asm_ok("mov eax, r16d\n", a_reg_src, sizeof a_reg_src);
        asm_ok("add r16d, eax\n", a_add, sizeof a_add);
        asm_ok("mov r16d, 1\n", a_mov_imm_r, sizeof a_mov_imm_r);
        asm_ok("mov r16d, [r16d]\n", a_both, sizeof a_both);
        asm_ok("{rex2} mov eax, [ebx]\n", a_explicit, sizeof a_explicit);
        asm_ok("mov eax, [ebx]\n", a_ebx, sizeof a_ebx);
        asm_ok("mov rax, [r16]\n", a_r16, sizeof a_r16);

        /* 负例：APX 只在长模式；地址尺寸不能混用。 */
        asm_fail_msg("bits 32\nmov eax, [r16d]\n",
                     "requires 64-bit mode");
        asm_fail_msg("cpu x86-64\nmov eax, [r16d]\n",
                     "requires APX, which is not enabled");
        asm_fail_msg("mov eax, [r16d+r16]\n", "same size");
    }

    /* ---------------- TC-250 / ADR-0188：8/16 位 EGPR 名字（r16w/r16b） ----------------
     * NASM 3.02 -f bin 实测（ADR-0188 §2）：16 位由 66 承载（在 D5 前），
     * 8 位无额外前缀；payload W=0，B3/B4/R3/R4 与低 3 位分工不变。 */
    {
        const unsigned char w_dst[]    = {0x66, 0xD5, 0x10, 0x89, 0xC0};
        const unsigned char w_src[]    = {0x66, 0xD5, 0x40, 0x89, 0xC0};
        const unsigned char w_2w[]     = {0x66, 0xD5, 0x50, 0x89, 0xC8};
        const unsigned char w_imm8[]   = {0x66, 0xD5, 0x10, 0xB8, 0x01, 0x00};
        const unsigned char w_imm16[]  = {0x66, 0xD5, 0x10, 0xB8, 0x34, 0x12};
        const unsigned char w_r31d[]   = {0x66, 0xD5, 0x11, 0x89, 0xC7};
        const unsigned char w_r31s[]   = {0x66, 0xD5, 0x44, 0x89, 0xF8};
        const unsigned char b_dst[]    = {0xD5, 0x10, 0x88, 0xC0};
        const unsigned char b_src[]    = {0xD5, 0x40, 0x88, 0xC0};
        const unsigned char b_imm[]    = {0xD5, 0x10, 0xB0, 0x01};
        const unsigned char b_imm_ff[] = {0xD5, 0x10, 0xB0, 0xFF};
        const unsigned char b_r31d[]   = {0xD5, 0x11, 0x88, 0xC7};
        const unsigned char b_r31s[]   = {0xD5, 0x44, 0x88, 0xF8};
        const unsigned char add_w[]    = {0x66, 0xD5, 0x10, 0x01, 0xC0};
        const unsigned char add_ws[]   = {0x66, 0xD5, 0x40, 0x01, 0xC0};
        const unsigned char add_wimm[] = {0x66, 0xD5, 0x10, 0x81, 0xC0,
                                          0x34, 0x12};
        const unsigned char add_bimm[] = {0xD5, 0x10, 0x80, 0xC0, 0x01};
        const unsigned char inc_w[]    = {0x66, 0xD5, 0x10, 0xFF, 0xC0};
        const unsigned char inc_b[]    = {0xD5, 0x10, 0xFE, 0xC0};
        const unsigned char store_w[]  = {0x66, 0xD5, 0x40, 0x89, 0x00};
        const unsigned char load_w[]   = {0x66, 0xD5, 0x40, 0x8B, 0x00};
        const unsigned char store_b[]  = {0xD5, 0x40, 0x88, 0x00};
        const unsigned char load_b[]   = {0xD5, 0x40, 0x8A, 0x00};
        const unsigned char addr32[]   = {0x67, 0x66, 0xD5, 0x50, 0x8B,
                                          0x40, 0x04};
        const unsigned char spl_dst[]  = {0xD5, 0x10, 0x88, 0xE0};
        const unsigned char spl_src[]  = {0xD5, 0x40, 0x88, 0xC4};
        const unsigned char lea_w[]    = {0x66, 0xD5, 0x40, 0x8D, 0x00};
        const unsigned char bt_w[]     = {0x66, 0xD5, 0x90, 0xA3, 0xC0};
        const unsigned char test_b[]   = {0xD5, 0x10, 0x84, 0xC0};
        const unsigned char cmp_w[]    = {0x66, 0xD5, 0x10, 0x81, 0xF8,
                                          0xFF, 0x7F};
        const unsigned char shl_w[]    = {0x66, 0xD5, 0x10, 0xD1, 0xE0};
        const unsigned char push_w[]   = {0x66, 0xD5, 0x10, 0x50};
        const unsigned char pop_w[]    = {0x66, 0xD5, 0x10, 0x58};
        /* 既有非 EGPR 字节零变化（回归）。 */
        const unsigned char reg_w[]    = {0x66, 0x89, 0xD8};
        const unsigned char push_16[]  = {0xD5, 0x10, 0x50};

        asm_ok("mov r16w, ax\n", w_dst, sizeof w_dst);
        asm_ok("mov ax, r16w\n", w_src, sizeof w_src);
        asm_ok("mov r16w, r17w\n", w_2w, sizeof w_2w);
        asm_ok("mov r16w, 1\n", w_imm8, sizeof w_imm8);
        asm_ok("mov r16w, 0x1234\n", w_imm16, sizeof w_imm16);
        asm_ok("mov r31w, ax\n", w_r31d, sizeof w_r31d);
        asm_ok("mov ax, r31w\n", w_r31s, sizeof w_r31s);
        asm_ok("mov r16b, al\n", b_dst, sizeof b_dst);
        asm_ok("mov al, r16b\n", b_src, sizeof b_src);
        asm_ok("mov r16b, 1\n", b_imm, sizeof b_imm);
        asm_ok("mov r16b, 0xFF\n", b_imm_ff, sizeof b_imm_ff);
        asm_ok("mov r31b, al\n", b_r31d, sizeof b_r31d);
        asm_ok("mov al, r31b\n", b_r31s, sizeof b_r31s);
        asm_ok("add r16w, ax\n", add_w, sizeof add_w);
        asm_ok("add ax, r16w\n", add_ws, sizeof add_ws);
        asm_ok("add r16w, 0x1234\n", add_wimm, sizeof add_wimm);
        asm_ok("add r16b, 1\n", add_bimm, sizeof add_bimm);
        asm_ok("inc r16w\n", inc_w, sizeof inc_w);
        asm_ok("inc r16b\n", inc_b, sizeof inc_b);
        asm_ok("mov [rax], r16w\n", store_w, sizeof store_w);
        asm_ok("mov r16w, [rax]\n", load_w, sizeof load_w);
        asm_ok("mov [rax], r16b\n", store_b, sizeof store_b);
        asm_ok("mov r16b, [rax]\n", load_b, sizeof load_b);
        asm_ok("mov r16w, [r16d+4]\n", addr32, sizeof addr32);
        asm_ok("mov r16b, spl\n", spl_dst, sizeof spl_dst);
        asm_ok("mov spl, r16b\n", spl_src, sizeof spl_src);
        asm_ok("lea r16w, [rax]\n", lea_w, sizeof lea_w);
        asm_ok("bt r16w, ax\n", bt_w, sizeof bt_w);
        asm_ok("test r16b, al\n", test_b, sizeof test_b);
        asm_ok("cmp r16w, 0x7FFF\n", cmp_w, sizeof cmp_w);
        asm_ok("shl r16w, 1\n", shl_w, sizeof shl_w);
        asm_ok("push r16w\n", push_w, sizeof push_w);
        asm_ok("pop r16w\n", pop_w, sizeof pop_w);
        asm_ok("mov ax, bx\n", reg_w, sizeof reg_w);
        asm_ok("push r16\n", push_16, sizeof push_16);

        /* 负例：高 8 位与 REX2 互斥；APX 只在长模式；地址不能用 8/16 位。 */
        asm_fail_msg("mov ah, r16b\n", "high-byte register");
        asm_fail_msg("mov r16b, ah\n", "high-byte register");
        asm_fail_msg("bits 32\nmov r16w, ax\n",
                     "not available in 32-bit mode");
        asm_fail_msg("cpu x86-64\nmov r16w, ax\n",
                     "requires APX, which is not enabled");
        asm_fail_msg("mov [r16w], eax\n",
                     "16-bit addressing is not available in 64-bit mode");
        asm_fail("mov eax, r16w\n");
        asm_fail("mov ax, r16b\n");
    }

    /* ---------------- TC-251 / ADR-0189：bt 族没有 EVEX/NF 形状 ----------------
     * APX 规范 355828-007US Rev 7.0 §3.1.5 的提升清单不含 BT/BTS/BTR/BTC；
     * {evex}/{nf} 由 AS266 拒绝，REX2 仍是唯一 APX 路径。 */
    {
        const unsigned char bt_rex2[] = {0xD5, 0x88, 0xA3, 0xD8};

        asm_fail_msg("{evex} bt rax, rbx\n",
                     "requires an EVEX-encoded form of 'bt'");
        asm_fail_msg("bt {nf} rax, rbx\n",
                     "requires an EVEX-encoded form of 'bt'");
        asm_fail_msg("{nf} btc rax, rbx\n",
                     "requires an EVEX-encoded form of 'btc'");
        asm_fail_msg("{evex} bts qword [rax], 3\n",
                     "requires an EVEX-encoded form of 'bts'");
        asm_fail_msg("{evex} btr rax, rbx\n",
                     "requires an EVEX-encoded form of 'btr'");
        asm_ok("{rex2} bt rax, rbx\n", bt_rex2, sizeof bt_rex2);
    }

    /* ---------------- TC-240 / ADR-0178：arith 其余成员的 APX 形式 ---------------- */
    {
        /* NASM 3.02 -f bin 实测（ADR-0178 §2）：or/and/sub/xor/adc/sbb 各 30 个
         * EVEX 形状，前四条带 NFOK；cmp 没有 EVEX，只扩 REX2。
         * EVEX P2：08 = ND0/NF0、0c = ND0/NF1、18 = ND1/NF0。 */
        const unsigned char or_r64[]  = {0x62, 0xF4, 0xFC, 0x08, 0x0B, 0xC3};
        const unsigned char and_r64[] = {0x62, 0xF4, 0xFC, 0x08, 0x23, 0xC3};
        const unsigned char sub_r64[] = {0x62, 0xF4, 0xFC, 0x08, 0x2B, 0xC3};
        const unsigned char xor_r64[] = {0x62, 0xF4, 0xFC, 0x08, 0x33, 0xC3};
        const unsigned char adc_r64[] = {0x62, 0xF4, 0xFC, 0x08, 0x13, 0xC3};
        const unsigned char sbb_r64[] = {0x62, 0xF4, 0xFC, 0x08, 0x1B, 0xC3};

        const unsigned char or_nd[]  = {0x62, 0xF4, 0xFC, 0x18, 0x0B, 0xD9};
        const unsigned char and_nd[] = {0x62, 0xF4, 0xFC, 0x18, 0x23, 0xD9};
        const unsigned char sub_nd[] = {0x62, 0xF4, 0xFC, 0x18, 0x2B, 0xD9};
        const unsigned char xor_nd[] = {0x62, 0xF4, 0xFC, 0x18, 0x33, 0xD9};
        const unsigned char adc_nd[] = {0x62, 0xF4, 0xFC, 0x18, 0x13, 0xD9};
        const unsigned char sbb_nd[] = {0x62, 0xF4, 0xFC, 0x18, 0x1B, 0xD9};

        const unsigned char or_imm[]  = {0x62, 0xF4, 0xFC, 0x08, 0x83, 0xC8,
                                         0x01};
        const unsigned char and_imm[] = {0x62, 0xF4, 0xFC, 0x08, 0x83, 0xE0,
                                         0x01};
        const unsigned char sub_imm[] = {0x62, 0xF4, 0xFC, 0x08, 0x83, 0xE8,
                                         0x01};
        const unsigned char xor_imm[] = {0x62, 0xF4, 0xFC, 0x08, 0x83, 0xF0,
                                         0x01};
        const unsigned char adc_imm[] = {0x62, 0xF4, 0xFC, 0x08, 0x83, 0xD0,
                                         0x01};
        const unsigned char sbb_imm[] = {0x62, 0xF4, 0xFC, 0x08, 0x83, 0xD8,
                                         0x01};

        const unsigned char or_nf[]     = {0x62, 0xF4, 0xFC, 0x0C, 0x0B, 0xC3};
        const unsigned char and_nf[]    = {0x62, 0xF4, 0xFC, 0x0C, 0x23, 0xC3};
        const unsigned char sub_nf[]    = {0x62, 0xF4, 0xFC, 0x0C, 0x2B, 0xC3};
        const unsigned char xor_nf[]    = {0x62, 0xF4, 0xFC, 0x0C, 0x33, 0xC3};
        const unsigned char or_imm_nf[] = {0x62, 0xF4, 0xFC, 0x0C, 0x83, 0xC8,
                                           0x01};

        const unsigned char or_rx[]    = {0xD5, 0x08, 0x09, 0xD8};
        const unsigned char and_rx[]   = {0xD5, 0x08, 0x21, 0xD8};
        const unsigned char sub_rx[]   = {0xD5, 0x08, 0x29, 0xD8};
        const unsigned char xor_rx[]   = {0xD5, 0x08, 0x31, 0xD8};
        const unsigned char adc_rx[]   = {0xD5, 0x08, 0x11, 0xD8};
        const unsigned char sbb_rx[]   = {0xD5, 0x08, 0x19, 0xD8};
        const unsigned char cmp_rx[]   = {0xD5, 0x08, 0x39, 0xD8};
        const unsigned char or_egpr[]  = {0xD5, 0x48, 0x09, 0xC0};
        const unsigned char cmp_egpr[] = {0xD5, 0x48, 0x39, 0xC0};
        const unsigned char or_store[] = {0xD5, 0x08, 0x09, 0x18};
        const unsigned char or_load[]  = {0xD5, 0x08, 0x0B, 0x03};
        const unsigned char or_ibs[]   = {0xD5, 0x08, 0x83, 0xC9, 0x7F};
        const unsigned char or_iz[]    = {0xD5, 0x08, 0x81, 0xC9, 0x80, 0x00,
                                          0x00, 0x00};
        /* TC-246 / ADR-0184：EGPR 内存基址。 */
        const unsigned char or_egpr_mem[] = {0xD5, 0x18, 0x0B, 0x00};
        const unsigned char or_16[]    = {0x66, 0xD5, 0x00, 0x09, 0xD8};
        const unsigned char or_leg[]   = {0x48, 0x09, 0xD8};
        const unsigned char cmp_leg[]  = {0x48, 0x39, 0xD8};

        /* 六条的两操作数、三操作数 NDD3、两操作数立即数。 */
        asm_ok("or {evex} rax, rbx\n", or_r64, sizeof or_r64);
        asm_ok("and {evex} rax, rbx\n", and_r64, sizeof and_r64);
        asm_ok("sub {evex} rax, rbx\n", sub_r64, sizeof sub_r64);
        asm_ok("xor {evex} rax, rbx\n", xor_r64, sizeof xor_r64);
        asm_ok("adc {evex} rax, rbx\n", adc_r64, sizeof adc_r64);
        asm_ok("sbb {evex} rax, rbx\n", sbb_r64, sizeof sbb_r64);

        asm_ok("or rax, rbx, rcx\n", or_nd, sizeof or_nd);
        asm_ok("and rax, rbx, rcx\n", and_nd, sizeof and_nd);
        asm_ok("sub rax, rbx, rcx\n", sub_nd, sizeof sub_nd);
        asm_ok("xor rax, rbx, rcx\n", xor_nd, sizeof xor_nd);
        asm_ok("adc rax, rbx, rcx\n", adc_nd, sizeof adc_nd);
        asm_ok("sbb rax, rbx, rcx\n", sbb_nd, sizeof sbb_nd);

        asm_ok("or {evex} rax, 1\n", or_imm, sizeof or_imm);
        asm_ok("and {evex} rax, 1\n", and_imm, sizeof and_imm);
        asm_ok("sub {evex} rax, 1\n", sub_imm, sizeof sub_imm);
        asm_ok("xor {evex} rax, 1\n", xor_imm, sizeof xor_imm);
        asm_ok("adc {evex} rax, 1\n", adc_imm, sizeof adc_imm);
        asm_ok("sbb {evex} rax, 1\n", sbb_imm, sizeof sbb_imm);

        /* `{nf}` 只落在 or/and/sub/xor（NFOK）；adc/sbb 无此能力。 */
        asm_ok("or {nf} rax, rbx\n", or_nf, sizeof or_nf);
        asm_ok("and {nf} rax, rbx\n", and_nf, sizeof and_nf);
        asm_ok("sub {nf} rax, rbx\n", sub_nf, sizeof sub_nf);
        asm_ok("xor {nf} rax, rbx\n", xor_nf, sizeof xor_nf);
        asm_ok("or {nf} rax, 1\n", or_imm_nf, sizeof or_imm_nf);
        asm_fail_msg("adc {nf} rax, rbx\n", "can suppress flags");
        asm_fail_msg("sbb {nf} rax, rbx\n", "can suppress flags");

        /* REX2 扩到 7 条传统行；EGPR 自动选择沿用 add 的规则。 */
        asm_ok("or {rex2} rax, rbx\n", or_rx, sizeof or_rx);
        asm_ok("and {rex2} rax, rbx\n", and_rx, sizeof and_rx);
        asm_ok("sub {rex2} rax, rbx\n", sub_rx, sizeof sub_rx);
        asm_ok("xor {rex2} rax, rbx\n", xor_rx, sizeof xor_rx);
        asm_ok("adc {rex2} rax, rbx\n", adc_rx, sizeof adc_rx);
        asm_ok("sbb {rex2} rax, rbx\n", sbb_rx, sizeof sbb_rx);
        asm_ok("cmp {rex2} rax, rbx\n", cmp_rx, sizeof cmp_rx);
        asm_ok("or rax, r16\n", or_egpr, sizeof or_egpr);
        asm_ok("cmp rax, r16\n", cmp_egpr, sizeof cmp_egpr);
        asm_ok("or {rex2} qword [rax], rbx\n", or_store, sizeof or_store);
        asm_ok("or {rex2} rax, [rbx]\n", or_load, sizeof or_load);
        asm_ok("or {rex2} rcx, 0x7f\n", or_ibs, sizeof or_ibs);
        asm_ok("or {rex2} rcx, 0x80\n", or_iz, sizeof or_iz);
        asm_ok("or {rex2} ax, bx\n", or_16, sizeof or_16);

        /* 回归：无装饰符、无 EGPR 的既有字节不变。 */
        asm_ok("or rax, rbx\n", or_leg, sizeof or_leg);
        asm_ok("cmp rax, rbx\n", cmp_leg, sizeof cmp_leg);

        /* 负例：cmp 无 EVEX；REX2 冲突/模式/high-byte/EGPR 内存。 */
        asm_fail_msg("cmp {evex} rax, rbx\n",
                     "requires an EVEX-encoded form");
        asm_fail_msg("cmp {nf} rax, rbx\n",
                     "requires an EVEX-encoded form");
        asm_fail_msg("or {rex2} {evex} rax, rbx\n",
                     "cannot be combined with '{vex}', '{evex}' or '{nf}'");
        asm_fail_msg("bits 32\nor {rex2} eax, ebx\n", "requires 64-bit mode");
        asm_fail_msg("or {rex2} ah, al\n",
                     "cannot be used with a REX prefix");
        /* EGPR 内存基址由 TC-246 放开；负例只剩装饰符冲突。 */
        asm_ok("or rax, [r16]\n", or_egpr_mem, sizeof or_egpr_mem);
    }

    /* ---------------- TC-241 / ADR-0179：一元与移位的 APX EVEX 形式 ---------------- */
    {
        /* NASM 3.02 -f bin 实测（ADR-0179 §2）：一元 4 条各 4 宽度，移位
         * 8 条各 cl / 隐式 1 / imm8 三档；not 不写标志、无 NFOK。 */
        const unsigned char inc_r64[]   = {0x62, 0xF4, 0xFC, 0x08, 0xFF, 0xC0};
        const unsigned char inc_al[]    = {0x62, 0xF4, 0x7C, 0x08, 0xFE, 0xC0};
        const unsigned char inc_ax[]    = {0x62, 0xF4, 0x7D, 0x08, 0xFF, 0xC0};
        const unsigned char inc_eax[]   = {0x62, 0xF4, 0x7C, 0x08, 0xFF, 0xC0};
        const unsigned char inc_m64[]   = {0x62, 0xF4, 0xFC, 0x08, 0xFF, 0x00};
        const unsigned char inc_m8[]    = {0x62, 0xF4, 0x7C, 0x08, 0xFE, 0x00};
        const unsigned char inc_nf[]    = {0x62, 0xF4, 0xFC, 0x0C, 0xFF, 0xC0};
        const unsigned char inc_nf_m8[] = {0x62, 0xF4, 0x7C, 0x0C, 0xFE, 0x00};
        const unsigned char inc_egpr[]  = {0x62, 0xFC, 0xFC, 0x08, 0xFF, 0xC0};
        const unsigned char inc_spl[]   = {0x62, 0xF4, 0x7C, 0x08, 0xFE, 0xC4};
        const unsigned char dec_r64[]   = {0x62, 0xF4, 0xFC, 0x08, 0xFF, 0xC8};
        const unsigned char dec_m8[]    = {0x62, 0xF4, 0x7C, 0x08, 0xFE, 0x08};
        const unsigned char neg_r64[]   = {0x62, 0xF4, 0xFC, 0x08, 0xF7, 0xD8};
        const unsigned char neg_al[]    = {0x62, 0xF4, 0x7C, 0x08, 0xF6, 0xD8};
        const unsigned char neg_m8[]    = {0x62, 0xF4, 0x7C, 0x08, 0xF6, 0x18};
        const unsigned char neg_m64[]   = {0x62, 0xF4, 0xFC, 0x08, 0xF7, 0x18};
        const unsigned char neg_nf[]    = {0x62, 0xF4, 0xFC, 0x0C, 0xF7, 0xD8};
        const unsigned char neg_nf_m64[] = {0x62, 0xF4, 0xFC, 0x0C, 0xF7, 0x18};
        const unsigned char not_r64[]   = {0x62, 0xF4, 0xFC, 0x08, 0xF7, 0xD0};
        const unsigned char not_al[]    = {0x62, 0xF4, 0x7C, 0x08, 0xF6, 0xD0};
        const unsigned char not_m8[]    = {0x62, 0xF4, 0x7C, 0x08, 0xF6, 0x10};
        const unsigned char not_m64[]   = {0x62, 0xF4, 0xFC, 0x08, 0xF7, 0x10};

        const unsigned char shl_1[]     = {0x62, 0xF4, 0xFC, 0x08, 0xD1, 0xE0};
        const unsigned char shl_1_nf[]  = {0x62, 0xF4, 0xFC, 0x0C, 0xD1, 0xE0};
        const unsigned char shl_cl[]    = {0x62, 0xF4, 0xFC, 0x08, 0xD3, 0xE0};
        const unsigned char shl_cl_nf[] = {0x62, 0xF4, 0xFC, 0x0C, 0xD3, 0xE0};
        const unsigned char shl_ib[]    = {0x62, 0xF4, 0xFC, 0x08, 0xC1, 0xE0,
                                           0x7F};
        const unsigned char shl_ib80[]  = {0x62, 0xF4, 0xFC, 0x08, 0xC1, 0xE0,
                                           0x80};
        const unsigned char shl_ib_nf[] = {0x62, 0xF4, 0xFC, 0x0C, 0xC1, 0xE0,
                                           0x7F};
        const unsigned char shl_m1[]    = {0x62, 0xF4, 0xFC, 0x08, 0xD1, 0x20};
        const unsigned char shl_m16_1[] = {0x62, 0xF4, 0x7D, 0x08, 0xD1, 0x20};
        const unsigned char shl_m8_1[]  = {0x62, 0xF4, 0x7C, 0x08, 0xD0, 0x20};
        const unsigned char shl_m8_nf[] = {0x62, 0xF4, 0x7C, 0x0C, 0xD0, 0x20};
        const unsigned char shl_al_nf[] = {0x62, 0xF4, 0x7C, 0x0C, 0xD0, 0xE0};
        const unsigned char shl_ax_nf[] = {0x62, 0xF4, 0x7D, 0x0C, 0xD1, 0xE0};
        const unsigned char shl_eax_nf[] = {0x62, 0xF4, 0x7C, 0x0C, 0xD1, 0xE0};
        const unsigned char shl_alcl_nf[] = {0x62, 0xF4, 0x7C, 0x0C, 0xD2, 0xE0};
        const unsigned char shl_axcl_nf[] = {0x62, 0xF4, 0x7D, 0x0C, 0xD3, 0xE0};
        const unsigned char shl_eaxcl_nf[] = {0x62, 0xF4, 0x7C, 0x0C, 0xD3, 0xE0};
        const unsigned char shr_cl[]    = {0x62, 0xF4, 0xFC, 0x08, 0xD3, 0xE8};
        const unsigned char sar_cl[]    = {0x62, 0xF4, 0xFC, 0x08, 0xD3, 0xF8};
        const unsigned char rol_cl[]    = {0x62, 0xF4, 0xFC, 0x08, 0xD3, 0xC0};
        const unsigned char ror_cl[]    = {0x62, 0xF4, 0xFC, 0x08, 0xD3, 0xC8};
        const unsigned char rcl_cl[]    = {0x62, 0xF4, 0xFC, 0x08, 0xD3, 0xD0};
        const unsigned char rcr_cl[]    = {0x62, 0xF4, 0xFC, 0x08, 0xD3, 0xD8};
        const unsigned char sal_1[]     = {0x62, 0xF4, 0xFC, 0x08, 0xD1, 0xE0};
        const unsigned char shl_egpr1[] = {0x62, 0xFC, 0xFC, 0x08, 0xD1, 0xE0};
        const unsigned char shl_egprcl[] = {0x62, 0xFC, 0xFC, 0x08, 0xD3, 0xE0};
        const unsigned char inc_leg[]   = {0x48, 0xFF, 0xC0};
        const unsigned char shl_leg[]   = {0x48, 0xD1, 0xE0};
        const unsigned char sal_leg[]   = {0x48, 0xD1, 0xE0};
        const unsigned char not_leg[]   = {0x48, 0xF7, 0xD0};

        /* 一元：8/16/32/64、寄存器/内存、NF。 */
        asm_ok("inc {evex} rax\n", inc_r64, sizeof inc_r64);
        asm_ok("inc {evex} al\n", inc_al, sizeof inc_al);
        asm_ok("inc {evex} ax\n", inc_ax, sizeof inc_ax);
        asm_ok("inc {evex} eax\n", inc_eax, sizeof inc_eax);
        asm_ok("inc {evex} qword [rax]\n", inc_m64, sizeof inc_m64);
        asm_ok("inc {evex} byte [rax]\n", inc_m8, sizeof inc_m8);
        asm_ok("inc {nf} rax\n", inc_nf, sizeof inc_nf);
        asm_ok("inc {nf} byte [rax]\n", inc_nf_m8, sizeof inc_nf_m8);
        asm_ok("inc {evex} r16\n", inc_egpr, sizeof inc_egpr);
        asm_ok("inc {evex} spl\n", inc_spl, sizeof inc_spl);
        asm_ok("dec {evex} rax\n", dec_r64, sizeof dec_r64);
        asm_ok("dec {evex} byte [rax]\n", dec_m8, sizeof dec_m8);
        asm_ok("neg {evex} rax\n", neg_r64, sizeof neg_r64);
        asm_ok("neg {evex} al\n", neg_al, sizeof neg_al);
        asm_ok("neg {evex} byte [rax]\n", neg_m8, sizeof neg_m8);
        asm_ok("neg {evex} qword [rax]\n", neg_m64, sizeof neg_m64);
        asm_ok("neg {nf} rax\n", neg_nf, sizeof neg_nf);
        asm_ok("neg {nf} qword [rax]\n", neg_nf_m64, sizeof neg_nf_m64);
        asm_ok("not {evex} rax\n", not_r64, sizeof not_r64);
        asm_ok("not {evex} al\n", not_al, sizeof not_al);
        asm_ok("not {evex} byte [rax]\n", not_m8, sizeof not_m8);
        asm_ok("not {evex} qword [rax]\n", not_m64, sizeof not_m64);

        /* 移位：三档计数 × 四宽度，七条助记符 + sal。 */
        asm_ok("shl {evex} rax, 1\n", shl_1, sizeof shl_1);
        asm_ok("shl {nf} rax, 1\n", shl_1_nf, sizeof shl_1_nf);
        asm_ok("shl {evex} rax, cl\n", shl_cl, sizeof shl_cl);
        asm_ok("shl {nf} rax, cl\n", shl_cl_nf, sizeof shl_cl_nf);
        asm_ok("shl {evex} rax, 0x7f\n", shl_ib, sizeof shl_ib);
        asm_ok("shl {evex} rax, 0x80\n", shl_ib80, sizeof shl_ib80);
        asm_ok("shl {nf} rax, 0x7f\n", shl_ib_nf, sizeof shl_ib_nf);
        asm_ok("shl {evex} qword [rax], 1\n", shl_m1, sizeof shl_m1);
        asm_ok("shl {evex} word [rax], 1\n", shl_m16_1, sizeof shl_m16_1);
        asm_ok("shl {evex} byte [rax], 1\n", shl_m8_1, sizeof shl_m8_1);
        asm_ok("shl {nf} byte [rax], 1\n", shl_m8_nf, sizeof shl_m8_nf);
        asm_ok("shl {nf} al, 1\n", shl_al_nf, sizeof shl_al_nf);
        asm_ok("shl {nf} ax, 1\n", shl_ax_nf, sizeof shl_ax_nf);
        asm_ok("shl {nf} eax, 1\n", shl_eax_nf, sizeof shl_eax_nf);
        asm_ok("shl {nf} al, cl\n", shl_alcl_nf, sizeof shl_alcl_nf);
        asm_ok("shl {nf} ax, cl\n", shl_axcl_nf, sizeof shl_axcl_nf);
        asm_ok("shl {nf} eax, cl\n", shl_eaxcl_nf, sizeof shl_eaxcl_nf);
        asm_ok("shr {evex} rax, cl\n", shr_cl, sizeof shr_cl);
        asm_ok("sar {evex} rax, cl\n", sar_cl, sizeof sar_cl);
        asm_ok("rol {evex} rax, cl\n", rol_cl, sizeof rol_cl);
        asm_ok("ror {evex} rax, cl\n", ror_cl, sizeof ror_cl);
        asm_ok("rcl {evex} rax, cl\n", rcl_cl, sizeof rcl_cl);
        asm_ok("rcr {evex} rax, cl\n", rcr_cl, sizeof rcr_cl);
        asm_ok("sal {evex} rax, 1\n", sal_1, sizeof sal_1);
        asm_ok("shl {evex} r16, 1\n", shl_egpr1, sizeof shl_egpr1);
        asm_ok("shl {evex} r16, cl\n", shl_egprcl, sizeof shl_egprcl);

        /* 回归：无装饰符时仍走传统行。 */
        asm_ok("inc rax\n", inc_leg, sizeof inc_leg);
        asm_ok("shl rax, 1\n", shl_leg, sizeof shl_leg);
        asm_ok("sal rax, 1\n", sal_leg, sizeof sal_leg);
        asm_ok("not rax\n", not_leg, sizeof not_leg);

        /* 负例：not 不写标志；test 无 EVEX；裸内存缺宽度；计数负数。 */
        asm_fail_msg("not {nf} rax\n", "can suppress flags");
        asm_fail_msg("test {evex} rax, rbx\n",
                     "requires an EVEX-encoded form");
        asm_fail_msg("test {nf} rax, rbx\n",
                     "requires an EVEX-encoded form");
        asm_fail_msg("inc {evex} [rax]\n", "operand size required");
        asm_fail_msg("shl {evex} [rax], 1\n", "operand size required");
        asm_fail_msg("shl al, -1\n", "shift count -1 out of range");
    }

    /* ---------------- TC-259 / ADR-0196：APX ccmp/ctest（map4 SCC） ---------------- */
    {
        /* NASM 3.02 -f bin 实测：P1 = W|0x04|(dfv<<3)|pp，P2 = SCC。
         * DFV 位序 OF,SF,ZF,CF（值 = of<<3 | sf<<2 | zf<<1 | cf）。 */
        const unsigned char nz_0[]    = {0x62, 0xF4, 0x84, 0x05, 0x39, 0xD8};
        const unsigned char nz_cf[]   = {0x62, 0xF4, 0x8C, 0x05, 0x39, 0xD8};
        const unsigned char nz_all[]  = {0x62, 0xF4, 0xFC, 0x05, 0x39, 0xD8};
        const unsigned char e_zf_m[]  = {0x62, 0xF4, 0x94, 0x04, 0x39, 0x03};
        const unsigned char b_m8[]    = {0x62, 0xF4, 0x04, 0x02, 0x38, 0x03};
        const unsigned char g_egpr[]  = {0x62, 0x6C, 0x84, 0x0F, 0x39, 0xF8};
        const unsigned char g_m16[]   = {0x62, 0xF4, 0x05, 0x0F, 0x81, 0x3B,
                                         0x34, 0x12};
        const unsigned char g_m32[]   = {0x62, 0xF4, 0x04, 0x0F, 0x83, 0x3B,
                                         0x7F};
        const unsigned char l_imm[]   = {0x62, 0xF4, 0xCC, 0x0C, 0x81, 0xF8,
                                         0x34, 0x12, 0x00, 0x00};
        const unsigned char t_nz[]    = {0x62, 0xF4, 0x84, 0x05, 0x85, 0xD8};
        const unsigned char t_nz_m[]  = {0x62, 0xF4, 0x0C, 0x05, 0x84, 0x03};
        const unsigned char t_z_imm[] = {0x62, 0xF4, 0x84, 0x04, 0xF7, 0xC0,
                                         0x34, 0x12, 0x00, 0x00};
        const unsigned char t_l_m8[]  = {0x62, 0xF4, 0x04, 0x0C, 0xF6, 0x03,
                                         0x7F};
        const unsigned char t_l_m16[] = {0x62, 0xF4, 0x05, 0x0C, 0xF7, 0x03,
                                         0x34, 0x12};
        /* 16 个 SCC 值的规范后缀（基础助记符 + 条件）。 */
        const unsigned char scc_o[]   = {0x62, 0xF4, 0x84, 0x00, 0x39, 0xD8};
        const unsigned char scc_no[]  = {0x62, 0xF4, 0x84, 0x01, 0x39, 0xD8};
        const unsigned char scc_c[]   = {0x62, 0xF4, 0x84, 0x02, 0x39, 0xD8};
        const unsigned char scc_nc[]  = {0x62, 0xF4, 0x84, 0x03, 0x39, 0xD8};
        const unsigned char scc_z[]   = {0x62, 0xF4, 0x84, 0x04, 0x39, 0xD8};
        const unsigned char scc_nz[]  = {0x62, 0xF4, 0x84, 0x05, 0x39, 0xD8};
        const unsigned char scc_na[]  = {0x62, 0xF4, 0x84, 0x06, 0x39, 0xD8};
        const unsigned char scc_a[]   = {0x62, 0xF4, 0x84, 0x07, 0x39, 0xD8};
        const unsigned char scc_s[]   = {0x62, 0xF4, 0x84, 0x08, 0x39, 0xD8};
        const unsigned char scc_ns[]  = {0x62, 0xF4, 0x84, 0x09, 0x39, 0xD8};
        const unsigned char scc_t[]   = {0x62, 0xF4, 0x84, 0x0A, 0x39, 0xD8};
        const unsigned char scc_f[]   = {0x62, 0xF4, 0x84, 0x0B, 0x39, 0xD8};
        const unsigned char scc_l[]   = {0x62, 0xF4, 0x84, 0x0C, 0x39, 0xD8};
        const unsigned char scc_nl[]  = {0x62, 0xF4, 0x84, 0x0D, 0x39, 0xD8};
        const unsigned char scc_ng[]  = {0x62, 0xF4, 0x84, 0x0E, 0x39, 0xD8};
        const unsigned char scc_g[]   = {0x62, 0xF4, 0x84, 0x0F, 0x39, 0xD8};
        /* 常量 spec4：3、15、4（SF）、0。 */
        const unsigned char spec3[]   = {0x62, 0xF4, 0x9C, 0x0F, 0x39, 0xD8};
        const unsigned char spec15[]  = {0x62, 0xF4, 0xFC, 0x0F, 0x39, 0xD8};
        const unsigned char spec4[]   = {0x62, 0xF4, 0xA4, 0x04, 0x39, 0xD8};
        const unsigned char ts_0[]    = {0x62, 0xF4, 0x84, 0x0B, 0x85, 0xD8};
        const unsigned char ts_2[]    = {0x62, 0xF4, 0x94, 0x02, 0x85, 0xD8};
        /* 宽度与 EGPR / 内存方向。 */
        const unsigned char g_16d[]   = {0x62, 0xEC, 0x04, 0x0F, 0x39, 0xC8};
        const unsigned char g_16w[]   = {0x62, 0xEC, 0x05, 0x0F, 0x39, 0xC8};
        const unsigned char g_16b[]   = {0x62, 0xEC, 0x04, 0x0F, 0x38, 0xC8};
        const unsigned char g_m64[]   = {0x62, 0xF4, 0x84, 0x0F, 0x39, 0x03};
        const unsigned char g_rm_m[]  = {0x62, 0xF4, 0x84, 0x0F, 0x3B, 0x03};
        const unsigned char b_al_m[]  = {0x62, 0xF4, 0x04, 0x02, 0x3A, 0x03};
        const unsigned char t_g_m[]   = {0x62, 0xF4, 0x84, 0x0F, 0x85, 0x03};
        const unsigned char t_g_i8[]  = {0x62, 0xF4, 0x84, 0x0F, 0xF7, 0xC0,
                                         0x7F, 0x00, 0x00, 0x00};
        const unsigned char t_g_i32[] = {0x62, 0xF4, 0x84, 0x0F, 0xF7, 0xC0,
                                         0x78, 0x56, 0x34, 0x12};

        /* 四种操作码方向 + 立即数宽度。 */
        asm_ok("cpu apx\nccmpnz {dfv=} rax, rbx\n", nz_0, sizeof nz_0);
        asm_ok("cpu apx\nccmpnz {dfv=cf} rax, rbx\n", nz_cf, sizeof nz_cf);
        asm_ok("cpu apx\nccmpnz {dfv=of,sf,cf,zf} rax, rbx\n", nz_all,
               sizeof nz_all);
        asm_ok("cpu apx\nccmpe {dfv=zf} [rbx], rax\n", e_zf_m,
               sizeof e_zf_m);
        asm_ok("cpu apx\nccmpb {dfv=} byte [rbx], al\n", b_m8, sizeof b_m8);
        asm_ok("cpu apx\nccmpg {dfv=} r16, r31\n", g_egpr, sizeof g_egpr);
        asm_ok("cpu apx\nccmpg {dfv=} word [rbx], 0x1234\n", g_m16,
               sizeof g_m16);
        asm_ok("cpu apx\nccmpg {dfv=} dword [rbx], 0x7f\n", g_m32,
               sizeof g_m32);
        asm_ok("cpu apx\nccmpl {dfv=of,cf} rax, 0x1234\n", l_imm,
               sizeof l_imm);
        asm_ok("cpu apx\nctestnz {dfv=} rax, rbx\n", t_nz, sizeof t_nz);
        asm_ok("cpu apx\nctestnz {dfv=cf} [rbx], al\n", t_nz_m,
               sizeof t_nz_m);
        asm_ok("cpu apx\nctestz {dfv=} rax, 0x1234\n", t_z_imm,
               sizeof t_z_imm);
        asm_ok("cpu apx\nctestl {dfv=} byte [rbx], 0x7f\n", t_l_m8,
               sizeof t_l_m8);
        asm_ok("cpu apx\nctestl {dfv=} word [rbx], 0x1234\n", t_l_m16,
               sizeof t_l_m16);

        /* 16 个 SCC 值 + 别名 + 裸名 + t/f。 */
        asm_ok("cpu apx\nccmpo {dfv=} rax, rbx\n", scc_o, sizeof scc_o);
        asm_ok("cpu apx\nccmpno {dfv=} rax, rbx\n", scc_no, sizeof scc_no);
        asm_ok("cpu apx\nccmpc {dfv=} rax, rbx\n", scc_c, sizeof scc_c);
        asm_ok("cpu apx\nccmpb {dfv=} rax, rbx\n", scc_c, sizeof scc_c);
        asm_ok("cpu apx\nccmpnae {dfv=} rax, rbx\n", scc_c, sizeof scc_c);
        asm_ok("cpu apx\nccmpnc {dfv=} rax, rbx\n", scc_nc, sizeof scc_nc);
        asm_ok("cpu apx\nccmpae {dfv=} rax, rbx\n", scc_nc, sizeof scc_nc);
        asm_ok("cpu apx\nccmpnb {dfv=} rax, rbx\n", scc_nc, sizeof scc_nc);
        asm_ok("cpu apx\nccmpz {dfv=} rax, rbx\n", scc_z, sizeof scc_z);
        asm_ok("cpu apx\nccmpe {dfv=} rax, rbx\n", scc_z, sizeof scc_z);
        asm_ok("cpu apx\nccmpnz {dfv=} rax, rbx\n", scc_nz, sizeof scc_nz);
        asm_ok("cpu apx\nccmpne {dfv=} rax, rbx\n", scc_nz, sizeof scc_nz);
        asm_ok("cpu apx\nccmpna {dfv=} rax, rbx\n", scc_na, sizeof scc_na);
        asm_ok("cpu apx\nccmpbe {dfv=} rax, rbx\n", scc_na, sizeof scc_na);
        asm_ok("cpu apx\nccmpa {dfv=} rax, rbx\n", scc_a, sizeof scc_a);
        asm_ok("cpu apx\nccmpnbe {dfv=} rax, rbx\n", scc_a, sizeof scc_a);
        asm_ok("cpu apx\nccmps {dfv=} rax, rbx\n", scc_s, sizeof scc_s);
        asm_ok("cpu apx\nccmpns {dfv=} rax, rbx\n", scc_ns, sizeof scc_ns);
        asm_ok("cpu apx\nccmpt {dfv=} rax, rbx\n", scc_t, sizeof scc_t);
        asm_ok("cpu apx\nccmpf {dfv=} rax, rbx\n", scc_f, sizeof scc_f);
        asm_ok("cpu apx\nccmp {dfv=} rax, rbx\n", scc_f, sizeof scc_f);
        asm_ok("cpu apx\nccmpl {dfv=} rax, rbx\n", scc_l, sizeof scc_l);
        asm_ok("cpu apx\nccmpnge {dfv=} rax, rbx\n", scc_l, sizeof scc_l);
        asm_ok("cpu apx\nccmpnl {dfv=} rax, rbx\n", scc_nl, sizeof scc_nl);
        asm_ok("cpu apx\nccmpge {dfv=} rax, rbx\n", scc_nl, sizeof scc_nl);
        asm_ok("cpu apx\nccmpng {dfv=} rax, rbx\n", scc_ng, sizeof scc_ng);
        asm_ok("cpu apx\nccmple {dfv=} rax, rbx\n", scc_ng, sizeof scc_ng);
        asm_ok("cpu apx\nccmpg {dfv=} rax, rbx\n", scc_g, sizeof scc_g);
        asm_ok("cpu apx\nccmpnle {dfv=} rax, rbx\n", scc_g, sizeof scc_g);

        /* 常量 spec4 与 {dfv=...} 等价（花括号无逗号也收）。 */
        asm_ok("cpu apx\nccmpg 3, rax, rbx\n", spec3, sizeof spec3);
        asm_ok("cpu apx\nccmpg {dfv=cf,zf} rax, rbx\n", spec3, sizeof spec3);
        asm_ok("cpu apx\nccmpg {dfv=cf,zf}, rax, rbx\n", spec3, sizeof spec3);
        asm_ok("cpu apx\nccmpg 15, rax, rbx\n", spec15, sizeof spec15);
        asm_ok("cpu apx\nccmpe 0x4, rax, rbx\n", spec4, sizeof spec4);
        asm_ok("cpu apx\nctest 0, rax, rbx\n", ts_0, sizeof ts_0);
        asm_ok("cpu apx\nctestb 2, rax, rbx\n", ts_2, sizeof ts_2);

        /* 宽度、EGPR、内存方向与 ctest 立即数。 */
        asm_ok("cpu apx\nccmpg {dfv=} r16d, r17d\n", g_16d, sizeof g_16d);
        asm_ok("cpu apx\nccmpg {dfv=} r16w, r17w\n", g_16w, sizeof g_16w);
        asm_ok("cpu apx\nccmpg {dfv=} r16b, r17b\n", g_16b, sizeof g_16b);
        asm_ok("cpu apx\nccmpg {dfv=} qword [rbx], rax\n", g_m64,
               sizeof g_m64);
        asm_ok("cpu apx\nccmpg {dfv=} rax, qword [rbx]\n", g_rm_m,
               sizeof g_rm_m);
        asm_ok("cpu apx\nccmpb {dfv=} al, byte [rbx]\n", b_al_m,
               sizeof b_al_m);
        asm_ok("cpu apx\nctestg {dfv=} qword [rbx], rax\n", t_g_m,
               sizeof t_g_m);
        asm_ok("cpu apx\nctestg {dfv=} rax, 0x7f\n", t_g_i8, sizeof t_g_i8);
        asm_ok("cpu apx\nctestg {dfv=} rax, 0x12345678\n", t_g_i32,
               sizeof t_g_i32);

        /* `{evex}` 可写，字节不变。 */
        asm_ok("cpu apx\nccmpnz {dfv=} {evex} rax, rbx\n", nz_0,
               sizeof nz_0);

        /* 负例：缺 DFV、DFV 只允许 ccmp/ctest、非法标志、越界、
         * 非首位、32 位模式、操作数个数与宽度。 */
        asm_fail_msg("ccmpnz rax, rbx\n",
                     "require a default flags operand");
        asm_fail_msg("add {dfv=} rax, rbx\n",
                     "only valid with ccmp/ctest");
        asm_fail_msg("ccmpnz {dfv=pf} rax, rbx\n",
                     "invalid '{dfv=...}' flag");
        asm_fail_msg("ccmpnz 16, rax, rbx\n",
                     "default flags value must be 0..15");
        asm_fail_msg("ccmpnz rax, {dfv=} rbx\n",
                     "must be the first operand");
        asm_fail_msg("bits 32\nccmpnz {dfv=} eax, ebx\n",
                     "not available in 32-bit mode");
        asm_fail_msg("ccmpnz {dfv=} rax\n", "expects 2 operands, got 1");
        asm_fail_msg("ctestnz {dfv=} rax, rbx, rcx\n",
                     "expects 2 operands, got 3");
        asm_fail_msg("ccmpnz {dfv=} rax, ebx\n",
                     "must be a 64-bit general register");
        asm_fail_msg("ccmpnz {dfv=} {nf} rax, rbx\n", "'{nf}' requires");
        asm_fail("ccmpp {dfv=} rax, rbx\n");
    }

    lang_pool_free(g_pool);
    g_pool = NULL;
}

TEST_MAIN()
