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

/* 汇编源码；成功时 out 为 flat binary 字节。aopt 为 NULL 时使用默认
 * 选项（分支自动松弛）。 */
static bool asm_src_opt(const char *src, const LangAsmOptions *aopt,
                        SBuf *out) {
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
        ok = lang_asm_assemble("<test>", &ir, aopt, out);
    }
    lang_ir_free(&ir);
    lang_module_free(&mod);
    return ok;
}

static bool asm_src(const char *src, SBuf *out) {
    return asm_src_opt(src, NULL, out);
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
    /* mov：立即数按寄存器宽度选择编码 */
    {
        const unsigned char w[] = {0x48, 0xC7, 0xC0, 0x01, 0x00, 0x00, 0x00};
        asm_ok("mov rax, 1\n", w, sizeof w);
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
    /* ALU：寄存器/立即数（立即数固定 0x81，不使用 0x83） */
    {
        const unsigned char w[] = {0x48, 0x01, 0xD8};
        asm_ok("add rax, rbx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x81, 0xC0, 0x01, 0x00, 0x00, 0x00};
        asm_ok("add rax, 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x81, 0xEC, 0x08, 0x00, 0x00, 0x00};
        asm_ok("sub rsp, 8\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x81, 0xE0, 0xFF, 0x00, 0x00, 0x00};
        asm_ok("and eax, 0xFF\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x81, 0xF8, 0x00, 0x00, 0x00, 0x00};
        asm_ok("cmp rax, 0\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x31, 0xC0};
        asm_ok("xor rax, rax\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0xF7, 0xC0, 0x01, 0x00, 0x00, 0x00};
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
        const unsigned char w[] = {0x68, 0x01, 0x00, 0x00, 0x00};
        asm_ok("push 1\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0xFF, 0x30};
        asm_ok("push qword [rax]\n", w, sizeof w);
    }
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
    /* branch-relax=none：直接分支固定 rel32 */
    {
        LangAsmOptions aopt;
        const unsigned char w[] = {0xE9, 0x01, 0x00, 0x00,
                                   0x00, 0xC3, 0xC3};
        aopt.branch_relax = 1;
        asm_ok_opt("jmp done\nret\ndone: ret\n", &aopt, w, sizeof w);
    }
    {
        LangAsmOptions aopt;
        const unsigned char w[] = {0x0F, 0x84, 0x01, 0x00, 0x00, 0x00,
                                   0xC3, 0xC3};
        aopt.branch_relax = 1;
        asm_ok_opt("je done\nret\ndone: ret\n", &aopt, w, sizeof w);
    }

    /* 指令错误路径 */
    asm_fail("hlt\n");
    asm_fail("inc [rax]\n");       /* 缺少宽度前缀 */
    asm_fail("mov [rax], 1\n");    /* 缺少宽度前缀 */
    asm_fail("mov [rax], [rbx]\n");
    asm_fail("mov ah, r8b\n");     /* 高字节寄存器与 REX 冲突 */
    asm_fail("add rax\n");
    asm_fail("jmp missing\n");
    asm_fail("ret 1, 2\n");
    asm_fail("mov rax, 0x100000000\n");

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
