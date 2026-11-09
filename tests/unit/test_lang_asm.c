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
    {
        const unsigned char w[] = {0x66, 0x41, 0x0F, 0xB6, 0x00};
        asm_ok("movzx ax, byte [r8]\n", w, sizeof w);
    }
    asm_fail("movzx rax, eax\n");     /* movzx 无 32 位源 */
    asm_fail("movsx eax, eax\n");     /* movsx 32 位源仅支持 64 位目标 */
    asm_fail("movzx ax, ax\n");       /* 目标宽度必须大于源 */
    asm_fail("movsx al, byte [rax]\n");
    asm_fail("movzx eax, [rax]\n");   /* 内存源缺少宽度前缀 */
    asm_fail("movzx eax, 1\n");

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
        const unsigned char w[] = {0x69, 0xC3, 0x05, 0x00, 0x00, 0x00};
        asm_ok("imul eax, ebx, 5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x48, 0x69, 0xC3, 0x05, 0x00, 0x00, 0x00};
        asm_ok("imul rax, rbx, 5\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x69, 0x00, 0x05, 0x00, 0x00, 0x00};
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

    /* 移位/循环移位：cl（D2/D3）与 imm8（C0/C1） */
    {
        const unsigned char w[] = {0x48, 0xC1, 0xE0, 0x01};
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
        const unsigned char w[] = {0xC0, 0xC0, 0x01};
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
    asm_fail("setz [rax]\n");     /* 内存目标缺少宽度前缀 */
    asm_fail("setz al, bl\n");

    /* xchg / bswap */
    {
        const unsigned char w[] = {0x48, 0x87, 0xD8};
        asm_ok("xchg rax, rbx\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x86, 0x08};
        asm_ok("xchg byte [rax], cl\n", w, sizeof w);
    }
    {
        const unsigned char w[] = {0x44, 0x87, 0xC0};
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
